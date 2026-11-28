#include "InstrumentEdit.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace emk
{
namespace
{
/** "INST0artic12veloLay3minvel" with prefix "INST0artic" -> (12, "veloLay3minvel"); -1 when
    the key doesn't continue the prefix with a number. */
std::pair<int, std::string> numbered (const std::string& key, const std::string& prefix)
{
    if (key.compare (0, prefix.size(), prefix) != 0)
        return { -1, {} };
    size_t end = prefix.size();
    while (end < key.size() && std::isdigit ((unsigned char) key[end]))
        ++end;
    if (end == prefix.size())
        return { -1, {} };
    return { std::stoi (key.substr (prefix.size(), end - prefix.size())), key.substr (end) };
}

bool startsWith (const std::string& key, const char* prefix)
{
    return key.rfind (prefix, 0) == 0;
}

std::map<std::string, mci::Value> newLayerMeta()
{
    auto release = [] (double first)
    {
        std::vector<float> v ((size_t) mci::rtArrayLen, 1.0f);
        v[0] = (float) first;
        return mci::Value::ofFloats (v);
    };
    return { { "minvel", mci::Value::ofInt (1) }, { "minvol", mci::Value::ofFloat (0.0) },
             { "maxvol", mci::Value::ofFloat (1.0) }, { "minrtl", release (0.3) }, { "maxrtl", release (1.5) } };
}
} // namespace

int InstrumentEdit::Layer::minVelocity() const
{
    const auto it = meta.find ("minvel");
    return it != meta.end() ? it->second.i : 1;
}

juce::String InstrumentEdit::Zone::name() const
{
    const auto it = meta.find ("artn");
    juce::String out;   // latin-1, as stored
    if (it != meta.end())
        for (auto c : it->second.text)
            out << juce::String::charToString ((juce::juce_wchar) (unsigned char) c);
    return out;
}

int InstrumentEdit::Zone::artid() const
{
    const auto it = meta.find ("artid");
    return it != meta.end() ? it->second.i : 0;
}

int InstrumentEdit::Zone::cellCount() const
{
    int n = 0;
    for (const auto& l : layers)
        n += (int) l.cells.size();
    return n;
}

int InstrumentEdit::cellCount() const
{
    int n = 0;
    for (const auto& z : zones)
        n += z.cellCount();
    return n;
}

InstrumentEdit::InstrumentEdit (const mci::MciFile& f)
{
    const int numArt = f.getInt ("INST0numart", -1);
    if (numArt < 0 || f.find ("INST0pool0psz") == nullptr)
        throw mci::Error ("not a Mimic instrument");

    // Each zone's keys and each layer's, split from the file's flat key list.
    zones.resize ((size_t) numArt);
    for (const auto& [key, value] : f.meta)
    {
        const auto [a, rest] = numbered (key, "INST0artic");
        if (a < 0 || a >= numArt)
            continue;
        auto& zone = zones[(size_t) a];
        if (const auto [l, layerKey] = numbered (rest, "veloLay"); l >= 0)
        {
            if (layerKey == "nums" || layerKey == "smpidx")
                continue;
            if ((int) zone.layers.size() <= l)
                zone.layers.resize ((size_t) l + 1);
            zone.layers[(size_t) l].meta[layerKey] = value;
        }
        else if (rest != "numlay")
            zone.meta[rest] = value;
    }

    std::map<int, int> zoneTypeOf;   // artid -> pad zone type
    for (int z = 0; z < f.getInt ("INST0zonecnt"); ++z)
        zoneTypeOf[f.getInt ("INST0zoneArtId" + std::to_string (z))] = f.getInt ("INST0zoneType" + std::to_string (z));

    const auto svol = f.getFloats ("INST0pool0svol");
    const auto nchn = f.getInts ("INST0pool0nchn");
    for (int a = 0; a < numArt; ++a)
    {
        auto& zone = zones[(size_t) a];
        if (const auto it = zoneTypeOf.find (zone.artid()); it != zoneTypeOf.end())
            zone.zoneType = it->second;
        const auto P = "INST0artic" + std::to_string (a) + "veloLay";
        zone.layers.resize ((size_t) std::max (0, f.getInt ("INST0artic" + std::to_string (a) + "numlay")));
        for (size_t l = 0; l < zone.layers.size(); ++l)
        {
            const auto L = P + std::to_string (l);
            const auto idx = f.getInts (L + "smpidx");
            const int nums = std::min ((int) idx.size(), f.getInt (L + "nums"));
            for (int r = 0; r < nums; ++r)
            {
                const int i = idx[(size_t) r];
                Cell c;
                c.samples = mci::sample (f, i);
                c.envelope = f.getInts ("INST0pool0rmsenv" + std::to_string (i) + "rmse");
                if (c.envelope.empty())
                    c.envelope.push_back (0);
                if ((size_t) i < svol.size())
                    c.volume = svol[(size_t) i];
                if ((size_t) i < nchn.size())
                    numChannels = nchn[(size_t) i];
                zone.layers[l].cells.push_back (std::move (c));
            }
        }
    }

    for (int m = 0; m < f.getInt ("INST0micnt"); ++m)
        stereoMics.push_back (f.getInt ("INST0micinf" + std::to_string (m) + "isst") != 0);

    base.version = f.version;
    base.image = f.image;
    for (const auto& [key, value] : f.meta)
        if (! startsWith (key, "INST0artic") && ! startsWith (key, "INST0pool0") && ! startsWith (key, "INST0zoneArtId")
            && ! startsWith (key, "INST0zoneType"))
            base.meta[key] = value;
}

mci::MciFile InstrumentEdit::save() const
{
    auto out = base;
    std::vector<mci::Samples> stored;
    std::vector<int> roundRobin, channels;
    std::vector<std::vector<int>> envelopes;
    std::vector<float> volumes;
    int zoneCount = 0;
    for (size_t a = 0; a < zones.size(); ++a)
    {
        const auto& zone = zones[a];
        const auto P = "INST0artic" + std::to_string (a);
        for (const auto& [k, v] : zone.meta)
            out.set (P + k, v);
        out.set (P + "numlay", mci::Value::ofInt ((int) zone.layers.size()));
        for (size_t l = 0; l < zone.layers.size(); ++l)
        {
            const auto& layer = zone.layers[l];
            const auto L = P + "veloLay" + std::to_string (l);
            for (const auto& [k, v] : layer.meta)
                out.set (L + k, v);
            std::vector<int> idx;
            for (size_t r = 0; r < layer.cells.size(); ++r)
            {
                idx.push_back ((int) stored.size());
                stored.push_back (layer.cells[r].samples);
                envelopes.push_back (layer.cells[r].envelope);
                volumes.push_back (layer.cells[r].volume);
                roundRobin.push_back ((int) r);
                channels.push_back (numChannels);
            }
            idx.resize ((size_t) mci::maxRoundRobins, -1);
            out.set (L + "nums", mci::Value::ofInt ((int) layer.cells.size()));
            out.set (L + "smpidx", mci::Value::ofInts (idx));
        }
        if (zone.zoneType.has_value())
        {
            out.set ("INST0zoneArtId" + std::to_string (zoneCount), mci::Value::ofInt (zone.artid()));
            out.set ("INST0zoneType" + std::to_string (zoneCount), mci::Value::ofInt (*zone.zoneType));
            ++zoneCount;
        }
    }
    out.set ("INST0numart", mci::Value::ofInt ((int) zones.size()));
    out.set ("INST0zonecnt", mci::Value::ofInt (zoneCount));
    mci::writePool (out, stored, roundRobin, envelopes, volumes, channels);
    return out;
}

juce::String InstrumentEdit::copyZone (const InstrumentEdit& from, int fromZone)
{
    if (from.numChannels != numChannels)
        throw mci::Error ("its sounds have " + std::to_string (from.numChannels) + " channels and this instrument's "
                          + std::to_string (numChannels) + "; both need the same mics");
    auto zone = from.zones.at ((size_t) fromZone);
    if (! zone.zoneType.has_value())
        throw mci::Error ("no pad zone plays " + zone.name().toStdString() + " on its own (a hi-hat opening); "
                          "copy its cells instead");
    for (auto& z : zones)
        if (z.zoneType == zone.zoneType)
        {
            // It takes the place of the zone the same pad zone plays, under that zone's id.
            zone.meta["artid"] = z.meta["artid"];
            if (z.meta.count ("noteon") > 0)
                zone.meta["noteon"] = z.meta["noteon"];
            const auto was = z.name();
            z = std::move (zone);
            return "Replaced " + was + " with " + from.name() + "'s " + z.name();
        }
    int next = 0;
    for (const auto& z : zones)
        next = std::max (next, z.artid() + 1);
    zone.meta["artid"] = mci::Value::ofInt (next);
    zones.push_back (std::move (zone));
    return "Added " + from.name() + "'s " + zones.back().name();
}

void InstrumentEdit::copyCell (const InstrumentEdit& from, int fromZone, int fromLayer, int fromCell, int toZone, int toLayer)
{
    if (from.numChannels != numChannels)
        throw mci::Error ("its sounds have " + std::to_string (from.numChannels) + " channels and this instrument's "
                          + std::to_string (numChannels) + "; both need the same mics");
    addCell (from.zones.at ((size_t) fromZone).layers.at ((size_t) fromLayer).cells.at ((size_t) fromCell), toZone, toLayer);
}

void InstrumentEdit::addCell (Cell cell, int toZone, int toLayer)
{
    auto& zone = zones.at ((size_t) toZone);
    if (zone.layers.empty())
    {
        zone.layers.push_back ({ newLayerMeta(), {} });
        toLayer = 0;
    }
    auto& layer = zone.layers.at ((size_t) toLayer);
    if ((int) layer.cells.size() >= mci::maxRoundRobins)
        throw mci::Error ("a layer holds 16 round robins at most");
    layer.cells.push_back (std::move (cell));
}

std::vector<int> InstrumentEdit::envelopeOf (const mci::Samples& s) const
{
    std::vector<int> env;
    if (numChannels == 1)
        env = mci::rmsEnvelope (s);
    else if (stereoMics.size() <= 1)
    {
        // One stereo mic holding the same sound twice (a cymbal or ride): its first channel.
        mci::Samples left;
        for (size_t i = 0; i < s.size(); i += (size_t) numChannels)
            left.push_back (s[i]);
        env = mci::rmsEnvelope (left);
    }
    else
    {
        const auto mix = mci::micMix (s, stereoMics);
        mci::Samples m (mix.size());
        for (size_t i = 0; i < mix.size(); ++i)
            m[i] = (int) juce::jlimit ((juce::int64) std::numeric_limits<int>::min(),
                                       (juce::int64) std::numeric_limits<int>::max(), mix[i]);
        env = mci::rmsEnvelope (m);
    }
    if (env.empty())
        env.push_back (0);
    return env;
}

void InstrumentEdit::addWav (const juce::File& file, int toZone, int toLayer)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
    if (reader == nullptr)
        throw mci::Error (file.getFileName().toStdString() + " is not a WAV file");
    if (std::abs (reader->sampleRate - 44100.0) > 0.5)
        throw mci::Error (file.getFileName().toStdString() + " is not 44.1 kHz");
    const int ch = (int) reader->numChannels;
    const bool duplicate = ch == 1 && numChannels > 1 && stereoMics.size() <= 1;
    if (ch != numChannels && ! duplicate)
        throw mci::Error (file.getFileName().toStdString() + " has " + std::to_string (ch) + " channels; this instrument's "
                          "sounds have " + std::to_string (numChannels));
    juce::AudioBuffer<float> audio (ch, (int) reader->lengthInSamples);
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
    std::vector<float> interleaved;
    interleaved.reserve ((size_t) audio.getNumSamples() * (size_t) numChannels);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        for (int c = 0; c < numChannels; ++c)
            interleaved.push_back (audio.getSample (duplicate ? 0 : c, i));
    Cell cell;
    cell.samples = mci::quantize (interleaved.data(), interleaved.size());
    cell.envelope = envelopeOf (cell.samples);
    for (const auto& z : zones)
        for (const auto& l : z.layers)
            if (! l.cells.empty())
                cell.volume = l.cells.front().volume;
    addCell (std::move (cell), toZone, toLayer);
}

void InstrumentEdit::removeCell (int zone, int layer, int cell)
{
    auto& layers = zones.at ((size_t) zone).layers;
    auto& cells = layers.at ((size_t) layer).cells;
    cells.erase (cells.begin() + cell);
    if (! cells.empty())
        return;
    layers.erase (layers.begin() + layer);
    if (layer == 0 && ! layers.empty())
        layers.front().meta["minvel"] = mci::Value::ofInt (1);
}

void InstrumentEdit::changeLevel (int zone, double decibels)
{
    const double gain = juce::Decibels::decibelsToGain (decibels, -200.0);
    for (auto& layer : zones.at ((size_t) zone).layers)
        for (auto& cell : layer.cells)
        {
            for (auto& v : cell.samples)
                v = (int) juce::jlimit ((double) -mci::fullScale, (double) mci::fullScale, std::round (v * gain));
            cell.envelope = envelopeOf (cell.samples);
        }
}

juce::AudioBuffer<float> InstrumentEdit::preview (int zone, int layer, int cell) const
{
    const auto& l = zones.at ((size_t) zone).layers.at ((size_t) layer);
    const auto& c = l.cells.at ((size_t) cell);
    const auto top = l.meta.find ("maxvol");
    const float gain = c.volume * (top != l.meta.end() ? top->second.f : 1.0f) / 8388608.0f;
    size_t width = 0;
    for (bool st : stereoMics)
        width += st ? 2 : 1;
    const auto nchn = (size_t) std::max (1, numChannels);
    const bool byMic = nchn == width;
    const int frames = (int) (c.samples.size() / nchn);
    juce::AudioBuffer<float> out (2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const auto* v = c.samples.data() + (size_t) i * nchn;
        float left = 0.0f, right = 0.0f;
        if (! byMic)
            left = right = 0.5f * (float) v[0];
        else
            for (size_t m = 0, k = 0; m < stereoMics.size(); ++m)
            {
                const float a = (float) v[k], b = stereoMics[m] ? (float) v[k + 1] : a;   // as MciPlayer, every mic at 1
                k += stereoMics[m] ? 2u : 1u;
                left += 0.5f * a;
                right += 0.5f * b;
            }
        out.setSample (0, i, left * gain);
        out.setSample (1, i, right * gain);
    }
    return out;
}
} // namespace emk

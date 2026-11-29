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
                const bool plain = juce::exactlyEqual (zone.pitch, 0.0) && juce::exactlyEqual (zone.gain, 0.0);
                const auto cell = plain ? layer.cells[r] : adjusted (layer.cells[r], zone.pitch, zone.gain);
                stored.push_back (cell.samples);
                envelopes.push_back (cell.envelope);
                volumes.push_back (cell.volume);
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

juce::AudioBuffer<float> InstrumentEdit::preview (int zone, int layer, int cell) const
{
    const auto& z = zones.at ((size_t) zone);
    const auto& l = z.layers.at ((size_t) layer);
    return play (adjusted (l.cells.at ((size_t) cell), z.pitch, z.gain), l);
}

juce::AudioBuffer<float> InstrumentEdit::play (const Cell& c, const Layer& l) const
{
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

InstrumentEdit::Cell InstrumentEdit::adjusted (const Cell& cell, double pitch, double gain) const
{
    if (juce::exactlyEqual (pitch, 0.0) && juce::exactlyEqual (gain, 0.0))
        return cell;
    const auto nchn = (size_t) std::max (1, numChannels);
    const int frames = (int) (cell.samples.size() / nchn);
    const double speed = std::pow (2.0, pitch / 12.0);
    const int outFrames = juce::jmax (1, (int) std::floor (frames / speed));
    const double g = juce::Decibels::decibelsToGain (gain, -200.0);
    Cell out = cell;
    out.samples.assign ((size_t) outFrames * nchn, 0);
    std::vector<float> in ((size_t) frames + 8, 0.0f), res ((size_t) outFrames);
    for (size_t ch = 0; ch < nchn; ++ch)
    {
        for (int i = 0; i < frames; ++i)
            in[(size_t) i] = (float) cell.samples[(size_t) i * nchn + ch];
        if (juce::exactlyEqual (pitch, 0.0))
            std::copy (in.begin(), in.begin() + outFrames, res.begin());
        else
        {
            juce::LagrangeInterpolator resampler;
            resampler.process (speed, in.data(), res.data(), outFrames, (int) in.size(), 0);
        }
        for (int i = 0; i < outFrames; ++i)
            out.samples[(size_t) i * nchn + ch]
                = (int) juce::jlimit ((double) -mci::fullScale, (double) mci::fullScale, std::round (res[(size_t) i] * g));
    }
    out.envelope = envelopeOf (out.samples);
    return out;
}

double InstrumentEdit::pitchOf (const Cell& cell) const
{
    // The first channel from just after the hit's peak, 8192 frames, by normalised
    // autocorrelation (the first lag past the start of the curve that comes back highest),
    // looked for between 50 and 600 Hz, where drum heads ring.
    const auto nchn = (size_t) std::max (1, numChannels);
    std::vector<double> x;
    for (size_t i = 0; i < cell.samples.size(); i += nchn)
        x.push_back (cell.samples[i]);
    const auto peak = (size_t) std::distance (x.begin(), std::max_element (x.begin(), x.end(), [] (double a, double b)
                                                                            { return std::abs (a) < std::abs (b); }));
    const size_t start = peak + 441, n = 8192;   // 10 ms past the peak
    const int minLag = 44100 / 600, maxLag = 44100 / 50;
    if (x.size() < start + n + (size_t) maxLag)
        return 0.0;
    std::vector<double> nsdf ((size_t) maxLag + 1, 0.0);
    for (int lag = minLag / 2; lag <= maxLag; ++lag)
    {
        double acf = 0.0, energy = 0.0;
        for (size_t i = start; i < start + n; ++i)
        {
            acf += x[i] * x[i + (size_t) lag];
            energy += x[i] * x[i] + x[i + (size_t) lag] * x[i + (size_t) lag];
        }
        nsdf[(size_t) lag] = energy > 0.0 ? 2.0 * acf / energy : 0.0;
    }
    int lag = minLag / 2;
    while (lag <= maxLag && nsdf[(size_t) lag] > 0.0)   // past the start of the curve
        ++lag;
    int best = -1;
    for (; lag <= maxLag; ++lag)
        if (lag >= minLag && (best < 0 || nsdf[(size_t) lag] > nsdf[(size_t) best]))
            best = lag;
    if (best < 0 || nsdf[(size_t) best] < 0.3)
        return 0.0;
    // Between samples: a parabola through the peak and its neighbours.
    double at = best;
    if (best > minLag && best < maxLag)
    {
        const double a = nsdf[(size_t) best - 1], b = nsdf[(size_t) best], c = nsdf[(size_t) best + 1];
        if (const double d = a - 2.0 * b + c; d < 0.0)
            at += 0.5 * (a - c) / d;
    }
    return 44100.0 / at;
}

InstrumentEdit::Measure InstrumentEdit::measure (int zone) const
{
    return measure (zone, 0.0);
}

InstrumentEdit::Measure InstrumentEdit::measure (int zone, double pitch) const
{
    Measure m;
    const auto& z = zones.at ((size_t) zone);
    if (z.layers.empty())
        return m;
    const auto& top = z.layers.back();
    double sum = 0.0;
    std::vector<double> pitches;
    for (const auto& c : top.cells)
    {
        const auto cell = adjusted (c, pitch, 0.0);
        const auto played = play (cell, top);   // as played: svol and the layer's top volume
        const int n = juce::jmin (played.getNumSamples(), 11025);
        sum += juce::square ((double) played.getRMSLevel (0, 0, n)) + juce::square ((double) played.getRMSLevel (1, 0, n));
        if (const auto hz = pitchOf (cell); hz > 0.0)
            pitches.push_back (hz);
    }
    if (sum > 0.0)
        m.levelDb = juce::Decibels::gainToDecibels (std::sqrt (sum / (2.0 * (double) top.cells.size())), -200.0);
    if (! pitches.empty())
    {
        std::sort (pitches.begin(), pitches.end());
        m.pitchHz = pitches[pitches.size() / 2];
    }
    return m;
}

juce::String InstrumentEdit::autoMatch (int zone, const InstrumentEdit& from)
{
    // A pad zone both instruments have, other than the one being matched: the center first.
    auto& z = zones.at ((size_t) zone);
    std::vector<int> types { 1 };
    for (const auto& other : zones)
        if (other.zoneType.has_value())
            types.push_back (*other.zoneType);
    for (auto type : types)
    {
        int here = -1, there = -1;
        for (int i = 0; i < (int) zones.size(); ++i)
            if (i != zone && zones[(size_t) i].zoneType == type && ! zones[(size_t) i].layers.empty())
                here = i;
        for (int i = 0; i < (int) from.zones.size(); ++i)
            if (from.zones[(size_t) i].zoneType == type && ! from.zones[(size_t) i].layers.empty()
                && from.zones[(size_t) i].name() != z.name())
                there = i;
        if (here < 0 || there < 0)
            continue;
        const auto a = measure (here), b = from.measure (there);
        if (a.levelDb <= -199.0 || b.levelDb <= -199.0)
            continue;
        juce::String how;
        if (a.pitchHz > 0.0 && b.pitchHz > 0.0)
        {
            z.pitch = juce::jlimit (-12.0, 12.0, 12.0 * std::log2 (a.pitchHz / b.pitchHz));
            how << "pitch " << juce::String (z.pitch, 2) << " semitones (" << juce::String (b.pitchHz, 0) << " Hz to "
                << juce::String (a.pitchHz, 0) << " Hz), ";
        }
        else
            how << "no clear pitch to match (pitch left as it was), ";
        // Retuned, a hit rings longer or shorter: the gain makes up for that too.
        const auto mine = measure (zone, 0.0), retuned = measure (zone, z.pitch);
        z.gain = juce::jlimit (-24.0, 24.0, a.levelDb - b.levelDb + mine.levelDb - retuned.levelDb);
        how << "gain " << juce::String (z.gain, 1) << " dB";
        return "Matched " + z.name() + " through " + zones[(size_t) here].name() + ": " + how + ".";
    }
    return "Can't match " + z.name() + ": the two instruments have no other pad zone in common.";
}
} // namespace emk

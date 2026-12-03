#include "BatchRecorder.h"
#include "WavToMci.h"
#include <set>

namespace emk
{
juce::Array<int> BatchRecorder::velocities (int count, int softest, int hardest)
{
    softest = juce::jlimit (1, 127, softest);
    hardest = juce::jlimit (softest, 127, hardest);
    juce::Array<int> out;
    for (int i = 0; i < count; ++i)
        out.add (count == 1 ? hardest
                            : (int) std::lround (hardest - (double) i * (hardest - softest) / (count - 1)));
    return out;
}

juce::String BatchRecorder::safeName (const juce::String& s)
{
    return s.replace (" - ", " ").removeCharacters ("/\\:*?\"<>|").trim();
}

juce::File BatchRecorder::fileFor (const juce::File& root, const juce::String& kitName, const KitZone& zone,
                                   int hitIndex, int velocity)
{
    const auto kit = safeName (kitName.isNotEmpty() ? kitName : juce::String ("Kit"));
    const auto piece = safeName (kit + " " + zone.piece);
    // The zone label may not contain '-' at all: wav2mci reads it as "[^-]+".
    const auto label = safeName (zone.label).replaceCharacter ('-', ' ');
    const auto name = piece + " - " + label + " - " + juce::String (hitIndex).paddedLeft ('0', 3)
                      + "v" + juce::String (velocity) + ".wav";
    return root.getChildFile (kit).getChildFile (piece).getChildFile (label).getChildFile (name);
}

juce::Array<int> BatchRecorder::findSoundingNotes (juce::AudioPluginInstance& plugin, HitRenderer::Settings settings,
                                                   std::function<bool (int)> onProgress)
{
    juce::Array<int> found;
    HitRenderer renderer (plugin, settings);
    for (int note = 0; note < 128; ++note)
    {
        if (! onProgress (note))
            break;
        if (renderer.renderHit (note, 100).getNumSamples() > 0)
            found.add (note);
    }
    return found;
}

bool BatchRecorder::writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate)
{
    // Through a temporary file, so a recording stopped mid-write leaves no cut-off hit to keep.
    file.getParentDirectory().createDirectory();
    const auto temp = file.getSiblingFile ("." + file.getFileName() + ".part");
    temp.deleteFile();
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (temp.createOutputStream());
        if (stream == nullptr)
            return false;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate (sampleRate)
                                                       .withNumChannels (audio.getNumChannels())
                                                       .withBitsPerSample (32)   // float: a hit past full scale isn't clipped
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
        {
            writer.reset();
            temp.deleteFile();
            return false;
        }
    }
    file.deleteFile();
    return temp.moveFileTo (file);
}

int BatchRecorder::Settings::hitsFor (const KitZone& zone) const
{
    const auto& p = pieces[PieceDefaults::ofLabel (zone.label)];
    return p.hits > 0 ? p.hits : hitsPerZone;
}

int BatchRecorder::Settings::softestFor (const KitZone& zone) const
{
    const auto& p = pieces[PieceDefaults::ofLabel (zone.label)];
    return p.softest != PieceDefaults::Settings{}.softest ? p.softest : softestVelocity;
}

int BatchRecorder::Settings::hardestFor (const KitZone& zone) const
{
    const auto& p = pieces[PieceDefaults::ofLabel (zone.label)];
    return p.hardest != PieceDefaults::Settings{}.hardest ? p.hardest : hardestVelocity;
}

double BatchRecorder::Settings::secondsFor (const KitZone& zone) const
{
    const auto& p = pieces[PieceDefaults::ofLabel (zone.label)];
    return p.recordSeconds > 0 ? p.recordSeconds : render.maxSeconds;
}

juce::String BatchRecorder::zoneInfo (const KitZone& zone, const juce::Array<int>& vels, const Settings& settings,
                                      const juce::String& pluginName)
{
    juce::StringArray v;
    for (auto x : vels)
        v.add (juce::String (x));
    const auto& m = settings.render.mics;
    juce::String text;
    text << "note: " << zone.note << "\n"
         << "cc4: " << zone.cc4 << "\n"
         << "velocities: " << v.joinIntoString (",") << "\n"
         << "mics: " << (m.enabled() ? "close " + juce::String (m.close) + ", overheads " + juce::String (m.overheads)
                                           + ", room " + juce::String (m.room)
                                     : juce::String ("one mix")) << "\n"
         << "longest: " << settings.secondsFor (zone) << " s\n"
         << "rate: " << settings.render.sampleRate << "\n"
         << "plugin: " << pluginName << "\n";
    return text;
}

namespace
{
struct ZoneJob
{
    KitZone zone;
    juce::Array<int> velocities;
    juce::File folder;
    juce::String info;
};

/** The hi-hat area ("bow", "edge"...) and level of a row, e.g. { "bow", "open2" }; the area
    is "pedal" or "footsplash" for those, and empty when the row isn't a hi-hat's. */
std::pair<juce::String, juce::String> hatAreaOf (const KitZone& zone)
{
    try
    {
        const auto hat = WavToMci::classifyHat (zone.label);
        return { hat.upToFirstOccurrenceOf (":", false, false), hat.fromFirstOccurrenceOf (":", false, false) };
    }
    catch (const std::exception&)
    {
        return {};
    }
}

/** Whether a ticked row is recorded. With the hi-hat built only for a cymbal pad, just each
    hi-hat area's most closed row is: the one the converter would pick as closed. */
bool records (const KitMap& map, int index, const BatchRecorder::Settings& settings)
{
    const auto& zone = map.zones.getReference (index);
    if (! zone.enabled)
        return false;
    if (PieceDefaults::ofLabel (zone.label) != PieceDefaults::hiHat
        || settings.pieces[PieceDefaults::hiHat].hatPad != PieceDefaults::padOnly)
        return true;
    const auto [area, level] = hatAreaOf (zone);
    if (area.isEmpty())
        return true;
    if (level.isEmpty())
        return false;   // the pedal and the foot splash
    juce::StringArray levels;
    for (const auto& z : map.zones)
        if (z.enabled && z.piece == zone.piece)
            if (const auto other = hatAreaOf (z); other.first == area && other.second.isNotEmpty())
                levels.add (other.second);
    return WavToMci::pickOpenness (levels)[0] == level;
}

std::vector<ZoneJob> jobsFor (const KitMap& map, const BatchRecorder::Settings& settings, const juce::File& root,
                              const juce::String& pluginName)
{
    std::vector<ZoneJob> jobs;
    for (int i = 0; i < map.zones.size(); ++i)
        if (records (map, i, settings))
        {
            ZoneJob j;
            j.zone = map.zones[i];
            j.velocities = BatchRecorder::velocities (map.hitsFor (i, settings.hitsFor (j.zone), settings.fitMimicLimits,
                                                                   settings.stockLimits),
                                                      settings.softestFor (j.zone), settings.hardestFor (j.zone));
            j.folder = BatchRecorder::fileFor (root, map.kitName, j.zone, 1, 1).getParentDirectory();
            j.info = BatchRecorder::zoneInfo (j.zone, j.velocities, settings, pluginName);
            jobs.push_back (std::move (j));
        }
    return jobs;
}

bool sameInfo (const ZoneJob& job)
{
    const auto file = job.folder.getChildFile (BatchRecorder::zoneInfoFile);
    return file.existsAsFile() && file.loadFileAsString() == job.info;
}

/** The zone's hit files: "<piece> - <label> - NNNvVV.wav". */
juce::Array<juce::File> hitFiles (const ZoneJob& job, const KitMap& map, const juce::File& root)
{
    const auto prefix = BatchRecorder::fileFor (root, map.kitName, job.zone, 1, 1).getFileName()
                            .upToLastOccurrenceOf (" - ", true, false);
    juce::Array<juce::File> out;
    for (const auto& f : job.folder.findChildFiles (juce::File::findFiles, false, "*.wav;*.WAV"))
        if (f.getFileName().startsWith (prefix))
            out.add (f);
    return out;
}

/** What the Mimic shows for a piece, from the rows recorded for it; the library is the kit's
    name when no row gives one. */
WavToMci::PieceInfo infoOf (const juce::Array<KitZone>& zones, const juce::String& piece, const juce::String& kitName)
{
    WavToMci::PieceInfo info;
    for (const auto& z : zones)
        if (z.piece == piece)
        {
            if (info.name.isEmpty()) info.name = z.name.trim();
            if (info.library.isEmpty()) info.library = z.library.trim();
            if (info.image.getSize() == 0) info.image = z.image;
        }
    if (info.library.isEmpty())
        info.library = kitName.trim();
    return info;
}

/** A "key: value" line of a recording.txt or mimic.txt. */
juce::String valueOf (const juce::File& file, const juce::String& key)
{
    for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
        if (line.startsWith (key + ": "))
            return line.fromFirstOccurrenceOf (": ", false, false).trim();
    return {};
}

/** How loud a hit starts: its RMS over the first quarter second, every channel. */
double onsetLevel (const juce::AudioBuffer<float>& hit, double sampleRate)
{
    const int n = juce::jmin (hit.getNumSamples(), (int) (0.25 * sampleRate));
    double sum = 0.0;
    for (int c = 0; c < hit.getNumChannels(); ++c)
        for (int i = 0; i < n; ++i)
            sum += (double) hit.getSample (c, i) * hit.getSample (c, i);
    return n > 0 && hit.getNumChannels() > 0 ? std::sqrt (sum / (n * hit.getNumChannels())) : 0.0;
}

juce::AudioBuffer<float> readWav (const juce::File& file)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
    juce::AudioBuffer<float> out;
    if (reader != nullptr)
    {
        out.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&out, 0, out.getNumSamples(), 0, true, true);
    }
    return out;
}

/** A piece this recording adds zones to, from another library (or plugin) than the zones
    recorded for it before: those stay, as do its name, library and picture, and the new hits
    are brought to their level. */
struct Borrowing
{
    float gain = 1.0f;
    juce::String note;   // for the report
};

std::map<juce::String, Borrowing> borrowingsFor (const std::vector<ZoneJob>& jobs, const juce::Array<KitZone>& zones,
                                                 const KitMap& map, const BatchRecorder::Settings& settings,
                                                 const juce::File& root, const juce::String& pluginName,
                                                 HitRenderer& renderer)
{
    std::map<juce::String, Borrowing> out;
    for (const auto& job : jobs)
    {
        const auto& piece = job.zone.piece;
        if (out.count (piece) > 0)
            continue;
        const auto pieceFolder = job.folder.getParentDirectory();
        juce::Array<juce::File> earlier;   // zone folders recorded before, not by this recording
        for (const auto& info : pieceFolder.findChildFiles (juce::File::findFiles, true, BatchRecorder::zoneInfoFile))
        {
            const auto folder = info.getParentDirectory();
            if (std::none_of (jobs.begin(), jobs.end(), [&] (const ZoneJob& j) { return j.folder == folder; }))
                earlier.add (folder);
        }
        if (earlier.isEmpty())
            continue;
        const auto before = valueOf (pieceFolder.getChildFile (WavToMci::infoFile), "library");
        const bool otherLibrary = before.isNotEmpty() && before != infoOf (zones, piece, map.kitName).library;
        const bool otherPlugin = std::any_of (earlier.begin(), earlier.end(), [&] (const juce::File& f)
            { return valueOf (f.getChildFile (BatchRecorder::zoneInfoFile), "plugin") != pluginName; });
        if (! otherLibrary && ! otherPlugin)
            continue;

        Borrowing b;
        // A zone both recorded, played here at the loudest velocity it was recorded at.
        for (const auto& row : map.zones)
        {
            const auto folder = BatchRecorder::fileFor (root, map.kitName, row, 1, 1).getParentDirectory();
            if (row.piece != piece || ! earlier.contains (folder))
                continue;
            juce::File loudest;
            int velocity = 0;
            for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.wav;*.WAV"))
                if (const int v = f.getFileNameWithoutExtension().fromLastOccurrenceOf ("v", false, false).getIntValue(); v > velocity)
                {
                    velocity = v;
                    loudest = f;
                }
            if (velocity == 0)
                continue;
            renderer.setMaxSeconds (settings.secondsFor (row));
            const auto was = onsetLevel (readWav (loudest), settings.render.sampleRate);
            const auto now = onsetLevel (renderer.renderHit (row.note, velocity, row.cc4), settings.render.sampleRate);
            if (was <= 0.0 || now <= 0.0)
                continue;
            b.gain = (float) juce::jlimit (0.0625, 16.0, was / now);   // within 24 dB
            const auto db = juce::Decibels::gainToDecibels (b.gain);
            b.note = piece + ": the new zones were brought " + (db >= 0 ? "up " : "down ") + juce::String (std::abs (db), 1)
                     + " dB to match " + row.label + " as recorded before.";
            break;
        }
        if (b.note.isEmpty())
            b.note = piece + ": no zone recorded before is in this kit's table, so the new zones keep their own level.";
        out[piece] = b;
    }
    return out;
}
} // namespace

BatchRecorder::Plan BatchRecorder::plan (const KitMap& map, const Settings& settings, const juce::File& root,
                                         const juce::String& pluginName)
{
    Plan p;
    for (const auto& job : jobsFor (map, settings, root, pluginName))
    {
        if (! job.folder.isDirectory())
        {
            ++p.zonesNew;
            p.toRecord += job.velocities.size();
            continue;
        }
        if (! sameInfo (job))
        {
            ++p.zonesChanged;
            p.toRecord += job.velocities.size();
            continue;
        }
        int kept = 0;
        for (int i = 0; i < job.velocities.size(); ++i)
            kept += fileFor (root, map.kitName, job.zone, i + 1, job.velocities[i]).existsAsFile() ? 1 : 0;
        p.kept += kept;
        p.toRecord += job.velocities.size() - kept;
        ++(kept == job.velocities.size() ? p.zonesKept : p.zonesChanged);
    }
    return p;
}

juce::String BatchRecorder::record (juce::AudioPluginInstance& plugin, const KitMap& map, const Settings& settings,
                                    const juce::File& root, std::function<bool (const Progress&)> onProgress)
{
    const auto jobs = jobsFor (map, settings, root, plugin.getName());
    juce::Array<KitZone> zones;
    Progress progress;
    for (const auto& job : jobs)
    {
        zones.add (job.zone);
        progress.total += job.velocities.size();
    }

    int written = 0, kept = 0;
    juce::StringArray silent, failed;
    // Separate mics: whether the outputs picked for the overheads and the room ever sounded.
    const auto& mics = settings.render.mics;
    bool overheadsHeard = false, roomHeard = false;
    auto heard = [] (const juce::AudioBuffer<float>& hit, int first)
    {
        return hit.getNumChannels() > first + 1
               && (hit.getMagnitude (first, 0, hit.getNumSamples()) > 0.0f
                   || hit.getMagnitude (first + 1, 0, hit.getNumSamples()) > 0.0f);
    };

    HitRenderer renderer (plugin, settings.render);
    const auto borrowings = borrowingsFor (jobs, zones, map, settings, root, plugin.getName(), renderer);
    for (const auto& job : jobs)
    {
        const auto& zone = job.zone;
        const auto& vels = job.velocities;
        const bool keep = settings.keepExisting && sameInfo (job);
        // Old hits this recording doesn't make (another count, another velocity) would end up in
        // the instrument: take them out. With keep, those it makes again stay until replaced.
        juce::Array<juce::File> wanted;
        for (int i = 0; i < vels.size(); ++i)
            wanted.add (fileFor (root, map.kitName, zone, i + 1, vels[i]));
        for (const auto& f : hitFiles (job, map, root))
            if (! keep || ! wanted.contains (f))
                f.deleteFile();
        // Written first, so a recording that stops halfway keeps what it made.
        job.folder.createDirectory();
        job.folder.getChildFile (zoneInfoFile).replaceWithText (job.info, false, false, "\n");

        int silentHits = 0;
        for (int i = 0; i < vels.size(); ++i)
        {
            progress.current = zone.piece + " - " + zone.label + " v" + juce::String (vels[i]);
            if (! onProgress (progress))
                return "Stopped after " + juce::String (written) + " hits. Record kit again to finish it: the hits "
                       "already made are kept.";
            const auto& file = wanted.getReference (i);
            if (keep && file.existsAsFile())
            {
                ++progress.done;
                ++kept;
                continue;
            }

            renderer.setMaxSeconds (settings.secondsFor (zone));
            auto hit = renderer.renderHit (zone.note, vels[i], zone.cc4);
            ++progress.done;
            if (hit.getNumSamples() == 0)
            {
                ++silentHits;
                continue;
            }
            overheadsHeard = overheadsHeard || heard (hit, 1);
            roomHeard = roomHeard || heard (hit, 3);
            if (const auto b = borrowings.find (zone.piece); b != borrowings.end())
                hit.applyGain (b->second.gain);
            if (writeWav (file, hit, settings.render.sampleRate))
                ++written;
            else
                failed.addIfNotAlreadyThere (file.getParentDirectory().getFullPathName());
        }
        if (silentHits == vels.size())
            silent.add (zone.piece + " " + zone.label + " (note " + juce::String (zone.note) + ")");
    }

    // What the Mimic shows for each piece, next to its zone folders for the converter.
    std::set<juce::String> described;
    for (const auto& zone : zones)
        if (described.insert (zone.piece).second)
        {
            const auto info = infoOf (zones, zone.piece, map.kitName);
            const auto folder = fileFor (root, map.kitName, zone, 1, 1).getParentDirectory().getParentDirectory();
            if (! folder.isDirectory())
                continue;
            if (borrowings.count (zone.piece) > 0 && folder.getChildFile (WavToMci::infoFile).existsAsFile())
                continue;   // the name, library and picture of the zones recorded before stay
            folder.getChildFile (WavToMci::infoFile).replaceWithText (WavToMci::infoText (info));
            const auto png = folder.getChildFile (WavToMci::imageFile);
            if (info.image.getSize() > 0)
                png.replaceWithData (info.image.getData(), info.image.getSize());
            else
                png.deleteFile();
        }

    juce::String report = "Recorded " + juce::String (written) + " hits to "
                          + root.getChildFile (safeName (map.kitName)).getFullPathName() + ".";
    if (kept > 0)
        report << " Kept " << kept << " recorded before.";
    for (const auto& [piece, b] : borrowings)
        report << "\n" << b.note;
    if (! silent.isEmpty())
        report << "\nNo sound from: " << silent.joinIntoString (", ") << ".";
    juce::StringArray quiet;
    if (written > 0 && mics.overheads >= 0 && ! overheadsHeard)
        quiet.add ("overheads");
    if (written > 0 && mics.room >= 0 && ! roomHeard)
        quiet.add ("room");
    if (! quiet.isEmpty())
        report << "\nThe outputs picked for the " << quiet.joinIntoString (" and the ") << " recorded nothing: in "
               << plugin.getName() << ", send those mics to them (or pick One mix under Mics). Pieces with no "
                  "overheads or room are built as one mix.";
    if (! failed.isEmpty())
        report << "\nCould not write to: " << failed.joinIntoString (", ") << ".";
    return report;
}
} // namespace emk

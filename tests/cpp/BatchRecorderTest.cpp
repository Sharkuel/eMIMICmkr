// Records a kit from a stand-in drum plugin, so the batch recorder can be checked
// without a commercial plugin. Usage: eMIMICmkr_tests OUTPUT_FOLDER
// tests/test_batch_recording.py then converts the result with wav2mci.
#include "../../Source/Core/BatchRecorder.h"
#include "../../Source/App/FileSettings.h"
#include "../../Source/Core/RecordQueue.h"
#include "../../Source/App/LiveHost.h"
#include "../../Source/Core/SoundPrint.h"
#include "../../Source/Core/WavToMci.h"
#include "../../Source/Core/MimicImage.h"
#include "../../Source/Core/MimicDrive.h"
#include "../../Source/App/ScreenTools.h"

namespace
{
/** Each note-on plays a decaying noise burst, louder with velocity and panned hard left,
    so the test can tell a centred mono mix from a single channel. */
class FakeDrums final : public juce::AudioPluginInstance
{
public:
    FakeDrums() : AudioPluginInstance (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo())) {}

    const juce::String getName() const override { return "Fake Drums"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d.name = getName(); d.isInstrument = true; }
    void prepareToPlay (double rate, int) override { decay = std::exp (-1.0 / (0.3 * rate)); }
    void releaseResources() override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        int pos = 0;
        auto render = [&] (int end)
        {
            for (; pos < end; ++pos, level *= decay)
                if (level > 1.0e-6)
                    buffer.setSample (0, pos, (float) (level * (random.nextFloat() * 2.0f - 1.0f)));
        };
        for (const auto m : midi)
        {
            render (m.samplePosition);
            const auto msg = m.getMessage();
            if (msg.isNoteOn() && msg.getNoteNumber() >= 20 && msg.getNoteNumber() <= 70)   // the "kit"
                level = msg.getFloatVelocity() * 0.9;
            if (msg.isController() && msg.getControllerNumber() == 4)
                ++ccCount;
        }
        render (buffer.getNumSamples());
        if (clickSilently)   // a click in a window that sends no MIDI: only heard
        {
            level = 0.8;
            clickSilently = false;
            render (buffer.getNumSamples());   // nothing; the next block plays it
        }
        if (clickNote >= 0)   // a click on a drum in the plugin's window: heard, and sent out as MIDI
        {
            midi.addEvent (juce::MidiMessage::noteOn (10, clickNote, (juce::uint8) 100), 0);
            clickNote = -1;
        }
    }

    int ccCount = 0, clickNote = -1;
    bool clickSilently = false;

private:
    double level = 0.0, decay = 0.0;
    juce::Random random { 1 };
};
/** A multi-out drum plugin: every hit plays on its Close output (left only), its OH output
    (half as loud, both sides) and its Room output (a quarter left, a fifth right), never on Main.
    Its extra outputs start off, as SD3's do. */
class FakeMultiOut final : public juce::AudioPluginInstance
{
public:
    FakeMultiOut() : AudioPluginInstance (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo())
                                                           .withOutput ("Close", juce::AudioChannelSet::stereo(), false)
                                                           .withOutput ("OH", juce::AudioChannelSet::stereo(), false)
                                                           .withOutput ("Room", juce::AudioChannelSet::stereo(), false)) {}

    const juce::String getName() const override { return "Fake Multi Out"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d.name = getName(); d.isInstrument = true; }
    void prepareToPlay (double rate, int) override { decay = std::exp (-1.0 / (0.05 * rate)); }
    void releaseResources() override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }

    using AudioPluginInstance::processBlock;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        auto put = [&] (int bus, int ch, int pos, float v)
        {
            if (const auto* b = getBus (false, bus); b != nullptr && b->isEnabled() && ch < b->getNumberOfChannels())
                buffer.setSample (b->getChannelIndexInProcessBlockBuffer (ch), pos, v);
        };
        int pos = 0;
        auto render = [&] (int end)
        {
            for (; pos < end; ++pos, level *= decay)
                if (level > 1.0e-6)
                {
                    const auto v = (float) (level * (random.nextFloat() * 2.0f - 1.0f));
                    put (1, 0, pos, v);
                    put (2, 0, pos, 0.5f * v);
                    put (2, 1, pos, 0.5f * v);
                    put (3, 0, pos, 0.25f * v);
                    put (3, 1, pos, 0.2f * v);
                }
        };
        for (const auto m : midi)
        {
            render (m.samplePosition);
            if (m.getMessage().isNoteOn())
                level = m.getMessage().getFloatVelocity() * 0.9;
        }
        render (buffer.getNumSamples());
    }

private:
    double level = 0.0, decay = 0.0;
    juce::Random random { 2 };
};

/** Records a snare and a ride with separate mics and builds them: five-channel WAVs, then
    instruments in Pearl's factory mic layouts. */
bool separateMicsRecord (const juce::File& root)
{
    FakeMultiOut plugin;
    emk::KitMap map;
    map.kitName = "Mic Kit";
    map.zones.add ({ "Snare", "SNARE1 CENTER", 38 });
    map.zones.add ({ "Ride", "RIDE1 BOW", 51 });
    map.zones.add ({ "Ride", "RIDE1 BELL", 53 });
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 4;
    settings.render.maxSeconds = 1.0;
    settings.render.mics = { 1, 2, 3 };
    const auto names = emk::HitRenderer::outputBusNames (plugin);
    emk::BatchRecorder::record (plugin, map, settings, root, [] (const auto&) { return true; });

    // close = the Close bus averaged (left only: half), OH = half on both sides, room 1/4 and 1/5.
    const auto wav = emk::BatchRecorder::fileFor (root, map.kitName, map.zones[0], 1, 127);
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (wav.createInputStream().release(), true));
    bool wavOk = reader != nullptr && reader->numChannels == 5;
    if (wavOk)
    {
        juce::AudioBuffer<float> b (5, (int) reader->lengthInSamples);
        reader->read (&b, 0, b.getNumSamples(), 0, true, true);
        auto peak = [&] (int c) { return b.getMagnitude (c, 0, b.getNumSamples()); };
        wavOk = peak (0) > 0.1f && std::abs (peak (1) / peak (0) - 1.0f) < 0.01f && std::abs (peak (2) / peak (0) - 1.0f) < 0.01f
                && std::abs (peak (3) / peak (0) - 0.5f) < 0.01f && std::abs (peak (4) / peak (0) - 0.4f) < 0.01f;
    }
    const auto made = emk::WavToMci::run (root.getChildFile ("Mic Kit"), root.getChildFile ("mic mimic"), {},
                                          [] (const juce::String&) {}, [] (double) { return true; });
    bool built = made.written.size() == 2;
    for (const auto& path : made.written)
    {
        const auto f = emk::mci::readMci (juce::File (path));
        const auto type = f.getString ("INST0instyp");
        const int mics = f.getInt ("INST0micnt"), nchn = f.getInts ("INST0pool0nchn").front();
        built = built && (type == "Snare" ? mics == 2 && nchn == 3 && f.getString ("INST0micinf1micn") == "Room"
                                          : type == "Ride" && mics == 3 && nchn == 5 && f.getString ("INST0micinf1micn") == "OH"
                                                && f.getInt ("INST0micinf2micpos") == 6);
    }
    emk::WavToMci::Options mixed;
    mixed.mixMics = true;
    const auto one = emk::WavToMci::run (root.getChildFile ("Mic Kit"), root.getChildFile ("mic mimic mixed"), mixed,
                                         [] (const juce::String&) {}, [] (double) { return true; });
    const bool mixOk = one.written.size() == 2
                       && emk::mci::readMci (juce::File (one.written[0])).getInt ("INST0micnt") == 1;
    const bool ok = names == juce::StringArray { "Main", "Close", "OH", "Room" } && wavOk && built && mixOk;
    std::printf ("separate mics %s (wav %s, built %s, mixed %s)\n", ok ? "ok" : "WRONG", wavOk ? "ok" : "WRONG",
                 built ? "ok" : "WRONG", mixOk ? "ok" : "WRONG");
    return ok;
}

/** Recording again keeps the hits made the same way and records only the missing ones; a zone
    recorded another way is recorded again, its old hits removed. */
bool resumeKeepsWhatWasRecorded (const juce::File& root)
{
    FakeDrums plugin;
    emk::KitMap map;
    map.kitName = "Resume Kit";
    map.zones.add ({ "Snare", "SNARE1 CENTER", 38 });
    map.zones.add ({ "Kick", "KICK1", 36 });
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 4;
    settings.fitMimicLimits = false;
    settings.render.maxSeconds = 0.5;
    auto record = [&]
    {
        int rendered = 0;
        emk::BatchRecorder::record (plugin, map, settings, root, [&] (const auto&) { ++rendered; return true; });
        return rendered;
    };
    record();
    const auto first = emk::BatchRecorder::fileFor (root, map.kitName, map.zones[0], 1, 127);
    const auto gone = emk::BatchRecorder::fileFor (root, map.kitName, map.zones[0], 3, 43);
    const auto before = first.getLastModificationTime();
    gone.deleteFile();
    map.zones.getReference (1).note = 35;   // the kick moves: recorded again
    const auto plan = emk::BatchRecorder::plan (map, settings, root, plugin.getName());
    settings.keepExisting = true;
    juce::Thread::sleep (1100);   // file times have one-second steps on some systems
    record();
    const bool kept = first.getLastModificationTime() == before && gone.existsAsFile();
    // Fewer hits: the old fourth hit goes, so it can't end up in the instrument.
    settings.hitsPerZone = 3;
    settings.keepExisting = false;
    record();
    const auto snareFolder = first.getParentDirectory();
    const int left = snareFolder.getNumberOfChildFiles (juce::File::findFiles, "*.wav");
    const bool ok = plan.kept == 3 && plan.toRecord == 5 && plan.zonesChanged == 2 && kept && left == 3
                    && snareFolder.getChildFile (emk::BatchRecorder::zoneInfoFile).existsAsFile();
    std::printf ("resume %s (kept %d, to record %d, zones changed %d, untouched %s, wavs left %d)\n", ok ? "ok" : "WRONG",
                 plan.kept, plan.toRecord, plan.zonesChanged, kept ? "yes" : "no", left);
    return ok;
}

/** Settings > Kit pieces > Hi-hat openings: each pedal area recorded at fewer positions, and back. */
bool hatOpeningsChange()
{
    const auto original = emk::KitMap::rolandEDrum();
    auto map = original;
    auto hatRows = [] (const emk::KitMap& m, const juce::String& area)
    {
        juce::StringArray out;
        for (const auto& z : m.zones)
            if (z.label.startsWith (area))
                out.add (z.label.fromLastOccurrenceOf (" ", false, false) + "@" + juce::String (z.cc4) + "#" + juce::String (z.note));
        return out;
    };
    juce::String bowNote;
    for (const auto& z : original.zones)
        if (z.label == "HATS BOW CLOSED")
            bowNote = juce::String (z.note);
    const int changed = map.setHatOpenings (3);
    const bool three = hatRows (map, "HATS BOW").joinIntoString (" ") == "CLOSED@127#" + bowNote + " OPEN1@64#" + bowNote + " OPEN2@0#" + bowNote
                       && hatRows (map, "HATS EDGE").size() == 3 && hatRows (map, "HATS PEDAL").size() == 1
                       && map.zones.size() == original.zones.size() - 4;
    const bool again = map.setHatOpenings (3) == 0;
    map.setHatOpenings (5);
    bool back = map.zones.size() == original.zones.size();
    for (int i = 0; back && i < map.zones.size(); ++i)
        back = map.zones[i].label == original.zones[i].label && map.zones[i].cc4 == original.zones[i].cc4
               && map.zones[i].note == original.zones[i].note && map.zones[i].enabled == original.zones[i].enabled;
    // Openings that are notes of their own (ML Drums style) stay.
    emk::KitMap notes;
    for (int k = 0; k < 5; ++k)
        notes.zones.add ({ "Hi-Hat", k == 0 ? juce::String ("HATS EDGE CLOSED") : "HATS EDGE OPEN" + juce::String (k), 40 + k, 127 });
    const bool notesKept = notes.setHatOpenings (2) == 0 && notes.zones.size() == 5;
    const bool ok = changed == 2 && three && again && back && notesKept;
    std::printf ("hat openings %s (changed %d, three %d, back %d, notes kept %d)\n", ok ? "ok" : "WRONG", changed, three, back, notesKept);
    return ok;
}

/** A hi-hat built only for a cymbal pad records just each area's closed row and converts to one
    ride-type instrument; built for both it gives the Hat and "<name> 3-zone". */
bool hatPadBuilds (const juce::File& root)
{
    FakeDrums plugin;
    emk::KitMap map;
    map.kitName = "Pad Kit";
    for (const auto& z : emk::KitMap::rolandEDrum().zones)
        if (z.piece == "Hi-Hat")
            map.zones.add (z);
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 2;
    settings.fitMimicLimits = false;
    settings.render.maxSeconds = 0.3;
    settings.pieces[emk::PieceDefaults::hiHat].hatPad = emk::PieceDefaults::padOnly;
    emk::BatchRecorder::record (plugin, map, settings, root, [] (const auto&) { return true; });
    const auto kitFolder = root.getChildFile (map.kitName);
    juce::StringArray recorded;
    for (const auto& info : kitFolder.findChildFiles (juce::File::findFiles, true, emk::BatchRecorder::zoneInfoFile))
        recorded.add (info.getParentDirectory().getFileName());
    recorded.sort (false);

    auto build = [&] (int hatPad)
    {
        emk::WavToMci::Options options;
        options.pieces[emk::PieceDefaults::hiHat].hatPad = hatPad;
        const auto out = root.getChildFile ("Pad Mimic " + juce::String (hatPad));
        out.deleteRecursively();
        emk::WavToMci::run ({ kitFolder }, out, options, [] (const juce::String&) {}, [] (double) { return true; });
        juce::StringArray types;
        for (const auto& f : out.findChildFiles (juce::File::findFiles, true, "*.mci"))
            types.add (f.getFileNameWithoutExtension() + "=" + emk::mci::readSettings (f).getString ("INST0instyp"));
        types.sort (false);
        return types;
    };
    const auto padOnly = build (emk::PieceDefaults::padOnly);
    const auto both = build (emk::PieceDefaults::hatAndPad);
    const bool ok = recorded == juce::StringArray { "HATS BOW CLOSED", "HATS EDGE CLOSED" }
                    && padOnly == juce::StringArray { "Pad Kit Hi-Hat=Ride" }
                    && both == juce::StringArray { "Pad Kit Hi-Hat 3-zone=Ride", "Pad Kit Hi-Hat=Hat" };
    std::printf ("hat pad %s (recorded %s; pad only %s; both %s)\n", ok ? "ok" : "WRONG",
                 recorded.joinIntoString (", ").toRawUTF8(), padOnly.joinIntoString (", ").toRawUTF8(),
                 both.joinIntoString (", ").toRawUTF8());
    return ok;
}

/** A second library adding a zone to a piece: the zones and name recorded before stay, and the
    new hits come at the level of a zone both have. The same library recording one row again
    changes nothing of that. */
bool borrowedZoneMatches (const juce::File& root)
{
    auto rms = [] (const juce::File& f)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
        juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        return b.getRMSLevel (0, 0, juce::jmin (b.getNumSamples(), 11025));
    };
    FakeDrums plugin;
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 2;
    settings.fitMimicLimits = false;
    settings.render.maxSeconds = 0.5;

    emk::KitMap a;
    a.kitName = "Borrow Kit";
    a.zones.add ({ "Snare", "SNARE1 CENTER", 38 });
    a.zones.add ({ "Snare", "SNARE1 RIMSHOT", 40 });
    for (auto& z : a.zones) { z.name = "Foundry Snare"; z.library = "Library A"; }
    emk::BatchRecorder::record (plugin, a, settings, root, [] (const auto&) { return true; });
    // Library A plays at half the level library B (the same fake drum) does.
    const auto center = emk::BatchRecorder::fileFor (root, a.kitName, a.zones[0], 1, 127);
    for (const auto& f : center.getParentDirectory().findChildFiles (juce::File::findFiles, false, "*.wav"))
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
        juce::AudioBuffer<float> buf ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&buf, 0, buf.getNumSamples(), 0, true, true);
        r.reset();
        buf.applyGain (0.5f);
        emk::BatchRecorder::writeWav (f, buf, settings.render.sampleRate);
    }

    emk::KitMap b;
    b.kitName = a.kitName;
    b.zones.add ({ "Snare", "SNARE1 CENTER", 38, -1, false });
    b.zones.add ({ "Snare", "SNARE1 SIDESTICK", 37 });
    for (auto& z : b.zones) { z.name = "Other Snare"; z.library = "Library B"; }
    const auto report = emk::BatchRecorder::record (plugin, b, settings, root, [] (const auto&) { return true; });
    const auto side = emk::BatchRecorder::fileFor (root, b.kitName, b.zones[1], 1, 127);
    const auto info = side.getParentDirectory().getParentDirectory().getChildFile (emk::WavToMci::infoFile).loadFileAsString();
    // A fresh, unmatched sidestick hit for comparison.
    emk::HitRenderer renderer (plugin, settings.render);
    renderer.setMaxSeconds (0.5);
    const auto fresh = renderer.renderHit (37, 127);
    const auto freshRms = fresh.getRMSLevel (0, 0, juce::jmin (fresh.getNumSamples(), 11025));
    const auto ratio = side.existsAsFile() ? rms (side) / freshRms : 0.0f;
    const bool kept = emk::BatchRecorder::fileFor (root, a.kitName, a.zones[1], 1, 127).existsAsFile();

    // Library A again, one row: nothing borrowed.
    emk::KitMap again = a;
    again.zones.getReference (1).enabled = false;
    const auto sameReport = emk::BatchRecorder::record (plugin, again, settings, root, [] (const auto&) { return true; });

    const bool ok = std::abs (juce::Decibels::gainToDecibels (ratio) + 6.0f) < 1.0f && report.contains ("down 6.")
                    && info.contains ("Library A") && info.contains ("Foundry Snare") && kept
                    && ! sameReport.contains ("dB to match") && ! sameReport.contains ("keep their own level");
    std::printf ("borrowed zone %s (level %.1f dB; %s)\n", ok ? "ok" : "WRONG", juce::Decibels::gainToDecibels (ratio),
                 report.fromFirstOccurrenceOf ("\n", false, false).toRawUTF8());
    return ok;
}

/** Deleting WAV hits after converting takes only what the recorder made, and where Mimic files go. */
bool recordedWavsRemoved (const juce::File& root)
{
    FakeDrums plugin;
    emk::KitMap map;
    map.kitName = "Cleanup Kit";
    map.zones.add ({ "Snare", "SNARE1 CENTER", 38 });
    map.zones.add ({ "Kick", "KICK1", 36 });
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 3;
    settings.fitMimicLimits = false;
    settings.render.maxSeconds = 0.5;
    emk::BatchRecorder::record (plugin, map, settings, root, [] (const auto&) { return true; });
    const auto kitFolder = root.getChildFile ("Cleanup Kit");
    const auto mimic = FileSettings::mimicFolder (FileSettings::Layout::inKitFolder, root, map.kitName);
    mimic.getChildFile ("Cleanup Kit Snare.mci").create();
    const auto ownWav = kitFolder.getChildFile ("my own hits").getChildFile ("keep me.wav");   // no recording.txt
    ownWav.create();
    const auto snareInfo = emk::BatchRecorder::fileFor (root, map.kitName, map.zones[0], 1, 1).getParentDirectory()
                               .getParentDirectory().getChildFile (emk::WavToMci::infoFile);
    const int removed = FileSettings::removeRecordedWavs (kitFolder, mimic);
    const bool ok = removed == 6 && ownWav.existsAsFile() && mimic.getChildFile ("Cleanup Kit Snare.mci").existsAsFile()
                    && snareInfo.existsAsFile()
                    && kitFolder.findChildFiles (juce::File::findFiles, true, emk::BatchRecorder::zoneInfoFile).isEmpty()
                    && FileSettings::mimicFolder (FileSettings::Layout::perKit, root, "A/B") == root.getChildFile ("Mimic").getChildFile ("AB")
                    && FileSettings::mimicFolder (FileSettings::Layout::together, root, "x") == root.getChildFile ("Mimic")
                    && FileSettings::mimicFolder (FileSettings::Layout::kitLib, root, "Kit 12") == root.getChildFile ("Kit 12").getChildFile ("Kit 12.lib")
                    && FileSettings::mimicFolder (FileSettings::Layout::libPerKit, root, "A/B") == root.getChildFile ("Mimic").getChildFile ("AB.lib");
    std::printf ("remove recorded wavs %s (removed %d)\n", ok ? "ok" : "WRONG", removed);
    return ok;
}

/** Piece defaults: the snare records its own hit count and velocity range, the kick keeps the
    main settings, and a neutral piece leaves recording.txt as it was. */
bool pieceDefaultsRecord (const juce::File& root)
{
    FakeDrums plugin;
    emk::KitMap map;
    map.kitName = "Defaults Kit";
    map.zones.add ({ "Snare", "SNARE1 CENTER", 38 });
    map.zones.add ({ "Kick", "KICK1", 36 });
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 4;
    settings.fitMimicLimits = false;
    settings.render.maxSeconds = 0.5;
    const auto plainInfo = emk::BatchRecorder::zoneInfo (map.zones[1], emk::BatchRecorder::velocities (4, 1, 127), settings, "x");
    auto& snare = settings.pieces[emk::PieceDefaults::snare];
    snare.hits = 3;
    snare.softest = 60;
    snare.hardest = 100;
    snare.recordSeconds = 0.25;
    emk::BatchRecorder::record (plugin, map, settings, root, [] (const auto&) { return true; });
    juce::StringArray snareHits, kickHits;
    for (const auto& f : emk::BatchRecorder::fileFor (root, map.kitName, map.zones[0], 1, 1).getParentDirectory()
                             .findChildFiles (juce::File::findFiles, false, "*.wav"))
        snareHits.add (f.getFileName().fromLastOccurrenceOf (" - ", false, false));
    for (const auto& f : emk::BatchRecorder::fileFor (root, map.kitName, map.zones[1], 1, 1).getParentDirectory()
                             .findChildFiles (juce::File::findFiles, false, "*.wav"))
        kickHits.add (f.getFileName());
    snareHits.sort (false);
    const auto info = emk::BatchRecorder::fileFor (root, map.kitName, map.zones[0], 1, 1).getParentDirectory()
                          .getChildFile (emk::BatchRecorder::zoneInfoFile).loadFileAsString();
    const auto kickInfo = emk::BatchRecorder::zoneInfo (map.zones[1], emk::BatchRecorder::velocities (4, 1, 127), settings, "x");
    const bool ok = snareHits == juce::StringArray { "001v100.wav", "002v80.wav", "003v60.wav" } && kickHits.size() == 4
                    && info.contains ("longest: 0.25 s") && kickInfo == plainInfo;
    std::printf ("piece defaults %s (snare %s, kick %d hits)\n", ok ? "ok" : "WRONG",
                 snareHits.joinIntoString (" ").toRawUTF8(), kickHits.size());
    return ok;
}

/** Kits queued keep their plugin state and map, in order; a preset that stays silent is waited
    for, then given up on. */
bool queueKeepsKits (const juce::File& root)
{
    emk::KitMap a, b;
    a.kitName = "Queue One";
    a.zones.add ({ "Snare", "SNARE1 CENTER", 38 });
    b.kitName = "Queue: Two";
    b.zones.add ({ "Silent", "NOTHING", 90 });
    const juce::MemoryBlock stateA ("state A", 7), stateB ("state B", 7);
    const bool added = emk::RecordQueue::add (root, "Fake Drums", stateA, a).wasOk()
                       && emk::RecordQueue::add (root, "Fake Drums", stateB, b).wasOk()
                       && emk::RecordQueue::add (root, "Fake Drums", stateB, emk::KitMap()).failed();
    auto list = emk::RecordQueue::list (root);
    const bool listed = list.size() == 2 && list[0].kitName == "Queue One" && list[1].kitName == "Queue: Two"
                        && list[0].state == stateA && list[1].state == stateB && list[0].pluginName == "Fake Drums"
                        && list[0].map.zones.size() == 1 && list[0].map.zones[0].note == 38
                        && list[1].folder.getFileName() == "02 Queue Two";
    FakeDrums plugin;
    emk::HitRenderer::Settings render;
    render.maxSeconds = 0.5;
    const bool sounds = list.size() == 2 && emk::RecordQueue::waitForSound (plugin, list[0].map, render, 1.0, [] { return false; }, 0.05);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    FakeDrums quiet;   // a fresh one: the first still rings
    const bool silent = list.size() == 2 && ! emk::RecordQueue::waitForSound (quiet, list[1].map, render, 0.3, [] { return false; }, 0.05);
    const bool gaveUp = juce::Time::getMillisecondCounterHiRes() - start < 5000.0;
    const bool removed = list.size() == 2 && emk::RecordQueue::remove (list[0]) && emk::RecordQueue::list (root).size() == 1;
    const bool ok = added && listed && sounds && silent && gaveUp && removed;
    std::printf ("queue %s (added %s, listed %d, sounds %s, silent %s, removed %s)\n", ok ? "ok" : "WRONG",
                 added ? "yes" : "no", (int) list.size(), sounds ? "yes" : "no", silent ? "yes" : "no", removed ? "yes" : "no");
    emk::RecordQueue::folderIn (root).deleteRecursively();
    return ok;
}

/** Just enough of a sound card to drive LiveHost. */
class FakeDevice final : public juce::AudioIODevice
{
public:
    FakeDevice() : AudioIODevice ("fake", "fake") {}
    juce::StringArray getOutputChannelNames() override { return { "L", "R" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 256 }; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start (juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 256; }
    double getCurrentSampleRate() override { return 48000.0; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return 3; }
    juce::BigInteger getActiveInputChannels() const override { return 0; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

/** A Superior Drummer 3 kit (trimmed from a real preset) read into a map, also when wrapped in other bytes. */
bool sd3KitReads()
{
    const auto file = juce::File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("data/sd3-kit.txt");
    juce::MemoryBlock wrapped;
    wrapped.append ("VST3\x01\x02junk", 10);
    wrapped.append (file.loadFileAsString().toRawUTF8(), file.loadFileAsString().getNumBytesAsUTF8() + 1);
    juce::String error;
    const auto map = emk::KitMap::fromSd3 (emk::KitMap::sd3TextIn (wrapped), error);
    auto noteOf = [&map] (const juce::String& piece, const juce::String& label, bool* on = nullptr)
    {
        for (const auto& z : map.zones)
            if (z.piece == piece && z.label == label)
            {
                if (on != nullptr) *on = z.enabled;
                return z.note;
            }
        return -1;
    };
    // The same kit as a VST3 plugin's state reaches the app: XML, the plugin's data in base64.
    juce::MemoryBlock inner;
    inner.append ("VstW\0\0\0\x08", 8);
    inner.append (wrapped.getData(), wrapped.getSize());
    const auto xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?> <VST3PluginState><IComponent>"
                     + inner.toBase64Encoding() + "</IComponent></VST3PluginState>";
    juce::MemoryBlock vst3;
    vst3.append ("VC2!", 4);
    const auto xmlSize = juce::ByteOrder::swapIfBigEndian ((juce::uint32) xml.getNumBytesAsUTF8());
    vst3.append (&xmlSize, 4);
    vst3.append (xml.toRawUTF8(), xml.getNumBytesAsUTF8() + 1);
    const bool vst3Ok = emk::KitMap::sd3TextIn (vst3) == emk::KitMap::sd3TextIn (wrapped);
    if (const auto real = juce::SystemStats::getEnvironmentVariable ("SD3_STATE", {}); real.isNotEmpty())
    {
        juce::MemoryBlock data;
        juce::File (real).loadFileAsData (data);
        juce::String realError;
        const auto realMap = emk::KitMap::fromSd3 (emk::KitMap::sd3TextIn (data), realError);
        std::cout << "real state: " << realMap.zones.size() << " zones " << realError << "\n";
        for (const auto& z : realMap.zones)
            std::cout << "  " << z.piece << " | " << z.label << " | " << z.note << " | " << (z.enabled ? "on" : "off") << " | " << z.instrument << "\n";
    }
    bool rimclickOn = false, edgeOn = false;
    // Edge hits and shallow rimshots (FO, MR) fill the Side and Rim Shot Side zones, which
    // Mimic OS 2's xplay blends with the center and rimshot by where the pad is hit.
    const bool ok = error.isEmpty() && vst3Ok
                    && noteOf ("Snare", "SNARE1 EDGE", &edgeOn) == 33 && edgeOn
                    && noteOf ("Snare", "SNARE1 RIMSHOT SHALLOW") == 68
                    && noteOf ("Kick", "KICK1") == 36 && noteOf ("Snare", "SNARE1 CENTER") == 38
                    && noteOf ("Snare", "SNARE1 SIDESTICK") == 37 && noteOf ("Snare", "SNARE1 RIMSHOT") == 40
                    && noteOf ("Snare", "SNARE1 RIMCLICK") == 76
                    && noteOf ("Snare 2", "SNARE2 CENTER") == 67 && noteOf ("Tom 1", "TOM1 CENTER") == 48
                    && noteOf ("Tom 1", "TOM1 RIMSHOT") == 82 && noteOf ("Tom 1", "TOM1 RIMCLICK", &rimclickOn) == 81
                    && rimclickOn && noteOf ("Tom 5", "TOM5 CENTER") == 41
                    && noteOf ("Ride 1", "RIDE1 BOW") == 51 && noteOf ("Ride 1", "RIDE1 BELL") == 53
                    && noteOf ("Ride 1", "RIDE1 EDGE") == 59 && noteOf ("Crash 2", "CRASH2 EDGE") == 57
                    && noteOf ("Splash 1", "SPLASH1 EDGE") == 55 && noteOf ("Hi-Hat", "HATS EDGE OPEN2") == 7
                    && noteOf ("Hi-Hat", "HATS BOW CLOSED") == 8 && noteOf ("Hi-Hat", "HATS BELL OPEN2") == 9
                    && noteOf ("Hi-Hat", "HATS PEDAL CLOSED") == 21
                    && noteOf ("Hi-Hat", "HATS FOOT SPLASH") == 23 && noteOf ("Kick 2", "KICK2") == 35
                    && noteOf ("Octoban1", "PERC OCTOBAN1 MAIN") == 69 && noteOf ("Octoban1", "PERC OCTOBAN1 SECONDARY") == 4
                    // A slot named only "Cymbal6" is a crash by its pads, not percussion.
                    && noteOf ("Crash 3", "CRASH3 EDGE") == 52 && noteOf ("Crash 3", "CRASH3 BOW") == 108;
    // Names typed for drums come back by their SD3 ID, one piece each.
    auto named = map;
    juce::MemoryBlock png ("\x89PNG\r\n\x1a\nfake", 12);
    std::map<juce::String, emk::DrumInfo> drums { { "SL-DRUMFACTORYARCADES/SD01_01", { "5x14\" DW Timeless Timber Maple", png } },
                                                  { "SL-DRUMFACTORYARCADES/SD01_02", { "5x14\" DW Timeless Timber Maple", {} } } };
    named.applyNames (drums, { { "SL-DRUMFACTORYARCADES", "SD3 Drum Factory Arcades" } });
    auto zoneCalled = [&named] (const juce::String& label) -> const emk::KitZone&
    {
        for (const auto& z : named.zones)
            if (z.label == label)
                return z;
        return named.zones.getReference (0);
    };
    juce::String csvError;
    const auto back = emk::KitMap::fromCsv (named.toCsv(), csvError);
    const bool namesOk = noteOf ("Snare", "SNARE1 CENTER") == 38
                         && zoneCalled ("SNARE1 CENTER").name == "5x14\" DW Timeless Timber Maple"
                         && zoneCalled ("SNARE1 RIMSHOT").image == png
                         && zoneCalled ("SNARE2 CENTER").name == "5x14\" DW Timeless Timber Maple 2"
                         && zoneCalled ("SNARE1 CENTER").piece == "Snare"
                         && zoneCalled ("TOM1 CENTER").library == "SD3 Drum Factory Arcades"
                         && back.toCsv() == named.toCsv() && back.zones[1].name == named.zones[1].name
                         && emk::KitMap::fromValueTree (juce::ValueTree::fromXml (*named.toValueTree().createXml())).toCsv()
                                == named.toCsv();
    juce::String notSd3;
    emk::KitMap::fromSd3 ("piece,zone,note", notSd3);
    std::printf ("sd3 kit %s (%d zones, snare rimshot %d)\n", ok && notSd3.isNotEmpty() ? "ok" : "WRONG",
                 map.zones.size(), noteOf ("Snare", "SNARE1 RIMSHOT"));
    std::printf ("drum names %s\n", namesOk ? "ok" : "WRONG");
    return ok && notSd3.isNotEmpty() && namesOk;
}

/** A BFD3 kit (from a real state, trimmed) read from a VST3 state, and from a kit preset with no MIDI map. */
bool bfd3KitReads()
{
    const auto xml = juce::File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("data/bfd3-kit.xml").loadFileAsString();
    // As the plugin's state reaches the app: BFD3's own header, then the XML, in base64 inside JUCE's VST3 wrapper.
    juce::MemoryBlock inner;
    inner.append ("BFDstate\x0c\0\0\0\0\0\0\0\x01\0\0\0", 16);
    inner.append (xml.toRawUTF8(), xml.getNumBytesAsUTF8());
    const auto wrapper = "<?xml version=\"1.0\" encoding=\"UTF-8\"?> <VST3PluginState><IComponent>"
                         + inner.toBase64Encoding() + "</IComponent></VST3PluginState>";
    juce::MemoryBlock vst3;
    vst3.append ("VC2!", 4);
    const auto size = juce::ByteOrder::swapIfBigEndian ((juce::uint32) wrapper.getNumBytesAsUTF8());
    vst3.append (&size, 4);
    vst3.append (wrapper.toRawUTF8(), wrapper.getNumBytesAsUTF8() + 1);

    juce::String error, presetError, sd3Error;
    const auto map = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (vst3), error);
    const auto preset = xml.upToFirstOccurrenceOf ("<BFD2MidiMap", false, false) + "</root>";   // a .bfd3kit has no map
    const auto presetMap = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (juce::MemoryBlock (preset.toRawUTF8(), preset.getNumBytesAsUTF8())), presetError);
    auto find = [] (const emk::KitMap& m, const juce::String& piece, const juce::String& label) -> const emk::KitZone*
    {
        for (const auto& z : m.zones)
            if (z.piece == piece && z.label == label)
                return &z;
        return nullptr;
    };
    auto noteOf = [&] (const emk::KitMap& m, const juce::String& piece, const juce::String& label, bool on = true)
    {
        const auto* z = find (m, piece, label);
        return z != nullptr && z->enabled == on ? z->note : -1;
    };
    bool ok = error.isEmpty() && presetError.isEmpty() && map.zones.size() == presetMap.zones.size()
              && emk::KitMap::sd3TextIn (vst3).isEmpty() && emk::KitMap::bfd3TextIn (juce::MemoryBlock ("PlugVersion 3", 13)).isEmpty()
              && map.kitName == "BFD Crush - I Want It All";
    for (const auto* m : { &map, &presetMap })
        ok = ok && noteOf (*m, "Kick", "KICK1") == 24 && noteOf (*m, "Snare", "SNARE1 CENTER") == 26
             && noteOf (*m, "Snare", "SNARE1 RIMSHOT") == 29 && noteOf (*m, "Snare", "SNARE1 SIDESTICK") == 25
             && noteOf (*m, "Snare", "SNARE1 RIMCLICK", false) == 88 && noteOf (*m, "Snare", "SNARE1 DRAG", false) == 27
             && noteOf (*m, "Tom 1", "TOM1 CENTER") == 40 && noteOf (*m, "Tom 1", "TOM1 RIMSHOT") == 73
             && noteOf (*m, "Tom 1", "TOM1 RIMCLICK") == 94 && noteOf (*m, "Tom 6", "TOM6 CENTER") == 33
             && noteOf (*m, "Hi-Hat", "HATS BOW CLOSED") == 30 && noteOf (*m, "Hi-Hat", "HATS EDGE OPEN4") == 39
             && noteOf (*m, "Hi-Hat", "HATS BOW OPEN2") == 46 && noteOf (*m, "Hi-Hat", "HATS PEDAL CLOSED") == 32
             && noteOf (*m, "Hi-Hat", "HATS FOOT SPLASH") == 56
             && noteOf (*m, "Ride 1", "RIDE1 BOW") == 60 && noteOf (*m, "Ride 1", "RIDE1 BELL") == 71
             && noteOf (*m, "Ride 1", "RIDE1 EDGE") == 50 && noteOf (*m, "Ride 1", "RIDE1 CHOKE", false) == 87
             && noteOf (*m, "Crash 1", "CRASH1 EDGE") == 41 && noteOf (*m, "Crash 1", "CRASH1 BOW") == 52
             && noteOf (*m, "Crash 1", "CRASH1 BELL", false) == 62 && noteOf (*m, "China 1", "CHINA1 EDGE") == 45
             && noteOf (*m, "Splash 1", "SPLASH1 EDGE") == 48;
    const auto* snare = find (map, "Snare", "SNARE1 CENTER");
    ok = ok && snare != nullptr && snare->name == "Snare AXM Open High" && snare->library == "Crush Drums"
         && snare->instrument == "Crush Drums/Snare AXM Open High";
    if (const auto real = juce::SystemStats::getEnvironmentVariable ("BFD3_STATE", {}); real.isNotEmpty())
    {
        juce::MemoryBlock data;
        juce::File (real).loadFileAsData (data);
        juce::String realError;
        const auto realMap = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (data), realError);
        std::cout << "real state: " << realMap.zones.size() << " zones " << realError << "\n";
        for (const auto& z : realMap.zones)
            std::cout << "  " << z.piece << " | " << z.label << " | " << z.note << " | " << (z.enabled ? "on" : "off") << " | " << z.pluginName << "\n";
    }
    juce::String empty;
    emk::KitMap::fromBfd3 ("<root><BFD2KitInfo/></root>", empty);
    std::printf ("bfd3 kit %s (%d zones)\n", ok && empty.isNotEmpty() ? "ok" : "WRONG", map.zones.size());
    return ok && empty.isNotEmpty();
}

/** A BFD3 plugin state as a VST3 host saves it, around BFD3's kit XML. */
juce::MemoryBlock bfd3State (const juce::String& xml)
{
    juce::MemoryBlock inner;
    inner.append ("BFDstate\x0c\0\0\0\0\0\0\0\x01\0\0\0\0\0\0\0\0\0\0\0\x01", 29);
    inner.append (xml.toRawUTF8(), xml.getNumBytesAsUTF8());
    inner.append ("\r\n\0JUCEPrivateData", 18);
    const auto outer = "<?xml version=\"1.0\" encoding=\"UTF-8\"?> <VST3PluginState><IComponent>"
                       + inner.toBase64Encoding() + "</IComponent></VST3PluginState>";
    juce::MemoryBlock state;
    const auto size = (juce::uint32) outer.getNumBytesAsUTF8();
    state.append ("VC2!", 4);
    state.append (&size, 4);
    state.append (outer.toRawUTF8(), size);
    state.append ("\0", 1);
    return state;
}

/** Drums in BFD3 slots its MIDI map leaves out get free notes, then groove notes; the state
    keeps everything else (BFD3_STATE names a real state file to try it on). */
bool bfd3MapsEveryDrum()
{
    const juce::String xml = "<root SourceEngine=\"BFD3\"><BFD2Kit>"
        "<VString name=\"kit_slot_0\">Crush Drums/Kick No Reso Slam Pad</VString>"
        "<VString name=\"kit_slot_48\">Sabian/Crash 18 Evolution oZone</VString>"
        "<VString name=\"kit_slot_54\">Bosphorus Stanton Moore/Ride 22 Wide</VString>"
        "<BFD2KitPiece name=\"kp_slot_0\"><BFD2Artic name=\"artic_0_Hit\" artic_name=\"Hit\"/></BFD2KitPiece>"
        "<BFD2KitPiece name=\"kp_slot_48\"><BFD2Artic name=\"artic_0_Hit\" artic_name=\"Hit\"/>"
        "<BFD2Artic name=\"artic_1_Bell\" artic_name=\"Bell\"/><BFD2Artic name=\"artic_2_Bow\" artic_name=\"Bow\"/></BFD2KitPiece>"
        "<BFD2KitPiece name=\"kp_slot_54\"><BFD2Artic name=\"artic_0_Hit\" artic_name=\"Hit\"/>"
        "<BFD2Artic name=\"artic_1_Bell\" artic_name=\"Bell\"/></BFD2KitPiece></BFD2Kit>"
        "<BFD2MidiMap info_name=\"BFD 3.0\">"
        "<VObjectArray name=\"midi_note_1\"/>"
        "<VObjectArray name=\"midi_note_10\"><MIDIMapElement note=\"10\" isgrv=\"true\" grvid=\"1\"/></VObjectArray>"
        "<VObjectArray name=\"midi_note_11\"><MIDIMapElement note=\"11\" isgrv=\"true\" grvid=\"2\"/></VObjectArray>"
        "<VObjectArray name=\"midi_note_12\"><MIDIMapElement note=\"12\" isgrv=\"true\" grvid=\"3\"/></VObjectArray>"
        "<VObjectArray name=\"midi_note_13\"><MIDIMapElement note=\"13\" isgrv=\"true\" grvid=\"4\"/></VObjectArray>"
        "<VObjectArray name=\"midi_note_36\"><MIDIMapElement note=\"36\" isgrv=\"false\">"
        "<RequestedArticulationID name=\"req_artic\" slot=\"0\" artic=\"0\"/></MIDIMapElement></VObjectArray>"
        "</BFD2MidiMap></root>";
    const auto state = bfd3State (xml);
    int mapped = 0;
    const auto everyDrum = emk::KitMap::bfd3WithEveryDrumMapped (state, mapped);
    juce::String error;
    const auto m = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (everyDrum), error);
    auto noteOf = [&] (const char* label)
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return z.note;
        return -1;
    };
    // Crash: Hit (its edge) on the free note 1, then Bell and Bow on groove notes; the ride's
    // Hit is its bow. The kick keeps its own note and nothing is mapped twice.
    int again = -1;
    emk::KitMap::bfd3WithEveryDrumMapped (everyDrum, again);
    bool ok = mapped == 5 && error.isEmpty() && noteOf ("KICK1") == 36 && noteOf ("CRASH1 EDGE") == 1
              && noteOf ("CRASH1 BELL") == 10 && noteOf ("CRASH1 BOW") == 11 && noteOf ("RIDE1 BOW") == 12
              && noteOf ("RIDE1 BELL") == 13 && again == 0
              && emk::KitMap::bfd3TextIn (everyDrum).contains ("grvid=\"1\"") == false
              && everyDrum.getSize() > 8 && static_cast<const char*> (everyDrum.getData())[everyDrum.getSize() - 1] == 0;

    if (const auto real = juce::SystemStats::getEnvironmentVariable ("BFD3_STATE", {}); real.isNotEmpty())
    {
        juce::MemoryBlock data;
        juce::File (real).loadFileAsData (data);
        int realMapped = 0;
        const auto realEvery = emk::KitMap::bfd3WithEveryDrumMapped (data, realMapped);
        juce::String realError;
        const auto r = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (realEvery.isEmpty() ? data : realEvery), realError);
        std::printf ("BFD3 every drum: %d notes given, %d zones, error '%s'\n", realMapped, r.zones.size(), realError.toRawUTF8());
        for (const auto& z : r.zones)
            std::printf ("  %-12s %-24s %3d %s %s\n", z.piece.toRawUTF8(), z.label.toRawUTF8(), z.note, z.enabled ? "on " : "off", z.name.toRawUTF8());
    }
    if (! ok)
        std::printf ("bfd3MapsEveryDrum failed (mapped %d, again %d, error '%s')\n", mapped, again, error.toRawUTF8());
    return ok;
}

/** An ML Drums kit, as a VST3 host saves its state: the plugin's own XML in base64 under
    IComponent (ML_DRUMS_STATE names a real state file). */
/** Cymbal names hiding "tom" ("A-Custom") stay cymbals; real toms are still toms. */
bool bfd3CustomCrashIsNoTom()
{
    const juce::String xml =
        "<root SourceEngine=\"BFD3\"><BFD2Kit>"
        "<VString name=\"kit_slot_7\">Zildjian/Zildjian A-Custom Fast Crash</VString>"
        "<VString name=\"kit_slot_14\">DW/DW Mardi Gras Sparkle Floor Tom 2</VString>"
        "<VString name=\"kit_slot_15\">Sonor/Rototom 10</VString>"
        "<BFD2KitPiece name=\"kp_slot_7\"><BFD2Artic name=\"artic_0_Edge\" artic_name=\"Edge\"/></BFD2KitPiece>"
        "<BFD2KitPiece name=\"kp_slot_14\"><BFD2Artic name=\"artic_0_Hit\" artic_name=\"Hit\"/></BFD2KitPiece>"
        "<BFD2KitPiece name=\"kp_slot_15\"><BFD2Artic name=\"artic_0_Hit\" artic_name=\"Hit\"/></BFD2KitPiece></BFD2Kit>"
        "<BFD2MidiMap><VObjectArray name=\"midi_note_49\"><MIDIMapElement note=\"49\">"
        "<RequestedArticulationID slot=\"7\" artic=\"0\"/></MIDIMapElement></VObjectArray>"
        "<VObjectArray name=\"midi_note_41\"><MIDIMapElement note=\"41\">"
        "<RequestedArticulationID slot=\"14\" artic=\"0\"/></MIDIMapElement></VObjectArray>"
        "<VObjectArray name=\"midi_note_50\"><MIDIMapElement note=\"50\">"
        "<RequestedArticulationID slot=\"15\" artic=\"0\"/></MIDIMapElement></VObjectArray></BFD2MidiMap></root>";
    juce::String error;
    const auto m = emk::KitMap::fromBfd3 (xml, error);
    auto pieceOf = [&] (int note)
    {
        for (const auto& z : m.zones)
            if (z.note == note)
                return z.piece + "|" + z.label;
        return juce::String();
    };
    const bool ok = pieceOf (49) == "Crash 1|CRASH1 EDGE" && pieceOf (41) == "Tom 1|TOM1 CENTER" && pieceOf (50) == "Tom 2|TOM2 CENTER";
    if (! ok)
        std::printf ("bfd3CustomCrashIsNoTom failed: '%s' '%s' '%s'\n", pieceOf (49).toRawUTF8(), pieceOf (41).toRawUTF8(), pieceOf (50).toRawUTF8());
    return ok;
}

/** A hi-hat with a bell (Zildjian A New Beat HH: ClosedB...OpenB, articulations 15-19): BFD3's own
    map plays its tip, shank and pedal but leaves the bell out, so the bell gets free notes and
    reads as the hat's bell zones; the in-between 7_8B stays out. */
bool bfd3HatBellStepsRead()
{
    const juce::String xml = "<root SourceEngine=\"BFD3\"><BFD2Kit>"
        "<VString name=\"kit_slot_2\">ZAF1 Kit/Zildjian 14in A New Beat HH</VString>"
        "<BFD2KitPiece name=\"kp_slot_2\"><BFD2Artic name=\"artic_8_ClosedT\" artic_name=\"ClosedT\"/>"
        "<BFD2Artic name=\"artic_10_Pedal\" artic_name=\"Pedal\"/><BFD2Artic name=\"artic_15_OpenB\" artic_name=\"OpenB\"/>"
        "<BFD2Artic name=\"artic_19_ClosedB\" artic_name=\"ClosedB\"/><BFD2Artic name=\"artic_23_7_8B\" artic_name=\"7_8B\"/></BFD2KitPiece></BFD2Kit>"
        "<BFD2MidiMap info_name=\"BFD 3.0\">"
        "<VObjectArray name=\"midi_note_1\"/><VObjectArray name=\"midi_note_2\"/><VObjectArray name=\"midi_note_3\"/>"
        "<VObjectArray name=\"midi_note_30\"><MIDIMapElement note=\"30\" isgrv=\"false\">"
        "<RequestedArticulationID name=\"req_artic\" slot=\"2\" artic=\"8\"/></MIDIMapElement></VObjectArray>"
        "<VObjectArray name=\"midi_note_32\"><MIDIMapElement note=\"32\" isgrv=\"false\">"
        "<RequestedArticulationID name=\"req_artic\" slot=\"2\" artic=\"10\"/></MIDIMapElement></VObjectArray>"
        "</BFD2MidiMap></root>";
    int mapped = 0;
    const auto everyBell = emk::KitMap::bfd3WithEveryDrumMapped (bfd3State (xml), mapped);
    juce::String error;
    const auto m = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (everyBell), error);
    auto noteOf = [&] (const char* label)
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return z.note;
        return -1;
    };
    // OpenB (15) then ClosedB (19) on the free notes 1 and 2; nothing for 7_8B.
    const bool ok = mapped == 2 && error.isEmpty() && noteOf ("HATS BOW CLOSED") == 30 && noteOf ("HATS PEDAL CLOSED") == 32
                    && noteOf ("HATS BELL OPEN4") == 1 && noteOf ("HATS BELL CLOSED") == 2 && m.zones.size() == 4;
    if (! ok)
        std::printf ("bfd3HatBellStepsRead failed (mapped %d, zones %d, error '%s')\n", mapped, m.zones.size(), error.toRawUTF8());
    return ok;
}

/** A saved BFD3 state lists a hat's articulations 0-10, 13 and 14 but not its bell's openings
    (15 OpenB ... 19 ClosedB), though the map plays them (Zildjian New Beats-Mastersound Hihat):
    they still read as the hat's bell, and get free notes when the map leaves them out. */
bool bfd3HatBellStepsUnlisted()
{
    const juce::String kit = "<root SourceEngine=\"BFD3\"><BFD2Kit>"
        "<VString name=\"kit_slot_2\">BFD3 Kit 1/Zildjian New Beats-Mastersound Hihat</VString>"
        "<BFD2KitPiece name=\"kp_slot_2\"><BFD2Artic name=\"artic_8_ClosedT\" artic_name=\"ClosedT\"/>"
        "<BFD2Artic name=\"artic_10_Pedal\" artic_name=\"Pedal\"/><BFD2Artic name=\"artic_14_BellT\" artic_name=\"BellT\"/>"
        "</BFD2KitPiece></BFD2Kit><BFD2MidiMap info_name=\"BFD 3.0\">";
    auto note = [] (int n, int artic)
    {
        return "<VObjectArray name=\"midi_note_" + juce::String (n) + "\"><MIDIMapElement note=\"" + juce::String (n)
               + "\" isgrv=\"false\"><RequestedArticulationID name=\"req_artic\" slot=\"2\" artic=\"" + juce::String (artic)
               + "\"/></MIDIMapElement></VObjectArray>";
    };
    const auto base = note (30, 8) + note (32, 10) + note (58, 14);
    // Mapped in BFD3, as Alexandre did by hand.
    juce::String error;
    const auto m = emk::KitMap::fromBfd3 (kit + base + note (3, 15) + note (4, 16) + note (5, 17) + note (6, 18) + note (0, 19)
                                          + "</BFD2MidiMap></root>", error);
    auto zoneOf = [] (const emk::KitMap& map, const char* label)
    {
        for (const auto& z : map.zones)
            if (z.label == label)
                return juce::String (z.note) + (z.enabled ? " on" : " off");
        return juce::String ("none");
    };
    bool ok = zoneOf (m, "HATS BELL OPEN4") == "3 on" && zoneOf (m, "HATS BELL OPEN3") == "4 on" && zoneOf (m, "HATS BELL OPEN2") == "5 on"
              && zoneOf (m, "HATS BELL OPEN1") == "6 on" && zoneOf (m, "HATS BELL CLOSED") == "0 on" && zoneOf (m, "HATS BELLT") == "58 off";
    // Left out of the map: Read plugin gives them free notes.
    int mapped = 0;
    const auto every = emk::KitMap::bfd3WithEveryDrumMapped (bfd3State (kit + "<VObjectArray name=\"midi_note_1\"/><VObjectArray name=\"midi_note_2\"/>"
        "<VObjectArray name=\"midi_note_3\"/><VObjectArray name=\"midi_note_4\"/><VObjectArray name=\"midi_note_5\"/>" + base
        + "</BFD2MidiMap></root>"), mapped);
    const auto e = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (every), error);
    ok = ok && mapped == 5 && zoneOf (e, "HATS BELL OPEN4") == "1 on" && zoneOf (e, "HATS BELL CLOSED") == "5 on"
         && zoneOf (e, "HATS BELLT") == "58 off";
    if (! ok)
        std::printf ("bfd3HatBellStepsUnlisted failed (mapped %d: %s, %s, %s)\n", mapped, zoneOf (m, "HATS BELL OPEN4").toRawUTF8(),
                     zoneOf (m, "HATS BELL CLOSED").toRawUTF8(), zoneOf (e, "HATS BELL OPEN4").toRawUTF8());
    return ok;
}

/** A drum the map plays but whose bell it leaves out (an e-kit map's hi-hat) gets a free note for the
    bell, never a groove note. */
bool bfd3MapsHatBell()
{
    const juce::String xml = "<root SourceEngine=\"BFD3\"><BFD2Kit>"
        "<VString name=\"kit_slot_2\">Meinl Cymbals/Hihat</VString>"
        "<BFD2KitPiece name=\"kp_slot_2\"><BFD2Artic name=\"artic_0_ClosedT\" artic_name=\"ClosedT\"/>"
        "<BFD2Artic name=\"artic_14_BellT\" artic_name=\"BellT\"/></BFD2KitPiece></BFD2Kit>"
        "<BFD2MidiMap info_name=\"TD-50\">"
        "<VObjectArray name=\"midi_note_10\"><MIDIMapElement note=\"10\" isgrv=\"true\" grvid=\"1\"/></VObjectArray>"
        "<VObjectArray name=\"midi_note_42\"><MIDIMapElement note=\"42\" isgrv=\"false\">"
        "<RequestedArticulationID name=\"req_artic\" slot=\"2\" artic=\"0\"/></MIDIMapElement></VObjectArray>"
        "</BFD2MidiMap></root>";
    int onlyGroove = -1;
    emk::KitMap::bfd3WithEveryDrumMapped (bfd3State (xml), onlyGroove);
    int mapped = 0;
    const auto withFree = xml.replace ("<VObjectArray name=\"midi_note_10\">", "<VObjectArray name=\"midi_note_5\"/><VObjectArray name=\"midi_note_10\">");
    const auto every = emk::KitMap::bfd3WithEveryDrumMapped (bfd3State (withFree), mapped);
    juce::String error;
    const auto m = emk::KitMap::fromBfd3 (emk::KitMap::bfd3TextIn (every), error);
    int bell = -1;
    for (const auto& z : m.zones)
        if (z.label == "HATS BELL CLOSED")
            bell = z.note;
    const bool ok = onlyGroove == 0 && mapped == 1 && bell == 5;
    if (! ok)
        std::printf ("bfd3MapsHatBell failed (groove %d, mapped %d, bell %d)\n", onlyGroove, mapped, bell);
    return ok;
}

/** A BFD3 hi-hat's bell ("Bell Tip" in BFD3's key map) is read as the hat's bell, the tip before the
    shank, and articulations the hat has nothing for are listed to tick instead of dropped. */
bool bfd3HatBellReads()
{
    const juce::String xml =
        "<root SourceEngine=\"BFD3\"><BFD2Kit>"
        "<VString name=\"kit_slot_2\">Meinl Cymbals/Hihat</VString>"
        "<BFD2KitPiece name=\"kp_slot_2\">"
        "<BFD2Artic name=\"artic_0_ClosedT\" artic_name=\"ClosedT\"/>"
        "<BFD2Artic name=\"artic_6_ClosedS\" artic_name=\"ClosedS\"/>"
        "<BFD2Artic name=\"artic_7_Pedal\" artic_name=\"Pedal\"/>"
        "<BFD2Artic name=\"artic_11_BellS\" artic_name=\"BellS\"/>"
        "<BFD2Artic name=\"artic_14_BellT\" artic_name=\"BellT\"/>"
        "<BFD2Artic name=\"artic_20_VarT\" artic_name=\"VarT\"/>"
        "</BFD2KitPiece></BFD2Kit><BFD2MidiMap>";
    juce::String map;
    for (const auto& [note, artic] : { std::pair { 30, 0 }, { 37, 6 }, { 32, 7 }, { 18, 11 }, { 58, 14 }, { 22, 20 } })
        map << "<VObjectArray name=\"midi_note_" << note << "\"><MIDIMapElement note=\"" << note << "\">"
            << "<RequestedArticulationID slot=\"2\" artic=\"" << artic << "\"/></MIDIMapElement></VObjectArray>";
    juce::String error;
    const auto m = emk::KitMap::fromBfd3 (xml + map + "</BFD2MidiMap></root>", error);
    auto zoneOf = [&] (int note)
    {
        for (const auto& z : m.zones)
            if (z.note == note)
                return z.piece + "|" + z.label + "|" + (z.enabled ? "on" : "off");
        return juce::String();
    };
    const bool ok = zoneOf (58) == "Hi-Hat|HATS BELL CLOSED|on" && zoneOf (18) == "Hi-Hat|HATS BELLS|off"
                    && zoneOf (22) == "Hi-Hat|HATS VART|off" && zoneOf (30) == "Hi-Hat|HATS BOW CLOSED|on"
                    && zoneOf (32) == "Hi-Hat|HATS PEDAL CLOSED|on";
    if (! ok)
        std::printf ("bfd3HatBellReads failed: '%s' '%s' '%s'\n", zoneOf (58).toRawUTF8(), zoneOf (18).toRawUTF8(), zoneOf (22).toRawUTF8());
    return ok;
}

bool mlDrumsKitReads()
{
    const juce::String params = "<?xml version=\"1.0\"?> <PARAMS instrument0=\"1\" instrument1=\"27\" "
        "midikey___0Kick1Key=\"36\" midikey___0Kick2Key=\"-1\" midikey___0Snare1Key=\"38\" "
        "midikey___0SnareSideStick1Key=\"37\" midikey___0RackTom11Key=\"-1\" midikey___0RackTom12Key=\"48\" "
        "midikey___0HihatTip1Key=\"66\" midikey___0HihatEdge1Key=\"42\" midikey___0HihatSemiOpen21Key=\"69\" "
        "midikey___0HihatOpen1Key=\"46\" midikey___0HihatPedal1Key=\"44\" midikey___0RideBell1Key=\"53\" "
        "midikey___0Crash3Midi1Key=\"51\" midikey___0Crash3Choke1Key=\"63\" midikey___0Bell1Key=\"72\">"
        "<PARAM id=\"gain______0\" value=\"0.0\"/></PARAMS>";
    juce::MemoryBlock inner;
    inner.append ("VC2!\0\0\0\0", 8);
    inner.append (params.toRawUTF8(), params.getNumBytesAsUTF8());
    const auto outerXml = "<?xml version=\"1.0\"?> <VST3PluginState><IComponent>" + inner.toBase64Encoding()
                          + "</IComponent></VST3PluginState>";
    juce::MemoryBlock state;
    const auto size = (juce::uint32) outerXml.getNumBytesAsUTF8();
    state.append ("VC2!", 4);
    state.append (&size, 4);
    state.append (outerXml.toRawUTF8(), size);

    juce::String error;
    const auto m = emk::KitMap::fromMlDrums (emk::KitMap::mlDrumsTextIn (state), error);
    auto find = [&m] (const char* label) -> const emk::KitZone*
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return &z;
        return nullptr;
    };
    auto noteOf = [&] (const char* label) { const auto* z = find (label); return z != nullptr ? z->note : -2; };
    bool ok = error.isEmpty() && m.kitName == "ML Drums" && noteOf ("KICK1") == 36 && noteOf ("SNARE1 SIDESTICK") == 37
              && noteOf ("TOM1 CENTER") == 48                       // only the second key is set
              && noteOf ("HATS BOW CLOSED") == 66 && noteOf ("HATS EDGE OPEN2") == 69 && noteOf ("HATS EDGE OPEN4") == 46
              && noteOf ("HATS PEDAL CLOSED") == 44 && find ("HATS EDGE OPEN1") == nullptr
              && noteOf ("RIDE1 BELL") == 53 && noteOf ("CRASH3 EDGE") == 51 && noteOf ("CRASH3 CHOKE") == 63
              && ! find ("CRASH3 CHOKE")->enabled && ! find ("BELL1 EDGE")->enabled
              && find ("KICK1")->instrument == "ML Drums/Kick#1" && find ("SNARE1 CENTER")->instrument == "ML Drums/Snare#27"
              && find ("KICK1")->library == "ML Drums" && find ("KICK1")->cc4 == -1;

    juce::String notMl;
    emk::KitMap::fromMlDrums ("<PARAMS/>", notMl);
    ok = ok && notMl.isNotEmpty() && emk::KitMap::mlDrumsTextIn (juce::MemoryBlock ("PlugVersion 3", 13)).isEmpty();

    if (const auto path = juce::SystemStats::getEnvironmentVariable ("ML_DRUMS_STATE", {}); path.isNotEmpty())
    {
        juce::MemoryBlock real;
        juce::File (path).loadFileAsData (real);
        juce::String realError;
        const auto r = emk::KitMap::fromMlDrums (emk::KitMap::mlDrumsTextIn (real), realError);
        std::printf ("ML Drums state: %d zones, error '%s'\n", r.zones.size(), realError.toRawUTF8());
        for (const auto& z : r.zones)
            std::printf ("  %-10s %-20s %3d %s %s\n", z.piece.toRawUTF8(), z.label.toRawUTF8(), z.note, z.enabled ? "on " : "off",
                         z.instrument.toRawUTF8());
        ok = ok && realError.isEmpty();
    }
    if (! ok)
        std::printf ("mlDrumsKitReads failed (%s)\n", error.toRawUTF8());
    return ok;
}

/** An Ugritone kit, as its plugin state holds it (UGRITONE_STATE names a real state file). */
bool ugritoneKitReads()
{
    juce::String params;
    for (int note : { 36, 48, 47, 45, 43, 41, 38, 42, 44, 46, 32, 49, 50, 57, 58, 55, 56, 59, 52, 61, 51, 53, 54 })
        params << juce::String (note / 127.0, 6) << ",";
    const juce::String text = "<Root curkitpresetname=\"ModernDeathMetal\" "
        "LastLoadedPresetFile=\"/mnt/SL Libraries/Soundbanks/KVLT Drums II Data/Presets/OSDM/ModernDeathMetal.xml\" "
        "Loadedpresetname0panels=\"DM Felt Tight\" PanelName0panels=\"KICK\" "
        "Loadedpresetname1panels=\"DM SPL 12\" PanelName1panels=\"SNARE\" "
        "Loadedpresetname2panels=\"DM Pancake 10i\" PanelName2panels=\"TOM1\" "
        "Loadedpresetname3panels=\"DM B8 Pro\" PanelName3panels=\"HIHAT\" "
        "Loadedpresetname4panels=\"DM Custom Z18\" PanelName4panels=\"CRASH2\" "
        "Loadedpresetname5panels=\"Disabled\" PanelName5panels=\"SPLASH1\" "
        "Loadedpresetname6panels=\"DM 2002 GigaBell\" PanelName6panels=\"RIDE\">"
        "<AllUserParam>" + params + "0,0,0.5</AllUserParam></Root>";

    juce::MemoryBlock state;
    state.append ("VC2!\0\0\0\0", 8);
    state.append (text.toRawUTF8(), text.getNumBytesAsUTF8());
    const auto found = emk::KitMap::ugritoneTextIn (state);
    juce::String error;
    const auto m = emk::KitMap::fromUgritone (found, error);
    auto find = [&m] (const char* label) -> const emk::KitZone*
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return &z;
        return nullptr;
    };
    const auto* kick = find ("KICK1");
    const auto* tom = find ("TOM1 CENTER");
    const auto* open = find ("HATS BOW OPEN4");
    const auto* crash = find ("CRASH2 EDGE");
    const auto* bell = find ("RIDE1 BELL");
    bool ok = error.isEmpty() && m.kitName == "ModernDeathMetal" && kick != nullptr && kick->note == 36
              && kick->name == "DM Felt Tight" && kick->library == "KVLT Drums II"
              && tom != nullptr && tom->note == 48 && find ("SNARE1 CENTER")->note == 38
              && open != nullptr && open->note == 32 && find ("HATS BOW OPEN2")->note == 46
              && find ("CRASH2 CHOKE") != nullptr && find ("CRASH2 CHOKE")->note == 58 && ! find ("CRASH2 CHOKE")->enabled && crash != nullptr && crash->note == 57 && crash->enabled
              && bell != nullptr && bell->note == 53 && find ("SPLASH1 EDGE") == nullptr;

    juce::String notUgritone;
    emk::KitMap::fromUgritone ("<Root/>", notUgritone);
    ok = ok && notUgritone.isNotEmpty();

    if (const auto path = juce::SystemStats::getEnvironmentVariable ("UGRITONE_STATE", {}); path.isNotEmpty())
    {
        juce::MemoryBlock real;
        juce::File (path).loadFileAsData (real);
        juce::String realError;
        const auto r = emk::KitMap::fromUgritone (emk::KitMap::ugritoneTextIn (real), realError);
        std::printf ("Ugritone state: %s, %d zones, error '%s'\n", r.kitName.toRawUTF8(), r.zones.size(), realError.toRawUTF8());
        for (const auto& z : r.zones)
            std::printf ("  %-10s %-20s %3d %s %s\n", z.piece.toRawUTF8(), z.label.toRawUTF8(), z.note, z.enabled ? "on " : "off",
                         z.name.toRawUTF8());
        ok = ok && realError.isEmpty();
    }
    if (! ok)
        std::printf ("ugritoneKitReads failed (%s)\n", error.toRawUTF8());
    return ok;
}

/** A DW Soundworks kit, cut down from one Alexandre saved (DW Maple Mahogany, 2026-10-10). */
bool soundworksKitReads()
{
    auto inst = [] (int mixer, const char* channel, const char* drum, const char* name, int note)
    {
        return juce::String ("<Instrument Mixer=\"") + juce::String (mixer) + "\" Midi=\"" + juce::String (note)
             + "\" LibName=\"" + (juce::String (drum).isEmpty() ? "" : "DW Maple Mahogany") + "\" MixerName=\"" + channel
             + "\" InstrumentName=\"" + drum + "\" Name=\"" + name + "\"><Sound VelIx=\"1\"/></Instrument>\r\n";
    };
    const juce::String snare = "DW TrueCast 6.5x14 Snare Drum", hat = "Zildjian 15'' Sweet K Hi-Hat";
    const auto text = "<PDPreset>\r\n<InstDef Ver=\"213\" InstrumentType=\"1\">\r\n"
        + inst (1, "Kick", "DW Maple Mahogany 16x22 Plastic Beater P3BD Coated", "Center", 36)
        + inst (1, "Instrument 01", "", "ADD 1", -1)
        + inst (2, "Snare", snare.toRawUTF8(), "Center", 38) + inst (2, "Snare", snare.toRawUTF8(), "Edge", -1)
        + inst (2, "Snare", snare.toRawUTF8(), "Rimshot", 40) + inst (2, "Snare", snare.toRawUTF8(), "X Stick", 37)
        + inst (2, "Snare", snare.toRawUTF8(), "Rim", 4) + inst (2, "Snare", snare.toRawUTF8(), "Center SO", 19)
        + inst (3, "Floor 1", "DW Maple Mahogany 12x14 Floor Tom", "Rimshot", 58)
        + inst (3, "Floor 1", "DW Maple Mahogany 12x14 Floor Tom", "Center", 43)
        + inst (8, "Hi Hat", hat.toRawUTF8(), "Open 4 Bow", 46) + inst (8, "Hi Hat", hat.toRawUTF8(), "Normal Closed Edge", 81)
        + inst (8, "Hi Hat", hat.toRawUTF8(), "Tight Closed Bow", 74) + inst (8, "Hi Hat", hat.toRawUTF8(), "Pedal Closed", 44)
        + inst (9, "Ride", "Zildjian 22'' Sweet K Ride-Crash", "Bell", 53)
        + inst (13, "Crash 4", "Zildjian 19'' Sweet K Crash", "Edge", 52) + inst (13, "Crash 4", "Zildjian 19'' Sweet K Crash", "Bell", 96)
        + inst (18, "Stack", "Paiste Signature 8", "Edge", 99)
        + inst (19, "Crash 1", "Sabian Freq 17 Crash", "Edge", 52)
        + inst (26, "Cowbell", "Meinl Black 8", "Edge", 102) + inst (27, "Cowbell", "LP 229 SG", "Edge", 103)
        + inst (20, "Instrument 20", "", "MAIN", 61)
        + "</InstDef>\r\n<InstDef Ver=\"213\" InstrumentType=\"2\"/><Pars Ver=\"213\"><Par ix=\"0\" Name=\"MainVol\" val=\"1\"/></Pars></PDPreset>";

    juce::MemoryBlock state;
    state.append ("\0\0\0\0K\001", 6);
    state.append (text.toRawUTF8(), text.getNumBytesAsUTF8());
    juce::String error;
    const auto m = emk::KitMap::fromSoundworks (emk::KitMap::soundworksTextIn (state), error);
    auto find = [&m] (const char* label) -> const emk::KitZone*
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return &z;
        return nullptr;
    };
    auto is = [&] (const char* label, const char* piece, int note, bool on)
    {
        const auto* z = find (label);
        return z != nullptr && z->piece == piece && z->note == note && z->enabled == on;
    };
    bool ok = error.isEmpty() && m.kitName == "DW Maple Mahogany" && is ("KICK1", "Kick", 36, true)
              && find ("KICK1")->name == "DW Maple Mahogany 16x22 Plastic Beater P3BD Coated" && find ("KICK1")->library == "DW Maple Mahogany"
              && is ("SNARE1 CENTER", "Snare", 38, true) && is ("SNARE1 RIMSHOT", "Snare", 40, true)
              && is ("SNARE1 SIDESTICK", "Snare", 37, true) && is ("SNARE1 RIMCLICK", "Snare", 4, true)
              && find ("SNARE1 EDGE") == nullptr   // no note
              && is ("SNARE2 CENTER", "Snare 2", 19, false) && find ("SNARE2 CENTER")->name == snare + " Snares Off"
              && is ("TOM1 CENTER", "Tom 1", 43, true) && is ("TOM1 RIMSHOT", "Tom 1", 58, true)
              && is ("HATS BOW OPEN4", "Hi-Hat", 46, true) && is ("HATS EDGE CLOSED", "Hi-Hat", 81, true)
              && is ("HATS BOW TIGHT", "Hi-Hat", 74, false) && is ("HATS PEDAL CLOSED", "Hi-Hat", 44, true)
              && is ("RIDE1 BELL", "Ride 1", 53, true) && is ("CRASH4 EDGE", "Crash 4", 52, true) && is ("CRASH4 BELL", "Crash 4", 96, false)
              && is ("STACK1 EDGE", "Stack 1", 99, true)
              && is ("CRASH1 EDGE", "Crash 1", 52, false)   // DW also plays Crash 4 from 52
              && find ("CRASH1 EDGE")->pluginName.contains ("note shared with Zildjian 19'' Sweet K Crash")
              && is ("PERC COWBELL MAIN", "Cowbell", 102, true) && is ("PERC COWBELL2 MAIN", "Cowbell 2", 103, true)
              && m.zones.size() == 19;

    juce::String notSoundworks;
    emk::KitMap::fromSoundworks ("<Root/>", notSoundworks);
    ok = ok && notSoundworks.isNotEmpty() && emk::KitMap::soundworksTextIn (juce::MemoryBlock ("PlugVersion 3", 13)).isEmpty();

    if (const auto path = juce::SystemStats::getEnvironmentVariable ("SOUNDWORKS_STATE", {}); path.isNotEmpty())
    {
        juce::MemoryBlock real;
        juce::File (path).loadFileAsData (real);
        juce::String realError;
        const auto r = emk::KitMap::fromSoundworks (emk::KitMap::soundworksTextIn (real), realError);
        std::printf ("DW Soundworks state: %s, %d zones, error '%s'\n", r.kitName.toRawUTF8(), r.zones.size(), realError.toRawUTF8());
        for (const auto& z : r.zones)
            std::printf ("  %-10s %-20s %3d %s %-24s %s\n", z.piece.toRawUTF8(), z.label.toRawUTF8(), z.note, z.enabled ? "on " : "off",
                         z.pluginName.toRawUTF8(), z.name.toRawUTF8());
        ok = ok && realError.isEmpty();
    }
    if (! ok)
        std::printf ("soundworksKitReads failed (%s)\n", error.toRawUTF8());
    return ok;
}

/** An Addictive Drums 2 kit, built as AD2 stores it ("key\0value\0" pairs), with AD2 Standard's notes. */
bool addictiveKitReads()
{
    juce::MemoryOutputStream out;
    out << "COTTAD2State";
    auto put = [&out] (const juce::String& key, const juce::String& value)
    {
        out << key;
        out.writeByte (0);
        out << value;
        out.writeByte (0);
    };
    put ("Version", "8");
    put ("Layer1/CurrentPresetId", "app____Black Oyster__Black Room.AD2Preset");
    put ("Layer1/CurrentPresetName", "Black Room");
    put ("Layer1/PresetSaveInfo", "");
    for (const auto& [note, artic] : std::initializer_list<std::pair<int, int>> {
             { 36, 1 }, { 37, 2 }, { 38, 3 }, { 41, 4 }, { 42, 5 }, { 43, 6 }, { 45, 21 }, { 46, 34 }, { 49, 10 }, { 50, 11 },
             { 54, 15 }, { 57, 18 }, { 48, 9 }, { 60, 21 }, { 61, 22 }, { 62, 23 }, { 71, 31 }, { 72, 32 }, { 65, 25 },
             { 77, 34 }, { 78, 35 }, { 84, 62 }, { 101, 77 } })
        put ("MidiFilterMap_MAP_KeyMap_" + juce::String (note).paddedLeft ('0', 3), juce::String (artic));
    for (const auto& [slot, id] : std::initializer_list<std::pair<const char*, const char*>> {
             { "KICK", "40102" }, { "SNAR", "40202" }, { "HHAT", "40314" }, { "TOM1", "40402" }, { "TOM4", "40602" },
             { "RID1", "41004" }, { "RID2", "0" }, { "CYM1", "40911" }, { "FLX3", "41302" } })
        put (juce::String ("Sampler_") + slot + "_KitPieceSelection", id);
    put ("StateProductName", "Addictive Drums 2");

    juce::String error;
    const auto m = emk::KitMap::fromAddictive (emk::KitMap::addictiveTextIn (out.getMemoryBlock()), error);
    auto find = [&m] (const char* label) -> const emk::KitZone*
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return &z;
        return nullptr;
    };
    auto is = [&] (const char* label, const char* piece, int note, bool on)
    {
        const auto* z = find (label);
        return z != nullptr && z->piece == piece && z->note == note && z->enabled == on;
    };
    bool ok = error.isEmpty() && m.kitName == "Black Room" && is ("KICK1", "Kick", 36, true)
              && find ("KICK1")->library == "Black Oyster" && find ("KICK1")->instrument == "Addictive Drums 2/40102"
              && is ("SNARE1 CENTER", "Snare", 38, true) && is ("SNARE1 RIMSHOT", "Snare", 37, true)
              && is ("SNARE1 SIDESTICK", "Snare", 42, true) && is ("SNARE1 RIMSHOT SHALLOW", "Snare", 41, true)
              && is ("SNARE1 EDGE", "Snare", 43, true)
              && is ("HATS BOW CLOSED", "Hi-Hat", 49, true) && is ("HATS EDGE OPEN4", "Hi-Hat", 57, true)
              && is ("HATS BOW OPEN1", "Hi-Hat", 54, true) && is ("HATS PEDAL CLOSED", "Hi-Hat", 48, true)
              && is ("TOM1 CENTER", "Tom 1", 71, true) && is ("TOM4 CENTER", "Tom 4", 65, true) && find ("TOM4 RIMSHOT") == nullptr
              && is ("RIDE1 BOW", "Ride 1", 60, true) && is ("RIDE1 EDGE", "Ride 1", 62, true) && find ("RIDE2 BOW") == nullptr
              && is ("CRASH1 EDGE", "Cymbal 1", 77, true) && is ("CRASH1 CHOKE", "Cymbal 1", 78, false)
              && is ("PERC FLEXI3 MAIN", "Flexi 3", 101, true);

    juce::String notAddictive;
    emk::KitMap::fromAddictive ("<Root/>", notAddictive);
    ok = ok && notAddictive.isNotEmpty() && emk::KitMap::addictiveTextIn (juce::MemoryBlock ("PlugVersion 3", 13)).isEmpty();

    if (const auto path = juce::SystemStats::getEnvironmentVariable ("AD2_STATE", {}); path.isNotEmpty())
    {
        juce::MemoryBlock real;
        juce::File (path).loadFileAsData (real);
        juce::String realError;
        const auto r = emk::KitMap::fromAddictive (emk::KitMap::addictiveTextIn (real), realError);
        std::printf ("Addictive Drums 2 state: %s, %d zones, error '%s'\n", r.kitName.toRawUTF8(), r.zones.size(), realError.toRawUTF8());
        for (const auto& z : r.zones)
            std::printf ("  %-10s %-24s %3d %s %-24s %s\n", z.piece.toRawUTF8(), z.label.toRawUTF8(), z.note, z.enabled ? "on " : "off",
                         z.pluginName.toRawUTF8(), z.instrument.toRawUTF8());
        ok = ok && realError.isEmpty();
    }
    if (! ok)
        std::printf ("addictiveKitReads failed (%s)\n", error.toRawUTF8());
    return ok;
}

/** MDL Tone's Ultimate Heavy Drums MIDI mapping (.nka), as its default kit exports it. */
bool mdlToneMapReads()
{
    juce::String text = "%mapping\r\n";
    for (int note : { 36, 38, 48, 47, 45, 43, 41, 40, 72, 71, 54, 52, 67, 66, 50, 49, 58, 57, 22, 62, 61, 63, 59, 60, 44, 74, 75,
                      65, 64, 53, 51, 56, 55, 70, 69, 35 })
        text << note << "\r\n";
    for (int i = 36; i < 128; ++i)
        text << (i < 72 ? -1 : 0) << "\r\n";

    juce::String error;
    const auto m = emk::KitMap::fromMdlTone (text, error);
    auto is = [&] (const char* label, const char* piece, int note, bool on)
    {
        for (const auto& z : m.zones)
            if (z.label == label)
                return z.piece == piece && z.note == note && z.enabled == on;
        return false;
    };
    bool ok = error.isEmpty() && m.zones.size() == 38 && is ("KICK1", "Kick", 36, true) && is ("SNARE1 CENTER", "Snare", 38, true)
              && is ("TOM6 CENTER", "Tom 6", 40, true) && is ("CHINA1 EDGE", "China 1", 71, true) && is ("CHINA1 CHOKE", "China 1", 72, false)
              && is ("CRASH3 EDGE", "Crash 3", 57, true) && is ("HATS EDGE CLOSED", "Hi-Hat", 22, true)
              && is ("HATS BOW OPEN4", "Hi-Hat", 60, true) && is ("HATS EDGE OPEN4", "Hi-Hat", 60, true)
              && is ("HATS PEDAL CLOSED", "Hi-Hat", 44, true) && is ("RIDE2 BOW", "Ride 2", 51, true)
              && is ("SPLASH2 EDGE", "Splash 2", 69, true) && is ("KICK2", "Kick 2", 35, false);

    juce::String notMdl;
    emk::KitMap::fromMdlTone ("piece,zone,note", notMdl);
    ok = ok && notMdl.isNotEmpty();
    if (! ok)
        std::printf ("mdlToneMapReads failed (%s, %d zones)\n", error.toRawUTF8(), m.zones.size());
    return ok;
}

/** The built-in Kontakt library maps: Kontakt's note names (C3 = 60) and every label unique. */
bool kontaktLibrariesRead()
{
    const auto names = emk::KitMap::kontaktLibraries();
    bool ok = names.size() == 7;
    for (const auto& name : names)
    {
        const auto m = emk::KitMap::kontaktLibrary (name);
        juce::StringArray labels;
        for (const auto& z : m.zones)
        {
            ok = ok && z.note >= 0 && z.note <= 127 && ! labels.contains (z.label) && z.library.isNotEmpty();
            labels.add (z.label);
        }
        ok = ok && m.zones.size() > 20 && m.kitName == name;
    }
    const auto krimh = emk::KitMap::kontaktLibrary ("Krimh Drums");
    auto noteOf = [&] (const juce::String& label) { for (const auto& z : krimh.zones) if (z.label == label) return z.note; return -1; };
    ok = ok && noteOf ("KICK1") == 24 && noteOf ("KICK2") == 23 && noteOf ("HATS EDGE CLOSED") == 42
            && noteOf ("RIDE1 BOW") == 62 && noteOf ("HATS2 EDGE OPEN6") == 88 && noteOf ("CRASH1 EDGE") == 52
            && emk::KitMap::kontaktLibrary ("Odeholm Drums").zones[0].note == 36
            && emk::KitMap::kontaktLibrary ("Odeholm Drums").zones[4].note == 47;
    if (! ok)
        std::printf ("kontaktLibrariesRead failed\n");
    return ok;
}

/** A MODO DRUM kit, built as MODO DRUM stores it (a binary ValueTree after its own header). */
bool modoKitReads()
{
    auto slot = [] (const char* type, std::initializer_list<std::pair<const char*, int>> artics)
    {
        juce::ValueTree s (type);
        for (const auto& [name, note] : artics)
            s.appendChild (juce::ValueTree (name, { { "MIDINote", note } }), nullptr);
        return s;
    };
    auto bus = [] (const char* type, const char* element, bool on)
    {
        juce::ValueTree b (type, { { "isEnabled", on ? "1" : "0" } });
        b.appendChild (juce::ValueTree ("ELEMENT", { { "referencedElementId", element } }), nullptr);
        return b;
    };
    juce::ValueTree session ("SESSION_STATE"), project ("PROJECT", { { "presetName", "METAL" } }), midiMap ("MIDI_MAP");
    project.appendChild (bus ("Slot2Cymbal", "Crash16_Custom", true), nullptr);
    project.appendChild (bus ("Slot4Cymbal", "Splash10_Vintage", false), nullptr);
    project.appendChild (bus ("Slot6Ride", "Ride24_Custom", true), nullptr);
    project.appendChild (bus ("Slot8RightKick", "Kick_Metal", true), nullptr);
    project.appendChild (bus ("Slot14Snare", "Snare_Metal", true), nullptr);
    project.appendChild (bus ("Slot15HiHat", "HiHat_Custom", true), nullptr);
    project.appendChild (bus ("Slot19FloorTom0", "FloorTom0_Metal", true), nullptr);
    project.appendChild (bus ("Slot22Tom0", "Tom0_Metal", true), nullptr);
    project.appendChild (bus ("SlotCowbell", "Cowbell", true), nullptr);
    midiMap.appendChild (slot ("Slot2Cymbal", { { "Edge", 49 }, { "Catch", 66 } }), nullptr);
    midiMap.appendChild (slot ("Slot4Cymbal", { { "Edge", 55 } }), nullptr);
    midiMap.appendChild (slot ("Slot6Ride", { { "Edge", 51 }, { "Bell", 53 } }), nullptr);
    midiMap.appendChild (slot ("Slot8RightKick", { { "Beater", 36 }, { "BeaterBuried", 35 } }), nullptr);
    midiMap.appendChild (slot ("Slot14Snare", { { "SnareL", 38 }, { "SnareR", 62 }, { "SideStick", 37 }, { "RimShotL", 40 } }), nullptr);
    midiMap.appendChild (slot ("Slot15HiHat", { { "ClosedTip", 42 }, { "ClosedShank", 30 }, { "HalfOpenTip", 46 },
                                                { "OpenShank", 31 }, { "FootClosed", 44 }, { "FootOpen", 32 }, { "SuperTight", 29 } }), nullptr);
    midiMap.appendChild (slot ("Slot19FloorTom0", { { "TomL", 45 }, { "TomR", 69 } }), nullptr);
    midiMap.appendChild (slot ("Slot22Tom0", { { "TomL", 50 } }), nullptr);
    midiMap.appendChild (slot ("SlotCowbell", { { "Normal", 56 } }), nullptr);
    session.appendChild (project, nullptr);
    session.appendChild (midiMap, nullptr);
    juce::MemoryOutputStream state;
    state.write ("VstW\0\0\0\x08", 8);
    session.writeToStream (state);

    juce::String error;
    const auto map = emk::KitMap::fromModo (state.getMemoryBlock(), error);
    auto noteOf = [&map] (const juce::String& piece, const juce::String& label, bool on = true)
    {
        for (const auto& z : map.zones)
            if (z.piece == piece && z.label == label)
                return z.enabled == on ? z.note : -2;
        return -1;
    };
    juce::StringArray pieces;
    for (const auto& z : map.zones)
        pieces.addIfNotAlreadyThere (z.piece);
    bool ok = error.isEmpty() && map.kitName == "METAL" && emk::KitMap::isModoState (state.getMemoryBlock())
              && ! emk::KitMap::isModoState (juce::MemoryBlock ("PlugVersion 3", 13))
              && pieces.joinIntoString (",") == "Kick,Snare,Hi-Hat,Tom 1,Tom 2,Crash 1,Ride 1,Cowbell"
              && noteOf ("Kick", "KICK1") == 36 && noteOf ("Kick", "KICK1 BURIED", false) == 35
              && noteOf ("Snare", "SNARE1 CENTER") == 38 && noteOf ("Snare", "SNARE1 RIMSHOT") == 40
              && noteOf ("Snare", "SNARE1 SIDESTICK") == 37 && noteOf ("Snare", "SNARE1 CENTER R", false) == 62
              && noteOf ("Hi-Hat", "HATS BOW CLOSED") == 42 && noteOf ("Hi-Hat", "HATS EDGE CLOSED") == 30
              && noteOf ("Hi-Hat", "HATS BOW OPEN2") == 46 && noteOf ("Hi-Hat", "HATS EDGE OPEN4") == 31
              && noteOf ("Hi-Hat", "HATS PEDAL CLOSED") == 44 && noteOf ("Hi-Hat", "HATS FOOT SPLASH") == 32
              && noteOf ("Hi-Hat", "HATS SUPERTIGHT", false) == 29
              && noteOf ("Tom 1", "TOM1 CENTER") == 50 && noteOf ("Tom 2", "TOM2 CENTER") == 45
              && noteOf ("Crash 1", "CRASH1 EDGE") == 49 && noteOf ("Crash 1", "CRASH1 CHOKE", false) == 66
              && noteOf ("Ride 1", "RIDE1 BOW") == 51 && noteOf ("Ride 1", "RIDE1 BELL") == 53
              && noteOf ("Cowbell", "PERC COWBELL MAIN") == 56;
    for (const auto& z : map.zones)
        if (z.piece == "Crash 1")
            ok = ok && z.name == "Crash 16 Custom" && z.library == "MODO DRUM" && z.instrument == "MODO DRUM/Crash16_Custom";
    if (const auto real = juce::SystemStats::getEnvironmentVariable ("MODO_STATE", {}); real.isNotEmpty())
    {
        juce::MemoryBlock data;
        juce::File (real).loadFileAsData (data);
        juce::String realError;
        const auto realMap = emk::KitMap::fromModo (data, realError);
        std::cout << "real state: " << realMap.kitName << ", " << realMap.zones.size() << " zones " << realError << "\n";
        for (const auto& z : realMap.zones)
            std::cout << "  " << z.piece << " | " << z.name << " | " << z.label << " | " << z.note << " | " << (z.enabled ? "on" : "off") << " | " << z.pluginName << "\n";
    }
    juce::String notModo;
    emk::KitMap::fromModo (juce::MemoryBlock ("hello", 5), notModo);
    std::printf ("modo kit %s (%d zones)\n", ok && notModo.isNotEmpty() ? "ok" : "WRONG", map.zones.size());
    return ok && notModo.isNotEmpty();
}

/** Drum-like test sounds: a low thud, a short noisy crack, a long bright ring. */
juce::AudioBuffer<float> testHit (int kind, double rate, float gain, int seed)
{
    juce::Random random (seed);
    juce::AudioBuffer<float> b (1, (int) (0.5 * rate));
    double lowpass = 0.0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / rate;
        double x = 0.0;
        if (kind == 0) x = std::sin (juce::MathConstants<double>::twoPi * 60.0 * t) * std::exp (-t / 0.15);
        if (kind == 1) { lowpass += 0.3 * ((random.nextFloat() * 2.0 - 1.0) - lowpass); x = lowpass * std::exp (-t / 0.05); }
        if (kind == 2) x = (random.nextFloat() * 2.0 - 1.0) * std::exp (-t / 1.5) * (i % 2 == 0 ? 1.0 : -1.0);
        b.setSample (0, i, gain * (float) x);
    }
    return b;
}

/** Each test sound, heard at another rate and strength, is matched to its own note. */
bool soundPrintsMatch()
{
    std::map<int, emk::SoundPrint> prints;
    for (int kind = 0; kind < 3; ++kind)
    {
        const auto ref = testHit (kind, 44100.0, 0.9f, 1);
        prints[36 + kind] = emk::SoundPrint::of (ref.getReadPointer (0), ref.getNumSamples(), 44100.0);
    }
    bool ok = true;
    for (int kind = 0; kind < 3; ++kind)
    {
        const auto heard = testHit (kind, 48000.0, 0.3f, 7);
        ok = ok && emk::closestNote (prints, emk::SoundPrint::of (heard.getReadPointer (0), heard.getNumSamples(), 48000.0)) == 36 + kind;
    }
    std::printf ("sound prints %s\n", ok ? "ok" : "WRONG");
    return ok;
}

/** Plays a note from "MIDI input" and a click in the plugin's window through LiveHost. */
bool liveHostWorks()
{
    FakeDrums drums;
    FakeDevice device;
    LiveHost live;
    juce::Array<int> learned;
    live.onPluginNote = [&] (int note) { learned.add (note); };
    live.audioDeviceAboutToStart (&device);
    live.setProcessor (&drums);

    juce::AudioBuffer<float> out (2, 256);
    auto block = [&]
    {
        out.clear();
        live.audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, 256, {});
        return out.getMagnitude (0, 0, 256) + out.getMagnitude (1, 0, 256);
    };

    const float before = block();
    live.handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100)
                                                 .withTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001));
    juce::Thread::sleep (20);
    float fromInput = 0.0f;
    for (int i = 0; i < 4; ++i)
        fromInput = juce::jmax (fromInput, block());
    live.poll();
    const bool inputNotLearned = learned.isEmpty();   // pads are learned from the MIDI input itself

    drums.clickNote = 42;
    block();
    live.poll();
    // A click that only makes a sound is caught for learning by ear.
    int heard = 0;
    live.onHeardHit = [&] (const juce::AudioBuffer<float>& hit, double rate)
    {
        if (hit.getNumSamples() == (int) (LiveHost::captureSeconds * rate) && hit.getMagnitude (0, 0, 256) > 0.1f)
            ++heard;
    };
    live.setListening (true);
    for (int i = 0; i < 400; ++i)   // let the earlier hits die away first
        block();
    live.poll();
    const int heardBefore = heard;
    drums.clickSilently = true;
    for (int i = 0; i < 80; ++i)
        block();
    live.poll();

    live.setProcessor (nullptr);
    const float afterStop = block();

    const bool ok = before <= 0.0f && fromInput > 0.0f && inputNotLearned && learned == juce::Array<int> { 42 }
                    && afterStop <= 0.0f && heardBefore == 0 && heard == 1;
    std::printf ("live host %s (input level %.2f, plugin notes %d, clicks heard %d)\n", ok ? "ok" : "WRONG", fromInput,
                 learned.size(), heard);
    return ok;
}
} // namespace

// Save to Mimic: files land whole under their own names, unchanged ones are left alone, and
// nothing hidden is left behind.
bool mimicDriveSends (const juce::File& root)
{
    namespace D = emk::MimicDrive;
    const auto drive = root.getChildFile ("fake Mimic drive");
    drive.deleteRecursively();
    const bool notYet = ! D::isDrive (drive) && D::find (drive) != drive;
    drive.getChildFile ("Instruments").createDirectory();
    drive.getChildFile ("Kits").createDirectory();

    const auto src = root.getChildFile ("drive source");
    src.deleteRecursively();
    src.createDirectory();
    const auto a = src.getChildFile ("Kick.mci"), b = src.getChildFile ("Snare.mci");
    a.replaceWithText ("kick");
    juce::MemoryBlock big;
    big.setSize (3 << 20, true);
    b.replaceWithData (big.getData(), big.getSize());

    const auto folder = D::instrumentsFor (drive, "My Kit");
    const auto first = D::send ({ a, b }, folder);
    const auto again = D::send ({ a, b }, folder);
    static_cast<char*> (big.getData())[big.getSize() - 1] = 1;   // the last bytes hold a .mci's MD5
    b.replaceWithData (big.getData(), big.getSize());
    const auto changed = D::send ({ a, b }, folder);
    const auto kit = D::kitFileFor (drive, "My Kit");
    const auto kitSent = D::send ({ a }, kit.getParentDirectory(), { kit.getFileName() });

    const bool ok = notYet && D::isDrive (drive) && D::find (drive) == drive
                    && folder == drive.getChildFile ("Instruments/eMIMICmkr/My Kit")
                    && kit == drive.getChildFile ("Kits/[U] My Kit.kit")
                    && first.copied.size() == 2 && first.failed.isEmpty()
                    && again.copied.isEmpty() && again.unchanged.size() == 2
                    && changed.copied == juce::StringArray { "Snare.mci" } && changed.unchanged == juce::StringArray { "Kick.mci" }
                    && kitSent.copied.size() == 1 && kit.loadFileAsString() == "kick"
                    && folder.getChildFile ("Snare.mci").getSize() == (juce::int64) big.getSize()
                    && folder.findChildFiles (juce::File::findFiles, false, ".*").isEmpty();
    std::printf ("mimic drive %s (%s; again %s; changed %s)\n", ok ? "ok" : "WRONG", first.toString().toRawUTF8(),
                 again.toString().toRawUTF8(), changed.toString().toRawUTF8());
    return ok;
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: %s OUTPUT_FOLDER\n", argv[0]);
        return 2;
    }
    const juce::File root (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));

    FakeDrums plugin;
    auto map = emk::KitMap::rolandEDrum();
    map.kitName = "Test Kit";
    emk::BatchRecorder::Settings settings;
    settings.hitsPerZone = 8;
    settings.render.maxSeconds = 3.0;

    int enabled = 0;
    for (const auto& z : map.zones)
        enabled += z.enabled ? 1 : 0;

    int snare = -1;
    for (int i = 0; i < map.zones.size(); ++i)
        if (map.zones[i].label == "SNARE1 CENTER")
            snare = i;
    const auto picture = emk::WavToMci::thumbnail (94, 63);
    map.setPieceName (snare, "14\" Brass Snare");
    map.setPieceLibrary (snare, "My Library");
    map.setPieceImage (snare, picture);

    int calls = 0;
    const auto report = emk::BatchRecorder::record (plugin, map, settings, root, [&] (const auto&) { ++calls; return true; });
    std::printf ("%s\nprogress calls %d, CC4 messages %d\n", report.toRawUTF8(), calls, plugin.ccCount);

    // The name, library and image given to a piece end up in its Mimic instrument.
    const auto snareFolder = emk::BatchRecorder::fileFor (root, map.kitName, map.zones[snare], 1, 1)
                                 .getParentDirectory().getParentDirectory();
    const auto mimicDir = root.getChildFile ("mimic info test");
    const auto built = emk::WavToMci::run (snareFolder, mimicDir, {}, [] (const juce::String&) {}, [] (double) { return true; });
    bool infoOk = built.written.size() == 1 && built.written[0].endsWith ("14 Brass Snare.mci");
    if (infoOk)
    {
        const auto mci = emk::mci::readMci (juce::File (built.written[0]));
        infoOk = mci.getString ("INST0insnam") == "14\" Brass Snare" && mci.getString ("INST0libnam") == "My Library"
                 && mci.image == picture;
    }
    // Percussion: zones named in the label take those places, the rest fill in by label order.
    {
        emk::KitMap perc;
        perc.kitName = "Perc Kit";
        perc.zones.add ({ "Octobans", "PERC 2 HEAD", 31 });
        perc.zones.add ({ "Octobans", "PERC 1 HEAD", 30 });
        perc.zones.add ({ "Octobans", "PERC OCTOBAN4 ADD2", 33 });
        emk::BatchRecorder::record (plugin, perc, settings, root, [] (const auto&) { return true; });
        const auto made = emk::WavToMci::run (root.getChildFile ("Perc Kit"), root.getChildFile ("perc mimic"), {},
                                              [] (const juce::String&) {}, [] (double) { return true; });
        bool percOk = made.written.size() == 1;
        if (percOk)
        {
            const auto mci = emk::mci::readMci (juce::File (made.written[0]));
            percOk = mci.getString ("INST0instyp") == "Perc" && mci.getInt ("INST0numart") == 3
                     && mci.getString ("INST0artic0artn") == "Main" && mci.getString ("INST0artic2artn") == "Additional 2";
        }
        std::printf ("percussion %s (%s)\n", percOk ? "ok" : "WRONG", made.toString().toRawUTF8());
        infoOk = infoOk && percOk;
    }

    // Any picture becomes the Mimic's 94x63 PNG, whole and centred on black.
    juce::Image wide (juce::Image::ARGB, 400, 100, true);
    wide.clear (wide.getBounds(), juce::Colours::red);
    const auto small = emk::MimicImage::load (emk::MimicImage::png (wide));
    const bool imageOk = small.getWidth() == 94 && small.getHeight() == 63 && small.getPixelAt (47, 31).getRed() > 200
                         && small.getPixelAt (47, 2).getRed() < 30;
    infoOk = infoOk && imageOk;

    // A name read off a plugin-style picture: light letters on a dark panel.
    juce::Image plate (juce::Image::RGB, 260, 22, true);
    {
        juce::Graphics g (plate);
        g.fillAll (juce::Colour (0xff2b2d33));
        g.setColour (juce::Colour (0xffd8d8d8));
        g.setFont (juce::FontOptions (15.0f));
        g.drawText ("DW Timeless Timber Maple", plate.getBounds(), juce::Justification::centredLeft);
    }
    juce::String ocrError;
    const auto read = ScreenTools::readText (plate, ocrError);
    std::printf ("text read: \"%s\" %s\n", read.toRawUTF8(), ocrError.toRawUTF8());
    if (ocrError.isEmpty())
        infoOk = infoOk && read.contains ("Timeless Timber Maple");
    if (const auto shot = juce::SystemStats::getEnvironmentVariable ("OCR_IMAGE", {}); shot.isNotEmpty())
    {
        // OCR_BOXES="x,y,w,h;x,y,w,h": read each box of a screenshot, to try real plugin windows.
        const auto screenshot = juce::ImageFileFormat::loadFrom (juce::File (shot));
        for (const auto& b : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("OCR_BOXES", {}), ";", ""))
        {
            const auto v = juce::StringArray::fromTokens (b, ",", "");
            const juce::Rectangle<int> r (v[0].getIntValue(), v[1].getIntValue(), v[2].getIntValue(), v[3].getIntValue());
            juce::String e;
            std::printf ("box %s: \"%s\" %s\n", b.toRawUTF8(), ScreenTools::readText (screenshot.getClippedImage (r).createCopy(), e).toRawUTF8(),
                         e.toRawUTF8());
        }
    }
    using K = emk::KitMap;
    const bool fileNamesOk = K::nameFromFileName ("YamahaVintage.png") == "Yamaha Vintage"
                             && K::nameFromFileName ("5x14_DW_Timeless_Timber_Maple.png") == "5x14 DW Timeless Timber Maple"
                             && K::nameFromFileName ("DWTimelessTimberMaple.jpg") == "DW Timeless Timber Maple"
                             && K::nameFromFileName ("22in K Custom Ride.png") == "22in K Custom Ride"
                             && K::nameFromFileName ("Screenshot_20261008.png").isEmpty();
    std::printf ("names from files %s (%s)\n", fileNamesOk ? "ok" : "WRONG", K::nameFromFileName ("DWTimelessTimberMaple.jpg").toRawUTF8());
    infoOk = infoOk && fileNamesOk;
    std::printf ("piece info %s, picture %s\n", infoOk ? "ok" : "WRONG", imageOk ? "ok" : "WRONG");

    // Only notes 20 to 70 make a sound.
    const auto sounding = emk::BatchRecorder::findSoundingNotes (plugin, settings.render, [] (int) { return true; });
    std::printf ("sounding notes %d (%d to %d)\n", sounding.size(), sounding.getFirst(), sounding.getLast());

    // Maps survive a trip through a .csv file.
    juce::String csvError;
    const auto reread = emk::KitMap::fromCsv (map.toCsv(), csvError);
    const bool csvOk = csvError.isEmpty() && reread.toCsv() == map.toCsv();
    juce::String badError;
    emk::KitMap::fromCsv ("Kick,KICK1,abc", badError);

    // Hits per zone that fit the Mimic's wave-cell limits: the Instrument Editor's, or the stock sounds'.
    auto hitsOf = [&map] (const juce::String& label, bool stock)
    {
        for (int i = 0; i < map.zones.size(); ++i)
            if (map.zones[i].label == label)
                return map.hitsFor (i, 127, true, stock);
        return -1;
    };
    const bool limitsOk = hitsOf ("KICK1", true) == 48 && hitsOf ("SNARE1 CENTER", true) == 46
                          && hitsOf ("TOM1 RIMSHOT", true) == 35 && hitsOf ("CRASH1 EDGE", true) == 31
                          && hitsOf ("RIDE1 BELL", true) == 37 && hitsOf ("HATS BOW OPEN2", true) == 32
                          && hitsOf ("KICK1", false) == 64 && hitsOf ("SNARE1 CENTER", false) == 100
                          && hitsOf ("TOM1 RIMSHOT", false) == 100 && hitsOf ("CRASH1 EDGE", false) == 99
                          && hitsOf ("RIDE1 BELL", false) == 99 && hitsOf ("HATS BOW OPEN2", false) == 32;
    std::printf ("limits %s\n", limitsOk ? "ok" : "WRONG");

    // A count set by hand: the snare's other ticked zones share what's left of its 140 (stock limits).
    auto chosen = map;
    int sidestick = -1;
    for (int i = 0; i < chosen.zones.size(); ++i)
        if (chosen.zones[i].label == "SNARE1 SIDESTICK")
            sidestick = i;
    const int set = chosen.setHits (sidestick, 30, true, true);
    const int tooMany = emk::KitMap (chosen).setHits (sidestick, 1000, true, true);
    auto hitsIn = [&chosen] (const juce::String& label, int most)
    {
        for (int i = 0; i < chosen.zones.size(); ++i)
            if (chosen.zones[i].label == label)
                return chosen.hitsFor (i, most, true, true);
        return -1;
    };
    juce::String err;
    const bool setOk = set == 30 && hitsIn ("SNARE1 SIDESTICK", 127) == 30 && hitsIn ("SNARE1 CENTER", 200) == 55
                       && hitsIn ("SNARE1 CENTER", 40) == 40 && tooMany == 138
                       && emk::KitMap::fromCsv (chosen.toCsv(), err).toCsv() == chosen.toCsv()
                       && emk::KitMap::fromValueTree (chosen.toValueTree()).zones[sidestick].hits == 30;
    std::printf ("chosen hits %s (sidestick %d, center %d, at most %d)\n", setOk ? "ok" : "WRONG", set,
                 hitsIn ("SNARE1 CENTER", 200), tooMany);

    // Note names from plugins.
    const auto g1 = emk::KitMap::guessFromName ("Ride 1 Bell"), g2 = emk::KitMap::guessFromName ("Snare Rimshot"),
               g3 = emk::KitMap::guessFromName ("Hats Open 2 Edge"), g4 = emk::KitMap::guessFromName ("Tom 3 Rim");
    const bool namesOk = g1.second == "RIDE1 BELL" && g2.second == "SNARE1 RIMSHOT" && g3.second == "HATS EDGE OPEN2"
                         && g4.second == "TOM3 RIMSHOT" && emk::KitMap::guessFromName ("Tambourine").first.isEmpty();
    std::printf ("names %s (%s, %s, %s, %s)\n", namesOk ? "ok" : "WRONG", g1.second.toRawUTF8(), g2.second.toRawUTF8(),
                 g3.second.toRawUTF8(), g4.second.toRawUTF8());

    // Velocity spread and names are what wav2mci depends on.
    const auto v = emk::BatchRecorder::velocities (5, 1, 127);
    const bool ok = v == juce::Array<int> { 127, 96, 64, 33, 1 }
                    && emk::BatchRecorder::safeName ("A - B/C") == "A BC"
                    && calls == enabled * settings.hitsPerZone
                    && plugin.ccCount > 0 && plugin.ccCount <= 11
                    && sounding.size() == 51 && sounding.getFirst() == 20 && sounding.getLast() == 70
                    && csvOk && badError.isNotEmpty() && limitsOk && namesOk && setOk && liveHostWorks() && soundPrintsMatch() && sd3KitReads() && bfd3KitReads() && bfd3MapsEveryDrum() && bfd3CustomCrashIsNoTom() && bfd3HatBellReads() && bfd3MapsHatBell() && bfd3HatBellStepsRead() && bfd3HatBellStepsUnlisted() && modoKitReads() && ugritoneKitReads() && mlDrumsKitReads() && soundworksKitReads() && addictiveKitReads() && mdlToneMapReads() && kontaktLibrariesRead() && mimicDriveSends (root) && separateMicsRecord (root) && resumeKeepsWhatWasRecorded (root) && pieceDefaultsRecord (root) && recordedWavsRemoved (root) && hatOpeningsChange() && hatPadBuilds (root) && borrowedZoneMatches (root) && queueKeepsKits (root) && infoOk;
    std::printf ("velocities %s, name \"%s\"\n%s\n", juce::String (v[1]).toRawUTF8(),
                 emk::BatchRecorder::safeName ("A - B/C").toRawUTF8(), ok ? "OK" : "FAILED");
    return ok ? 0 : 1;
}

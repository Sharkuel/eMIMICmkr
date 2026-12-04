// Checks of the C++ .mci writer and WAV converter, and the converter's command line.
//
//   eMIMICmkr_mci_tests                      run the self-checks
//   eMIMICmkr_mci_tests --convert INPUT [INPUT...] [--out DIR] [--name NAME] [--no-choke] [--hat-as-ride] [--stock-limits]
//                                            convert a folder or .zip of rendered WAVs, or
//                                            several folders read as one
//   eMIMICmkr_mci_tests --rewrite IN OUT     read a .mci and write it back (reader/writer check)
//   eMIMICmkr_mci_tests --rewrite-kit IN OUT read a .kit and write it back
//   eMIMICmkr_mci_tests --kit TEMPLATE OUT MCI...
//                                            build a kit preset from instruments
//
// tests/test_cpp_converter.py compares --convert with tools/mci/wav2mci.py.
#include "../../Source/Core/MciPlayer.h"
#include "../../Source/Core/InstrumentEdit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "../../Source/Core/MimicKit.h"
#include "../../Source/Core/WavToMci.h"
#include "../../Source/Core/LibraryRename.h"
#include <cstdio>
#include <random>

namespace
{
using namespace emk;

int failures = 0;

void check (bool ok, const char* what)
{
    if (! ok)
    {
        ++failures;
        std::printf ("FAILED: %s\n", what);
    }
}

void checkCodec()
{
    std::mt19937 rng (7);
    std::uniform_int_distribution<int> full (-(1 << 23), (1 << 23) - 1), small (-300, 300);
    for (size_t length : { 0u, 1u, 2u, 3u, 1016u, 1017u, 8129u, 50000u })
    {
        mci::Samples x (length);
        for (size_t i = 0; i < length; ++i)
            x[i] = (i / 997) % 2 == 0 ? full (rng) : small (rng) * 256;   // wide and narrow stretches
        juce::MemoryOutputStream out;
        const auto frames = mci::encodeBlocks (x, out);
        check (out.getDataSize() == frames.size() * (size_t) mci::blockSize, "blocks are 1024 bytes");
        check (mci::decodeBlocks (out.getData(), out.getDataSize()) == x, "codec round trip");
    }
    const mci::Samples extremes { (1 << 23) - 1, -(1 << 23), (1 << 23) - 1, 0, -(1 << 23) };
    juce::MemoryOutputStream out;
    mci::encodeBlocks (extremes, out);
    check (mci::decodeBlocks (out.getData(), out.getDataSize()) == extremes, "codec handles full-scale jumps");

    check (mci::headLayout ({}).desc == mci::headPad, "empty head");
    const auto layout = mci::headLayout (std::vector<int> (100, 1000));
    check (layout.nobu == 32 && layout.desc == 63 + 32000 + 1, "head layout");
}

void checkBuilders()
{
    using Shares = WavToMci::Shares;
    check (WavToMci::shareCells (199, { { "edge", 127 }, { "bow", 127 } }) == Shares { { "edge", 100 }, { "bow", 99 } },
           "shareCells splits evenly");
    check (WavToMci::shareCells (300, { { "center", 200 }, { "rimshot", 200 }, { "sidestick", 40 } })
               == Shares { { "sidestick", 40 }, { "center", 130 }, { "rimshot", 130 } },
           "shareCells hands spare cells on");

    WavToMci::Hits hits;
    for (int v = 1; v <= 100; ++v)
        hits.push_back ({ v, {}, {} });
    const auto layers = WavToMci::splitLayers (hits);
    check (layers.size() == 20 && layers[0].size() == 5, "splitLayers");
    const auto vel = WavToMci::minVelocities (layers);
    check (vel[0] == 0 && vel[1] == 6 && vel[2] == 11, "minVelocities");

    auto hitsOf = [] (int n)
    {
        WavToMci::Hits h;
        for (int i = 0; i < n; ++i)
            h.push_back ({ 1 + i * 126 / std::max (1, n - 1), {}, {} });
        return h;
    };
    auto sizes = [] (const std::vector<WavToMci::Hits>& split)
    {
        std::vector<size_t> out;
        for (const auto& l : split)
            out.push_back (l.size());
        return out;
    };
    check (WavToMci::roundRobins ("kick", "kick") == 4 && WavToMci::roundRobins ("snare", "rimshot") == 6
               && WavToMci::roundRobins ("tom", "center") == 5 && WavToMci::roundRobins ("snare", "sidestick") == 4
               && WavToMci::roundRobins ("cymbal", "edge") == 4,
           "roundRobins");
    check (sizes (WavToMci::roundRobinLayers (hitsOf (64), 4)) == std::vector<size_t> (16, 4), "64 kick hits: 16 layers of 4");
    check (WavToMci::roundRobinLayers (hitsOf (100), 6).size() == 17, "100 snare hits: 17 layers");
    check (sizes (WavToMci::roundRobinLayers (hitsOf (300), 4)) == std::vector<size_t> (20, 6), "300 cymbal hits: 20 layers of 6");
    check (sizes (WavToMci::roundRobinLayers (hitsOf (3), 4)) == std::vector<size_t> { 3 }, "3 sidesticks: 1 layer");

    check (WavToMci::pickOpenness ({ "tight", "closed2", "open1", "open2", "open3", "open4", "open5", "open6" })
               == juce::StringArray { "closed2", "open2", "open3", "open4", "open6" },
           "pickOpenness spreads closed to open");
    check (WavToMci::pickOpenness ({ "closed", "open1" }) == juce::StringArray { "closed", "open1", "open1", "open1", "open1" },
           "pickOpenness repeats the most open");
    check (WavToMci::pickOpenness ({ "closed", "open1", "open2" }, 5, true) == juce::StringArray { "closed", "closed", "open1", "open2", "open2" }
           && WavToMci::pickOpenness ({ "closed", "open1" }, 5, true) == juce::StringArray { "closed", "closed", "closed", "open1", "open1" },
           "pickOpenness spreads fewer openings over the five steps");
    check (WavToMci::classify ("RIDE1 BELL") == std::pair<juce::String, juce::String> ("cymbal", "bell"), "classify ride bell");
    check (WavToMci::classify ("HATS BOW OPEN3") == std::pair<juce::String, juce::String> ("hat", "bow:open3"), "classify hat");
    check (WavToMci::classify ("HATS FOOT SPLASH").second == "footsplash", "classify foot splash");
    check (WavToMci::classify ("TOM2 RIM").second == "rimshot", "classify tom rim");
    check (WavToMci::classify ("SNARE1 RIMSHOT SHALLOW").second == "rimshotside"
           && WavToMci::classify ("SNARE1 RIMSHOT SIDE").second == "rimshotside"
           && WavToMci::classify ("TOM1 RIMSHOT SHALLOW").second == "rimshot", "classify shallow rimshots");

    check (mci::velocityThresholds ({ 1.0, 4.0, 16.0 }) == std::vector<int> { 0, 64, 127 }, "velocityThresholds");

    // A loud 30 ms click on top of a quieter ring: the choke keeps 3 s of the ring only.
    const int rate = 44100;
    std::vector<double> hit ((size_t) rate * 5);
    for (size_t i = 0; i < hit.size(); ++i)
        hit[i] = ((double) i < rate * 0.03 ? 1.0 : 0.2) * std::sin ((double) i / 3.0);
    const auto choke = mci::makeChoke (hit, rate);
    double loudest = 0.0;
    for (auto v : choke)
        loudest = std::max (loudest, std::abs (v));
    check (choke.size() == (size_t) (3 * rate) && loudest <= 0.2 + 1e-9 && std::abs (choke.front()) < 1e-12
               && std::abs (choke.back()) < 1e-3,
           "makeChoke keeps only the ring");
}

void checkContainer()
{
    mci::Samples s (5000);
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = (int) (std::sin ((double) i / 9.0) * 3000.0) * 256;
    auto arts = mci::cymbalArticulations ({ { s, s }, { s } }, { { s } }, { { s } });
    const auto f = mci::buildInstrument ("Test Crash", "Cymbal", arts, WavToMci::thumbnail(), {}, "Cymbal");
    const auto bytes = mci::writeMci (f);
    const auto again = mci::readMci (bytes.getData(), bytes.getSize());
    check (mci::writeMci (again) == bytes, "container round trip");
    check (again.getString ("INST0artic2artn") == "Choke Ring" && again.getInt ("INST0pool0psz") == 5, "metadata read back");
    // Cymbals are stored as two identical channels, so they play centred on the overhead mic,
    // turned up so the loudest sample peaks at -1 dBFS.
    int peak = 0;
    for (auto v : s)
        peak = std::max (peak, std::abs (v));
    mci::Samples stereo;
    for (auto v : s)
        stereo.insert (stereo.end(), 2, (int) std::floor ((double) v * mci::targetPeak / peak));
    for (int i = 0; i < again.getInt ("INST0pool0psz"); ++i)
        check (mci::sample (again, i) == stereo, "audio read back");
    check (again.getInts ("INST0pool0nchn") == std::vector<int> (5, 2) && again.getInt ("INST0micinf0isst") == 1
               && again.getInts ("INST0pool0fcnt")[0] == (int) stereo.size()
               && again.getInt ("INST0pool0rmsenv0rmsl") == 4,   // per frame, not per value
           "cymbal written in stereo");

    // Silence never packs into blocks narrower than Pearl's 4 bits, and a hit past full scale
    // turns the whole instrument down to -1 dBFS instead of clipping.
    mci::Samples loud (20000, 0);
    loud[10] = 3 * mci::fullScale;
    loud[11] = -mci::fullScale;
    mci::Articulation kick;
    kick.name = "Kick";
    kick.zoneType = 36;
    kick.layers = { { loud }, { s } };
    const auto k = mci::buildInstrument ("Test Kick", "Kick", { kick }, WavToMci::thumbnail());
    const auto* blob = static_cast<const juce::uint8*> (k.data.getData());
    bool narrow = false;
    for (size_t off = 0; off < k.data.getSize(); off += (size_t) mci::blockSize)
        narrow = narrow || blob[off] < mci::minBlockBits;
    const auto quieter = mci::sample (k, 0);
    check (! narrow && quieter[10] == mci::targetPeak && quieter[11] == -mci::targetPeak / 3   // exact: targetPeak divides by 3
               && mci::sample (k, 1)[1] == (int) std::floor ((double) s[1] * mci::targetPeak / (3.0 * mci::fullScale))
               && k.getInts ("INST0pool0nchn") == std::vector<int> { 1, 1 },
           "minimum block width and full-scale fit");

    juce::TemporaryFile temp (".mci");
    check (mci::writeMciFile (f, temp.getFile()).wasOk(), "writeMciFile");
    juce::MemoryBlock onDisk;
    temp.getFile().loadFileAsData (onDisk);
    check (onDisk == bytes, "writeMciFile writes what writeMci returns");

    auto broken = bytes;
    static_cast<char*> (broken.getData())[100] ^= 1;
    bool threw = false;
    try
    {
        mci::readMci (broken.getData(), broken.getSize());
    }
    catch (const mci::Error&)
    {
        threw = true;
    }
    check (threw, "a damaged file fails its MD5 check");
}

/** A made-up kit in the Mimic's layout: Kick and Kick Layer loaded, everything else empty. */
mci::MciFile templateKit()
{
    using mci::Value;
    const juce::StringArray slots { "Kick", "Kick Layer", "Snare", "Snare Layer", "Hi-Hat", "Ride 1", "Ride 2",
                                    "Tom 1", "Tom 2", "Tom 3", "Tom 4", "Crash 1", "Crash 2", "Aux 1", "Aux 2",
                                    "Aux 3", "Aux 4", "Aux 5", "Xtra 1", "Xtra 2", "Xtra 3", "Xtra 4", "Xtra 5",
                                    "Xtra 6", "Xtra 7", "Xtra 8" };
    mci::MciFile kit;
    kit.set ("KitVol", Value::ofFloat (1.0));
    kit.set ("TPADKICKKICKfprn", Value::ofString ("R-KD-120"));
    kit.set ("CMEKickscb", Value::ofFloat (0.7));   // the Kicks bus, not the Kick slot
    kit.set ("CMEKicksvr", Value::ofFloat (1.0));
    for (int n = 0; n < slots.size(); ++n)
    {
        const auto P = "insstCS" + slots[n].toStdString();
        const bool full = n < 2;
        kit.set (P + "isltn", Value::ofInt (n));
        kit.set (P + "itp", Value::ofString (full ? "Kick" : "Wave"));
        kit.set (P + "artc", Value::ofInt (1));
        kit.set (P + "artn0", Value::ofString ("Center"));
        kit.set (P + "azt", Value::ofInts ({ 1 }));
        kit.set (P + "enb", Value::ofU8 (slots[n] == "Ride 2" ? 0 : 1));
        kit.set (P + "isld", Value::ofU8 (full ? 1 : 0));
        kit.set (P + "lsin", Value::ofString (full ? "Factory Kick" : ""));
        kit.set (P + "lsln", Value::ofString (full ? "SSD 5" : ""));
        kit.set (P + "nm", Value::ofString (slots[n]));
        kit.set (P + "tnm", Value::ofString (full ? slots[n] : ""));
        kit.set (P + "mdir", Value::ofInt (16));
        if (! full)
            continue;
        const auto C = "CME" + slots[n].toStdString();
        kit.set (C + "cv", Value::ofFloat (1.0));
        kit.set (C + "nm", Value::ofInt (2));
        kit.set (C + "cmp0en", Value::ofU8 (1));
        kit.set (C + "eq0e5v1en", Value::ofU8 (1));
        for (int m = 0; m < 2; ++m)
        {
            const auto M = C + "mi" + std::to_string (m);
            kit.set (M + "micn", Value::ofString (m == 0 ? "Kick In" : "OH"));
            kit.set (M + "micp", Value::ofFloat (m == 0 ? 0.5 : 0.2));
            kit.set (M + "micv", Value::ofFloat (m == 0 ? 0.8 : 0.4));
        }
    }
    return kit;
}

void checkKits()
{
    const auto bytes = mci::writeKit (templateKit());
    const auto read = mci::readSettings (bytes.getData(), bytes.getSize());
    check (mci::writeKit (read) == bytes && read.meta.size() == templateKit().meta.size(), "kit round trip");
    check (MimicKit::slotsOf (read).size() == 26 && MimicKit::slotsOf (read)[4] == "Hi-Hat", "kit slots in order");

    juce::TemporaryFile dir;
    dir.getFile().createDirectory();
    mci::Samples s (3000, 1 << 16);
    const auto image = WavToMci::thumbnail();
    juce::Array<juce::File> files;
    auto add = [&] (const juce::String& name, const juce::String& type, std::vector<mci::Articulation> arts)
    {
        const auto file = dir.getFile().getChildFile (name + ".mci");
        check (mci::writeMciFile (mci::buildInstrument (name, type, arts, image), file).wasOk(), "write instrument");
        files.add (file);
    };
    const mci::Layers one { { s } };
    const auto drum = [&] { mci::Articulation a; a.name = "Center"; a.zoneType = 1; a.layers = one; return std::vector<mci::Articulation> { a }; };
    add ("22 Kick", "Kick", drum());
    add ("14 Snare", "Snare", drum());
    add ("12 Tom", "Tom", drum());
    add ("10 Tom", "Tom", drum());
    add ("16 Floor Tom", "Tom", drum());
    add ("20 Ride", "Ride", mci::rideArticulations (one, one, one));
    add ("16 Crash 3-zone", "Ride", mci::rideArticulations (one, one, one));
    add ("18 Crash", "Cymbal", mci::cymbalArticulations (one, one));
    add ("10 Splash", "Cymbal", mci::cymbalArticulations (one, one));

    const auto templateFile = dir.getFile().getChildFile ("template.kit");
    check (mci::writeKitFile (templateKit(), templateFile).wasOk(), "write template");
    const auto out = MimicKit::kitFile (dir.getFile(), "My Kit");
    check (out.getFileName() == "[U] My Kit.kit" && out.getParentDirectory().getFileName() == "My Kit.mdp", "kit file name");
    const auto report = MimicKit::buildFile (files, templateFile, out);
    const auto kit = mci::readSettings (out);

    auto in = [&] (const char* slot) { return kit.getString (std::string ("insstCS") + slot + "lsin"); };
    check (in ("Kick") == "22 Kick" && in ("Snare") == "14 Snare" && in ("Ride 1") == "20 Ride", "kick, snare, ride");
    check (in ("Tom 1") == "10 Tom" && in ("Tom 2") == "12 Tom" && in ("Tom 3") == "16 Floor Tom" && in ("Tom 4").isEmpty(),
           "toms smallest first");
    check (in ("Crash 1") == "16 Crash 3-zone" && in ("Crash 2") == "18 Crash" && in ("Aux 1") == "10 Splash", "cymbals");
    check (kit.getString ("insstCSCrash 1itp") == "Ride" && kit.getInt ("insstCSCrash 1artc") == 4
           && kit.getInts ("insstCSCrash 1azt") == std::vector<int> { 40, 42, 43, 41 }, "3-zone crash slot");
    check (kit.getString ("insstCSTom 1artn2") == "Rim Shot" && kit.getInt ("insstCSTom 1isld") == 1, "tom slot");
    check (in ("Kick Layer").isEmpty() && kit.getInt ("insstCSKick Layerisld") == 0 && kit.find ("CMEKick Layercv") == nullptr,
           "unused slot emptied");
    check (kit.getInt ("insstCSRide 2enb") == 0 && in ("Ride 2").isEmpty(), "disabled slot left alone");
    check (report.placed.size() == 9 && report.leftOut.isEmpty() && report.notes.isEmpty(), "report");

    // The memory meter: every placed instrument's RAM heads, found by name and library.
    juce::int64 heads = 0;
    int cells = 0;
    for (const auto& f : files)
    {
        const auto settings = mci::readSettings (f);
        for (auto d : settings.getInts ("INST0pool0desc"))
            heads += (juce::int64) d * 4;
        cells += settings.getInt ("INST0pool0psz");
    }
    const auto near = MimicKit::kitLoad (kit, MimicKit::instrumentsNear (out));
    check (report.load.bytes == heads && report.load.cells == cells && report.load.instruments == 9
           && report.load.unknown.isEmpty() && report.load.level() == MimicKit::Load::Level::fine, "kit memory");
    check (near.bytes == heads && near.instruments == 9, "kit memory from the files beside the kit");
    const auto none = MimicKit::kitLoad (kit, {});
    check (none.bytes == 0 && none.unknown.size() == 9 && none.describe().contains ("Not counted"), "kit memory, files missing");
    MimicKit::Load big;
    big.bytes = (juce::int64) (180.0 * 1024 * 1024);
    MimicKit::Load huge;
    huge.bytes = (juce::int64) (300.0 * 1024 * 1024);
    check (big.level() == MimicKit::Load::Level::big && huge.level() == MimicKit::Load::Level::tooBig
           && huge.describe().contains ("may glitch"), "kit memory levels");

    check (kit.getInt ("CMEKicknm") == 1 && kit.find ("CMEKickmi1micv") == nullptr
           && kit.getString ("CMEKickmi0micn") == "Kick", "kick channel has the instrument's one mic");
    check (juce::exactlyEqual (kit.getFloat ("CMEKickmi0micp"), 0.5f) && juce::exactlyEqual (kit.getFloat ("CMEKickmi0micv"), 0.8f), "kick mic centred at the template level");
    check (kit.getInt ("CMEKickcmp0en") == 1, "kick channel keeps its compressor");
    check (juce::exactlyEqual (kit.getFloat ("CMETom 1cv"), 1.0f) && kit.getInt ("CMETom 1cmp0en") == 0 && kit.getInt ("CMETom 1eq0e5v1en") == 0,
           "new channel copied, EQ and compressor off");
    check (kit.find ("CMEKickscb") != nullptr && kit.find ("CMEKicksvr") != nullptr
           && kit.getString ("TPADKICKKICKfprn") == "R-KD-120", "buses and pads kept");

    // The kit editor: slots, replacing and emptying one, mics, volume and tune.
    auto edited = kit;
    const auto slots = MimicKit::slotList (edited);
    check (slots.size() == 26 && slots[0].name == "Kick" && slots[0].loaded && slots[0].instrument == "22 Kick"
           && ! slots[1].loaded && ! slots[6].enabled, "slot list");
    auto mics = MimicKit::mics (edited, "Kick");
    check (mics.size() == 1 && mics[0].name == "Kick", "kick mics");
    mics[0].pan = 0.25f;
    mics[0].level = 0.6f;
    mics[0].muted = true;
    MimicKit::setMic (edited, "Kick", 0, mics[0]);
    MimicKit::setChannelValue (edited, "Kick", "tn", 0.7f);
    MimicKit::setChannelValue (edited, "Kick Layer", "tn", 0.7f);   // empty: ignored
    check (juce::exactlyEqual (MimicKit::mics (edited, "Kick")[0].pan, 0.25f) && MimicKit::mics (edited, "Kick")[0].muted
           && juce::exactlyEqual (MimicKit::channelValue (edited, "Kick", "tn", 0.5f), 0.7f)
           && edited.find ("CMEKick Layertn") == nullptr, "mic and channel edits");

    const auto other = MimicKit::readInstrument (files[0]);   // "22 Kick" again, into the empty Kick Layer
    MimicKit::place (edited, "Kick Layer", other);
    check (MimicKit::slotList (edited)[1].instrument == "22 Kick" && edited.getInt ("CMEKick Layercmp0en") == 0
           && edited.getInt ("CMEKick Layernm") == 1, "place in an empty slot borrows a channel");
    MimicKit::place (edited, "Kick", other);   // replacing keeps the slot's own channel and pan
    check (juce::exactlyEqual (MimicKit::mics (edited, "Kick")[0].pan, 0.25f) && edited.getInt ("CMEKickcmp0en") == 1
           && juce::exactlyEqual (MimicKit::channelValue (edited, "Kick", "tn", 0.5f), 0.7f), "replace keeps the channel");
    check (MimicKit::centreAll (edited) == 1 && juce::exactlyEqual (MimicKit::mics (edited, "Kick")[0].pan, 0.5f), "centre all");
    MimicKit::empty (edited, "Kick Layer");
    check (! MimicKit::slotList (edited)[1].loaded && edited.find ("CMEKick Layercv") == nullptr, "empty a slot");
    juce::String why;
    check (! MimicKit::canTake ("Snare", MimicKit::readInstrument (files[1]), why) == false
           && ! MimicKit::canTake ("Hi-Hat", MimicKit::readInstrument (files[1]), why) && why.isNotEmpty(), "hi-hat slot");
    const auto blank = MimicKit::emptied (kit);
    check (MimicKit::slotList (blank)[0].loaded == false && blank.getString ("TPADKICKKICKfprn") == "R-KD-120", "new kit from template");
    check (MimicKit::kitName (out) == "My Kit" && MimicKit::kitFolderOf (out) == dir.getFile(), "kit name and folder");
}

/** A mono 16-bit 44.1 kHz WAV of a decaying tone, `seconds` long. */
void writeTone (const juce::File& f, double seconds, double amp)
{
    const int n = (int) (seconds * 44100);
    juce::MemoryOutputStream out;
    auto u32 = [&] (juce::uint32 v) { out.writeInt ((int) v); };
    auto u16 = [&] (int v) { out.writeShort ((short) v); };
    out.write ("RIFF", 4); u32 ((juce::uint32) (36 + n * 2)); out.write ("WAVE", 4);
    out.write ("fmt ", 4); u32 (16); u16 (1); u16 (1); u32 (44100); u32 (44100 * 2); u16 (2); u16 (16);
    out.write ("data", 4); u32 ((juce::uint32) (n * 2));
    for (int i = 0; i < n; ++i)
        u16 ((int) std::lround (amp * 30000.0 * std::sin (i / 7.0) * std::exp (-i / 88200.0)));
    f.getParentDirectory().createDirectory();
    f.replaceWithData (out.getData(), out.getDataSize());
}

/** The cell editor: an instrument opened and saved unchanged is the same file; zones and cells
    from another instrument or a WAV go in, cells come out, a zone turns down. */
void checkInstrumentEdit()
{
    auto hit = [] (int length, int level)
    {
        mci::Samples s ((size_t) length);
        for (size_t i = 0; i < s.size(); ++i)
            s[i] = (int) (level * std::exp (-(double) i / 2000.0) * (i % 2 == 0 ? 1 : -1));
        return s;
    };
    auto art = [&] (const char* name, int type, int level)
    {
        mci::Articulation a;
        a.name = name;
        a.zoneType = type;
        a.layers = { { hit (4000, level / 4), hit (4100, level / 4) }, { hit (5000, level) } };
        return a;
    };
    const auto foundry = mci::buildInstrument ("Foundry Snare", "Snare",
        { art ("Snare Center", 1, 1 << 20), art ("Snare Rimshot", 3, 1 << 21) }, WavToMci::thumbnail(), "Library A");
    const auto other = mci::buildInstrument ("Other Snare", "Snare",
        { art ("Snare Center", 1, 1 << 19), art ("Snare Sidestick", 4, 1 << 18) }, WavToMci::thumbnail(), "Library B");

    InstrumentEdit edit (mci::readMci (mci::writeMci (foundry).getData(), mci::writeMci (foundry).getSize()));
    check (edit.zones.size() == 2 && edit.zones[1].name() == "Snare Rimshot" && edit.zones[1].layers.size() == 2
           && edit.zones[1].layers[0].cells.size() == 2 && edit.zones[1].zoneType == 3 && edit.cellCount() == 6,
           "edit: zones, layers and cells read");
    check (mci::writeMci (edit.save()) == mci::writeMci (foundry), "edit: saved unchanged, the same file");
    {
        auto pictured = edit;
        const juce::MemoryBlock png ("\x89PNG\r\n\x1a\nfake picture", 20);
        pictured.setPicture (png);
        const auto back = mci::writeMci (pictured.save());
        check (mci::readMci (back.getData(), back.getSize()).image == png, "edit: a new picture is saved");
    }

    const InstrumentEdit from (other);
    const auto added = edit.copyZone (from, 1);
    check (edit.zones.size() == 3 && edit.zones[2].name() == "Snare Sidestick" && edit.zones[2].zoneType == 4
           && edit.zones[2].artid() == 2 && added.contains ("Added"), "edit: a zone from another instrument is added");
    const auto replaced = edit.copyZone (from, 0);
    check (edit.zones.size() == 3 && edit.zones[0].artid() == 0 && replaced.startsWith ("Replaced Snare Center"),
           "edit: a zone the same pad zone plays is replaced");
    edit.copyCell (from, 1, 1, 0, 1, 0);
    check (edit.zones[1].layers[0].cells.size() == 3, "edit: a cell is added to a layer");
    edit.removeCell (1, 1, 0);
    check (edit.zones[1].layers.size() == 1, "edit: a layer left empty goes");
    const int secondFrom = edit.zones[0].layers[1].minVelocity();
    edit.removeCell (0, 0, 0);
    edit.removeCell (0, 0, 0);
    check (secondFrom > 1 && edit.zones[0].layers.size() == 1 && edit.zones[0].layers[0].minVelocity() == 1,
           "edit: the lowest layer left starts at velocity 1");

    juce::TemporaryFile wavFile (".wav");
    {
        juce::AudioBuffer<float> b (1, 3000);
        for (int i = 0; i < 3000; ++i)
            b.setSample (0, i, 0.5f * std::exp (-(float) i / 500.0f));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (wavFile.getFile().createOutputStream());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (1).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    edit.addWav (wavFile.getFile(), 2, 0);
    check (edit.zones[2].layers[0].cells.size() == 3 && edit.zones[2].layers[0].cells[2].samples.size() == 3000,
           "edit: a WAV is added as a round robin");

    const auto peakBefore = *std::max_element (edit.zones[0].layers[0].cells[0].samples.begin(), edit.zones[0].layers[0].cells[0].samples.end());
    edit.zones[0].gain = -6.0206;
    const auto turned = mci::readMci (mci::writeMci (edit.save()).getData(), mci::writeMci (edit.save()).getSize());
    const InstrumentEdit turnedEdit (turned);
    const auto& turnedCell = turnedEdit.zones[0].layers[0].cells[0].samples;
    const auto peakAfter = *std::max_element (turnedCell.begin(), turnedCell.end());
    check (std::abs (peakAfter * 2 - peakBefore) <= 2, "edit: a zone turned down 6 dB when saved");
    edit.zones[0].gain = 0.0;
    const auto saved = edit.save();
    const auto back = mci::readMci (mci::writeMci (saved).getData(), mci::writeMci (saved).getSize());
    MciPlayer player (back);
    check (player.articulations().size() == 3 && player.hit (2, 100).getNumSamples() > 0 && player.hit (0, 127).getNumSamples() > 0
           && back.getInt ("INST0zonecnt") == 3 && back.getString ("INST0libnam") == "Library A",
           "edit: the saved instrument plays every zone");
}

/** Auto match: a zone taken from another snare is moved by the pitch and level difference
    between the two snares' centers. */
void checkAutoMatch()
{
    auto ring = [] (double hz, double level, int length)
    {
        mci::Samples s ((size_t) length);
        for (size_t i = 0; i < s.size(); ++i)
            s[i] = (int) (level * std::exp (-(double) i / 6000.0) * std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) i / 44100.0));
        return s;
    };
    auto art = [&] (const char* name, int type, double hz, double level)
    {
        mci::Articulation a;
        a.name = name;
        a.zoneType = type;
        a.layers = { { ring (hz, level, 20000), ring (hz, level, 20000) } };
        return a;
    };
    // Both are normalised when built: the other snare's sidestick is half as loud as its center.
    const auto here = mci::buildInstrument ("Here", "Snare", { art ("Snare Center", 1, 200.0, 1 << 22) }, {});
    const auto there = mci::buildInstrument ("There", "Snare",
        { art ("Snare Center", 1, 250.0, 1 << 22), art ("Snare Sidestick", 4, 600.0, 1 << 21) }, {});
    InstrumentEdit edit (here);
    const InstrumentEdit from (there);
    const auto h = edit.measure (0), t = from.measure (0);
    check (std::abs (h.pitchHz - 200.0) < 2.0 && std::abs (t.pitchHz - 250.0) < 2.0, "edit: a drum's pitch is measured");
    edit.copyZone (from, 1);
    const auto how = edit.autoMatch (1, from);
    const double wantPitch = 12.0 * std::log2 (200.0 / 250.0);
    check (std::abs (edit.zones[1].pitch - wantPitch) < 0.1
           && how.startsWith ("Matched Snare Sidestick through Snare Center"), "edit: auto match sets pitch and gain");
    const auto saved = InstrumentEdit (edit.save());
    const auto side = saved.measure (1), before = from.measure (1);
    check (std::abs (side.pitchHz - 600.0 * 200.0 / 250.0) < 8.0, "edit: the saved zone is retuned");
    check (std::abs ((side.levelDb - h.levelDb) - (before.levelDb - t.levelDb)) < 0.5, "edit: the saved zone sits as it did");
}

void checkPieceDefaults()
{
    using emk::PieceDefaults;
    check (PieceDefaults::ofLabel ("KICK") == PieceDefaults::kick && PieceDefaults::ofLabel ("SNARE1 RIMSHOT") == PieceDefaults::snare
           && PieceDefaults::ofLabel ("TOM3 CENTER") == PieceDefaults::tom && PieceDefaults::ofLabel ("HATS BOW OPEN2") == PieceDefaults::hiHat
           && PieceDefaults::ofLabel ("RIDE1 BELL") == PieceDefaults::ride && PieceDefaults::ofLabel ("CHINA1 EDGE") == PieceDefaults::cymbal
           && PieceDefaults::ofLabel ("PERC1 MAIN") == PieceDefaults::perc && PieceDefaults::ofLabel ("COWBELL") == PieceDefaults::perc,
           "piece type from a zone label");
    check (PieceDefaults::ofFamily ("cymbal", true) == PieceDefaults::ride && PieceDefaults::ofFamily ("cymbal", false) == PieceDefaults::cymbal
           && PieceDefaults::ofFamily ("hat", false) == PieceDefaults::hiHat && PieceDefaults::ofInstrumentType ("Ride") == PieceDefaults::ride
           && PieceDefaults::ofInstrumentType ("Tom") == PieceDefaults::tom, "piece type from a family and an instrument type");

    PieceDefaults d;
    check (d.isNeutral() && d.toXmlString().isEmpty(), "untouched defaults are neutral and saved as nothing");
    d[PieceDefaults::snare].hits = 40;
    d[PieceDefaults::snare].softest = 20;
    d[PieceDefaults::snare].volume = 0.8f;
    d[PieceDefaults::ride].keepSeconds = 12.5;
    d[PieceDefaults::tom].pan = 0.25f;
    d[PieceDefaults::hiHat].hatPad = PieceDefaults::hatAndPad;
    const auto back = PieceDefaults::fromXmlString (d.toXmlString());
    check (! back.isNeutral() && back[PieceDefaults::snare] == d[PieceDefaults::snare] && back[PieceDefaults::ride] == d[PieceDefaults::ride]
           && back[PieceDefaults::tom] == d[PieceDefaults::tom] && back[PieceDefaults::hiHat].hatPad == PieceDefaults::hatAndPad
           && back[PieceDefaults::kick].isNeutral(), "defaults round trip");
    check (PieceDefaults::fromXmlString ("not xml").isNeutral(), "unreadable defaults are neutral");

    // Kits: a snare and a tom take their slot settings; the kick, left neutral, keeps the template's.
    juce::TemporaryFile dir;
    dir.getFile().createDirectory();
    const mci::Samples s (3000, 1 << 16);
    const mci::Layers one { { s } };
    mci::Articulation a;
    a.name = "Center";
    a.zoneType = 1;
    a.layers = one;
    juce::Array<juce::File> files;
    for (const auto& [name, type] : { std::pair<const char*, const char*> { "22 Kick", "Kick" }, { "14 Snare", "Snare" }, { "12 Tom", "Tom" } })
    {
        const auto file = dir.getFile().getChildFile (juce::String (name) + ".mci");
        check (mci::writeMciFile (mci::buildInstrument (name, type, { a }, WavToMci::thumbnail()), file).wasOk(), "write instrument");
        files.add (file);
    }
    const auto templateFile = dir.getFile().getChildFile ("template.kit");
    check (mci::writeKitFile (templateKit(), templateFile).wasOk(), "write template");
    const auto plainOut = dir.getFile().getChildFile ("plain.kit"), out = dir.getFile().getChildFile ("defaults.kit");
    MimicKit::buildFile (files, templateFile, plainOut);
    MimicKit::buildFile (files, templateFile, out, d);
    const auto plain = mci::readSettings (plainOut), kit = mci::readSettings (out);
    check (juce::exactlyEqual (MimicKit::channelValue (kit, "Snare", "iv", 1.0f), 0.8f)
           && juce::exactlyEqual (MimicKit::channelValue (kit, "Tom 1", "iv", 1.0f), MimicKit::channelValue (plain, "Tom 1", "iv", 1.0f))
           && juce::exactlyEqual (MimicKit::mics (kit, "Tom 1")[0].pan, 0.25f)
           && juce::exactlyEqual (MimicKit::mics (kit, "Snare")[0].pan, 0.5f)
           && juce::exactlyEqual (MimicKit::channelValue (kit, "Kick", "iv", 1.0f), MimicKit::channelValue (plain, "Kick", "iv", 1.0f)),
           "build applies the slot defaults of each kind");
    MimicKit::Report unused;
    const auto neutralKit = MimicKit::build (mci::readSettings (templateFile),
        { MimicKit::readInstrument (files[0]), MimicKit::readInstrument (files[1]), MimicKit::readInstrument (files[2]) }, unused,
        PieceDefaults{});
    check (mci::writeKit (plain) == mci::writeKit (neutralKit), "neutral defaults build the same kit");

    auto edited = plain;
    const auto snare = MimicKit::readInstrument (files[1]);
    MimicKit::place (edited, "Snare Layer", snare, d);   // an empty slot: takes the defaults
    MimicKit::setChannelValue (edited, "Snare", "iv", 1.3f);
    MimicKit::place (edited, "Snare", snare, d);         // a loaded one keeps what the user set
    check (juce::exactlyEqual (MimicKit::channelValue (edited, "Snare Layer", "iv", 1.0f), 0.8f)
           && juce::exactlyEqual (MimicKit::channelValue (edited, "Snare", "iv", 1.0f), 1.3f), "place applies defaults to empty slots only");

    // The converter: a 6 s kick is cut to 2.5 s by default, to 1 s with keepSeconds.
    const auto render = dir.getFile().getChildFile ("Long Kick");
    for (int i = 1; i <= 3; ++i)
        writeTone (render.getChildFile ("Long Kick - KICK").getChildFile ("Long Kick - KICK - 00" + juce::String (i) + "v"
                                                                          + juce::String (128 - i * 40) + ".wav"), 6.0, i / 3.0);
    auto longest = [&] (const PieceDefaults& pieces, const juce::String& to)
    {
        WavToMci::Options o;
        o.pieces = pieces;
        const auto outDir = dir.getFile().getChildFile (to);
        const auto report = WavToMci::run (render, outDir, o, {}, {});
        check (report.written.size() == 1, "converted the kick");
        const auto f = mci::readMci (juce::File (report.written[0]));
        size_t most = 0;
        for (int i = 0; i < f.getInt ("INST0pool0psz"); ++i)
            most = std::max (most, mci::sample (f, i).size());
        return (double) most / WavToMci::sampleRate;
    };
    PieceDefaults shortKick;
    shortKick[PieceDefaults::kick].keepSeconds = 1.0;
    const auto normal = longest ({}, "normal"), cut = longest (shortKick, "short");
    check (std::abs (normal - 2.5) < 0.01 && std::abs (cut - 1.0) < 0.01, "keepSeconds sets the longest hit kept");
}

void checkNameStyle()
{
    NameStyle plain;
    check (plain.isPlain() && plain.apply ("  6.5x14 DW Snare ", "SD3") == "6.5x14 DW Snare", "plain names stay as they are");
    NameStyle n;
    n.letterCase = NameStyle::Case::upper;
    n.library = NameStyle::Library::after;
    check (n.apply ("Kick", "SD3 Drum Factory") == "KICK - SD3 DRUM FACTORY", "upper case with the library after");
    check (n.apply ("Kick SD3 Drum Factory", "SD3 Drum Factory") == "KICK SD3 DRUM FACTORY", "a library already in the name isn't added");
    n.letterCase = NameStyle::Case::title;
    n.library = NameStyle::Library::before;
    check (n.apply ("dw collector's snare", "my lib") == "My Lib - Dw Collector's Snare", "title case with the library before");
    NameStyle s;
    s.maxLength = 20;
    check (s.apply ("6.5x14 DW Collector's Maple Snare", {}) == "6.5x14 DW Collector", "cut mid-word when the last break is far back");
    check (s.apply ("Pearl Masters Maple Reserve Snare", {}) == "Pearl Masters Maple", "shortened at a word break");
    s.library = NameStyle::Library::after;
    check (s.apply ("Pearl Masters Maple Reserve Snare", "SD3") == "Pearl Masters - SD3", "the name gives way to the library");
    check (s.apply ("Supercalifragilisticexpialidocious", {}) == "Supercalifragilistic", "shortened mid-word when no break is close");
    juce::StringArray used;
    check (NameStyle::unique ("Tom", used) == "Tom" && NameStyle::unique ("tom", used) == "tom 2"
           && NameStyle::unique ("Tom", used) == "Tom 3", "names that meet are numbered");
    juce::StringArray usedShort { "Abcdefghij" };
    check (NameStyle::unique ("Abcdefghij", usedShort, 10) == "Abcdefgh 2", "a numbered name still fits");

    // The converter writes styled names, inside and on the file, and numbers two that meet.
    juce::TemporaryFile dir;
    const auto render = dir.getFile();
    for (const auto* piece : { "Snare Drum Number One", "Snare Drum Number Two" })
        for (int i = 1; i <= 2; ++i)
            writeTone (render.getChildFile (juce::String (piece)).getChildFile (juce::String (piece) + " - SNARE1 CENTER")
                           .getChildFile (juce::String (piece) + " - SNARE1 CENTER - 00" + juce::String (i) + "v" + juce::String (130 - i * 50) + ".wav"),
                       0.2, i / 2.0);
    WavToMci::Options o;
    o.names.letterCase = NameStyle::Case::upper;
    o.names.maxLength = 16;
    const auto report = WavToMci::run (render, render.getChildFile ("out"), o, {}, {});
    juce::StringArray names, files;
    for (const auto& path : report.written)
    {
        names.add (mci::readSettings (juce::File (path)).getString ("INST0insnam"));
        files.add (juce::File (path).getFileNameWithoutExtension());
    }
    names.sort (false);
    files.sort (false);
    check (report.written.size() == 2 && names == juce::StringArray { "SNARE DRUM", "SNARE DRUM 2" } && files == names,
           "styled instrument names");
}

int buildKit (const juce::StringArray& args)
{
    try
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        juce::Array<juce::File> files;
        for (int i = 2; i < args.size(); ++i)
            files.add (cwd.getChildFile (args[i]));
        const auto report = MimicKit::buildFile (files, cwd.getChildFile (args[0]), cwd.getChildFile (args[1]));
        for (const auto& [slot, name] : report.placed)
            std::printf ("%-12s %s\n", slot.toRawUTF8(), name.toRawUTF8());
        for (const auto& name : report.leftOut)
            std::printf ("left out: %s\n", name.toRawUTF8());
        for (const auto& note : report.notes)
            std::printf ("note: %s\n", note.toRawUTF8());
        return 0;
    }
    catch (const mci::Error& e)
    {
        std::fprintf (stderr, "error: %s\n", e.what());
        return 1;
    }
}

int rewriteKit (const juce::String& in, const juce::String& out)
{
    try
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        const auto result = mci::writeKitFile (mci::readSettings (cwd.getChildFile (in)), cwd.getChildFile (out));
        if (result.failed())
            throw mci::Error (result.getErrorMessage().toStdString());
        return 0;
    }
    catch (const mci::Error& e)
    {
        std::fprintf (stderr, "error: %s\n", e.what());
        return 1;
    }
}

int convert (const juce::StringArray& args)
{
    WavToMci::Options options;
    juce::Array<juce::File> inputs;
    juce::File outDir;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& a = args[i];
        if (a == "--out" && i + 1 < args.size())
            outDir = juce::File::getCurrentWorkingDirectory().getChildFile (args[++i]);
        else if (a == "--name" && i + 1 < args.size())
            options.name = args[++i];
        else if (a == "--no-choke")
            options.choke = false;
        else if (a == "--hat-as-ride")
            options.hatAsRide = true;
        else if (a == "--cells-percent" && i + 1 < args.size())
            options.cellsPercent = juce::jlimit (1, 100, args[++i].getIntValue());
        else if (a == "--stock-limits")
            options.stockLimits = true;
        else if (a == "--full-length")
            options.fullLength = true;
        else if (a == "--mix-mics")
            options.mixMics = true;
        else if (! a.startsWith ("--"))
            inputs.add (juce::File::getCurrentWorkingDirectory().getChildFile (a));
        else
        {
            std::fprintf (stderr, "unknown argument %s\n", a.toRawUTF8());
            return 2;
        }
    }
    if (inputs.isEmpty())
    {
        std::fprintf (stderr, "usage: --convert INPUT.zip|FOLDER [FOLDER...] [--out DIR] [--name NAME] [--no-choke] [--hat-as-ride] [--stock-limits]\n");
        return 2;
    }
    const auto report = WavToMci::run (inputs, outDir, options,
                                       [] (const juce::String& line) { std::printf ("%s\n", line.toRawUTF8()); std::fflush (stdout); },
                                       [] (double) { return true; });
    std::printf ("%s\n", report.toString().toRawUTF8());
    return report.foundHits && report.failed.isEmpty() && ! report.written.isEmpty() ? 0 : 1;
}

int rewrite (const juce::String& in, const juce::String& out)
{
    try
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        const auto f = mci::readMci (cwd.getChildFile (in));
        const auto result = mci::writeMciFile (f, cwd.getChildFile (out));
        if (result.failed())
            throw mci::Error (result.getErrorMessage().toStdString());
        return 0;
    }
    catch (const mci::Error& e)
    {
        std::fprintf (stderr, "%s\n", e.what());
        return 1;
    }
}
} // namespace

void checkPlayer()
{
    // A kick of three layers, two round robins each; amplitude per layer as given.
    auto kickOf = [] (std::vector<double> amps)
    {
        mci::Articulation kick;
        kick.name = "Kick";
        kick.zoneType = 36;
        kick.minVelocities = { 1, 40, 90 };
        for (auto a : amps)
        {
            mci::Layers::value_type layer;
            for (int rr = 0; rr < 2; ++rr)
            {
                mci::Samples x (4000);
                for (size_t i = 0; i < x.size(); ++i)
                    x[i] = (int) (std::sin ((double) i / (7.0 + rr)) * a * (1 << 22) * std::exp (-(double) i / 1500.0)) * 256;
                layer.push_back (x);
            }
            kick.layers.push_back (layer);
        }
        return MciPlayer (mci::buildInstrument ("Test Kick", "Kick", { kick }, WavToMci::thumbnail()));
    };
    auto even = kickOf ({ 0.2, 0.3, 0.9 });
    const auto& art = even.articulations().at (0);
    check (art.layers.size() == 3 && MciPlayer::layerFor (art, 1) == 0 && MciPlayer::layerFor (art, 39) == 0
               && MciPlayer::layerFor (art, 40) == 1 && MciPlayer::layerFor (art, 127) == 2, "player picks the layer");
    const auto a = even.hit (0, 127), b = even.hit (0, 127), c = even.hit (0, 127);
    auto same = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y)
    {
        if (x.getNumSamples() != y.getNumSamples())
            return false;
        for (int i = 0; i < x.getNumSamples(); ++i)
            if (! juce::exactlyEqual (x.getSample (0, i), y.getSample (0, i)))
                return false;
        return true;
    };
    check (a.getNumChannels() == 2 && a.getNumSamples() == 4000 && ! same (a, b) && same (a, c), "player rotates round robins");
    check (even.hit (0, 89).getMagnitude (0, 0, 4000) < a.getMagnitude (0, 0, 4000), "softer hit plays softer");
    const auto levels = even.layerLevels (0);
    check (levels.size() == 3 && levels[0] < levels[1] && levels[1] < levels[2] && levels[2] < 0.0, "layer levels rise");
    // 0.2 to 0.3 is +3.5 dB, 0.3 to 0.9 +9.5 dB (a jump); 0.9 under 0.3 is a layer louder than the one above.
    check (even.layerProblems (0, 12.0).isEmpty() && even.layerProblems (0).size() == 1
               && even.layerProblems (0)[0].contains ("layer 3 (from velocity 90) jumps"), "player flags a level jump");
    auto swapped = kickOf ({ 0.1, 0.9, 0.3 });
    const auto problems = swapped.layerProblems (0, 20.0);
    check (problems.size() == 1 && problems[0].contains ("layer 2 (from velocity 40) is") && problems[0].contains ("louder than layer 3"),
           "player flags a layer louder than the next");
}

void checkLibraryRename()
{
    check (LibraryRename::renamedName ("SD3 - Kick", "SD3", "Drum Factory") == "Drum Factory - Kick", "library before the name");
    check (LibraryRename::renamedName ("KICK - SD3 MILL", "SD3 Mill", "Factory") == "KICK - FACTORY", "library after, upper case");
    check (LibraryRename::renamedName ("Sd3 Mill - Kick", "SD3 Mill", "drum factory") == "Drum Factory - Kick", "title case");
    check (LibraryRename::renamedName ("22 Kick", "SD3", "Mill") == "22 Kick", "a name without the library stays");

    juce::TemporaryFile dir;
    const auto root = dir.getFile();
    root.createDirectory();
    mci::Samples s (3000, 1 << 16);
    mci::Articulation a;
    a.name = "Center";
    a.zoneType = 1;
    a.layers = { { s } };
    juce::Array<juce::File> files;
    auto add = [&] (const juce::String& name, const juce::String& type, const juce::String& lib)
    {
        const auto file = root.getChildFile (name + ".mci");
        check (mci::writeMciFile (mci::buildInstrument (name, type, { a }, WavToMci::thumbnail(), lib), file).wasOk(),
               "write instrument");
        files.add (file);
    };
    add ("Wrong - Kick", "Kick", "Wrong");
    add ("14 Snare", "Snare", "Wrong");
    add ("12 Tom", "Tom", "Other");
    const auto before = mci::readMci (files[1]);
    const auto templateFile = root.getChildFile ("template.kit");
    check (mci::writeKitFile (templateKit(), templateFile).wasOk(), "write template");
    const auto kitOut = MimicKit::kitFile (root, "My Kit");
    MimicKit::buildFile (files, templateFile, kitOut);
    templateFile.deleteFile();
    const auto recording = root.getChildFile ("rec").getChildFile ("Kick");
    recording.createDirectory();
    recording.getChildFile (WavToMci::infoFile).replaceWithText ("name: Kick\nlibrary: Wrong\n", false, false, "\n");

    const auto libs = LibraryRename::libraries ({ root });
    check (libs.size() == 2 && libs.at ("Wrong") == 2 && libs.at ("Other") == 1, "libraries found");

    const auto report = LibraryRename::rename ({ root }, "Wrong", "Right");
    check (report.instruments.size() == 2 && report.kits.size() == 1 && report.infoFiles.size() == 1
           && report.failed.isEmpty(), "rename report");
    const auto kick = root.getChildFile ("Right - Kick.mci");
    check (kick.existsAsFile() && ! files[0].exists(), "the file follows the name");
    const auto k = mci::readSettings (kick);
    check (k.getString ("INST0insnam") == "Right - Kick" && k.getString ("INST0libnam") == "Right", "instrument renamed");
    auto after = mci::readMci (files[1]);
    check (after.getString ("INST0libnam") == "Right" && after.getString ("INST0insnam") == "14 Snare"
           && after.heads == before.heads && after.data == before.data && after.image == before.image, "audio kept");
    after.set ("INST0libnam", mci::Value::ofString ("Wrong"));
    check (mci::writeMci (after) == mci::writeMci (before), "only the library changed");
    check (mci::readSettings (files[2]).getString ("INST0libnam") == "Other", "other libraries left alone");

    const auto kit = mci::readSettings (kitOut);
    check (kit.getString ("insstCSKicklsin") == "Right - Kick" && kit.getString ("insstCSKicklsln") == "Right"
           && kit.getString ("insstCSSnarelsin") == "14 Snare" && kit.getString ("insstCSSnarelsln") == "Right"
           && kit.getString ("insstCSTom 1lsln") == "Other", "kit slots follow");
    check (recording.getChildFile (WavToMci::infoFile).loadFileAsString() == "name: Kick\nlibrary: Right\n", "mimic.txt follows");

    // A rename onto a name and library already there is refused.
    add ("Right - Kick 2", "Kick", "Wrong");
    mci::writeMciFile ([&] { auto f = mci::readMci (root.getChildFile ("Right - Kick 2.mci"));
                             f.set ("INST0insnam", mci::Value::ofString ("Wrong - Kick")); return f; }(),
                       root.getChildFile ("Right - Kick 2.mci"));
    const auto clash = LibraryRename::rename ({ root }, "Wrong", "Right");
    check (clash.instruments.isEmpty() && clash.failed.size() == 1, "a clash is refused");
}

int main (int argc, char** argv)
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    if (args[0] == "--convert")
    {
        args.remove (0);
        return convert (args);
    }
    if (args[0] == "--rewrite" && args.size() == 3)
        return rewrite (args[1], args[2]);
    if (args[0] == "--rewrite-kit" && args.size() == 3)
        return rewriteKit (args[1], args[2]);
    if (args[0] == "--kit" && args.size() >= 4)
    {
        args.remove (0);
        return buildKit (args);
    }
    if (args.size() > 0 && args[0] != "--selftest")
    {
        std::fprintf (stderr, "usage: %s [--selftest | --convert INPUT [INPUT...] [--out DIR] [--name NAME] [--no-choke] [--hat-as-ride] [--stock-limits]"
                              " | --rewrite IN.mci OUT.mci"
                              " | --rewrite-kit IN.kit OUT.kit | --kit TEMPLATE.kit OUT.kit IN.mci...]\n", argv[0]);
        return 2;
    }

    try
    {
        checkCodec();
        checkBuilders();
        checkContainer();
        checkPlayer();
        checkKits();
        checkPieceDefaults();
        checkInstrumentEdit();
        checkAutoMatch();
        checkNameStyle();
        checkLibraryRename();
    }
    catch (const std::exception& e)
    {
        std::printf ("FAILED: %s\n", e.what());
        ++failures;
    }
    std::printf ("%s\n", failures == 0 ? "OK" : "FAILED");
    return failures == 0 ? 0 : 1;
}

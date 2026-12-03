#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <map>

namespace emk
{
/** One playable zone of a kit piece, e.g. "Ride" / "Bell" on MIDI note 53. */
struct KitZone
{
    KitZone() = default;
    KitZone (juce::String p, juce::String l, int n, int cc = -1, bool on = true, juce::String nameInPlugin = {})
        : piece (std::move (p)), label (std::move (l)), note (n), cc4 (cc), enabled (on), pluginName (std::move (nameInPlugin)) {}

    juce::String piece;      // Kick, Snare, Tom 1, Hi-Hat, Ride, Crash 1...
    juce::String label;      // folder/file zone label wav2mci reads: "RIDE1 BELL", "HATS BOW OPEN2"
    int note = 0;            // MIDI note that triggers it in the plugin
    int cc4 = -1;            // hi-hat openness sent before the note (127 closed, 0 open), -1 = none
    bool enabled = true;
    juce::String pluginName; // the plugin's own name for this note, when it gives one
    int hits = 0;            // hits the user chose for this zone; 0 = share the piece's budget
    juce::String instrument; // the plugin's own ID for the drum, e.g. "SL-DRUMFACTORYARCADES/SD01_01"

    // What the Mimic shows for the piece; every zone of a piece carries the same.
    juce::String name;       // instrument name, e.g. "5x14 DW Timeless Timber Maple"; empty = from the piece
    juce::String library;    // library name, e.g. "SD3 Drum Factory Arcades"; empty = the kit name
    juce::MemoryBlock image; // 94x63 PNG

    /** The library part of instrument: "SL-DRUMFACTORYARCADES". */
    juce::String libraryId() const { return instrument.upToFirstOccurrenceOf ("/", false, false); }
};

/** What the user told the app about one drum, kept by the plugin's ID for it. */
struct DrumInfo
{
    juce::String name;
    juce::MemoryBlock image;
};

/** The note-to-zone map for one loaded kit. */
class KitMap
{
public:
    /** General MIDI drum map, used when a plugin exposes no note names. */
    static KitMap generalMidi();

    /** The Roland TD-style e-drum map, with hi-hat openness on CC4. Superior Drummer 3,
        BFD3 and Addictive Drums all ship a preset for it. */
    static KitMap rolandEDrum();

    /** Plain-text maps, one zone per line: piece,zone,note,cc4,record. Lets a map made for one
        library be saved, edited in a spreadsheet and shared. */
    juce::String toCsv() const;
    static KitMap fromCsv (const juce::String&, juce::String& error);

    /** The map a Superior Drummer 3 kit uses, from its preset (.sd3p) or plugin state: each
        instrument slot (Kick, Snare, Racktom1, Ride4...), its articulations and the notes
        they're on. The main zones are ticked; the rest are added unticked. Empty, with error
        set, when the text isn't SD3's. */
    static KitMap fromSd3 (const juce::String& text, juce::String& error);

    /** The map a BFD3 kit uses, from its plugin state or a kit preset (.bfd3kit): each slot's
        drum, named as BFD3 names it ("Crush Drums/Snare AXM Open High"), its articulations and
        the notes they're on. A kit preset has no MIDI map, so BFD3's default "BFD 3.0" map is
        used for it. Empty, with error set, when the text isn't BFD3's or the kit is empty. */
    static KitMap fromBfd3 (const juce::String& text, juce::String& error);

    /** The map a MODO DRUM kit uses, from its plugin state: each enabled slot's instrument, as
        MODO DRUM names it ("Crash16_Custom"), its articulations and the notes they're on.
        Empty, with error set, when the state isn't MODO DRUM's. */
    static KitMap fromModo (const juce::MemoryBlock& state, juce::String& error);

    /** Whether a plugin state is MODO DRUM's. */
    static bool isModoState (const juce::MemoryBlock&);

    /** The kit an Ugritone plugin (KVLT Drums II and its relatives) has loaded, from its plugin
        state: each panel (KICK, SNARE, TOM1-5, HIHAT, CRASH1...) and its drum ("DM Custom Z17").
        Every zone's note comes from the MIDI map the state holds. Empty, with error set, when the text isn't Ugritone's. */
    static KitMap fromUgritone (const juce::String& text, juce::String& error);

    /** Finds an Ugritone plugin's state XML inside a plugin state. */
    static juce::String ugritoneTextIn (const juce::MemoryBlock&);

    /** The kit DW Soundworks has loaded, from its plugin state: each instrument (Kick, Snare,
        Tom 1, Hi Hat, Ride, Crash 1...), its drum ("DW TrueCast 6.5x14 Snare Drum"), its
        articulations and the notes they're on. Empty, with error set, when the text isn't
        DW Soundworks' or no drums are loaded. */
    static KitMap fromSoundworks (const juce::String& text, juce::String& error);

    /** Finds DW Soundworks' kit XML inside a plugin state. */
    static juce::String soundworksTextIn (const juce::MemoryBlock&);

    /** The kit Addictive Drums 2 has loaded, from its plugin state: each kit piece slot that
        holds a drum (KICK, SNAR, HHAT, TOM1-4, RID1-2, CYM1-6, FLX1-3) and the notes its key map
        plays each articulation from. AD2's state names no drums, only an ID for each, so the
        names you give them are kept by that ID. Empty, with error set, when the text isn't
        AD2's or no drums are loaded. */
    static KitMap fromAddictive (const juce::String& text, juce::String& error);

    /** Finds Addictive Drums 2's settings inside a plugin state, one "key" line then one
        "value" line each. */
    static juce::String addictiveTextIn (const juce::MemoryBlock&);

    /** The kit ML Drums plays, from its plugin state: its 19 slots (Kick, Snare, five toms,
        Hi-Hat, Ride, three crashes, two chinas, two splashes, Stax, Mini China, Bell) and the
        notes its MIDI map plays each articulation from. The state names no drums, only an ID
        for each slot's, so the names you give them are kept by slot and ID. Empty, with error
        set, when the text isn't ML Drums'. */
    static KitMap fromMlDrums (const juce::String& text, juce::String& error);

    /** Finds ML Drums' parameter XML inside a plugin state. */
    static juce::String mlDrumsTextIn (const juce::MemoryBlock&);

    /** The map MDL Tone's Ultimate Heavy Drums (Kontakt) uses, from the .nka its MIDI Mapping
        page exports: "%mapping", then each articulation's note in the library's own order
        (Kick 1, Snare, Tom 1-6, China L Choke...), -1 for none. Empty, with error set, when
        the text isn't that. */
    static KitMap fromMdlTone (const juce::String& text, juce::String& error);

    /** Drum libraries that run inside Kontakt keep their kit encrypted in Kontakt's state, so
        their default MIDI maps are built in, read from each library's Mapping page. */
    static juce::StringArray kontaktLibraries();
    static KitMap kontaktLibrary (const juce::String& name);

    /** What you told the app about drums, by their plugin ID, and library names by the plugin's
        library ID: every zone whose drum is known takes its name and image, and its library's
        name. Two pieces never end up sharing one name. */
    void applyNames (const std::map<juce::String, DrumInfo>& drums,
                     const std::map<juce::String, juce::String>& libraries = {});

    /** A Mimic name from a picture's file name: "5x14_DW-TimelessTimberMaple.png" ->
        "5x14 DW Timeless Timber Maple". Empty for names that say nothing, like "Screenshot_2026". */
    static juce::String nameFromFileName (const juce::String& fileName);

    /** Moves zones[index] into piece: it takes that piece's name, library, image and drum, or,
        for a piece no other row has, drops its old ones. Only this row moves. */
    void movePiece (int index, const juce::String& piece);

    /** Whether the rows of piece go together; "?" rows (notes found but not sorted out) don't. */
    static bool sharesPiece (const juce::String& piece);

    /** Sets name, library or image on every zone of zones[index]'s piece ("?" rows: that row only). */
    void setPieceName (int index, const juce::String&);
    void setPieceLibrary (int index, const juce::String&);
    void setPieceImage (int index, const juce::MemoryBlock&);

    /** Finds SD3's kit text inside a plugin state or preset file, which may wrap it. */
    static juce::String sd3TextIn (const juce::MemoryBlock&);

    /** Finds BFD3's kit XML inside a plugin state or kit preset file. */
    static juce::String bfd3TextIn (const juce::MemoryBlock&);

    /** A BFD3 plugin state with a note for every articulation of the drums its MIDI map leaves
        out (drums loaded into extra slots), so they can be recorded. Free notes are used first,
        then the notes that start grooves. Articulations the map leaves out of drums it does play
        (an e-kit map's hi-hat bell) then get the free notes left, never a groove note. Hand the
        result to the plugin's setStateInformation. Empty when the state isn't BFD3's or every
        articulation already has a note; mapped counts the
        notes given. */
    static juce::MemoryBlock bfd3WithEveryDrumMapped (const juce::MemoryBlock& state, int& mapped);

    /** How many hits to record for zones[index] so the piece fits the Mimic's wave-cell limit
        for its instrument type: the Instrument Editor's limits (kick 64, snare 300, tom 200,
        cymbal 200, ride 300, percussion 200), or with stockLimits Pearl's factory sizes (kick 48,
        snare 140, tom 70, cymbal 64, ride 112, percussion 64), shared by the piece's ticked zones; one cymbal cell goes
        to the choke ring. Hi-hat positions get 32, what the converter keeps. Never more than maxHits.
        A zone the user gave a count keeps it; the piece's other ticked zones share what's left.
        With fitLimits off, every zone gets its own count or maxHits. */
    int hitsFor (int index, int maxHits, bool fitLimits = true, bool stockLimits = false) const;

    /** Sets zones[index]'s count (0 = back to an even share), held within what the piece can
        still give it so its other ticked zones keep at least one hit each. Returns the count set. */
    int setHits (int index, int count, bool fitLimits = true, bool stockLimits = false);

    /** Records each hi-hat playing area (HATS BOW, HATS EDGE, HATS BELL...) at count pedal
        positions (2-5), evenly from closed (CC4 127) to open (0), labelled CLOSED, OPEN1...:
        only areas whose rows all use the pedal (CC4) on one note; areas whose openings are notes
        of their own (ML Drums) are left as they are. An area keeps its note, plugin names and
        drum, and is ticked if any of its rows was; an area already at count is untouched.
        Returns how many areas changed. */
    int setHatOpenings (int count);

    /** Guesses the piece and zone label from a plugin's note name, e.g. "Ride 1 Bell" ->
        { "Ride", "RIDE1 BELL" }. Empty when the name isn't recognised. */
    static std::pair<juce::String, juce::String> guessFromName (const juce::String& noteName);

    juce::ValueTree toValueTree() const;
    static KitMap fromValueTree (const juce::ValueTree&);

    juce::Array<KitZone> zones;
    juce::String kitName;    // read from the plugin when it exposes one
};
} // namespace emk

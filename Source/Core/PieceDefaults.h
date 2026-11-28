#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <array>

namespace emk
{
/** Default settings per kind of kit piece (kick, snare, toms, hi-hat, ride, crashes,
    percussion), set once in the Piece defaults window and used whenever a piece of that kind is
    recorded, built into a Mimic instrument or put in a kit slot.

    Every value has a neutral setting (0 for hits and lengths, velocities 1 to 127, and 1 / 0.5 /
    0.5 for the kit's volume, tune and pan) that leaves the app doing what it did before these existed, so a type nobody
    touched records, converts and builds exactly as without them. */
struct PieceDefaults
{
    enum Type { kick, snare, tom, hiHat, ride, cymbal, perc, typeCount };

    /** What a hi-hat is built into. A cymbal pad's closed hi-hat is a ride-type instrument
        (bow, bell, edge) made from each playing area's most closed hits, for a 2- or 3-zone
        pad played as a closed hat, e.g. a second hat pad for double bass. */
    enum HatPad
    {
        hatOnly = 0,   // the Hat-type instrument, played with the pedal (as before)
        hatAndPad,     // that, and the cymbal pad's closed hi-hat ("<name> 3-zone")
        padOnly        // only the cymbal pad's: just the closed hits are recorded
    };

    struct Settings
    {
        // Recording
        int hits = 0;              // most hits per zone; 0 = the main window's "Most hits per zone"
        int softest = 1;           // softest velocity recorded (1-127)
        int hardest = 127;         // hardest velocity recorded (1-127)
        double recordSeconds = 0;  // longest a hit is recorded for; 0 = HitRenderer's 30 s
        int hatOpenings = 0;       // hi-hat only: pedal positions recorded per playing area, 2-5; 0 = the map's own (5)
        // Mimic instrument
        double keepSeconds = 0;    // longest hit kept in the .mci; 0 = Pearl-like length (WavToMci::maxSeconds)
        int hatPad = hatOnly;      // hi-hat only: also, or instead, a closed hi-hat for a 2- or 3-zone cymbal pad
        // Kit slot: applied when a piece goes in an empty slot or a kit is built
        float volume = 1.0f;       // the slot's iv, 1 = as recorded
        float tune = 0.5f;         // the slot's tn, 0.5 = as recorded
        float pan = 0.5f;          // every mic of the slot, 0 left, 0.5 centre, 1 right

        bool changesKit() const
        {
            return ! juce::exactlyEqual (volume, 1.0f) || ! juce::exactlyEqual (tune, 0.5f) || ! juce::exactlyEqual (pan, 0.5f);
        }
        bool isNeutral() const;
        bool operator== (const Settings&) const;
        bool operator!= (const Settings& o) const { return ! (*this == o); }
    };

    std::array<Settings, typeCount> types {};

    Settings& operator[] (Type t) { return types[(size_t) t]; }
    const Settings& operator[] (Type t) const { return types[(size_t) t]; }
    bool isNeutral() const;

    /** "Kick", "Snare", "Toms", "Hi-hat", "Ride", "Crashes, splashes, chinas", "Percussion". */
    static juce::String nameOf (Type);

    /** The type of a recording row from its zone label ("KICK", "TOM2 CENTER", "HATS BOW OPEN2",
        "RIDE1 BELL", "CRASH1 EDGE", "PERC1 MAIN"...). Anything not recognised is percussion. */
    static Type ofLabel (const juce::String& zoneLabel);
    /** The type of a piece as the converter names its family ("kick", "snare", "tom", "hat",
        "cymbal", "perc"); a cymbal with a bell is a ride. */
    static Type ofFamily (const juce::String& family, bool hasBell);
    /** The type of an instrument from its INST0instyp ("Kick", "Snare", "Tom", "Hat", "Ride",
        "Cymbal", "Perc"). */
    static Type ofInstrumentType (const juce::String&);

    juce::ValueTree toValueTree() const;
    static PieceDefaults fromValueTree (const juce::ValueTree&);
    /** As kept in the app's settings file, one XML string; empty for all-neutral. */
    juce::String toXmlString() const;
    static PieceDefaults fromXmlString (const juce::String&);
};
} // namespace emk

#pragma once
#include "HitRenderer.h"
#include "KitMap.h"
#include "PieceDefaults.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace emk
{
/** Records every enabled zone of a kit at many velocities, in the folder layout
    tools/mci/wav2mci.py reads:

        <root>/<kit>/<kit> <piece>/<LABEL>/<kit> <piece> - <LABEL> - 001v127.wav

    one folder per zone, mono 32-bit float 44.1 kHz, hardest hit first. With separate mics
    (HitRenderer::Settings::mics) each WAV holds five channels: close, OH L/R, room L/R. */
class BatchRecorder
{
public:
    struct Settings
    {
        int hitsPerZone = 127;          // the most per zone...
        bool fitMimicLimits = true;     // ...but no more than the Mimic can hold (KitMap::hitsFor)
        bool stockLimits = false;       // ...sized like Pearl's stock sounds rather than the Editor's limits
        int softestVelocity = 1;
        int hardestVelocity = 127;
        HitRenderer::Settings render;
        /** Keep the hits already recorded the same way (same note, pedal, velocities, mics,
            length and plugin, as each zone folder's recording.txt says) and record only the
            missing ones: to finish a recording that stopped, or after changing a few rows.
            Off, every zone is recorded again. Either way a zone's old hits that this
            recording doesn't make are removed, so they can't end up in its instrument. */
        bool keepExisting = false;
        /** Per kind of piece: its own most hits, velocity range and recording length, in
            place of hitsPerZone, softest/hardestVelocity and render.maxSeconds. */
        PieceDefaults pieces;

        /** What a zone records with, the piece defaults for its kind applied. */
        int hitsFor (const KitZone& zone) const;
        int softestFor (const KitZone& zone) const;
        int hardestFor (const KitZone& zone) const;
        double secondsFor (const KitZone& zone) const;
    };

    static constexpr const char* zoneInfoFile = "recording.txt";

    /** How a recording would go with keepExisting: hits already there and hits to record. */
    struct Plan
    {
        int kept = 0, toRecord = 0;
        int zonesKept = 0, zonesChanged = 0, zonesNew = 0;
    };
    static Plan plan (const KitMap&, const Settings&, const juce::File& root, const juce::String& pluginName);

    struct Progress
    {
        int done = 0, total = 0;
        juce::String current;   // "Ride - RIDE1 BELL v96"
    };

    /** count velocities from hardest to softest, evenly spread; repeats when count
        exceeds the range, which the plugin plays as round robins. */
    static juce::Array<int> velocities (int count, int softest, int hardest);

    /** Strips characters file systems reject, and " - ", which separates the parts of a hit's name. */
    static juce::String safeName (const juce::String&);

    static juce::File fileFor (const juce::File& root, const juce::String& kitName, const KitZone&,
                               int hitIndex, int velocity);

    /** Returns a short report. onProgress returns false to stop early. */
    static juce::String record (juce::AudioPluginInstance&, const KitMap&, const Settings&,
                                const juce::File& root, std::function<bool (const Progress&)> onProgress);

    /** What recording.txt holds for a zone: how its hits are made. */
    static juce::String zoneInfo (const KitZone&, const juce::Array<int>& velocities, const Settings&,
                                  const juce::String& pluginName);

    /** Plays every MIDI note once at velocity 100 and returns those that make a sound.
        onProgress gets the note being tried and returns false to stop. */
    static juce::Array<int> findSoundingNotes (juce::AudioPluginInstance&, HitRenderer::Settings,
                                               std::function<bool (int note)> onProgress);

    static bool writeWav (const juce::File&, const juce::AudioBuffer<float>&, double sampleRate);
};
} // namespace emk

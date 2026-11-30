#pragma once
#include "Mci.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace emk
{
/** A Mimic instrument (.mci) opened to edit its wave cells, as the Instrument Editor does: its
    zones (articulations), each zone's velocity layers, and each layer's round robins (cells).
    Cells and whole zones can be taken from another instrument or from WAV files, removed, or
    turned up and down; save() writes the instrument back with everything else as it was. */
class InstrumentEdit
{
public:
    /** One round robin: the sample as the file stores it, all channels interleaved. */
    struct Cell
    {
        mci::Samples samples;
        std::vector<int> envelope;   // rmsenv, one value per 1024 frames
        float volume = 0.52f;        // svol
    };
    struct Layer
    {
        std::map<std::string, mci::Value> meta;   // veloLay keys but nums and smpidx: minvel, minvol...
        std::vector<Cell> cells;
        int minVelocity() const;
    };
    struct Zone
    {
        std::map<std::string, mci::Value> meta;   // artic keys but numlay and the layers: artn, artid...
        std::optional<int> zoneType;              // the pad zone that plays it; none for hi-hat openings
        std::vector<Layer> layers;
        // Applied to every cell when saved (and heard in preview), so moving them loses nothing.
        double pitch = 0.0;   // semitones, by resampling: higher is also shorter, as the Mimic's tune
        double gain = 0.0;    // dB; what would pass full scale is clipped
        juce::String name() const;
        int artid() const;
        int cellCount() const;
    };

    /** Throws mci::Error when the file isn't a readable instrument. */
    explicit InstrumentEdit (const mci::MciFile&);
    mci::MciFile save() const;

    std::vector<Zone> zones;

    juce::String name() const { return base.getString ("INST0insnam"); }
    juce::String type() const { return base.getString ("INST0instyp"); }
    int channels() const { return numChannels; }   // per cell
    int cellCount() const;

    /** The picture the Mimic shows for the instrument (a 94x63 PNG), empty for none. */
    const juce::MemoryBlock& picture() const { return base.image; }
    void setPicture (const juce::MemoryBlock& png) { base.image = png; }

    /** Puts `from`'s zone in this instrument: in place of the zone the same pad zone plays (it
        keeps that zone's id), else as a new zone. Returns what it did, "Replaced Snare Rimshot".
        Throws mci::Error if the two instruments' cells have different channel counts. */
    juce::String copyZone (const InstrumentEdit& from, int fromZone);
    /** Adds `from`'s cell to a layer as one more round robin (16 at most). With no layers, the
        zone gets one. Throws mci::Error on a channel mismatch or a full layer. */
    void copyCell (const InstrumentEdit& from, int fromZone, int fromLayer, int fromCell, int toZone, int toLayer);
    /** Adds a WAV hit (44.1 kHz, mono or this instrument's channel count) to a layer as one more
        round robin, as recorded (not normalised). Throws mci::Error. */
    void addWav (const juce::File&, int toZone, int toLayer);
    /** Removes a cell; a layer left empty goes, and the lowest layer left then starts at velocity 1. */
    void removeCell (int zone, int layer, int cell);
    /** How a zone sounds, from its hardest layer: loudness over the first quarter second
        (dBFS, as played) and the drum's pitch (Hz, 0 when none is clear). Its pitch and gain
        settings are left out. */
    struct Measure
    {
        double levelDb = -200.0, pitchHz = 0.0;
    };
    Measure measure (int zone) const;

    /** Sets a zone's pitch and gain so it sits with this instrument as it sat with `from`, the
        instrument it came from: through a pad zone both have (the drum's center first), the
        zone is moved by the difference between the two instruments there. Returns what it set,
        or why it couldn't. */
    juce::String autoMatch (int zone, const InstrumentEdit& from);

    /** A cell as the Mimic plays it at the top of its layer, stereo, to listen to. */
    juce::AudioBuffer<float> preview (int zone, int layer, int cell) const;

private:
    void addCell (Cell, int toZone, int toLayer);
    Cell adjusted (const Cell&, double pitch, double gain) const;
    juce::AudioBuffer<float> play (const Cell&, const Layer&) const;
    Measure measure (int zone, double pitch) const;
    double pitchOf (const Cell&) const;
    std::vector<int> envelopeOf (const mci::Samples&) const;

    mci::MciFile base;                 // everything but the zones and the pool
    int numChannels = 1;
    std::vector<bool> stereoMics;      // INST0micinf#isst, in mic order
};
} // namespace emk

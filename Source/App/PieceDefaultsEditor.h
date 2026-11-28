#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Core/PieceDefaults.h"

/** The Piece defaults page: for each kind of kit piece, how it is recorded (most hits per zone,
    velocity range, recording length), how long its hits are kept in the Mimic instrument, and
    the volume, tune and pan its kit slot starts with. Every change is saved at once in the
    app's settings ("pieceDefaults"). */
class PieceDefaultsEditor : public juce::Component
{
public:
    explicit PieceDefaultsEditor (juce::PropertiesFile& settings);

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr const char* settingsKey = "pieceDefaults";
    static emk::PieceDefaults load (juce::PropertiesFile&);
    static void save (juce::PropertiesFile&, const emk::PieceDefaults&);

    std::function<void()> onChange;   // after every change, already saved

private:
    void select (emk::PieceDefaults::Type);
    void show();      // the controls, from the selected type's settings
    void store();     // the selected type's settings, from the controls
    void showTypeNames();

    juce::PropertiesFile& settings;
    emk::PieceDefaults defaults;
    emk::PieceDefaults::Type selected = emk::PieceDefaults::kick;
    bool showing = false;

    juce::OwnedArray<juce::TextButton> typeButtons;
    juce::GroupComponent piecesGroup { {}, "PIECES" }, recordGroup { {}, "RECORDING" },
        instrumentGroup { {}, "MIMIC INSTRUMENT" }, kitGroup { {}, "KIT SLOT" };
    juce::Label title;
    juce::Label hitsLabel { {}, "Most hits per zone" }, softestLabel { {}, "Softest velocity" },
        hardestLabel { {}, "Hardest velocity" }, recordLabel { {}, "Longest recording" },
        keepLabel { {}, "Longest hit kept" }, volumeLabel { {}, "Volume" }, tuneLabel { {}, "Tune" },
        panLabel { {}, "Pan" };
    juce::Slider hits, softest, hardest, recordSeconds, keepSeconds, volume, tune, pan;
    juce::TextButton resetButton { "Reset this piece" }, resetAllButton { "Reset all" };
    juce::Label note;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PieceDefaultsEditor)
};

/** The Piece defaults page in its own window. */
class PieceDefaultsWindow : public juce::DocumentWindow
{
public:
    PieceDefaultsWindow (juce::PropertiesFile& settings, std::function<void()> onChange, std::function<void()> onClosed);
    void closeButtonPressed() override { closed(); }

private:
    std::function<void()> closed;
};

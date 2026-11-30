#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Core/InstrumentEdit.h"
#include "InstrumentPlayer.h"

/** The cell editor: a Mimic instrument (.mci) on the left, its zones, velocity layers
    and wave cells laid out as in Pearl's Instrument Editor, and another instrument on the
    right to take zones and cells from (a sidestick a library lacks, say). Cells can also come
    from WAV files, be removed, and a zone turned up or down, and the instrument given a picture;
    Save writes a new .mci. */
class InstrumentEditor : public juce::Component
{
public:
    explicit InstrumentEditor (juce::PropertiesFile& settings);
    ~InstrumentEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;   // the theme's colours

    bool hasUnsavedChanges() const { return dirty; }
    /** Opens an instrument on the left (or the right, with other); false with the reason shown. */
    bool open (const juce::File&, bool other = false);

    std::function<void (const juce::String&)> onTitleChange;
    InstrumentPlayer::Play onPlay;

    /** The zones, layers and cells of one instrument; click a cell to select and hear it,
        a zone's name to select the zone. */
    class CellGrid;

private:
    void choose (bool other);
    void save (bool askWhere);
    void writeTo (const juce::File&);
    void copyZone();
    void copyCell();
    void addWavs();
    void removeCell();
    void choosePicture();
    void autoMatch();
    void showZone();      // the picked zone's pitch and gain
    void hearZone();      // the picked cell, or the zone's hardest
    void changed();
    void refresh();
    void setStatus (const juce::String&);
    juce::File startFolder() const;

    juce::PropertiesFile& settings;
    std::unique_ptr<emk::InstrumentEdit> edit, source;
    juce::File file, sourceFile;
    bool dirty = false;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::GroupComponent leftGroup { {}, "INSTRUMENT" }, rightGroup { {}, "TAKE FROM" };
    juce::TextButton openButton { "Open .mci..." }, saveButton { "Save" }, saveAsButton { "Save as..." },
        openOtherButton { "Open .mci..." }, pictureButton { "Picture..." };
    juce::ImageComponent picture;   // the instrument's picture, as the Mimic shows it
    juce::Label leftTitle, rightTitle;
    std::unique_ptr<CellGrid> leftGrid, rightGrid;
    juce::Viewport leftView, rightView;
    juce::TextButton copyZoneButton { "<< Copy zone" }, copyCellButton { "<< Copy cell" },
        wavButton { "Add WAVs..." }, removeButton { "Remove cell" };
    juce::GroupComponent zoneGroup { {}, "PICKED ZONE" };
    juce::Label zoneName, pitchLabel { {}, "Pitch" }, gainLabel { {}, "Gain" };
    juce::Slider pitch, gain;
    juce::TextButton matchButton { "Auto match" }, resetButton { "Reset" };
    juce::Label status;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InstrumentEditor)
};

/** The cell editor in its own window. Closing it with unsaved changes asks first. */
class InstrumentEditorWindow : public juce::DocumentWindow
{
public:
    InstrumentEditorWindow (juce::PropertiesFile& settings, std::function<void()> onClosed);
    void closeButtonPressed() override;
    InstrumentEditor& editor() { return *page; }

private:
    InstrumentEditor* page;
    std::function<void()> closed;
};

#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Core/NameStyle.h"

/** Where Mimic files go, how instruments are named and what happens to the WAV hits after
    converting: the Settings window's Files and folders page, and the settings it keeps. */
namespace FileSettings
{
/** Where Convert (after a recording, and the queue) puts a kit's Mimic files. */
enum class Layout
{
    inKitFolder = 0,   // <Save to>/<kit>/Mimic: next to the kit's WAV hits (the default)
    perKit,            // <Save to>/Mimic/<kit>: every kit's instruments under one Mimic folder
    together,          // <Save to>/Mimic: every kit's instruments in one folder
    kitLib,            // <Save to>/<kit>/<kit>.lib: next to the WAV hits, ready for the Mimic's import
    libPerKit          // <Save to>/Mimic/<kit>.lib: a .lib folder per kit, under one Mimic folder
};

Layout layout (juce::PropertiesFile&);
emk::NameStyle names (juce::PropertiesFile&);
bool deleteWavs (juce::PropertiesFile&);

/** The folder a kit's Mimic files go in, by the layout. */
juce::File mimicFolder (Layout, const juce::File& saveTo, const juce::String& kitName);

/** After a recorded kit converted: removes the WAV hits (and their recording.txt) from every
    folder under kitFolder that the recorder made, those holding a recording.txt, then any folder
    left empty. A piece's mimic.txt and mimic.png stay. Nothing under keep (the Mimic files) is
    touched. Returns how many WAV files were removed. */
int removeRecordedWavs (const juce::File& kitFolder, const juce::File& keep);
} // namespace FileSettings

/** The Files and folders page. Every change is saved at once. */
class FileSettingsEditor : public juce::Component
{
public:
    explicit FileSettingsEditor (juce::PropertiesFile& settings);
    void paint (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;   // the theme's colours

    std::function<void()> onRenameLibrary;

private:
    void store();
    void showExamples();

    juce::PropertiesFile& settings;
    juce::GroupComponent folderGroup { {}, "MIMIC FILES" }, namesGroup { {}, "INSTRUMENT NAMES" },
        afterGroup { {}, "AFTER CONVERTING" }, libraryGroup { {}, "LIBRARY NAMES" };
    juce::Label layoutLabel { {}, "Put them in" }, layoutExample;
    juce::ComboBox layoutChoice;
    juce::Label caseLabel { {}, "Letters" }, libraryLabel { {}, "Library name" }, lengthLabel { {}, "Shorten to" };
    juce::ComboBox caseChoice, libraryChoice;
    juce::Slider maxLength;
    juce::Label nameExample;
    juce::ToggleButton deleteWavs { "Delete the WAV hits of a recorded kit once its Mimic files are built" };
    juce::Label deleteNote;
    juce::TextButton renameLibrary { "Rename a library..." };
    juce::Label renameNote;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FileSettingsEditor)
};

#include "FileSettings.h"
#include "Theme.h"
#include "../Core/BatchRecorder.h"

namespace FileSettings
{
namespace
{
constexpr const char* layoutKey = "mimicLayout";
constexpr const char* caseKey = "nameCase";
constexpr const char* libraryKey = "nameLibrary";
constexpr const char* lengthKey = "nameMaxLength";
constexpr const char* deleteKey = "deleteWavsAfterConvert";
} // namespace

Layout layout (juce::PropertiesFile& s)
{
    return (Layout) juce::jlimit (0, 4, s.getIntValue (layoutKey, 0));
}

emk::NameStyle names (juce::PropertiesFile& s)
{
    emk::NameStyle n;
    n.letterCase = (emk::NameStyle::Case) juce::jlimit (0, 3, s.getIntValue (caseKey, 0));
    n.library = (emk::NameStyle::Library) juce::jlimit (0, 2, s.getIntValue (libraryKey, 0));
    n.maxLength = juce::jlimit (0, 99, s.getIntValue (lengthKey, 0));
    return n;
}

bool deleteWavs (juce::PropertiesFile& s)
{
    return s.getBoolValue (deleteKey, false);
}

juce::File mimicFolder (Layout l, const juce::File& saveTo, const juce::String& kitName)
{
    const auto kit = emk::BatchRecorder::safeName (kitName);
    switch (l)
    {
        case Layout::perKit:   return saveTo.getChildFile ("Mimic").getChildFile (kit);
        case Layout::together: return saveTo.getChildFile ("Mimic");
        case Layout::kitLib:   return saveTo.getChildFile (kit).getChildFile (kit + ".lib");
        case Layout::libPerKit: return saveTo.getChildFile ("Mimic").getChildFile (kit + ".lib");
        case Layout::inKitFolder:
        default:               return saveTo.getChildFile (kit).getChildFile ("Mimic");
    }
}

int removeRecordedWavs (const juce::File& kitFolder, const juce::File& keep)
{
    if (! kitFolder.isDirectory())
        return 0;
    int removed = 0;
    for (const auto& info : kitFolder.findChildFiles (juce::File::findFiles, true, emk::BatchRecorder::zoneInfoFile))
    {
        const auto zone = info.getParentDirectory();
        if (keep != juce::File() && (zone == keep || zone.isAChildOf (keep)))
            continue;
        for (const auto& wav : zone.findChildFiles (juce::File::findFiles, false, "*.wav;*.WAV"))
            removed += wav.deleteFile() ? 1 : 0;
        info.deleteFile();
        if (zone.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
            zone.deleteFile();
    }
    return removed;
}
} // namespace FileSettings

//==============================================================================
FileSettingsEditor::FileSettingsEditor (juce::PropertiesFile& s) : settings (s)
{
    for (auto* g : { &folderGroup, &namesGroup, &afterGroup, &libraryGroup })
        addAndMakeVisible (g);

    layoutChoice.addItem ("The kit's folder, next to its WAV hits", 1);
    layoutChoice.addItem ("One Mimic folder, a folder per kit", 2);
    layoutChoice.addItem ("One Mimic folder, every kit together", 3);
    layoutChoice.addItem ("The kit's folder, as <kit>.lib (for the Mimic's import)", 4);
    layoutChoice.addItem ("One Mimic folder, a <kit>.lib per kit", 5);
    layoutChoice.setSelectedId ((int) FileSettings::layout (settings) + 1, juce::dontSendNotification);
    layoutChoice.setTooltip ("Where Convert puts a recorded kit's Mimic files (.mci). Choose folder... after a "
                             "recording still puts them anywhere else. A folder named <kit>.lib can be imported on the Mimic "
                             "as a whole (Settings > Files) without renaming it.");

    caseChoice.addItem ("As typed", 1);
    caseChoice.addItem ("UPPER CASE", 2);
    caseChoice.addItem ("lower case", 3);
    caseChoice.addItem ("Title Case", 4);
    libraryChoice.addItem ("Leave out", 1);
    libraryChoice.addItem ("Before the name", 2);
    libraryChoice.addItem ("After the name", 3);
    const auto n = FileSettings::names (settings);
    caseChoice.setSelectedId ((int) n.letterCase + 1, juce::dontSendNotification);
    libraryChoice.setSelectedId ((int) n.library + 1, juce::dontSendNotification);
    caseChoice.setTooltip ("How instrument names are written, on the Mimic and in the .mci file names.");
    libraryChoice.setTooltip ("Adds the piece's library name (the Library column) to its name, for telling the "
                              "same drum from two libraries apart on the Mimic.");

    maxLength.setSliderStyle (juce::Slider::LinearHorizontal);
    maxLength.setTextBoxStyle (juce::Slider::TextBoxRight, false, 150, 20);
    maxLength.setRange (0, 64, 1);
    maxLength.setDoubleClickReturnValue (true, 0);
    maxLength.textFromValueFunction = [] (double v)
        { return v < 1 ? juce::String ("Never shorten") : juce::String ((int) v) + " characters"; };
    maxLength.valueFromTextFunction = [] (const juce::String& t) { return (double) t.getIntValue(); };
    maxLength.setValue (n.maxLength, juce::dontSendNotification);
    maxLength.updateText();
    maxLength.setTooltip ("Shortens longer names, at a word break where one is close, so they fit the Mimic's "
                          "screen. Two names that come out the same get 2, 3... Double-click: never.");

    deleteWavs.setToggleState (FileSettings::deleteWavs (settings), juce::dontSendNotification);
    deleteWavs.setTooltip ("Frees the disk space the hits take (often several GB a kit). Without them, the kit "
                           "can't be converted again or finished with Record what's missing: it is recorded again.");
    deleteNote.setText ("Only hits eMIMICmkr recorded are removed, and only once every piece of the kit built "
                        "without errors. Convert WAV folder never deletes anything.",
                        juce::dontSendNotification);
    renameLibrary.setTooltip ("For instruments built with the wrong library name: renames a library in a folder of "
                              ".mci files, or on the Mimic, with the kits that load them.");
    renameLibrary.onClick = [this] { if (onRenameLibrary) onRenameLibrary(); };
    renameNote.setText ("Also renames instrument names that hold the library (SD3 - Kick).", juce::dontSendNotification);
    lookAndFeelChanged();
    deleteNote.setJustificationType (juce::Justification::topLeft);
    deleteNote.setMinimumHorizontalScale (1.0f);   // wraps instead of squeezing

    for (auto* c : { (juce::Component*) &layoutLabel, (juce::Component*) &layoutChoice, (juce::Component*) &layoutExample,
                     (juce::Component*) &caseLabel, (juce::Component*) &caseChoice, (juce::Component*) &libraryLabel,
                     (juce::Component*) &libraryChoice, (juce::Component*) &lengthLabel, (juce::Component*) &maxLength,
                     (juce::Component*) &nameExample, (juce::Component*) &deleteWavs, (juce::Component*) &deleteNote,
                     (juce::Component*) &renameLibrary, (juce::Component*) &renameNote })
        addAndMakeVisible (c);
    for (auto* l : { &layoutExample, &nameExample })
    {
        l->setMinimumHorizontalScale (1.0f);
    }

    layoutChoice.onChange = caseChoice.onChange = libraryChoice.onChange = [this] { store(); };
    maxLength.onValueChange = [this] { store(); };
    deleteWavs.onClick = [this] { store(); };
    showExamples();
    setSize (760, 548);
}

void FileSettingsEditor::store()
{
    settings.setValue ("mimicLayout", layoutChoice.getSelectedId() - 1);
    settings.setValue ("nameCase", caseChoice.getSelectedId() - 1);
    settings.setValue ("nameLibrary", libraryChoice.getSelectedId() - 1);
    settings.setValue ("nameMaxLength", (int) maxLength.getValue());
    settings.setValue ("deleteWavsAfterConvert", deleteWavs.getToggleState());
    settings.saveIfNeeded();
    showExamples();
}

void FileSettingsEditor::showExamples()
{
    const juce::File saveTo ("/Save to");
    const auto folder = FileSettings::mimicFolder (FileSettings::layout (settings), saveTo, "My Kit");
    layoutExample.setText ("Example: <Save to>" + folder.getFullPathName().fromFirstOccurrenceOf ("/Save to", false, false)
                               .replaceCharacter ('/', juce::File::getSeparatorChar()),
                           juce::dontSendNotification);
    const juce::String name = "6.5x14 DW Collector's Maple Snare";
    nameExample.setText ("Example: \"" + name + "\" from SD3 Drum Factory becomes \""
                             + FileSettings::names (settings).apply (name, "SD3 Drum Factory") + "\"",
                         juce::dontSendNotification);
}

void FileSettingsEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

namespace
{
constexpr int gap = 10, rowH = 28, frameTop = 22, frameSide = 10;

/** Lays out a group box of `rows` rows at the top of area; returns the space inside it. */
juce::Rectangle<int> groupBox (juce::Rectangle<int>& area, juce::GroupComponent& g, int rows)
{
    const auto frame = area.removeFromTop (frameTop + rows * rowH + 8);
    g.setBounds (frame);
    area.removeFromTop (6);
    return frame.withTrimmedTop (frameTop).reduced (frameSide, 0);
}

juce::Rectangle<int> nextRow (juce::Rectangle<int>& inside)
{
    return inside.removeFromTop (rowH).reduced (0, 2);
}
} // namespace

void FileSettingsEditor::lookAndFeelChanged()
{
    for (auto* l : { &deleteNote, &layoutExample, &nameExample, &renameNote })
        l->setColour (juce::Label::textColourId, Theme::current().text.withAlpha (0.7f));
}

void FileSettingsEditor::resized()
{
    auto area = getLocalBounds().reduced (gap);

    auto box = groupBox (area, folderGroup, 2);
    auto r = nextRow (box);
    layoutLabel.setBounds (r.removeFromLeft (130));
    layoutChoice.setBounds (r.removeFromLeft (std::min (r.getWidth(), 380)));
    layoutExample.setBounds (nextRow (box).withTrimmedLeft (130));

    box = groupBox (area, namesGroup, 5);
    r = nextRow (box);
    caseLabel.setBounds (r.removeFromLeft (130));
    caseChoice.setBounds (r.removeFromLeft (std::min (r.getWidth(), 220)));
    r = nextRow (box);
    libraryLabel.setBounds (r.removeFromLeft (130));
    libraryChoice.setBounds (r.removeFromLeft (std::min (r.getWidth(), 220)));
    r = nextRow (box);
    lengthLabel.setBounds (r.removeFromLeft (130));
    maxLength.setBounds (r);
    nameExample.setBounds (box.removeFromTop (2 * rowH));

    box = groupBox (area, afterGroup, 3);
    deleteWavs.setBounds (nextRow (box));
    deleteNote.setBounds (box.withTrimmedLeft (26));

    box = groupBox (area, libraryGroup, 1);
    r = nextRow (box);
    renameLibrary.setBounds (r.removeFromLeft (180));
    renameNote.setBounds (r.withTrimmedLeft (gap));
}

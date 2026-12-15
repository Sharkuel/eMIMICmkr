#include "MainComponent.h"
#include "Theme.h"
#include "../Core/BatchRecorder.h"
#include "../Core/WavToMci.h"
#include "../Core/HitRenderer.h"
#include "../Core/MimicImage.h"
#include "../Core/MimicKit.h"
#include "../Core/MimicDrive.h"
#include "../Core/LibraryRename.h"
#include "../Core/RecordQueue.h"
#include "PluginScanner.h"
#include <BinaryData.h>

namespace
{
constexpr double sampleRate = 44100.0;   // the Mimic's rate
constexpr int blockSize = 512;
constexpr const char* requestPage = "https://github.com/Sharkuel/eMIMICmkr/issues/new";

juce::File defaultOutputFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("eMIMICmkr");
}

class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioProcessorEditor* editor, const juce::String& name)
        : DocumentWindow (name, juce::Colours::black, DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setVisible (true);
    }

    void closeButtonPressed() override { setVisible (false); }
};

/** A table cell the user can type into. */
class EditableCell : public juce::Label
{
public:
    EditableCell() { setEditable (false, true, false); }
    std::function<void (const juce::String&)> onEdit;
    std::function<void()> onSelect;
    void textWasEdited() override { if (onEdit) onEdit (getText()); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onSelect) onSelect();   // clicking a cell picks its row, for "Listen to zone"
        Label::mouseDown (e);
    }
};

/** A piece's picture in the table: click for a menu, or drop an image file on it. */
class ImageCell : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    std::function<void()> onClick;
    std::function<void (const juce::File&)> onFile;
    juce::Image image;

    void paint (juce::Graphics& g) override
    {
        if (image.isValid())
        {
            g.drawImageWithin (image, 2, 1, getWidth() - 4, getHeight() - 2, juce::RectanglePlacement::centred);
            return;
        }
        g.setColour (findColour (juce::Label::textColourId).withAlpha (0.4f));
        g.setFont (12.0f);
        g.drawText ("add...", getLocalBounds(), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        if (onFile && ! files.isEmpty())
            onFile (juce::File (files[0]));
    }
};

/** What a control does, in a call-out bubble: a bold title over a paragraph. */
class HelpBubble : public juce::Component
{
public:
    HelpBubble (const juce::String& title, const juce::String& body)
    {
        text.append (title + "\n", juce::FontOptions (16.0f, juce::Font::bold), Theme::current().text);
        text.append (body, juce::FontOptions (14.0f), Theme::current().text.withAlpha (0.85f));
        text.setLineSpacing (3.0f);
        layout.createLayout (text, (float) width);
        setSize (width, (int) std::ceil (layout.getHeight()));
    }
    void paint (juce::Graphics& g) override { layout.draw (g, getLocalBounds().toFloat()); }

private:
    static constexpr int width = 360;
    juce::AttributedString text;
    juce::TextLayout layout;
};

/** Lies over the window while Help is on: outlines what can be explained and takes the clicks. */
class HelpOverlay : public juce::Component
{
public:
    std::function<void (juce::Point<int>)> onClick;
    std::vector<juce::Rectangle<int>> spots;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.12f));
        g.setColour (Theme::current().accent);
        for (const auto& r : spots)
            g.drawRect (r.expanded (2), 2);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onClick)
            onClick (e.getPosition());
    }
};

/** Runs work on a background thread behind a progress window with a Cancel button. */
class Job final : public juce::ThreadWithProgressWindow
{
public:
    Job (const juce::String& title, std::function<juce::String (ThreadWithProgressWindow&)> w,
         std::function<void (const juce::String&)> d)
        : ThreadWithProgressWindow (title, true, true), work (std::move (w)), done (std::move (d))
    {
    }

    void run() override { report = work (*this); }
    void threadComplete (bool) override { done (report); }

private:
    std::function<juce::String (ThreadWithProgressWindow&)> work;
    std::function<void (const juce::String&)> done;
    juce::String report;
};

/** AlertWindow::showAsync with MessageBoxOptions shows at most three buttons: given a fourth,
    JUCE's look and feel adds none at all. This takes any number, numbered the same way: the
    first button 1, the second 2 and so on, the last 0 (also Esc). */
void askAsync (const juce::MessageBoxOptions& o, std::function<void (int)> done)
{
    if (o.getNumButtons() <= 3)
        return juce::AlertWindow::showAsync (o, std::move (done));
    auto* w = new juce::AlertWindow (o.getTitle(), o.getMessage(), o.getIconType(), o.getAssociatedComponent());
    const int n = o.getNumButtons();
    for (int i = 0; i < n; ++i)
        w->addButton (o.getButtonText (i), i == n - 1 ? 0 : i + 1,
                      i == n - 1 ? juce::KeyPress (juce::KeyPress::escapeKey) : juce::KeyPress());
    w->enterModalState (true, juce::ModalCallbackFunction::create (std::move (done)), true);
}

/** A drum plugin's own kit map, from its state or a preset file: Superior Drummer 3 or BFD3.
    found is false when the data is neither's. */
emk::KitMap kitFromPluginData (const juce::MemoryBlock& data, juce::String& error, bool& found)
{
    found = true;
    if (const auto sd3 = emk::KitMap::sd3TextIn (data); sd3.isNotEmpty())
        return emk::KitMap::fromSd3 (sd3, error);
    if (const auto bfd3 = emk::KitMap::bfd3TextIn (data); bfd3.isNotEmpty())
        return emk::KitMap::fromBfd3 (bfd3, error);
    if (emk::KitMap::isModoState (data))
        return emk::KitMap::fromModo (data, error);
    if (const auto ugritone = emk::KitMap::ugritoneTextIn (data); ugritone.isNotEmpty())
        return emk::KitMap::fromUgritone (ugritone, error);
    if (const auto soundworks = emk::KitMap::soundworksTextIn (data); soundworks.isNotEmpty())
        return emk::KitMap::fromSoundworks (soundworks, error);
    if (const auto addictive = emk::KitMap::addictiveTextIn (data); addictive.isNotEmpty())
        return emk::KitMap::fromAddictive (addictive, error);
    if (const auto ml = emk::KitMap::mlDrumsTextIn (data); ml.isNotEmpty())
        return emk::KitMap::fromMlDrums (ml, error);
    if (const auto text = data.toString(); text.trimStart().startsWith ("%mapping"))
        return emk::KitMap::fromMdlTone (text, error);
    found = false;
    return {};
}
} // namespace

MainComponent::MainComponent()
{
    formats.addDefaultFormats();

    settingsOptions.applicationName = "eMIMICmkr";
    settingsOptions.filenameSuffix = ".settings";
    settingsOptions.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile> (settingsOptions);
    Theme::applySaved (settings->getValue (Theme::settingsKey(), Theme::toSaved ("eMIMICmkr", false)));
    pieceSettings = PieceDefaultsEditor::load (*settings);
    if (auto xml = settings->getXmlValue ("knownPlugins"))
        knownPlugins.recreateFromXml (*xml);
    // A plugin that crashed the last scan is named in this file; it goes on the skip list.
    juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (knownPlugins, scanCrashFile());
    if (auto xml = knownPlugins.createXml())
        settings->setValue ("knownPlugins", xml.get());
    knownPlugins.addChangeListener (this);
    knownPlugins.setCustomScanner (std::make_unique<OutOfProcessScanner>());

    audioDevices.initialiseWithDefaultDevices (0, 2);
    audioDevices.addAudioCallback (&player);

    for (auto* b : { &scanButton, &loadButton, &showButton, &auditionButton, &recordButton, &queueButton, &learnButton,
                     &findButton, &addButton, &removeButton, &loadMapButton, &saveMapButton, &namesButton, (juce::TextButton*) &convertButton, (juce::TextButton*) &kitButton,
                     (juce::TextButton*) &kitEditorButton })
        addAndMakeVisible (b);
    addAndMakeVisible (fitLimits);
    addAndMakeVisible (lighter);
    addAndMakeVisible (micsButton);
    micsButton.onClick = [this] { chooseMics(); };
    addAndMakeVisible (settingsButton);
    settingsButton.onClick = [this] { showSettings(); };
    settingsButton.setTooltip ("Kit pieces: defaults for each kind of piece (hits, velocities and length to record, "
                               "how long hits are kept, the kit slot's volume, tune and pan). Files and folders: where "
                               "Mimic files go, how instruments are named, and deleting WAV hits after converting.");
    showMics();
    lighter.setToggleState (settings->getBoolValue ("stockLimits", false), juce::dontSendNotification);
    lighter.onClick = [this]
    {
        settings->setValue ("stockLimits", lighter.getToggleState());
        table.updateContent();
        table.repaint();
    };
    lighter.setTooltip ("Sizes each instrument like Pearl's stock sounds (kick 48, snare 140, tom 70, cymbal 64, "
                        "ride 112 wave cells) instead of the Instrument Editor's limits. Use it if the Mimic "
                        "glitches with many instruments loaded.");
    convertButton.onClick = [this] { convertWavFolder(); };
    kitButton.onClick = [this] { buildMimicKit(); };
    kitEditorButton.onClick = [this] { showKitEditor(); };
    addAndMakeVisible (cellEditorButton);
    cellEditorButton.onClick = [this] { showCellEditor(); };
    cellEditorButton.setTooltip ("Opens the cell editor: an instrument's zones, velocity layers and wave cells, to take "
                                 "zones and cells from another instrument or from WAVs, remove cells or turn a zone up or down.");
    kitEditorButton.setTooltip ("Opens the kit editor: put instruments in a Mimic kit's slots and set their volume, "
                                "tune and mic levels and pans.");
    kitButton.setTooltip ("Makes a Mimic kit preset (.kit) from .mci files, starting from one of your own kits "
                          "so its pad settings carry over.");
    for (juce::Component* c : { (juce::Component*) &saveToButton, (juce::Component*) &saveToLabel,
                                (juce::Component*) &saveToPath, (juce::Component*) &stateButton })
        addAndMakeVisible (c);
    saveToButton.onClick = [this] { chooseOutputFolder(); };
    saveToPath.setMinimumHorizontalScale (0.5f);
    showOutputFolder();
    stateButton.onClick = [this] { showPluginRequestHelp(); };
    stateButton.setTooltip ("Saves what the plugin stores about its kit to a file and shows how to send it to us, "
                            "to teach eMIMICmkr to read this plugin's kits.");
    addAndMakeVisible (stateNote);
    stateNote.setJustificationType (juce::Justification::centredRight);
    stateNote.setFont (juce::FontOptions (13.0f));
    for (auto* b : { &allButton, &noneButton })
        addAndMakeVisible (b);
    allButton.onClick = [this] { setAllRecorded (true); };
    noneButton.onClick = [this] { setAllRecorded (false); };
    // The frames go behind the controls they hold.
    for (auto* group : { &midiGroup, &rowsGroup, &selectGroup, &builderGroup, &settingsGroup, &exportGroup })
    {
        addAndMakeVisible (group);
        group->toBack();
    }
    allButton.setTooltip ("Ticks Record on every row.");
    noneButton.setTooltip ("Clears Record on every row, so you can tick just the pieces you want.");
    logo = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
    status.setJustificationType (juce::Justification::topLeft);
    namesButton.onClick = [this] { readNoteNames(); };
    addAndMakeVisible (captureButton);
    captureButton.onClick = [this] { startCapture(); };
    captureButton.setTooltip ("Takes a screenshot to pick the selected piece's picture and name (read from the "
                              "picture's text) straight from the plugin's window.");
    audioDevices.addAudioCallback (&live);
    live.onPluginNote = [this] (int note)
    {
        lastPluginNoteMs = juce::Time::getMillisecondCounter();
        learnNote (note);
    };
    live.onHeardHit = [this] (const juce::AudioBuffer<float>& hit, double rate) { learnFromSound (hit, rate); };
    enableMidiInputs();   // the e-kit plays the plugin as soon as one is loaded
    fitLimits.setToggleState (settings->getBoolValue ("fitMimicLimits", true), juce::dontSendNotification);
    fitLimits.onClick = [this]
    {
        settings->setValue ("fitMimicLimits", fitLimits.getToggleState());
        table.updateContent();
        table.repaint();
    };
    for (juce::Component* c : { (juce::Component*) &pluginChoice, (juce::Component*) &pluginSearch,
                                (juce::Component*) &mapChoice,
                                (juce::Component*) &kitLabel, (juce::Component*) &kitName,
                                (juce::Component*) &hitsLabel, (juce::Component*) &hitsPerZone,
                                (juce::Component*) &table, (juce::Component*) &status })
        addAndMakeVisible (c);

    scanButton.onClick = [this] { scanPlugins(); };
    pluginSearch.setTextToShowWhenEmpty ("Search plugins", juce::Colours::grey);
    pluginSearch.setJustification (juce::Justification::centredLeft);
    pluginSearch.setTooltip ("Type part of a plugin's name or maker to narrow the list.");
    pluginSearch.onTextChange = [this] { refreshPluginChoices(); };
    pluginSearch.onReturnKey = [this] { pluginChoice.showPopup(); };
    loadButton.onClick = [this] { loadSelectedPlugin(); };
    showButton.onClick = [this] { showPluginWindow(); };
    auditionButton.addMouseListener (&listenClick, false);
    auditionButton.onClick = [this]
    {
        // Left of the button plays soft, right hard; the slider shows (and keeps) where it landed.
        if (std::exchange (listenClick.clicked, false))
            listenVelocity.setValue (juce::jlimit (1, 127, 1 + juce::roundToInt (juce::jlimit (0.0f, 1.0f, listenClick.at) * 126.0f)));
        auditionSelectedZone();
    };
    listenVelocity.setSliderStyle (juce::Slider::LinearHorizontal);
    listenVelocity.setTextBoxStyle (juce::Slider::TextBoxRight, false, 36, 20);
    listenVelocity.setRange (1, 127, 1);
    listenVelocity.setDoubleClickReturnValue (true, 127);
    listenVelocity.setValue (settings->getIntValue ("listenVelocity", 127), juce::dontSendNotification);
    listenVelocity.onValueChange = [this] { settings->setValue ("listenVelocity", (int) listenVelocity.getValue()); };
    addAndMakeVisible (listenVelocity);
    recordButton.onClick = [this] { recordKit(); };
    queueButton.onClick = [this] { showQueue(); };
    findButton.onClick = [this] { findNotes(); };
    addButton.onClick = [this] { addZone(); };
    removeButton.onClick = [this] { removeZone(); };
    loadMapButton.onClick = [this] { loadMapFile(); };
    saveMapButton.onClick = [this] { saveMapFile(); };
    // The main action, in the logo's red.
    recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffe20000));
    recordButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    learnButton.setClickingTogglesState (true);
    // Red while on, so it isn't left learning by mistake.
    learnButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc62828));
    learnButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    learnButton.onStateChange = [this]
    {
        const auto text = learnButton.getToggleState() ? "Learning..." : "Learn notes";
        if (learnButton.getButtonText() != text)
            learnButton.setButtonText (text);
    };
    learnButton.onClick = [this]
    {
        if (! learnButton.getToggleState())
        {
            live.setListening (false);
            return setStatus ("Stopped learning notes.");
        }
        startLearning();
    };

    mapChoice.addItem ("Note map: e-drum (Roland TD, hi-hat on CC4)", 1);
    mapChoice.addItem ("Note map: General MIDI", 2);
    // Kontakt keeps its libraries' kits encrypted, so their maps are built in: ids from 100.
    const auto kontakt = emk::KitMap::kontaktLibraries();
    for (int i = 0; i < kontakt.size(); ++i)
        mapChoice.addItem ("Note map: " + kontakt[i] + " (Kontakt)", 100 + i);
    mapChoice.setTextWhenNothingSelected ("Note map: your edits");
    mapChoice.onChange = [this, kontakt]
    {
        const int id = mapChoice.getSelectedId();
        if (id == 1) useMap (emk::KitMap::rolandEDrum());
        if (id == 2) useMap (emk::KitMap::generalMidi());
        if (id >= 100)
        {
            auto map = emk::KitMap::kontaktLibrary (kontakt[id - 100]);
            map.applyNames (drums, libraries);
            useMap (std::move (map));
        }
    };

    kitName.onTextChange = [this] { kitMap.kitName = kitName.getText(); saveMap(); };
    hitsPerZone.setInputRestrictions (3, "0123456789");
    hitsPerZone.setText (settings->getValue ("maxHitsPerZone", "127"));
    hitsPerZone.onTextChange = [this]
    {
        settings->setValue ("maxHitsPerZone", hitsPerZone.getText());
        table.updateContent();
        table.repaint();
    };

    auto& header = table.getHeader();
    header.addColumn ("Record", colOn, 60);
    header.addColumn ("Piece", colPiece, 110);
    header.addColumn ("Name on the Mimic", colMimicName, 200);
    header.addColumn ("Library", colLibrary, 140);
    header.addColumn ("Image", colImage, 60);
    header.addColumn ("Zone (file label)", colZone, 200);
    header.addColumn ("Note", colNote, 60);
    header.addColumn ("CC4", colCc4, 50);
    header.addColumn ("Hits", colHits, 50);
    header.addColumn ("Name in plugin", colName, 180);
    table.setRowHeight (24);
    header.setStretchToFitActive (true);   // the columns share the table's width, with no sideways scrolling
    table.getViewport()->setScrollBarsShown (true, false);

    if (auto xml = settings->getXmlValue ("kitMap"))
        useMap (emk::KitMap::fromValueTree (juce::ValueTree::fromXml (*xml)));
    else
        mapChoice.setSelectedId (1);

    loadDrums();
    refreshPluginChoices();
    setStatus ("Find your drum plugins to start.");
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->reopenLastPlugin();
    });
    setUpHelp();
    // Names for the layers of --export-mockup (and for screen readers).
    pluginChoice.setName ("Plugin");
    pluginSearch.setName ("Search plugins");
    mapChoice.setName ("Note map");
    kitName.setName ("Kit name");
    hitsPerZone.setName ("Most hits per zone");
    table.setName ("Kit pieces");
    status.setName ("Status");
    saveToPath.setName ("Save to folder");
    setName ("eMIMICmkr main window");
    lookAndFeelChanged();
    setSize (1180, 720);
}

void MainComponent::lookAndFeelChanged()
{
    // Colours of the theme (Settings > Theme) that the look doesn't give by itself.
    const auto& theme = Theme::current();
    stateNote.setColour (juce::Label::textColourId, theme.text.withAlpha (0.7f));
    helpButton.setColour (juce::TextButton::buttonOnColourId, theme.accent);
    helpButton.setColour (juce::TextButton::textColourOnId, theme.ink);
    repaint();
}

MainComponent::~MainComponent()
{
    setLive (false);
    knownPlugins.removeChangeListener (this);
    audioDevices.removeMidiInputDeviceCallback ({}, this);
    audioDevices.removeMidiInputDeviceCallback ({}, &live);
    audioDevices.removeAudioCallback (&live);
    audioDevices.removeAudioCallback (&player);
    player.setSource (nullptr);
    if (plugin != nullptr)
    {
        // Kept for next time: the kit loaded, its mixer, everything the plugin keeps in its state.
        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        lastStateFile().replaceWithData (state.getData(), state.getSize());
    }
    pluginWindow = nullptr;
    plugin = nullptr;
    settings->setValue ("reopeningPlugin", false);   // closed normally: reopen it next time
    settings->saveIfNeeded();
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
    if (logo.isValid())
        g.drawImageWithin (logo, logoArea.getX(), logoArea.getY(), logoArea.getWidth(), logoArea.getHeight(),
                           juce::RectanglePlacement::centred);
}

void MainComponent::resized()
{
    // One grid: a left column and the main area, 10 px apart. Buttons on their own are 32 high,
    // buttons and rows in a frame 27, and buttons side by side share a width.
    constexpr int gap = 10, bigH = 32, buttonH = 27, frameTop = 20, frameSide = 8, sideW = 186, buttonW = 130;
    auto area = getLocalBounds().reduced (16);

    // Left column: the logo, Listen to zone, the MIDI, ROWS, SELECT and BUILDER frames, and Capture
    // at the foot, level with the bottom of the frames beside it.
    auto side = area.removeFromLeft (sideW);
    area.removeFromLeft (gap);
    // Bottom strip, under the main area: status, the plugin request and Save state.
    auto bottom = area.removeFromBottom (bigH);
    area.removeFromBottom (gap);
    side.removeFromBottom (bigH + gap);
    logoArea = side.removeFromTop (110).withSizeKeepingCentre (110, 110);
    side.removeFromTop (gap);
    auditionButton.setBounds (side.removeFromTop (bigH));
    listenVelocity.setBounds (side.removeFromTop (buttonH));
    side.removeFromTop (gap);
    captureButton.setBounds (side.removeFromBottom (bigH));
    // A frame around rows of buttons; each row is shared out between its buttons.
    auto stack = [&] (juce::GroupComponent& group, std::initializer_list<std::initializer_list<juce::Component*>> rows)
    {
        auto frame = side.removeFromTop (frameTop + (int) rows.size() * buttonH + frameSide);
        group.setBounds (frame);
        auto inside = frame.withTrimmedTop (frameTop).reduced (frameSide, 0);
        for (const auto& items : rows)
        {
            auto row = inside.removeFromTop (buttonH).reduced (0, 1);
            const int w = (row.getWidth() - gap * ((int) items.size() - 1)) / (int) items.size();
            for (auto* c : items)
            {
                c->setBounds (row.removeFromLeft (w));
                row.removeFromLeft (gap);
            }
        }
        side.removeFromTop (gap);
    };
    stack (midiGroup, { { &namesButton }, { &learnButton }, { &findButton } });
    stack (rowsGroup, { { &addButton }, { &removeButton } });
    stack (selectGroup, { { &allButton, &noneButton } });
    stack (builderGroup, { { &convertButton }, { &kitButton }, { &kitEditorButton }, { &cellEditorButton } });

    // Top rows: plugin, then kit name and note map.
    auto row = area.removeFromTop (bigH);
    scanButton.setBounds (row.removeFromLeft (buttonW));
    row.removeFromLeft (gap);
    pluginSearch.setBounds (row.removeFromLeft (180));
    row.removeFromLeft (gap);
    helpButton.setBounds (row.removeFromRight (60));
    row.removeFromRight (gap);
    loadButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (gap);
    showButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (gap);
    pluginChoice.setBounds (row);

    area.removeFromTop (gap);
    row = area.removeFromTop (bigH);
    kitLabel.setBounds (row.removeFromLeft (70));
    kitName.setBounds (row.removeFromLeft (buttonW + gap + 180 - 70));   // ends where the search box does
    row.removeFromLeft (gap);
    saveMapButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (gap);
    loadMapButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (gap);
    mapChoice.setBounds (row);
    area.removeFromTop (gap);

    // Under the table: EXPORT SETTINGS and EXPORT, two rows each.
    auto boxes = area.removeFromBottom (frameTop + 2 * buttonH + frameSide);
    area.removeFromBottom (gap);
    table.setBounds (area);

    auto frame = boxes.removeFromRight (320);
    exportGroup.setBounds (frame);
    auto inside = frame.withTrimmedTop (frameTop).reduced (frameSide, 0).withHeight (2 * buttonH);
    auto buttons = inside.removeFromLeft (buttonW);
    settingsButton.setBounds (buttons.removeFromTop (buttonH).reduced (0, 1));
    queueButton.setBounds (buttons.removeFromTop (buttonH).reduced (0, 1));
    inside.removeFromLeft (gap);
    recordButton.setBounds (inside.reduced (0, 1));
    boxes.removeFromRight (gap);

    // Three columns: Mics over Most hits, the two limits' ticks... and Save to with Change.
    settingsGroup.setBounds (boxes);
    inside = boxes.withTrimmedTop (frameTop).reduced (frameSide, 0);
    row = inside.removeFromTop (buttonH).reduced (0, 1);
    micsButton.setBounds (row.removeFromLeft (190));
    row.removeFromLeft (gap);
    fitLimits.setBounds (row.removeFromRight (buttonW));
    row.removeFromRight (gap);
    lighter.setBounds (row);
    row = inside.removeFromTop (buttonH).reduced (0, 1);
    hitsLabel.setBounds (row.removeFromLeft (190 - 50));
    hitsPerZone.setBounds (row.removeFromLeft (50));
    row.removeFromLeft (gap);
    saveToButton.setBounds (row.removeFromRight (buttonW));
    row.removeFromRight (gap);
    saveToLabel.setBounds (row.removeFromLeft (60));
    saveToPath.setBounds (row);

    stateButton.setBounds (bottom.removeFromRight (buttonW));
    bottom.removeFromRight (gap);
    stateNote.setBounds (bottom.removeFromRight (420));
    bottom.removeFromRight (gap);
    status.setBounds (bottom);

    if (helpOverlay)
    {
        helpOverlay->setBounds (getLocalBounds());
        auto& spots = static_cast<HelpOverlay&> (*helpOverlay).spots;
        spots.clear();
        for (const auto& [c, text] : helpTexts)
            if (c->isVisible())
                spots.push_back (c->getBounds());
    }
}

void MainComponent::setUpHelp()
{
    addAndMakeVisible (helpButton);
    helpButton.setClickingTogglesState (true);
    helpButton.setTooltip ("Turns Help on: then click any button, box or column to read what it does.");
    helpButton.onClick = [this] { showHelp (helpButton.getToggleState()); };

    auto overlay = std::make_unique<HelpOverlay>();
    overlay->onClick = [this] (juce::Point<int> at) { explainAt (at); };
    helpOverlay = std::move (overlay);
    addChildComponent (*helpOverlay);

    auto add = [this] (juce::Component& c, const juce::String& title, const juce::String& body)
    {
        helpTexts.push_back ({ &c, title + "\n" + body });
    };
    add (scanButton, "Find plugins",
         "Looks through your plugin folders for VST3 plugins and lists them in the box to the right. Each plugin "
         "is opened on its own, so one that crashes is skipped instead of closing eMIMICmkr. Run it again after "
         "installing a new drum plugin.");
    add (pluginSearch, "Search plugins",
         "Type part of a plugin's name or maker to narrow the list. Press Enter to open the list.");
    add (pluginChoice, "Plugin list",
         "The plugins Find plugins found. Drum plugins come first. Pick the one whose kit you want to record, "
         "then click Load plugin.");
    add (showButton, "Show plugin",
         "Opens the loaded plugin's own window, to choose a kit, tweak sounds or click its drums while Learn "
         "notes is on. Your e-drum kit plays the plugin too.");
    add (loadButton, "Load plugin",
         "Loads the plugin picked in the list. For plugins eMIMICmkr knows (Superior Drummer 3, BFD3, Addictive "
         "Drums 2, MODO DRUM and others), click Read plugin afterwards to fill the table from its kit.");
    add (kitName, "Kit name",
         "Names the folders and files a recording makes. The Mimic shows each instrument by its Name on the "
         "Mimic, not by this.");
    add (mapChoice, "Note map",
         "Which MIDI note plays each drum zone. Pick a ready-made map (e-drum, General MIDI or a Kontakt "
         "library), or keep your own edits. Read plugin replaces it with the plugin's own kit when it can.");
    add (learnButton, "Learn notes",
         "While it's red, play a drum on your e-kit or click it in the plugin's window: the selected row takes "
         "that note and the next row is selected. Click it again to stop.");
    add (findButton, "Find notes",
         "Plays every note from 0 to 127 and marks rows whose note makes no sound in red, so you can spot "
         "zones that won't record anything.");
    add (namesButton, "Read plugin",
         "Reads the loaded plugin's kit: its pieces, their notes and, where the plugin says, the brand and "
         "model of each drum. Pick a kit in the plugin first.");
    add (captureButton, "Capture from plugin",
         "Takes a screenshot so you can drag a box around a drum in the plugin's window. That picture becomes "
         "the selected piece's image on the Mimic, and any text in it can become its name.");
    add (addButton, "Add row", "Adds a zone to the table, for a drum or articulation the map left out.");
    add (removeButton, "Remove row", "Removes the selected row from the table.");
    add (allButton, "All", "Ticks Record on every row. It shows ticked while every row is.");
    add (noneButton, "None",
         "Clears Record on every row, so you can tick only the pieces you want. Handy for big kits. It shows "
         "ticked while no row is.");
    add (loadMapButton, "Open map...",
         "Opens a note map saved with Save map..., or a Kontakt library's .nka map.");
    add (saveMapButton, "Save map...",
         "Saves the table (pieces, zones, notes, names) to a file, to reuse it later or share it.");
    add (table, "Kit table",
         "One row per zone the kit will record. Click a column (with Help on) to read about it.");
    add (convertButton, "Convert WAV folder",
         "Builds Mimic instruments (.mci) from folders of WAV hits you already have: a kit recorded earlier, "
         "an SDSE render or a WAV library. You can pick several folders at once.");
    add (kitEditorButton, "Kit editor",
         "Opens a page to edit a Mimic kit (.kit): drop .mci files on its 26 slots, turn slots on or off, and set "
         "each slot's volume and tune and each mic's level, pan and mute. A new kit starts from one of your own "
         "kits, so its pad settings carry over. Save writes the kit as <name>.mdp/[U] <name>.kit.");
    add (cellEditorButton, "Cell editor",
         "Opens a page to edit a Mimic instrument (.mci) cell by cell, as Pearl's Instrument Editor shows it: each "
         "zone, its velocity layers and their round robins. Open a second instrument on the right to take a zone or "
         "single cells from it (a sidestick one library lacks, from a similar drum in another), add WAV hits, remove "
         "cells, and turn a zone up or down to match. Click a cell to hear it.");
    add (kitButton, "Build Mimic kit",
         "Makes a Mimic kit preset (.kit) from .mci files. It starts from one of your own Mimic kits, so its pad "
         "settings carry over.");
    add (lighter, "Stock sound limits",
         "Sizes each instrument like Pearl's stock sounds (kick 48, snare 140, tom 70, cymbal 64, ride 112 wave "
         "cells) instead of the Instrument Editor's limits. Use it if the Mimic glitches with many instruments loaded.");
    add (micsButton, "Mics",
         "One mix (the default) records the plugin's main output as one sound. Separate mics records the close "
         "mics, overheads and room from the plugin's own outputs (route them there in the plugin, Superior "
         "Drummer 3: Mixer > output of each channel), and builds instruments the way Pearl's own are: kick, snare "
         "and toms with close + room mics, crashes with overheads + room, rides, hi-hats and percussion with all "
         "three. The Mimic's kit mixer then sets each mic's level. The files are 3 to 5 times bigger; the memory "
         "the Mimic preloads for them stays about the same.");
    add (settingsButton, "Settings...",
         "Kit pieces: defaults for each kind of piece (kick, snare, toms, hi-hat, ride, crashes, percussion): the most "
         "hits per zone, softest and hardest velocity and longest recording used when its rows are recorded, how "
         "long its hits are kept when built into Mimic instruments, and the volume, tune and pan its slot gets "
         "when Build Mimic kit or the Kit editor puts it in a kit. Files and folders: where a recorded kit's Mimic "
         "files go, how instrument names are written (case, library name, shortening), and whether its WAV hits "
         "are deleted once converted. Anything left at its default changes nothing.");
    add (saveToPath, "Save to", "Where recordings go: <this folder>/<kit name>, with the Mimic files in it.");
    add (saveToButton, "Change...", "Picks the folder recordings and Mimic files are saved to.");
    add (auditionButton, "Listen to zone",
         "Plays the selected row's note through the plugin. Where you click sets the velocity: the left end plays "
         "soft, the right end hard (127); the slider below shows it, and you can type an exact one there.");
    add (listenVelocity, "Velocity",
         "The velocity Listen to zone plays at, 1 to 127 (127 is the hardest hit), set by where you click the button "
         "or here: drag it or type a number. Double-click: 127.");
    add (fitLimits, "Fit Editor limits",
         "Keeps each instrument within the most wave cells the Mimic Instrument Editor allows (kick 64, snare 300, "
         "tom 200, cymbal 200, ride 300), sharing them out between its zones. With Stock sound limits on, it uses "
         "the smaller stock sizes instead. Leave it on unless you know you need more.");
    add (hitsPerZone, "Most hits per zone",
         "The most velocities recorded per zone, from loudest to softest. More hits give smoother dynamics but "
         "take longer to record.");
    add (recordButton, "Record kit",
         "Records every ticked row at several velocities. When it's done, it offers to build the Mimic "
         "instruments (.mci) from them, in the kit's folder or straight onto a USB stick for the Mimic.");
    add (queueButton, "Queue...",
         "Records several kits one after another, say overnight. Set up a kit in the plugin and its rows here, "
         "then Queue... > Add this kit; do the same for the next kit. Record the queue loads each kit in the "
         "plugin in turn, waits for it to sound, records it and makes its Mimic files in its Mimic folder. A kit "
         "leaves the queue once it's done, so a queue that stopped carries on where it was, keeping the hits "
         "already recorded. Superior Drummer 3 and BFD3 keep the kit in their state; with other plugins, check "
         "a queued kit really loads.");
    add (stateButton, "Save state...",
         "Explains how to ask us to add a plugin eMIMICmkr doesn't read yet, saves the plugin's state for the "
         "request and opens it on GitHub.");
    add (status, "Status", "What eMIMICmkr just did, or what it needs from you next.");

    columnHelp = {
        { colOn, "Record\nTicked rows are recorded. Untick zones you don't need." },
        { colPiece, "Piece\nWhich instrument this zone belongs to. Zones with the same piece become one Mimic instrument." },
        { colMimicName, "Name on the Mimic\nThe instrument name the Mimic shows. Double-click to type it." },
        { colLibrary, "Library\nThe library name the Mimic shows. It changes every piece from the same plugin library." },
        { colImage, "Image\nThe picture the Mimic shows. Click to choose, paste or capture one, or drop an image file on it." },
        { colZone, "Zone (file label)\nThe articulation, such as SNARE1 RIMSHOT. It decides which Mimic zone the hits go to." },
        { colNote, "Note\nThe MIDI note that plays this zone in the plugin. Double-click to type it, or use Learn notes." },
        { colCc4, "CC4\nFor hi-hats: the pedal position sent before the note, 127 closed to 0 open." },
        { colHits, "Hits\nHow many velocities this zone records. Double-click to set it; the piece's other zones share out the rest." },
        { colName, "Name in plugin\nWhat the plugin calls this note, for reference." },
    };
}

void MainComponent::showHelp (bool on)
{
    helpOverlay->setVisible (on);
    if (on)
    {
        resized();
        helpOverlay->toFront (false);
        helpButton.toFront (false);   // stays clickable, to turn Help off
        setStatus ("Help is on: click anything outlined to read what it does. Click Help again when you're done.");
    }
    else
    {
        setStatus ("Help is off.");
    }
}

void MainComponent::explainAt (juce::Point<int> at)
{
    auto show = [this] (const juce::String& text, juce::Rectangle<int> target)
    {
        auto bubble = std::make_unique<HelpBubble> (text.upToFirstOccurrenceOf ("\n", false, false),
                                                    text.fromFirstOccurrenceOf ("\n", false, false));
        juce::CallOutBox::launchAsynchronously (std::move (bubble), target, this);
    };
    if (table.getBounds().contains (at))
    {
        const auto x = at.x - table.getX() + table.getViewport()->getViewPositionX();
        const auto column = table.getHeader().getColumnIdAtX (x);
        if (const auto it = columnHelp.find (column); it != columnHelp.end())
        {
            const auto left = table.getX() + table.getHeader().getColumnPosition (table.getHeader().getIndexOfColumnId (column, true)).getX()
                              - table.getViewport()->getViewPositionX();
            return show (it->second, { left, table.getY(), table.getHeader().getColumnWidth (column), table.getHeader().getHeight() });
        }
    }
    for (const auto& [c, text] : helpTexts)
        if (c->isVisible() && c->getBounds().expanded (2).contains (at))
            return show (text, c->getBounds());
}

void MainComponent::setAllRecorded (bool on)
{
    for (auto& zone : kitMap.zones)
        zone.enabled = on;
    mapChoice.setSelectedId (0, juce::dontSendNotification);
    saveMap();
    table.updateContent();
    table.repaint();
    setStatus (on ? "Every row will be recorded." : "No row is ticked. Tick the pieces you want to record.");
}

void MainComponent::loadDrums()
{
    drums.clear();
    libraries.clear();
    if (auto xml = settings->getXmlValue ("drumNames"))
        for (auto* drum : xml->getChildIterator())
        {
            auto& info = drums[drum->getStringAttribute ("id")];
            info.name = drum->getStringAttribute ("name");
            info.image.fromBase64Encoding (drum->getStringAttribute ("image"));
        }
    if (auto xml = settings->getXmlValue ("libraryNames"))
        for (auto* library : xml->getChildIterator())
            libraries[library->getStringAttribute ("id")] = library->getStringAttribute ("name");
}

void MainComponent::saveDrums()
{
    juce::XmlElement xml ("DrumNames");
    for (const auto& [id, info] : drums)
        if (info.name.isNotEmpty() || info.image.getSize() > 0)
        {
            auto* drum = xml.createNewChildElement ("Drum");
            drum->setAttribute ("id", id);
            drum->setAttribute ("name", info.name);
            if (info.image.getSize() > 0)
                drum->setAttribute ("image", info.image.toBase64Encoding());
        }
    settings->setValue ("drumNames", &xml);
    juce::XmlElement libs ("LibraryNames");
    for (const auto& [id, name] : libraries)
        if (name.isNotEmpty())
        {
            auto* library = libs.createNewChildElement ("Library");
            library->setAttribute ("id", id);
            library->setAttribute ("name", name);
        }
    settings->setValue ("libraryNames", &libs);
}

void MainComponent::rememberDrum (int row)
{
    // Named or pictured once, a drum comes back that way in every kit that uses it.
    const auto& zone = kitMap.zones[row];
    if (zone.instrument.isEmpty())
        return;
    drums[zone.instrument] = { zone.name, zone.image };
    saveDrums();
}

void MainComponent::setLibrary (int row, const juce::String& name)
{
    // One library name for every piece from the same plugin library (all of them, for a kit
    // with no library IDs), remembered for that library.
    const auto id = kitMap.zones[row].libraryId();
    for (auto& z : kitMap.zones)
        if (z.libraryId() == id)
            z.library = name;
    if (id.isNotEmpty())
    {
        libraries[id] = name;
        saveDrums();
    }
}

void MainComponent::setImage (int row, const juce::Image& picture, const juce::File& source)
{
    if (! juce::isPositiveAndBelow (row, kitMap.zones.size()))
        return setStatus ("Pick a piece in the table first.");
    const auto png = emk::MimicImage::png (picture);
    if (png.getSize() == 0)
        return setStatus ("That isn't a picture eMIMICmkr can read (PNG, JPEG or GIF).");
    kitMap.setPieceImage (row, png);
    rememberDrum (row);
    saveMap();
    table.updateContent();
    table.repaint();
    setStatus (kitMap.zones[row].piece + " has a new picture (" + juce::String (emk::MimicImage::width) + "x"
               + juce::String (emk::MimicImage::height) + ").");
    if (source != juce::File())
        offerNameFrom (row, source);
}

void MainComponent::offerNameFrom (int row, const juce::File& picture)
{
    const auto name = emk::KitMap::nameFromFileName (picture.getFileName());
    if (name.isEmpty() || name == kitMap.zones[row].name)
        return;

    auto apply = [this, row, name]
    {
        if (! juce::isPositiveAndBelow (row, kitMap.zones.size()))
            return;
        kitMap.setPieceName (row, name);
        rememberDrum (row);
        saveMap();
        table.updateContent();
        table.repaint();
        setStatus (kitMap.zones[row].piece + " is now \"" + name + "\" on the Mimic.");
    };
    const auto mode = settings->getValue ("nameFromPicture", "ask");
    if (mode == "always")
        return apply();
    if (mode == "never")
        return;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Name it after the picture?")
                                      .withMessage ("Call " + kitMap.zones[row].piece + " \"" + name
                                                    + "\" on the Mimic, from the picture's file name?")
                                      .withButton ("Use the name")
                                      .withButton ("Always")
                                      .withButton ("No")
                                      .withAssociatedComponent (this),
                                  [this, apply] (int button)
    {
        if (button == 2)
            settings->setValue ("nameFromPicture", "always");
        if (button == 1 || button == 2)
            apply();
    });
}

void MainComponent::showImageMenu (int row)
{
    table.selectRow (row);
    juce::PopupMenu menu;
    menu.addItem (1, "Choose a picture...");
    menu.addItem (2, "Paste a picture");
    menu.addItem (3, "Capture from the screen...");
    menu.addItem (4, "Remove the picture", kitMap.zones[row].image.getSize() > 0);
    menu.addSeparator();
    menu.addItem (5, "Name pieces after their picture files", true, settings->getValue ("nameFromPicture") == "always");
    menu.showMenuAsync (juce::PopupMenu::Options(), [this, row] (int choice)
    {
        if (choice == 1)
        {
            chooser = std::make_unique<juce::FileChooser> ("Picture for " + kitMap.zones[row].piece, juce::File(),
                                                           "*.png;*.jpg;*.jpeg;*.gif");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, row] (const juce::FileChooser& fc)
            {
                if (fc.getResult() != juce::File())
                    setImage (row, juce::ImageFileFormat::loadFrom (fc.getResult()), fc.getResult());
            });
        }
        if (choice == 2)
        {
            juce::String error;
            juce::File source;
            const auto picture = ScreenTools::clipboardImage (error, &source);
            if (picture.isValid())
                setImage (row, picture, source);
            else
                setStatus (error);
        }
        if (choice == 3)
            startCapture (true);
        if (choice == 5)
            settings->setValue ("nameFromPicture", settings->getValue ("nameFromPicture") == "always" ? "ask" : "always");
        if (choice == 4)
        {
            kitMap.setPieceImage (row, {});
            rememberDrum (row);
            saveMap();
            table.updateContent();
            table.repaint();
        }
    });
}

void MainComponent::startCapture (bool wholeScreen)
{
    if (captureView != nullptr)
        return;
    // The plugin's own window, taken with the system's own calls: no screenshot tool, and other
    // windows on top don't matter. Failing that (or for "Capture from the screen..."), the screen.
    if (! wholeScreen && plugin != nullptr)
    {
        showPluginWindow();
        if (pluginWindow != nullptr && pluginWindow->isVisible())
        {
            pluginWindow->toFront (false);
            setStatus ("Taking a picture of the plugin's window...");
            juce::Timer::callAfterDelay (300, [safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe == nullptr || safe->captureView != nullptr)
                    return;
                juce::String error;
                const auto shot = safe->pluginWindow != nullptr ? ScreenTools::grabWindow (*safe->pluginWindow, error)
                                                                : juce::Image();
                if (shot.isValid())
                    safe->showCapture (shot, {});
                else
                    safe->startCapture (true);
            });
            return;
        }
    }

    // Out of the way while the screenshot is taken, so the plugin's window shows.
    auto* window = getTopLevelComponent();
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = displays.getDisplayForRect (pluginWindow != nullptr && pluginWindow->isVisible()
                                                          ? pluginWindow->getScreenBounds() : window->getScreenBounds());
    const auto area = display != nullptr ? display->totalArea : window->getScreenBounds();
    window->setVisible (false);
    setStatus ("Taking a screenshot...");
    juce::Timer::callAfterDelay (600, [safe = juce::Component::SafePointer<MainComponent> (this), area]
    {
        if (safe == nullptr)
            return;
        juce::String error;
        auto shot = ScreenTools::grabScreen (error);
        safe->getTopLevelComponent()->setVisible (true);
        if (! shot.isValid())
            return safe->setStatus (error);
        juce::Displays::Display where;
        where.totalArea = area;
        safe->showCapture (ScreenTools::displayPart (shot, where), area);
    });
}

void MainComponent::showCapture (const juce::Image& shot, juce::Rectangle<int> screenArea)
{
    // A screenshot fills its screen; a picture of the plugin's window opens in a window of its size.
    captureView = std::make_unique<ScreenTools::CaptureView> (shot);
    auto& view = *captureView;
    auto safe = juce::Component::SafePointer<MainComponent> (this);
    view.onBox = [safe] (const juce::Image& crop, juce::Point<int> at)
    {
        if (safe != nullptr)
            safe->useCapture (crop, at);
    };
    view.onClose = [safe]
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr || safe->captureView == nullptr)
                return;
            juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
            safe->captureView = nullptr;
            safe->getTopLevelComponent()->toFront (true);
        });
    };
    const bool fullScreen = ! screenArea.isEmpty();
    if (fullScreen)
    {
        view.setBounds (screenArea);
        view.addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
    }
    else
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* display = displays.getDisplayForRect (pluginWindow != nullptr ? pluginWindow->getScreenBounds()
                                                                                  : getScreenBounds());
        const auto room = (display != nullptr ? display->userArea : getScreenBounds()).reduced (40);
        // At its own size where it fits (a high-DPI picture has more pixels than the window has points).
        const double scale = display != nullptr ? display->scale : 1.0;
        auto size = juce::Rectangle<int> (juce::roundToInt (shot.getWidth() / scale),
                                          juce::roundToInt (shot.getHeight() / scale + ScreenTools::CaptureView::bannerHeight));
        size = size.getIntersection ({ 0, 0, room.getWidth(), room.getHeight() });
        view.setBounds (size.withCentre (pluginWindow != nullptr ? pluginWindow->getScreenBounds().getCentre()
                                                                 : room.getCentre())
                            .constrainedWithin (room));
        view.setName ("Capture from plugin");
        view.addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar | juce::ComponentPeer::windowHasTitleBar
                           | juce::ComponentPeer::windowHasCloseButton);
    }
    view.setVisible (true);
    if (fullScreen)
        juce::Desktop::getInstance().setKioskModeComponent (&view, false);
    view.toFront (true);
    view.grabKeyboardFocus();
    const int row = table.getSelectedRow();
    if (juce::isPositiveAndBelow (row, kitMap.zones.size()))
        view.setMessage ("Drag a box around " + kitMap.zones[row].piece + "'s picture or name in the plugin, "
                         "then choose what it is. Esc or right-click when done.");
    setStatus ({});
}

void MainComponent::useCapture (const juce::Image& crop, juce::Point<int> at)
{
    // The pieces, each with its first row.
    juce::StringArray pieces;
    juce::Array<int> rows;
    for (int i = 0; i < kitMap.zones.size(); ++i)
        if (! pieces.contains (kitMap.zones[i].piece))
        {
            pieces.add (kitMap.zones[i].piece);
            rows.add (i);
        }
    const int selected = table.getSelectedRow();
    const auto current = juce::isPositiveAndBelow (selected, kitMap.zones.size()) ? kitMap.zones[selected].piece : juce::String();

    juce::PopupMenu menu, pictures, names;
    for (int p = 0; p < pieces.size(); ++p)
    {
        pictures.addItem (1000 + p, pieces[p]);
        names.addItem (2000 + p, pieces[p]);
    }
    if (current.isNotEmpty())
    {
        menu.addItem (1, "Picture of " + current);
        menu.addItem (2, "Name of " + current + " (reads the text)");
    }
    menu.addSubMenu ("Picture of...", pictures);
    menu.addSubMenu ("Name of...", names);
    menu.addItem (3, "Library name for this kit (reads the text)");

    auto* view = captureView.get();
    menu.showMenuAsync (juce::PopupMenu::Options().withParentComponent (view)
                                                  .withTargetScreenArea ({ at.x, at.y, 1, 1 }),
                        [safe = juce::Component::SafePointer<MainComponent> (this), crop, rows, selected] (int choice)
    {
        if (safe == nullptr || choice == 0 || safe->captureView == nullptr)
            return;
        auto& self = *safe;
        const int row = choice == 1 || choice == 2 || choice == 3 ? selected
                      : choice >= 2000 ? rows[choice - 2000] : rows[choice - 1000];
        if (! juce::isPositiveAndBelow (row, self.kitMap.zones.size()))
            return;
        const auto piece = self.kitMap.zones[row].piece;
        if (choice == 1 || (choice >= 1000 && choice < 2000))
        {
            self.setImage (row, crop);
            self.captureView->setMessage ("Picture of " + piece + " set. Drag another box, or Esc when done.");
            return;
        }
        juce::String error;
        const auto text = ScreenTools::readText (crop, error);
        if (text.isEmpty())
        {
            self.captureView->setMessage (error.isNotEmpty() ? error : "No text found in that box. Try a box around just the name.");
            return;
        }
        if (choice == 3)
        {
            juce::StringArray done;
            for (int i = 0; i < self.kitMap.zones.size(); ++i)
                if (! done.contains (self.kitMap.zones[i].libraryId()))
                {
                    done.add (self.kitMap.zones[i].libraryId());
                    self.setLibrary (i, text);
                }
            self.captureView->setMessage ("Library name set to \"" + text + "\". Fix any misread letters in the table.");
        }
        else
        {
            self.kitMap.setPieceName (row, text);
            self.rememberDrum (row);
            self.captureView->setMessage ("Name of " + piece + " set to \"" + text + "\". Fix any misread letters in the table.");
        }
        self.saveMap();
        self.table.updateContent();
        self.table.repaint();
    });
}

juce::File MainComponent::outputFolder() const
{
    const auto chosen = settings->getValue ("outputFolder");
    return chosen.isNotEmpty() && juce::File::isAbsolutePath (chosen) ? juce::File (chosen) : defaultOutputFolder();
}

void MainComponent::chooseOutputFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Where should recordings and Mimic files go?", outputFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        const auto folder = fc.getResult();
        if (folder == juce::File())
            return;
        if (! folder.createDirectory() || ! folder.hasWriteAccess())
            return setStatus ("Can't write to " + folder.getFullPathName() + ".");
        settings->setValue ("outputFolder", folder.getFullPathName());
        showOutputFolder();
        setStatus ("Kits will be recorded to " + folder.getFullPathName() + "/<kit name>, with their Mimic files in "
                   "its Mimic folder.");
    });
}

void MainComponent::showOutputFolder()
{
    saveToPath.setText (outputFolder().getFullPathName(), juce::dontSendNotification);
    saveToPath.setTooltip (outputFolder().getFullPathName());
}

void MainComponent::showPluginRequestHelp()
{
    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::InfoIcon)
                       .withTitle ("Ask us to add a plugin")
                       .withMessage ("eMIMICmkr reads the kits of the plugins it knows (piece names, brands and "
                                     "models). To ask for another plugin, or for a kit it reads wrong:\n\n"
                                     "1. Load the plugin here and pick a kit in it.\n"
                                     "2. Click \"Save state...\" to save what the plugin stores about that kit as "
                                     "a .zip file.\n"
                                     "3. Click \"Open GitHub\". A request opens in your browser with the plugin's "
                                     "name filled in.\n"
                                     "4. Drag the .zip file into the request, say which kit you loaded, and submit it.\n\n"
                                     "You need a free GitHub account to send a request.")
                       .withButton ("Save state...")
                       .withButton ("Open GitHub")
                       .withButton ("Close")
                       .withAssociatedComponent (this);
    juce::AlertWindow::showAsync (options, [this] (int result)
    {
        if (result == 1)
            savePluginState();
        else if (result == 2)
            openPluginRequest();
    });
}

void MainComponent::openPluginRequest()
{
    const auto name = plugin != nullptr ? plugin->getName() : juce::String();
    auto url = juce::URL (requestPage).withParameter ("template", "plugin-request.yml");
    if (name.isNotEmpty())
        url = url.withParameter ("title", "Add plugin: " + name).withParameter ("plugin", name);
    // Also on the clipboard: on Linux the link goes to whatever app claims web links, which
    // isn't always a browser (Alexandre's opened a Claude sign-in page, 2026-10-16).
    juce::SystemClipboard::copyTextToClipboard (url.toString (true));
    setStatus (juce::String (url.launchInDefaultBrowser() ? "Opened" : "Couldn't open")
               + " the request page in your browser. Its address is copied too: if the wrong page opened, paste it "
                 "into your browser (it starts " + juce::String (requestPage) + ").");
}

void MainComponent::savePluginState()
{
    if (plugin == nullptr)
        return setStatus ("Load a plugin first, then save its state.");
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    // Zipped: GitHub takes .zip attachments but not a bare .bin.
    const auto base = emk::BatchRecorder::safeName (plugin->getName()) + " state";
    chooser = std::make_unique<juce::FileChooser> ("Save the plugin's state", outputFolder().getChildFile (base + ".zip"),
                                                   "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, state, base] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension (".zip");
        juce::ZipFile::Builder zip;
        zip.addEntry (new juce::MemoryInputStream (state, true), 9, base + ".bin", juce::Time::getCurrentTime());
        bool saved = false;
        if (auto out = file.createOutputStream(); out != nullptr && out->openedOk())
        {
            out->setPosition (0);
            out->truncate();
            saved = zip.writeToStream (*out, nullptr);
        }
        if (! saved)
            return setStatus ("Couldn't write " + file.getFullPathName() + ".");
        setStatus ("Saved the plugin's state to " + file.getFullPathName() + ".");
        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::InfoIcon)
                           .withTitle ("State saved")
                           .withMessage ("Saved to " + file.getFullPathName() + ".\n\nOpen the request on GitHub "
                                         "now, then drag this file into it.")
                           .withButton ("Open GitHub")
                           .withButton ("Later")
                           .withAssociatedComponent (this);
        juce::AlertWindow::showAsync (options, [this, file] (int result)
        {
            if (result == 1)
            {
                file.revealToUser();
                openPluginRequest();
            }
        });
    });
}

void MainComponent::setStatus (const juce::String& text)
{
    status.setText (text, juce::dontSendNotification);
}

void MainComponent::useMap (emk::KitMap map)
{
    if (map.kitName.isEmpty())
        map.kitName = kitMap.kitName;
    kitMap = std::move (map);
    if (const int openings = pieceSettings[emk::PieceDefaults::hiHat].hatOpenings; openings > 0)
        kitMap.setHatOpenings (openings);   // Settings > Kit pieces > Hi-hat
    kitName.setText (kitMap.kitName, juce::dontSendNotification);
    table.updateContent();
    table.repaint();
    saveMap();
}

void MainComponent::showSelection()
{
    int ticked = 0;
    for (const auto& zone : kitMap.zones)
        ticked += zone.enabled ? 1 : 0;
    allButton.setToggleState (ticked > 0 && ticked == kitMap.zones.size(), juce::dontSendNotification);
    noneButton.setToggleState (ticked == 0, juce::dontSendNotification);
}

void MainComponent::saveMap()
{
    showSelection();
    if (auto xml = kitMap.toValueTree().createXml())
        settings->setValue ("kitMap", xml.get());
}

void MainComponent::refreshPluginChoices()
{
    // Rebuilt after every scan step and search keystroke, so keep the user's pick (or the last
    // plugin loaded) selected. Drum plugins come first; anything else is listed below them, in
    // case a plugin doesn't call itself an instrument.
    auto keep = pluginChoice.getText();
    if (keep.isEmpty())
        keep = settings->getValue ("lastPlugin");
    const auto words = juce::StringArray::fromTokens (pluginSearch.getText().toLowerCase(), true);
    auto matches = [&words] (const juce::PluginDescription& d)
    {
        const auto text = (d.name + " " + d.manufacturerName + " " + d.pluginFormatName).toLowerCase();
        for (const auto& w : words)
            if (w.isNotEmpty() && ! text.contains (w))
                return false;
        return true;
    };

    pluginChoice.clear (juce::dontSendNotification);
    int id = 1, shown = 0, lastId = 0;
    const auto types = knownPlugins.getTypes();
    for (const bool instruments : { true, false })
    {
        bool headed = instruments;
        for (const auto& d : types)
            if (d.isInstrument == instruments && matches (d))
            {
                if (! headed)
                {
                    pluginChoice.addSectionHeading ("Other plugins");
                    headed = true;
                }
                const auto name = pluginLabel (d);
                pluginChoice.addItem (name, id);
                if (name == keep)
                    pluginChoice.setSelectedId (id, juce::dontSendNotification);
                lastId = id++;
                ++shown;
            }
    }
    if (shown == 1)
        pluginChoice.setSelectedId (lastId, juce::dontSendNotification);
    pluginChoice.setTextWhenNothingSelected (types.isEmpty() ? "Find plugins first"
                                             : shown == 0  ? "No plugin matches the search"
                                                           : juce::String (shown) + " plugins");
}

juce::String MainComponent::pluginLabel (const juce::PluginDescription& d)
{
    return d.name + " (" + d.pluginFormatName + ")";
}

juce::File MainComponent::scanCrashFile() const
{
    return settings->getFile().getSiblingFile ("eMIMICmkr-scan-crash.txt");
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Saved after every plugin the scan finds, so a crash later in the scan loses nothing.
    if (auto xml = knownPlugins.createXml())
        settings->setValue ("knownPlugins", xml.get());
    settings->saveIfNeeded();
    refreshPluginChoices();
}

void MainComponent::scanPlugins()
{
    // Each plugin is opened in a child process (OutOfProcessScanner); one that crashes is skipped.
    // The crash file is a second line of defence should the app itself go down mid-scan.
    auto* list = new juce::PluginListComponent (formats, knownPlugins, scanCrashFile(), settings.get(), true);
    list->setSize (700, 500);

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (list);
    o.dialogTitle = "Find plugins";
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();

    setStatus ("Scan your plugin folders, then close the window and pick a plugin.");
}

juce::File MainComponent::lastStateFile() const
{
    return settings->getFile().getSiblingFile ("eMIMICmkr-last-plugin-state.bin");
}

void MainComponent::reopenLastPlugin()
{
    const auto last = settings->getValue ("lastPlugin");
    juce::MemoryBlock state;
    if (last.isEmpty() || pluginChoice.getText() != last || ! lastStateFile().loadFileAsData (state))
        return;
    // Set while a plugin is open and cleared when eMIMICmkr quits normally. Still set now means the
    // last session ended with the plugin open, without quitting: it crashed, or it hung (MODO DRUM
    // through yabridge can keep the app all but frozen) and was killed. Reopening it would most
    // likely do the same again, so it's left closed this once.
    if (settings->getBoolValue ("reopeningPlugin", false))
    {
        settings->setValue ("reopeningPlugin", false);
        settings->saveIfNeeded();
        return setStatus ("eMIMICmkr didn't close normally last time, with " + last + " open, so it was left "
                          "closed. Load it with the Load button.");
    }
    // Shift held at start-up, or eMIMICmkr --no-plugin: start without it.
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown()
        || juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--no-plugin"))
        return setStatus (last + " was left closed. Load it with the Load button.");
    loadSelectedPlugin (&state);
    if (plugin != nullptr)
        setStatus ("Reopened " + plugin->getName() + " as it was when eMIMICmkr closed. Should it ever keep "
                   "eMIMICmkr from responding, close eMIMICmkr: it starts without the plugin next time.");
}

void MainComponent::loadSelectedPlugin (const juce::MemoryBlock* state)
{
    const auto chosen = pluginChoice.getText();
    juce::PluginDescription desc;
    bool found = false;
    for (const auto& d : knownPlugins.getTypes())   // getTypes() returns a copy: keep our own
        if (pluginLabel (d) == chosen)
        {
            desc = d;
            found = true;
        }
    if (chosen.isEmpty() || ! found)
    {
        setStatus ("Pick a plugin first.");
        return;
    }
    settings->setValue ("lastPlugin", chosen);
    // Written before the plugin opens, so a crash or a kill from here on is known at the next start.
    settings->setValue ("reopeningPlugin", true);
    settings->saveIfNeeded();

    setLive (false);
    pluginWindow = nullptr;
    plugin = nullptr;
    juce::String error;
    plugin = formats.createPluginInstance (desc, sampleRate, blockSize, error);
    if (plugin == nullptr)
    {
        setStatus ("Could not load the plugin: " + error);
        return;
    }
    plugin->prepareToPlay (sampleRate, blockSize);
    if (state != nullptr)
        plugin->setStateInformation (state->getData(), (int) state->getSize());
    if (kitName.isEmpty())
    {
        auto program = plugin->getProgramName (plugin->getCurrentProgram()).trim();
        kitName.setText (program.isNotEmpty() ? program : plugin->getName(), juce::sendNotification);
    }
    showPluginWindow();
    setLive (true);
    setStatus ("Loaded " + plugin->getName() + ". Load a kit in the plugin window, set its MIDI map to match "
               "the note map here, then listen to a zone or record the kit.");
}

void MainComponent::showPluginWindow()
{
    if (plugin == nullptr)
        return;
    if (pluginWindow == nullptr)
    {
        // Some plugins (MODO DRUM through yabridge) crash if they're asked to play while their
        // window is being built, and may change their outputs when it opens: pause them for it,
        // and prepare them again afterwards.
        const bool wasLive = live.getProcessor() != nullptr;
        setLive (false);
        if (auto* editor = plugin->createEditorIfNeeded())
            pluginWindow = std::make_unique<PluginWindow> (editor, plugin->getName());
        if (wasLive)
            setLive (true);
    }
    if (pluginWindow != nullptr)
        pluginWindow->setVisible (true);
}

void MainComponent::auditionSelectedZone()
{
    const int row = table.getSelectedRow();
    if (plugin == nullptr || ! juce::isPositiveAndBelow (row, kitMap.zones.size()))
    {
        setStatus (plugin == nullptr ? "Load a plugin first." : "Pick a zone in the table first.");
        return;
    }

    setLive (false);
    const auto zone = kitMap.zones[row];
    const int velocity = (int) listenVelocity.getValue();
    juce::AudioBuffer<float> hit;
    {
        emk::HitRenderer renderer (*plugin, renderSettings());
        hit = emk::HitRenderer::mixDown (renderer.renderHit (zone.note, velocity, zone.cc4));
    }
    plugin->prepareToPlay (sampleRate, blockSize);
    setLive (true);

    if (hit.getNumSamples() == 0)
    {
        setStatus ("The plugin stayed silent on note " + juce::String (zone.note) + ".");
        return;
    }

    // Play it back in stereo (the same mono hit on both sides) and keep a copy to inspect.
    auto file = outputFolder().getChildFile ("listen.wav");
    emk::BatchRecorder::writeWav (file, hit, sampleRate);
    juce::AudioBuffer<float> stereo (2, hit.getNumSamples());
    stereo.copyFrom (0, 0, hit, 0, 0, hit.getNumSamples());
    stereo.copyFrom (1, 0, hit, 0, 0, hit.getNumSamples());
    player.setSource (nullptr);
    playing = std::make_unique<juce::MemoryAudioSource> (stereo, true, false);
    player.setSource (playing.get());

    setStatus (zone.piece + " " + zone.label + ", note " + juce::String (zone.note) + " at velocity " + juce::String (velocity) + ": "
               + juce::String (hit.getNumSamples() / sampleRate, 2) + " s. Saved to " + file.getFullPathName());
}

void MainComponent::showMics()
{
    const bool on = settings->getBoolValue ("separateMics", false);
    micsButton.setButtonText (on ? (settings->getBoolValue ("mixMics", false) ? "Mics: separate, built as one"
                                                                                : "Mics: separate")
                                 : "Mics: one mix");
}

emk::HitRenderer::Settings::MicBuses MainComponent::micBuses() const
{
    emk::HitRenderer::Settings::MicBuses mics;
    if (plugin == nullptr || ! settings->getBoolValue ("separateMics", false))
        return mics;
    const auto names = emk::HitRenderer::outputBusNames (*plugin);
    mics.close = names.indexOf (settings->getValue ("micClose"));
    mics.overheads = names.indexOf (settings->getValue ("micOverheads"));
    mics.room = names.indexOf (settings->getValue ("micRoom"));
    return mics;
}

emk::HitRenderer::Settings MainComponent::renderSettings() const
{
    emk::HitRenderer::Settings s;
    s.sampleRate = sampleRate;
    s.blockSize = blockSize;
    s.mics = micBuses();
    return s;
}

juce::StringPairArray MainComponent::outputNames() const
{
    juce::StringPairArray given;
    if (plugin == nullptr)
        return given;
    for (const auto& line : juce::StringArray::fromLines (settings->getValue ("outputNames " + plugin->getName())))
        if (line.containsChar ('\t') && line.fromFirstOccurrenceOf ("\t", false, false).isNotEmpty())
            given.set (line.upToFirstOccurrenceOf ("\t", false, false), line.fromFirstOccurrenceOf ("\t", false, false));
    return given;
}

void MainComponent::nameOutputs()
{
    if (plugin == nullptr)
        return;
    const auto names = emk::HitRenderer::outputBusNames (*plugin);
    const auto given = outputNames();
    auto* w = new juce::AlertWindow ("Name outputs",
                                     "What " + plugin->getName() + " sends to each output, as routed in its own "
                                     "mixer (\"Overheads\", \"Room\"...). The plugin only gives the hosts generic "
                                     "names, so these are yours, kept for this plugin. Leave one empty to show its "
                                     "own name.",
                                     juce::MessageBoxIconType::NoIcon, this);
    for (const auto& n : names)
        w->addTextEditor (n, given[n], n);
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, names] (int result)
    {
        if (result == 1)
        {
            juce::StringArray lines;
            for (const auto& n : names)
                if (const auto label = w->getTextEditorContents (n).trim().removeCharacters ("\t\r\n"); label.isNotEmpty())
                    lines.add (n + "\t" + label);
            settings->setValue ("outputNames " + plugin->getName(), lines.joinIntoString ("\n"));
        }
        chooseMics();
    }), true);
}

void MainComponent::chooseMics()
{
    if (plugin == nullptr)
        return setStatus ("Load a plugin first: the mics are picked from its outputs.");
    const auto names = emk::HitRenderer::outputBusNames (*plugin);
    const auto given = outputNames();
    juce::StringArray choices { "(none)" };
    for (const auto& n : names)
        choices.add (given[n].isNotEmpty() ? given[n] + " (" + n + ")" : n);

    auto* w = new juce::AlertWindow ("Mics",
                                     "Separate mics records the close mics, the overheads and the room from "
                                     + plugin->getName() + "'s own outputs. In the plugin, send every close mic "
                                     "to one output, the overheads to another and the room mics to a third; "
                                     "the main output then plays nothing.\n\nOne mix records the main output, "
                                     "as before.",
                                     juce::MessageBoxIconType::NoIcon, this);
    auto pick = [&] (const char* key, const juce::String& label, int fallback)
    {
        w->addComboBox (key, choices, label);
        auto* box = w->getComboBoxComponent (key);
        const int at = names.indexOf (settings->getValue (key));
        box->setSelectedItemIndex (at >= 0 ? at + 1 : juce::jmin (fallback, choices.size() - 1), juce::dontSendNotification);
    };
    pick ("micClose", "Close mics", 1);
    pick ("micOverheads", "Overheads", 2);
    pick ("micRoom", "Room", 3);
    auto mix = std::make_unique<juce::ToggleButton> ("Build them as one mix anyway (for a Mimic that won't play them apart)");
    mix->setSize (420, 24);
    mix->setToggleState (settings->getBoolValue ("mixMics", false), juce::dontSendNotification);
    w->addCustomComponent (mix.get());
    w->addButton ("Separate mics", 1);
    w->addButton ("One mix", 2);
    w->addButton ("Name outputs...", 3);
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, names, mix = std::move (mix)] (int result)
    {
        if (result == 1)
        {
            for (auto* key : { "micClose", "micOverheads", "micRoom" })
            {
                const int at = w->getComboBoxComponent (key)->getSelectedItemIndex() - 1;
                settings->setValue (key, juce::isPositiveAndBelow (at, names.size()) ? names[at] : juce::String());
            }
            settings->setValue ("separateMics", true);
            settings->setValue ("mixMics", mix->getToggleState());
            const auto m = micBuses();
            setStatus (m.enabled() ? "Separate mics: kits are recorded as close, overhead and room channels."
                                   : "Pick at least one output for the mics.");
            if (! m.enabled())
                settings->setValue ("separateMics", false);
        }
        else if (result == 2)
        {
            settings->setValue ("separateMics", false);
            setStatus ("One mix: kits are recorded from the plugin's main output.");
        }
        else if (result == 3)
        {
            // Back in this menu after naming, with the outputs picked here still picked.
            for (auto* key : { "micClose", "micOverheads", "micRoom" })
            {
                const int at = w->getComboBoxComponent (key)->getSelectedItemIndex() - 1;
                settings->setValue (key, juce::isPositiveAndBelow (at, names.size()) ? names[at] : juce::String());
            }
            juce::MessageManager::callAsync ([this] { nameOutputs(); });
            return;
        }
        showMics();
    }), true);
}

void MainComponent::recordKit()
{
    if (plugin == nullptr)
    {
        setStatus ("Load a plugin first.");
        return;
    }
    if (kitMap.kitName.trim().isEmpty())
    {
        setStatus ("Give the kit a name first; it names the folders and files.");
        return;
    }

    auto s = recordSettings();
    if (settings->getBoolValue ("separateMics", false) && ! s.render.mics.enabled())
        return setStatus ("Separate mics is on, but " + plugin->getName() + " has none of the outputs picked for them. "
                          "Pick them again with the Mics button.");

    // Hits already recorded the same way can be kept: to finish a recording that stopped, or
    // after changing a few rows.
    const auto plan = emk::BatchRecorder::plan (kitMap, s, outputFolder(), plugin->getName());
    if (plan.kept == 0)
        return startRecording (kitMap, s);
    const auto folder = outputFolder().getChildFile (emk::BatchRecorder::safeName (kitMap.kitName));
    juce::String what;
    what << plan.kept << " hits of " << kitMap.kitName << " are already recorded the same way in\n"
         << folder.getFullPathName() << "\n\n";
    if (plan.toRecord == 0)
        what << "Nothing is missing or changed.";
    else
        what << plan.toRecord << " hits are missing or changed (" << plan.zonesChanged + plan.zonesNew
             << (plan.zonesChanged + plan.zonesNew == 1 ? " zone)." : " zones).");
    what << "\n\nRecord only those, or everything again? Record everything again if you changed the sound in the "
            "plugin (another kit, mic or effect): eMIMICmkr can't tell.";
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Keep what's recorded?")
                                      .withMessage (what)
                                      .withButton (plan.toRecord == 0 ? "Keep it all" : "Record what's missing")
                                      .withButton ("Record everything again")
                                      .withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [this, map = kitMap, s] (int button) mutable
    {
        if (button == 0)
            return;
        s.keepExisting = button == 1;
        startRecording (map, s);
    });
}

emk::BatchRecorder::Settings MainComponent::recordSettings()
{
    emk::BatchRecorder::Settings s;
    s.hitsPerZone = maxHits();
    s.fitMimicLimits = fitLimits.getToggleState();
    s.stockLimits = lighter.getToggleState();
    s.render = renderSettings();
    s.pieces = pieceDefaults();
    return s;
}

int MainComponent::maxHitsFor (int row) const
{
    if (! juce::isPositiveAndBelow (row, kitMap.zones.size()))
        return maxHits();
    emk::BatchRecorder::Settings s;
    s.hitsPerZone = maxHits();
    s.pieces = pieceSettings;
    return juce::jlimit (1, 999, s.hitsFor (kitMap.zones.getReference (row)));
}

juce::File MainComponent::mimicFolderFor (const juce::File& saveTo, const juce::String& kit) const
{
    return FileSettings::mimicFolder (FileSettings::layout (*settings), saveTo, kit);
}

juce::String MainComponent::afterConverting (const juce::File& kitFolder, const juce::File& outDir, bool allBuilt)
{
    if (! FileSettings::deleteWavs (*settings))
        return {};
    if (! allBuilt)
        return "\nThe WAV hits were kept, since not every piece built.";
    const int n = FileSettings::removeRecordedWavs (kitFolder, outDir);
    return n > 0 ? "\nDeleted the " + juce::String (n) + " WAV hits (Settings > Files and folders)." : juce::String();
}

void MainComponent::showSettings()
{
    if (settingsWindow == nullptr)
        settingsWindow = std::make_unique<SettingsWindow> (*settings,
            [this]
            {
                const int openingsBefore = pieceSettings[emk::PieceDefaults::hiHat].hatOpenings;
                pieceSettings = PieceDefaultsEditor::load (*settings);
                // The hi-hat's openings show as rows: set back to five when the setting goes back to default.
                const int openings = pieceSettings[emk::PieceDefaults::hiHat].hatOpenings;
                if (openings != openingsBefore && kitMap.setHatOpenings (openings > 0 ? openings : 5) > 0)
                    saveMap();
                table.updateContent();
                table.repaint();
            },
            [this] { settingsWindow.reset(); },
            [this] { renameLibrary(); });
    settingsWindow->toFront (true);
}

void MainComponent::renameLibrary()
{
    const auto drive = mimicDrive();
    chooser = std::make_unique<juce::FileChooser> ("Pick the folder whose instruments to rename (your Mimic folder renames them on the Mimic)",
                                                   drive != juce::File() ? drive : outputFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this, drive] (const juce::FileChooser& c)
    {
        const auto folder = c.getResult();
        if (! folder.isDirectory())
            return;
        // The Mimic's kits load its instruments by name and library, so they follow too.
        juce::Array<juce::File> folders { folder };
        if (drive != juce::File() && folder.isAChildOf (drive) && drive.getChildFile ("Kits").isDirectory())
            folders.add (drive.getChildFile ("Kits"));

        auto found = std::make_shared<std::map<juce::String, int>>();
        runJob ("Reading the libraries", [folders, found] (juce::ThreadWithProgressWindow& w)
        {
            *found = emk::LibraryRename::libraries (folders, [&w] (double done)
                { w.setProgress (done); return ! w.threadShouldExit(); });
            return juce::String();
        },
        [this, folders, folder, found] (const juce::String&)
        {
            juce::StringArray names, items;
            for (const auto& [name, count] : *found)
                if (name.isNotEmpty())
                {
                    names.add (name);
                    items.add (name + "  (" + juce::String (count) + (count == 1 ? " instrument)" : " instruments)"));
                }
            if (names.isEmpty())
                return setStatus ("No instrument in " + folder.getFullPathName() + " has a library name.");

            renameDialog = std::make_unique<juce::AlertWindow> ("Rename a library",
                "Gives the instruments of a library in " + folder.getFullPathName() + " a new library name, and their "
                "names too where the library is part of them. The kits there that load them and the recordings' "
                "mimic.txt follow.", juce::MessageBoxIconType::NoIcon, this);
            renameDialog->addComboBox ("from", items, "Library");
            renameDialog->addTextEditor ("to", {}, "New name");
            renameDialog->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
            renameDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            renameDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this, folders, names] (int button)
            {
                const auto from = names[renameDialog->getComboBoxComponent ("from")->getSelectedItemIndex()];
                const auto to = renameDialog->getTextEditorContents ("to").trim();
                juce::MessageManager::callAsync ([this] { renameDialog = nullptr; });
                if (button != 1 || to.isEmpty() || to == from)
                    return;
                runJob ("Renaming " + from + " to " + to, [folders, from, to] (juce::ThreadWithProgressWindow& w)
                {
                    const auto report = emk::LibraryRename::rename (folders, from, to, [&w] (double done)
                        { w.setProgress (done); return ! w.threadShouldExit(); });
                    return "Renamed the library " + from + " to " + to + ".\n" + report.toString();
                },
                [this] (const juce::String& report) { setStatus (report); });
            }), false);
        });
    });
}

void MainComponent::showQueue()
{
    const auto entries = emk::RecordQueue::list (outputFolder());
    juce::String what;
    if (entries.empty())
        what << "No kits are queued.\n\n";
    else
    {
        what << "Queued, recorded in this order:\n";
        for (size_t i = 0; i < entries.size(); ++i)
            what << "  " << (int) i + 1 << ". " << entries[i].kitName << "  (" << entries[i].pluginName << ", "
                 << entries[i].map.zones.size() << " rows)\n";
        what << "\n";
    }
    what << "Add this kit keeps the plugin's kit as it is now and the rows below, under the name "
         << (kitMap.kitName.isNotEmpty() ? kitMap.kitName.quoted() : juce::String ("you give it"))
         << ". Record the queue then records every kit in turn with the export settings here, and makes its "
            "Mimic files.";
    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::QuestionIcon)
                       .withTitle ("Record several kits")
                       .withMessage (what)
                       .withButton ("Add this kit");
    if (! entries.empty())
        options = options.withButton ("Record the queue").withButton ("Clear the queue");
    options = options.withButton ("Close").withAssociatedComponent (this);
    askAsync (options, [this, queued = ! entries.empty()] (int button)
    {
        if (button == 1)
            return addToQueue();
        if (! queued)
            return;
        if (button == 2)
            return runQueue();
        if (button == 3)
        {
            for (const auto& e : emk::RecordQueue::list (outputFolder()))
                emk::RecordQueue::remove (e);
            setStatus ("Cleared the queue.");
        }
    });
}

void MainComponent::addToQueue()
{
    if (plugin == nullptr)
        return setStatus ("Load a plugin first, and the kit in it.");
    if (kitMap.kitName.trim().isEmpty())
        return setStatus ("Give the kit a name first; it names the folders and files.");
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto result = emk::RecordQueue::add (outputFolder(), plugin->getName(), state, kitMap);
    if (result.failed())
        return setStatus (result.getErrorMessage());
    const auto n = emk::RecordQueue::list (outputFolder()).size();
    setStatus ("Queued " + kitMap.kitName + " (" + juce::String ((int) n) + (n == 1 ? " kit" : " kits")
               + " in the queue). Load the next kit in the plugin, set its rows, give it a name and add it too, "
                 "or Queue... > Record the queue.");
}

void MainComponent::runQueue()
{
    if (plugin == nullptr)
        return setStatus ("Load the plugin the kits were queued with first.");
    const auto entries = emk::RecordQueue::list (outputFolder());
    if (entries.empty())
        return setStatus ("No kits are queued.");
    auto s = recordSettings();
    if (settings->getBoolValue ("separateMics", false) && ! s.render.mics.enabled())
        return setStatus ("Separate mics is on, but " + plugin->getName() + " has none of the outputs picked for them. "
                          "Pick them again with the Mics button.");
    s.keepExisting = true;   // a queue that stopped carries on
    juce::MemoryBlock before;
    plugin->getStateInformation (before);
    player.setSource (nullptr);
    runJob ("Recording the queue", [this, entries, s, before, root = outputFolder(), light = lighter.getToggleState()]
                                   (juce::ThreadWithProgressWindow& w)
    {
        // Plugins take their state on the message thread.
        auto load = [this] (const juce::MemoryBlock& state)
        {
            juce::WaitableEvent loaded;
            juce::MessageManager::callAsync ([this, &state, &loaded]
            {
                plugin->setStateInformation (state.getData(), (int) state.getSize());
                loaded.signal();
            });
            loaded.wait (-1);
        };
        const int n = (int) entries.size();
        int done = 0;
        juce::StringArray lines;
        for (int i = 0; i < n && ! w.threadShouldExit(); ++i)
        {
            const auto& e = entries[(size_t) i];
            const auto title = "Kit " + juce::String (i + 1) + " of " + juce::String (n) + ", " + e.kitName;
            w.setProgress ((double) i / n);
            if (e.pluginName != plugin->getName())
            {
                lines.add (e.kitName + ": skipped, it was queued in " + e.pluginName + ".");
                continue;
            }
            w.setStatusMessage (title + ": loading it in the plugin");
            load (e.state);
            w.setStatusMessage (title + ": waiting for the plugin to load its sounds");
            if (! emk::RecordQueue::waitForSound (*plugin, e.map, s.render, 300.0, [&w] { return w.threadShouldExit(); }))
            {
                if (! w.threadShouldExit())
                    lines.add (e.kitName + ": the plugin stayed silent for 5 minutes after loading it, so it wasn't "
                                           "recorded. It stays in the queue.");
                continue;
            }
            const auto report = emk::BatchRecorder::record (*plugin, e.map, s, root, [&] (const auto& p)
            {
                w.setProgress ((i + (p.total > 0 ? (double) p.done / p.total : 0.0)) / n);
                w.setStatusMessage (title + ": " + p.current + "  (" + juce::String (p.done + 1) + " of "
                                    + juce::String (p.total) + ")");
                return ! w.threadShouldExit();
            });
            if (w.threadShouldExit())
            {
                lines.add (e.kitName + ": stopped. " + report + " It stays in the queue.");
                break;
            }
            w.setStatusMessage (title + ": making the Mimic files");
            const auto kitFolder = root.getChildFile (emk::BatchRecorder::safeName (e.kitName));
            const auto outDir = mimicFolderFor (root, e.kitName);
            bool allBuilt = false;
            auto built = buildMimicFiles ({ kitFolder }, outDir, light, w, {}, &allBuilt);
            lines.add (e.kitName + ": " + report + " " + built + afterConverting (kitFolder, outDir, allBuilt));
            emk::RecordQueue::remove (e);
            ++done;
        }
        load (before);   // the plugin's kit as it was before the queue
        const auto summary = juce::String (done) + " of " + juce::String (n) + " queued kits recorded, each with its "
                             "Mimic files in its Mimic folder (Settings > Files and folders).\n" + lines.joinIntoString ("\n");
        emk::RecordQueue::folderIn (root).getChildFile ("last run.txt").replaceWithText (summary);
        return summary;
    },
    [this] (const juce::String& report) { setStatus (report); });
}

void MainComponent::startRecording (const emk::KitMap& map, const emk::BatchRecorder::Settings& s)
{
    if (plugin == nullptr)
        return setStatus ("Load a plugin first.");
    player.setSource (nullptr);
    runJob ("Recording " + map.kitName, [this, map, s, root = outputFolder()] (juce::ThreadWithProgressWindow& w)
    {
        auto report = emk::BatchRecorder::record (*plugin, map, s, root, [&w] (const auto& p)
        {
            w.setProgress (p.total > 0 ? (double) p.done / p.total : 0.0);
            w.setStatusMessage (p.current + "  (" + juce::String (p.done + 1) + " of " + juce::String (p.total) + ")");
            return ! w.threadShouldExit();
        });
        return report;
    },
    [this, kitFolder = outputFolder().getChildFile (emk::BatchRecorder::safeName (map.kitName)), kitName = map.kitName]
    (const juce::String& report)
    {
        setStatus (report);
        if (! kitFolder.isDirectory())
            return;
        // Offer the Mimic instruments now, next to the recordings; they can always be made later
        // with "Convert WAV folder...".
        const auto mimic = mimicFolderFor (outputFolder(), kitName);
        // With a Mimic running Mimic OS 2 connected (its ~/Mimic drive), the instruments can go
        // straight onto it.
        const auto drive = mimicDrive();
        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::QuestionIcon)
                           .withTitle ("Make the Mimic files?")
                           .withMessage ("The WAV files of " + kitName + " are in\n" + kitFolder.getFullPathName()
                                         + "\n\nConvert them to .mci files now? Convert puts them in\n"
                                         + mimic.getFullPathName()
                                         + (drive != juce::File() ? "\nSend to Mimic also copies them to the Mimic, in\n"
                                                                        + emk::MimicDrive::instrumentsFor (drive, kitName).getFullPathName()
                                                                  : juce::String())
                                         + "\nor choose another folder, such as a USB stick for the Mimic.")
                           .withButton ("Convert");
        if (drive != juce::File())
            options = options.withButton ("Send to Mimic");
        options = options.withButton ("Choose folder...").withButton ("Not now").withAssociatedComponent (this);
        askAsync (options, [this, report, kitFolder, mimic, kitName, drive] (int button)
        {
            auto convert = [this, report, kitFolder, kitName] (const juce::File& outDir, const juce::File& sendTo)
            {
                runJob ("Converting " + kitName, [this, kitFolder, outDir, sendTo, light = lighter.getToggleState()] (juce::ThreadWithProgressWindow& w)
                {
                    bool allBuilt = false;
                    auto text = buildMimicFiles ({ kitFolder }, outDir, light, w, sendTo, &allBuilt);
                    return text + afterConverting (kitFolder, outDir, allBuilt);
                },
                [this, report, outDir, sendTo] (const juce::String& built)
                {
                    setStatus (report + "\n" + built);
                    if (sendTo == juce::File() && outDir.isDirectory())
                        outDir.revealToUser();
                });
            };
            const int send = drive != juce::File() ? 2 : -1, choose = drive != juce::File() ? 3 : 2;
            if (button == 1)
                return convert (mimic, {});
            if (button == send)
                return convert (mimic, emk::MimicDrive::instrumentsFor (drive, kitName));
            if (button != choose)
                return;
            const auto last = settings->getValue ("mimicFolder");
            chooser = std::make_unique<juce::FileChooser> ("Where should the Mimic files for " + kitName + " go?",
                                                           last.isNotEmpty() && juce::File (last).isDirectory() ? juce::File (last) : kitFolder);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this, convert, mimic, kitName] (const juce::FileChooser& fc)
            {
                const auto folder = fc.getResult();
                if (folder == juce::File())
                    return;
                if (emk::MimicDrive::isDrive (folder))
                {
                    rememberMimicDrive (folder);
                    return convert (mimic, emk::MimicDrive::instrumentsFor (folder, kitName));
                }
                settings->setValue ("mimicFolder", folder.getFullPathName());
                convert (folder, {});
            });
        });
    });
}

juce::File MainComponent::mimicDrive() const
{
    return emk::MimicDrive::find (juce::File (settings->getValue ("mimicDrive")));
}

void MainComponent::rememberMimicDrive (const juce::File& drive)
{
    settings->setValue ("mimicDrive", drive.getFullPathName());
}

juce::String MainComponent::buildMimicFiles (const juce::Array<juce::File>& inputs, const juce::File& outDir, bool light,
                                             juce::ThreadWithProgressWindow& w, const juce::File& sendTo, bool* allBuilt)
{
    emk::WavToMci::Options options;
    options.stockLimits = light;
    options.mixMics = settings->getBoolValue ("mixMics", false);
    options.pieces = pieceDefaults();
    options.names = FileSettings::names (*settings);
    options.spreadOpenness = pieceDefaults()[emk::PieceDefaults::hiHat].hatOpenings > 0;
    w.setProgress (0.0);
    w.setStatusMessage ("Building Mimic instruments");
    outDir.createDirectory();
    const auto report = emk::WavToMci::run (inputs, outDir, options,
        [&w] (const juce::String& line) { w.setStatusMessage (line); },
        [&w] (double progress)
        {
            w.setProgress (progress);
            return ! w.threadShouldExit();
        });
    if (allBuilt != nullptr)
        *allBuilt = report.foundHits && ! report.stopped && report.failed.isEmpty() && ! report.written.isEmpty();
    if (! report.foundHits)
        return "No recognisable hits found in " + inputs[0].getFullPathName() + (inputs.size() > 1 ? " and the other folders." : ".");
    juce::String text = "Built " + juce::String (report.written.size()) + " Mimic instruments in "
                        + outDir.getFullPathName() + ".";
    if (report.stopped)
        text << " Stopped before the end.";
    if (! report.failed.isEmpty())
        text << "\nCould not convert: " << report.failed.joinIntoString ("; ") << ".";
    if (! report.skipped.isEmpty())
        text << "\nSkipped " << report.skipped.size() << " files, for example " << report.skipped[0] << ".";
    if (sendTo != juce::File() && ! report.written.isEmpty())
    {
        w.setStatusMessage ("Sending to the Mimic");
        juce::Array<juce::File> files;
        for (const auto& path : report.written)
            files.add (juce::File (path));
        const auto sent = emk::MimicDrive::send (files, sendTo);
        text << "\nTo the Mimic, in " << sendTo.getFullPathName() << ": " << sent.toString() << "."
             << (sent.copied.isEmpty() ? "" : " The Mimic shows them about 10 s after the copy.");
    }
    return text;
}

void MainComponent::convertWavFolder()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Folders...  (a kit, a piece, or several zone folders: Ctrl/Shift-click to pick more than one)");
    menu.addItem (2, "A .zip file...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (convertButton), [this] (int choice)
    {
        if (choice == 0)
            return;
        const bool zip = choice == 2;
        chooser = std::make_unique<juce::FileChooser> (zip ? "Pick a .zip of WAV hits" : "Pick the folders of WAV hits",
                                                       outputFolder(), zip ? "*.zip" : "");
        const int chooserFlags = juce::FileBrowserComponent::openMode
                          | (zip ? juce::FileBrowserComponent::canSelectFiles
                                 : juce::FileBrowserComponent::canSelectDirectories
                                       | juce::FileBrowserComponent::canSelectMultipleItems);
        chooser->launchAsync (chooserFlags, [this] (const juce::FileChooser& fc)
        {
            juce::Array<juce::File> inputs;
            for (const auto& f : fc.getResults())
                if (f != juce::File())
                    inputs.add (f);
            if (inputs.isEmpty())
                return;

            // The chooser for where the instruments go starts next to what was picked.
            auto base = inputs.size() == 1 && inputs[0].isDirectory() ? inputs[0] : inputs[0].getParentDirectory();
            for (const auto& f : inputs)
                while (! f.isAChildOf (base) && f != base && base.getParentDirectory() != base)
                    base = base.getParentDirectory();
            const auto title = inputs.size() == 1 ? inputs[0].getFileName() : juce::String (inputs.size()) + " folders";

            // Then where the instruments go: any folder, on any disk.
            chooser = std::make_unique<juce::FileChooser> ("Where should the Mimic files for " + title + " go?", base);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this, inputs, title] (const juce::FileChooser& out)
            {
                auto outDir = out.getResult();
                if (outDir == juce::File())
                    return;
                // Picked the Mimic's drive: build here first, then send them across whole.
                juce::File sendTo;
                if (emk::MimicDrive::isDrive (outDir))
                {
                    rememberMimicDrive (outDir);
                    sendTo = emk::MimicDrive::instrumentsFor (outDir, title);
                    outDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("eMIMICmkr", "");
                }
                player.setSource (nullptr);
                runJob ("Converting " + title, [this, inputs, outDir, sendTo, light = lighter.getToggleState()] (juce::ThreadWithProgressWindow& w)
                {
                    auto text = buildMimicFiles (inputs, outDir, light, w, sendTo);
                    if (sendTo != juce::File())
                        outDir.deleteRecursively();
                    return text;
                },
                [this] (const juce::String& report) { setStatus (report); });
            });
        });
    });
}

void MainComponent::showKitEditor()
{
    if (kitEditor == nullptr)
    {
        kitEditor = std::make_unique<KitEditorWindow> (*settings, [this]
        {
            // The window can't delete itself from inside its own close button.
            juce::Component::SafePointer<MainComponent> safe (this);
            juce::MessageManager::callAsync ([safe]
            {
                if (safe != nullptr)
                    safe->kitEditor = nullptr;
            });
        });
        kitEditor->editor().onPlay = [this] (const juce::AudioBuffer<float>& hit)
        {
            juce::AudioBuffer<float> copy (hit);
            player.setSource (nullptr);
            playing = std::make_unique<juce::MemoryAudioSource> (copy, true, false);
            player.setSource (playing.get());
        };
    }
    kitEditor->toFront (true);
}

void MainComponent::showCellEditor()
{
    if (cellEditor == nullptr)
    {
        cellEditor = std::make_unique<InstrumentEditorWindow> (*settings, [this]
        {
            juce::Component::SafePointer<MainComponent> safe (this);
            juce::MessageManager::callAsync ([safe]
            {
                if (safe != nullptr)
                    safe->cellEditor = nullptr;
            });
        });
        cellEditor->editor().onPlay = [this] (const juce::AudioBuffer<float>& hit)
        {
            juce::AudioBuffer<float> copy (hit);
            player.setSource (nullptr);
            playing = std::make_unique<juce::MemoryAudioSource> (copy, true, false);
            player.setSource (playing.get());
        };
    }
    cellEditor->toFront (true);
}

void MainComponent::buildMimicKit()
{
    const auto last = settings->getValue ("mimicFolder");
    chooser = std::make_unique<juce::FileChooser> ("Pick the .mci files for the kit, or the folder holding them",
                                                   last.isNotEmpty() && juce::File (last).isDirectory() ? juce::File (last) : outputFolder(),
                                                   "*.mci");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectDirectories | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
    {
        juce::Array<juce::File> instruments;
        for (const auto& f : fc.getResults())
        {
            if (f.isDirectory())
                instruments.addArray (f.findChildFiles (juce::File::findFiles, false, "*.mci;*.MCI"));
            else if (f.existsAsFile())
                instruments.add (f);
        }
        if (instruments.isEmpty())
        {
            if (fc.getResults().size() > 0)
                setStatus ("No .mci files there.");
            return;
        }
        settings->setValue ("mimicFolder", instruments[0].getParentDirectory().getFullPathName());

        const juce::File remembered (settings->getValue ("kitTemplate"));
        if (remembered.existsAsFile())
            return buildMimicKitWith (instruments, remembered);

        chooser = std::make_unique<juce::FileChooser> ("Pick one of your Mimic kits (.kit) to start from: its pad settings carry over",
                                                       instruments[0].getParentDirectory(), "*.kit;*.KIT");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, instruments] (const juce::FileChooser& t)
        {
            if (! t.getResult().existsAsFile())
                return;
            settings->setValue ("kitTemplate", t.getResult().getFullPathName());
            buildMimicKitWith (instruments, t.getResult());
        });
    });
}

void MainComponent::buildMimicKitWith (const juce::Array<juce::File>& instruments, const juce::File& templateKit)
{
    // The kit is named after the folder of instruments ("Mimic" is the one Convert makes, inside the kit's folder).
    auto folder = instruments[0].getParentDirectory();
    auto name = folder.getFileName() == "Mimic" ? folder.getParentDirectory().getFileName()
              : folder.hasFileExtension ("lib") ? folder.getFileNameWithoutExtension() : folder.getFileName();

    kitDialog = std::make_unique<juce::AlertWindow> ("Build Mimic kit",
                                                     juce::String (instruments.size()) + " instruments, starting from the kit\n"
                                                         + templateKit.getFileName() + "\n\nThe kit goes in " + folder.getFullPathName(),
                                                     juce::MessageBoxIconType::NoIcon, this);
    kitDialog->addTextEditor ("name", name, "Kit name");
    kitDialog->addButton ("Build", 1, juce::KeyPress (juce::KeyPress::returnKey));
    const auto drive = mimicDrive();
    if (drive != juce::File())
        kitDialog->addButton ("Build and send to Mimic", 3);
    kitDialog->addButton ("Other kit to start from...", 2);
    kitDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    kitDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this, instruments, templateKit, folder, drive] (int button)
    {
        const auto newKit = kitDialog->getTextEditorContents ("name").trim();
        juce::MessageManager::callAsync ([this] { kitDialog = nullptr; });
        if (button == 2)
        {
            settings->removeValue ("kitTemplate");
            chooser = std::make_unique<juce::FileChooser> ("Pick one of your Mimic kits (.kit) to start from: its pad settings carry over",
                                                           templateKit.getParentDirectory(), "*.kit;*.KIT");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, instruments] (const juce::FileChooser& t)
            {
                if (! t.getResult().existsAsFile())
                    return;
                settings->setValue ("kitTemplate", t.getResult().getFullPathName());
                buildMimicKitWith (instruments, t.getResult());
            });
            return;
        }
        if ((button != 1 && button != 3) || newKit.isEmpty())
            return;

        const auto out = emk::MimicKit::kitFile (folder, newKit);
        try
        {
            const auto report = emk::MimicKit::buildFile (instruments, templateKit, out, pieceDefaults());
            juce::String text = "Built the kit " + out.getFullPathName() + ":";
            for (const auto& [slot, instrument] : report.placed)
                text << " " << slot << " = " << instrument << ";";
            if (! report.leftOut.isEmpty())
                text << "\nNo slot for: " << report.leftOut.joinIntoString (", ") << ".";
            for (const auto& note : report.notes)
                text << "\n" << note;
            text << "\nMemory: " << report.load.describe() << ".";
            setStatus (text);
            if (button != 3)
                return out.revealToUser();

            // The Mimic finds a slot's instrument by name, so the instruments go along with the kit.
            runJob ("Sending " + newKit + " to the Mimic", [instruments, out, drive, newKit, leftOut = report.leftOut] (juce::ThreadWithProgressWindow& w)
            {
                w.setStatusMessage ("Sending the instruments");
                const auto inst = emk::MimicDrive::send (instruments, emk::MimicDrive::instrumentsFor (drive, newKit));
                const auto kitFile = emk::MimicDrive::kitFileFor (drive, newKit);
                const auto kit = emk::MimicDrive::send ({ out }, kitFile.getParentDirectory(), { kitFile.getFileName() });
                juce::String text = "To the Mimic: instruments " + inst.toString() + "; kit " + kit.toString() + ".";
                if (kit.failed.isEmpty() && inst.failed.isEmpty())
                    text << " The Mimic lists it about 10 s after the copy.";
                // Mimic OS 2 plays instruments beyond the kit's slots as extras, one per input.
                if (! leftOut.isEmpty() && inst.failed.isEmpty())
                    text << "\n" << leftOut.joinIntoString (", ") << (leftOut.size() == 1 ? " is" : " are")
                         << " on the Mimic too: to play " << (leftOut.size() == 1 ? "it" : "them")
                         << ", load the kit, then tap + on a free input on the HOME page, or use EXTRAS.";
                return text;
            },
            [this, text] (const juce::String& sent) { setStatus (text + "\n" + sent); });
        }
        catch (const std::exception& e)
        {
            setStatus ("Could not build the kit: " + juce::String (e.what()));
        }
    }));
}

bool MainComponent::runJob (const juce::String& title,
                            std::function<juce::String (juce::ThreadWithProgressWindow&)> work,
                            std::function<void (const juce::String&)> done)
{
    if (job != nullptr)
        return false;
    setLive (false);
    for (juce::TextButton* b : { &recordButton, &auditionButton, &findButton, (juce::TextButton*) &convertButton })
        b->setEnabled (false);
    job = std::make_unique<Job> (title, std::move (work), [this, done] (const juce::String& report)
    {
        if (plugin != nullptr)
            plugin->prepareToPlay (sampleRate, blockSize);
        setLive (true);
        for (juce::TextButton* b : { &recordButton, &auditionButton, &findButton, (juce::TextButton*) &convertButton })
            b->setEnabled (true);
        done (report);
        // The job can't delete itself from inside its own callback.
        juce::Component::SafePointer<MainComponent> self (this);
        juce::MessageManager::callAsync ([safe = self]
        {
            if (safe != nullptr)
                safe->job = nullptr;
        });
    });
    job->launchThread();
    return true;
}

void MainComponent::findNotes()
{
    if (plugin == nullptr)
        return setStatus ("Load a plugin first.");

    player.setSource (nullptr);
    auto found = std::make_shared<juce::Array<int>>();
    runJob ("Finding the notes " + plugin->getName() + " plays",
            [this, rs = renderSettings(), found] (juce::ThreadWithProgressWindow& w)
    {
        *found = emk::BatchRecorder::findSoundingNotes (*plugin, rs, [&w] (int note)
        {
            w.setProgress (note / 128.0);
            w.setStatusMessage ("Trying note " + juce::String (note) + " of 127");
            return ! w.threadShouldExit();
        });
        return juce::String();
    },
    [this, found] (const juce::String&)
    {
        soundingNotes = std::set<int> (found->begin(), found->end());
        std::set<int> mapped;
        juce::StringArray silent;
        for (const auto& z : kitMap.zones)
        {
            mapped.insert (z.note);
            if (z.enabled && soundingNotes.count (z.note) == 0)
                silent.add (z.label + " (" + juce::String (z.note) + ")");
        }
        int added = 0;
        for (int note : *found)
            if (mapped.count (note) == 0)
            {
                kitMap.zones.add ({ "?", "NOTE " + juce::String (note), note, -1, false });
                ++added;
            }
        mapChoice.setSelectedId (0, juce::dontSendNotification);
        saveMap();
        table.updateContent();
        table.repaint();

        juce::String report = "The plugin plays " + juce::String (found->size()) + " notes.";
        if (added > 0)
            report << " " << added << " of them weren't in the map and were added at the bottom as \"?\": "
                   << "listen to each, then name its piece and zone and tick it.";
        if (! silent.isEmpty())
            report << "\nSilent rows (shown in red): " << silent.joinIntoString (", ") << ".";
        setStatus (report);
    });
}

void MainComponent::addZone()
{
    const int row = table.getSelectedRow();
    auto zone = juce::isPositiveAndBelow (row, kitMap.zones.size()) ? kitMap.zones[row] : emk::KitZone { "Tom 1", "TOM1 CENTER", 0 };
    const int at = row >= 0 ? row + 1 : kitMap.zones.size();
    kitMap.zones.insert (at, zone);
    mapChoice.setSelectedId (0, juce::dontSendNotification);
    saveMap();
    table.updateContent();
    table.selectRow (at);
}

void MainComponent::removeZone()
{
    const int row = table.getSelectedRow();
    if (! juce::isPositiveAndBelow (row, kitMap.zones.size()))
        return setStatus ("Pick a row to remove first.");
    kitMap.zones.remove (row);
    mapChoice.setSelectedId (0, juce::dontSendNotification);
    saveMap();
    table.updateContent();
    table.selectRow (juce::jmin (row, kitMap.zones.size() - 1));
}

void MainComponent::loadMapFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a note map, a Superior Drummer 3 preset, a BFD3 kit or an MDL Tone mapping",
                                                   outputFolder(), "*.csv;*.sd3p;*.bfd3kit;*.nka");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file == juce::File())
            return;
        juce::String error;
        juce::MemoryBlock data;
        file.loadFileAsData (data);
        bool pluginKit = false;
        auto map = kitFromPluginData (data, error, pluginKit);
        if (! pluginKit)
            map = emk::KitMap::fromCsv (file.loadFileAsString(), error);
        if (pluginKit && error.isEmpty())
        {
            map.applyNames (drums, libraries);
            if (map.kitName.isEmpty())
                map.kitName = kitMap.kitName.isNotEmpty() ? kitMap.kitName
                                                          : file.getFileNameWithoutExtension().replaceCharacter ('_', ' ');
        }
        if (error.isNotEmpty())
            return setStatus ("Could not read " + file.getFileName() + ". " + error);
        mapChoice.setSelectedId (0, juce::dontSendNotification);
        useMap (std::move (map));
        setStatus ("Opened the map " + file.getFileName() + ".");
    });
}

void MainComponent::saveMapFile()
{
    outputFolder().createDirectory();
    const auto name = emk::BatchRecorder::safeName (kitMap.kitName.isNotEmpty() ? kitMap.kitName : juce::String ("note map"));
    chooser = std::make_unique<juce::FileChooser> ("Save the note map", outputFolder().getChildFile (name + ".csv"), "*.csv");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension ("csv");
        setStatus (file.replaceWithText (kitMap.toCsv()) ? "Saved the map to " + file.getFullPathName() + "."
                                                         : "Could not write " + file.getFullPathName() + ".");
    });
}

int MainComponent::maxHits() const
{
    return juce::jlimit (1, 999, hitsPerZone.getText().getIntValue());
}

void MainComponent::readNoteNames()
{
    if (plugin == nullptr)
        return setStatus ("Load a plugin first.");

    // Superior Drummer 3 and BFD3 keep their whole kit (slots, articulations, their notes) in their state.
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    juce::String sd3Note, bfd3Mapped;
    // Drums loaded into BFD3 slots its MIDI map leaves out, and articulations it leaves out of the
    // drums it plays, get free notes, so they can be recorded.
    int newNotes = 0;
    if (auto everyDrum = emk::KitMap::bfd3WithEveryDrumMapped (state, newNotes); newNotes > 0)
    {
        plugin->setStateInformation (everyDrum.getData(), (int) everyDrum.getSize());
        // Read the kit from the state just handed over: BFD3 may still be loading it, and asking
        // for its state now can return the old map, without the new notes.
        state = everyDrum;
        bfd3Mapped = "Gave " + juce::String (newNotes) + " notes in BFD3's MIDI map to drums and articulations "
                     "(a hi-hat's bell, say) that had none: free notes first, groove notes only for drums with no note. ";
    }
    juce::String error;
    bool pluginKit = false;
    if (auto map = kitFromPluginData (state, error, pluginKit); pluginKit)
    {
        if (error.isNotEmpty())
            return setStatus (error);
        map.applyNames (drums, libraries);
        if (map.kitName.isEmpty())
            map.kitName = kitMap.kitName;
        mapChoice.setSelectedId (0, juce::dontSendNotification);
        useMap (std::move (map));
        sd3Note = bfd3Mapped + "Read the kit's map from " + plugin->getName() + ": each instrument and the notes it plays. ";
    }

    // VST3 plugins can name their notes (Cubase shows them in its drum editor); not all do.
    std::map<int, juce::String> names;
    for (int note = 0; note < 128; ++note)
        if (auto name = plugin->getNameForMidiNoteNumber (note, 10); name && name->trim().isNotEmpty())
            names[note] = name->trim();
    if (names.empty())
        return setStatus (sd3Note.isNotEmpty() ? sd3Note + "Check the ticked rows with Listen to zone, then Save map."
                                               : plugin->getName() + " doesn't share its note names. Use Find notes and "
                                                 "Listen to zone instead, then Save map so you only do it once per library.");

    std::set<int> mapped;
    for (auto& z : kitMap.zones)
    {
        mapped.insert (z.note);
        if (auto it = names.find (z.note); it != names.end())
            z.pluginName = it->second;
    }
    int added = 0, guessed = 0;
    for (const auto& [note, name] : names)
        if (mapped.count (note) == 0 && sd3Note.isEmpty())   // SD3's own map already lists every articulation
        {
            auto [piece, label] = emk::KitMap::guessFromName (name);
            const bool known = piece.isNotEmpty();
            kitMap.zones.add ({ known ? piece : juce::String ("?"), known ? label : "NOTE " + juce::String (note),
                                note, -1, false, name });
            ++added;
            guessed += known ? 1 : 0;
        }
    mapChoice.setSelectedId (0, juce::dontSendNotification);
    saveMap();
    table.updateContent();
    table.repaint();
    if (sd3Note.isNotEmpty())
        return setStatus (sd3Note + "The main zones are ticked; the rest are below them, unticked. Check them with "
                          "Listen to zone, then Save map.");
    setStatus (juce::String (names.size()) + " notes have names in " + plugin->getName() + "; they're in the "
               "\"Name in plugin\" column. " + juce::String (added) + " notes weren't in the map and were added "
               "unticked at the bottom (" + juce::String (guessed) + " with a guessed piece and zone): check them, "
               "then tick the ones to record.");
}

void MainComponent::setLive (bool on)
{
    // The plugin runs on the sound card whenever it's loaded, except while it renders offline.
    if (on && plugin != nullptr)
    {
        player.setSource (nullptr);
        live.setProcessor (plugin.get());
        return;
    }
    if (live.getProcessor() != nullptr)
    {
        live.setProcessor (nullptr);
        if (plugin != nullptr)
            plugin->prepareToPlay (sampleRate, blockSize);
    }
}

void MainComponent::enableMidiInputs()
{
    // Every connected MIDI input: an e-kit module, a keyboard or a pad controller.
    audioDevices.removeMidiInputDeviceCallback ({}, this);
    audioDevices.removeMidiInputDeviceCallback ({}, &live);
    juce::StringArray names;
    for (const auto& device : juce::MidiInput::getAvailableDevices())
    {
        audioDevices.setMidiInputDeviceEnabled (device.identifier, true);
        names.add (device.name);
    }
    audioDevices.addMidiInputDeviceCallback ({}, this);
    audioDevices.addMidiInputDeviceCallback ({}, &live);
    if (names.isEmpty() && learnButton.getToggleState())
        setStatus ("No MIDI input found. Connect your e-kit or keyboard, then click Learn notes again.");
}

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    if (message.isNoteOn())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this),
                                          note = message.getNoteNumber()]
        {
            if (safe != nullptr)
                safe->learnNote (note);
        });
}

void MainComponent::startLearning()
{
    enableMidiInputs();
    if (table.getSelectedRow() < 0)
        table.selectRow (0);
    const juce::String how = "Hit the pad or key for the selected row, or click that drum in the plugin's window; "
                             "the next row is selected after each one. Click Learn notes again to stop.";
    if (plugin == nullptr)
        return setStatus (how);

    // To tell which drum a click in the plugin's window played, hear every note once first.
    // Short renders: the start of each hit is all the comparison needs.
    player.setSource (nullptr);
    auto prints = std::make_shared<std::map<int, emk::SoundPrint>>();
    auto quick = renderSettings();
    quick.maxSeconds = emk::SoundPrint::seconds + 0.2;
    quick.giveUpSeconds = 0.3;
    quick.silenceSeconds = 0.05;
    const bool started = runJob ("Listening to every note of " + plugin->getName(),
                                 [this, prints, quick] (juce::ThreadWithProgressWindow& w)
    {
        emk::HitRenderer renderer (*plugin, quick);
        for (int note = 0; note < 128 && ! w.threadShouldExit(); ++note)
        {
            w.setProgress (note / 128.0);
            w.setStatusMessage ("Note " + juce::String (note));
            const auto hit = emk::HitRenderer::mixDown (renderer.renderHit (note, 100));
            if (hit.getNumSamples() > 0)
                (*prints)[note] = emk::SoundPrint::of (hit.getReadPointer (0), hit.getNumSamples(), quick.sampleRate);
        }
        return juce::String();
    },
    [this, prints, how] (const juce::String&)
    {
        notePrints = *prints;
        if (! learnButton.getToggleState())
            return;
        live.setListening (true);
        setStatus (how + " (" + juce::String ((int) notePrints.size()) + " notes play a sound.)");
    });
    if (! started)
        learnButton.setToggleState (false, juce::dontSendNotification);
}

void MainComponent::learnFromSound (const juce::AudioBuffer<float>& hit, double rate)
{
    // A plugin that sends its clicks out as MIDI has already said which note it was.
    if (! learnButton.getToggleState() || notePrints.empty()
        || juce::Time::getMillisecondCounter() - lastPluginNoteMs < 1000)
        return;
    const auto heard = emk::SoundPrint::of (hit.getReadPointer (0), hit.getNumSamples(), rate);
    float ratio = 0.0f;
    int note = emk::closestNote (notePrints, heard, &ratio);
    if (note < 0)
        return;

    // Notes that play the same sound tie; keep the row's own note when it is one of them.
    const int row = table.getSelectedRow();
    if (juce::isPositiveAndBelow (row, kitMap.zones.size()))
    {
        const auto current = notePrints.find (kitMap.zones[row].note);
        if (current != notePrints.end()
            && heard.distanceTo (current->second) <= heard.distanceTo (notePrints[note]) * 1.1f)
            note = current->first;
    }
    learnNote (note);
    if (ratio > 0.0f && ratio < 1.15f)
        setStatus (status.getText() + " That was a close call between two notes: check it with Listen to zone.");
}

void MainComponent::learnNote (int note)
{
    const int row = table.getSelectedRow();
    if (! learnButton.getToggleState() || ! juce::isPositiveAndBelow (row, kitMap.zones.size()))
        return;
    auto& zone = kitMap.zones.getReference (row);
    zone.note = note;
    zone.enabled = true;
    mapChoice.setSelectedId (0, juce::dontSendNotification);
    saveMap();
    table.updateContent();
    table.repaint();
    setStatus (zone.piece + " " + zone.label + " is now note " + juce::String (note) + ".");
    if (row + 1 < kitMap.zones.size())
        table.selectRow (row + 1);
}

int MainComponent::getNumRows()
{
    return kitMap.zones.size();
}

void MainComponent::paintRowBackground (juce::Graphics& g, int row, int, int, bool selected)
{
    if (selected)
        g.fillAll (getLookAndFeel().findColour (juce::TextEditor::highlightColourId));
    else if (! soundingNotes.empty() && juce::isPositiveAndBelow (row, kitMap.zones.size())
             && kitMap.zones[row].enabled && soundingNotes.count (kitMap.zones[row].note) == 0)
        g.fillAll (Theme::current().red.withAlpha (0.25f));   // this note played nothing in "Find notes"
    else if (row % 2 == 1)
        g.fillAll (Theme::current().text.withAlpha (0.05f));   // stripes, to keep your place in a long kit
}

void MainComponent::paintCell (juce::Graphics&, int, int, int, int, bool)
{
}

juce::Component* MainComponent::refreshComponentForCell (int row, int column, bool, juce::Component* existing)
{
    if (! juce::isPositiveAndBelow (row, kitMap.zones.size()))
    {
        delete existing;
        return nullptr;
    }
    auto& zone = kitMap.zones.getReference (row);

    if (column == colOn)
    {
        auto* toggle = dynamic_cast<juce::ToggleButton*> (existing);
        if (toggle == nullptr)
        {
            delete existing;
            toggle = new juce::ToggleButton();
        }
        toggle->setToggleState (zone.enabled, juce::dontSendNotification);
        toggle->onClick = [this, row, toggle]
        {
            kitMap.zones.getReference (row).enabled = toggle->getToggleState();
            mapChoice.setSelectedId (0, juce::dontSendNotification);
            saveMap();
            table.updateContent();   // the other zones of this piece get a new share of hits
        };
        return toggle;
    }

    if (column == colImage)
    {
        auto* picture = dynamic_cast<ImageCell*> (existing);
        if (picture == nullptr)
        {
            delete existing;
            picture = new ImageCell();
        }
        picture->image = emk::MimicImage::load (zone.image);
        picture->repaint();
        picture->setTooltip ("The picture the Mimic shows for " + zone.piece + ". Click to choose, paste or capture one, "
                             "or drop an image file here; it's resized to 94x63.");
        picture->onClick = [this, row] { showImageMenu (row); };
        picture->onFile = [this, row] (const juce::File& f) { setImage (row, juce::ImageFileFormat::loadFrom (f), f); };
        return picture;
    }

    auto* cell = dynamic_cast<EditableCell*> (existing);
    if (cell == nullptr)
    {
        delete existing;
        cell = new EditableCell();
    }
    const int hits = ! zone.enabled ? 0 : kitMap.hitsFor (row, maxHitsFor (row), fitLimits.getToggleState(), lighter.getToggleState());
    // Empty name and library cells show, greyed, what the Mimic will get instead.
    const auto shownName = zone.name.isNotEmpty() ? zone.name
                                                  : emk::BatchRecorder::safeName (kitMap.kitName + " " + zone.piece);
    const auto shownLibrary = zone.library.isNotEmpty() ? zone.library : kitMap.kitName;
    const bool placeholder = (column == colMimicName && zone.name.isEmpty()) || (column == colLibrary && zone.library.isEmpty());
    cell->setColour (juce::Label::textColourId,
                     getLookAndFeel().findColour (juce::Label::textColourId).withAlpha (placeholder ? 0.45f : 1.0f));
    cell->setText (column == colPiece ? zone.piece
                   : column == colMimicName ? shownName
                   : column == colLibrary ? shownLibrary
                   : column == colZone ? zone.label
                   : column == colNote ? juce::String (zone.note)
                   : column == colHits ? (hits > 0 ? juce::String (hits) + (zone.hits > 0 ? " *" : "") : juce::String())
                   : column == colName ? zone.pluginName
                   : zone.cc4 >= 0 ? juce::String (zone.cc4) : juce::String(),
                   juce::dontSendNotification);
    cell->setEditable (false, column != colName, false);   // names come from the plugin
    cell->setTooltip ({});
    if (column == colPiece)
        cell->setTooltip ("Which instrument this row belongs to. Typing changes this row only: type another "
                          "piece's name to move the row into it, or a new name to make it a piece of its own.");
    if (column == colMimicName)
        cell->setTooltip ("The instrument name the Mimic shows. Double-click to type it, or use Capture... to read it "
                          "from the plugin. Superior Drummer drums keep the name in every kit that uses them. "
                          "Mimic kit presets find instruments by this name, so rename before saving presets.");
    if (column == colLibrary)
        cell->setTooltip ("The library name the Mimic shows; it changes every piece from the same plugin library. "
                          "Empty = the kit name.");
    if (column == colHits)
        cell->setTooltip ("Double-click to set this zone's hits; * marks a count you set. "
                          "Clear it to go back to an even share of the piece's wave cells.");
    cell->onEdit = [this, row, column] (const juce::String& text)
    {
        auto& z = kitMap.zones.getReference (row);
        if (column == colPiece)   // only this row: give it another piece's name to move it there
            kitMap.movePiece (row, text.trim());
        if (column == colMimicName)
        {
            kitMap.setPieceName (row, text.trim());
            rememberDrum (row);
        }
        if (column == colLibrary)
            setLibrary (row, text.trim());
        if (column == colZone) z.label = text.trim().toUpperCase();
        if (column == colNote) z.note = juce::jlimit (0, 127, text.getIntValue());
        if (column == colCc4) z.cc4 = text.trim().isEmpty() ? -1 : juce::jlimit (0, 127, text.getIntValue());
        if (column == colHits)
        {
            const int wanted = text.getIntValue();
            const int set = kitMap.setHits (row, juce::jmin (wanted, maxHitsFor (row)), fitLimits.getToggleState(),
                                                lighter.getToggleState());
            if (wanted > 0 && set < wanted)
                setStatus (z.piece + " " + z.label + " can have " + juce::String (set) + " hits: the Mimic's limit "
                           "for this piece is shared with its other ticked zones (or capped by Most hits per zone).");
        }
        mapChoice.setSelectedId (0, juce::dontSendNotification);
        saveMap();
        table.updateContent();
    };
    cell->onSelect = [this, row] { table.selectRow (row); };
    return cell;
}

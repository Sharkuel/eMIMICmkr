#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Core/BatchRecorder.h"
#include "../Core/HitRenderer.h"
#include "../Core/KitMap.h"
#include "../Core/SoundPrint.h"
#include "LiveHost.h"
#include "ScreenTools.h"
#include "IconButton.h"
#include "KitEditor.h"
#include "InstrumentEditor.h"
#include "SettingsWindow.h"
#include <BinaryData.h>
#include <map>
#include <set>

/** Find drum plugins, load one, map its notes to zones, audition a zone and record the kit. */
class MainComponent : public juce::Component,
                      private juce::TableListBoxModel,
                      private juce::ChangeListener,
                      private juce::MidiInputCallback
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    enum Column { colOn = 1, colPiece, colZone, colNote, colCc4, colHits, colName, colMimicName, colLibrary, colImage };

    void scanPlugins();
    void refreshPluginChoices();
    static juce::String pluginLabel (const juce::PluginDescription&);
    /** Loads the plugin picked in the list; with a state, puts the plugin back as it was. */
    void loadSelectedPlugin (const juce::MemoryBlock* state = nullptr);
    /** Reopens the plugin last loaded, as it was when eMIMICmkr closed. */
    void reopenLastPlugin();
    void showPluginWindow();
    void useMap (emk::KitMap);
    void saveMap();
    void auditionSelectedZone();
    void recordKit();
    void findNotes();
    void addZone();
    void removeZone();
    void loadMapFile();
    void saveMapFile();
    void enableMidiInputs();
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void learnNote (int note);
    void startLearning();
    void learnFromSound (const juce::AudioBuffer<float>& hit, double rate);
    void readNoteNames();
    void convertWavFolder();
    void buildMimicKit();
    void buildMimicKitWith (const juce::Array<juce::File>& instruments, const juce::File& templateKit);
    juce::File outputFolder() const;
    void chooseOutputFolder();
    void showOutputFolder();
    void savePluginState();
    void showPluginRequestHelp();
    void openPluginRequest();
    void setAllRecorded (bool on);
    void setUpHelp();
    void showHelp (bool on);
    void explainAt (juce::Point<int>);
    juce::String buildMimicFiles (const juce::Array<juce::File>& inputs, const juce::File& outDir, bool lighter,
                                  juce::ThreadWithProgressWindow&, const juce::File& sendTo = {}, bool* allBuilt = nullptr);
    juce::File mimicDrive() const;
    void rememberMimicDrive (const juce::File&);
    void setLive (bool on);
    int maxHits() const;
    bool runJob (const juce::String& title, std::function<juce::String (juce::ThreadWithProgressWindow&)> work,
                 std::function<void (const juce::String&)> done);
    void setStatus (const juce::String& text);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    juce::File scanCrashFile() const;
    juce::File lastStateFile() const;   // the plugin's state when eMIMICmkr last closed

    // TableListBoxModel
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int w, int h, bool selected) override;
    juce::Component* refreshComponentForCell (int row, int column, bool selected, juce::Component* existing) override;

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList knownPlugins;
    juce::PropertiesFile::Options settingsOptions;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::unique_ptr<juce::DocumentWindow> pluginWindow;
    emk::KitMap kitMap;

    juce::AudioDeviceManager audioDevices;
    juce::AudioSourcePlayer player;
    std::unique_ptr<juce::AudioSource> playing;
    LiveHost live;   // the plugin on the sound card, played from MIDI inputs and its own window
    std::unique_ptr<juce::ThreadWithProgressWindow> job;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::AlertWindow> kitDialog;
    std::map<int, emk::SoundPrint> notePrints;   // what each note sounds like, to learn clicks in the plugin window
    juce::uint32 lastPluginNoteMs = 0;
    std::map<juce::String, emk::DrumInfo> drums;       // names and pictures you gave drums, by the plugin's ID for them
    std::map<juce::String, juce::String> libraries;   // library names you gave, by the plugin's library ID
    void loadDrums();
    void saveDrums();
    void rememberDrum (int row);
    void setLibrary (int row, const juce::String&);
    void setImage (int row, const juce::Image&, const juce::File& source = {});
    void offerNameFrom (int row, const juce::File& picture);
    void showImageMenu (int row);
    void startCapture (bool wholeScreen = false);
    void showCapture (const juce::Image& shot, juce::Rectangle<int> screenArea);
    void useCapture (const juce::Image& crop, juce::Point<int> at);
    std::unique_ptr<ScreenTools::CaptureView> captureView;
    std::set<int> soundingNotes;   // from the last "Find notes", to flag rows that play nothing

    juce::TextButton scanButton { "Find plugins" }, loadButton { "Load plugin" },
        showButton { "Show plugin" }, auditionButton { "Listen to zone" }, recordButton { "Record kit" },
        queueButton { "Queue..." },
        learnButton { "Learn notes" }, findButton { "Find notes" }, addButton { "Add row" },
        removeButton { "Remove row" }, loadMapButton { "Open map..." }, saveMapButton { "Save map..." },
        namesButton { "Read plugin" },
        saveToButton { "Change..." }, stateButton { "Save state..." }, helpButton { "Help" };
    IconButton convertButton { "Convert WAV folder", IconButton::folder },
               kitButton { "Build Mimic kit", juce::ImageCache::getFromMemory (BinaryData::buildkiticon_png,
                                                                               BinaryData::buildkiticon_pngSize) },
               captureButton { "Capture from plugin", juce::ImageCache::getFromMemory (BinaryData::cameraicon_png,
                                                                                      BinaryData::cameraicon_pngSize) },
               kitEditorButton { "Kit editor", juce::ImageCache::getFromMemory (BinaryData::kiteditoricon_png,
                                                                                BinaryData::kiteditoricon_pngSize) },
               cellEditorButton { "Cell editor", juce::ImageCache::getFromMemory (BinaryData::celleditoricon_png,
                                                                                  BinaryData::celleditoricon_pngSize) };
    std::unique_ptr<KitEditorWindow> kitEditor;
    void showKitEditor();
    std::unique_ptr<InstrumentEditorWindow> cellEditor;
    void showCellEditor();
    // Defaults per kind of piece (kick, snare, toms...): recording, instrument length, kit slot.
    // Settings: defaults per kind of piece, and where Mimic files go and how they're named.
    juce::TextButton settingsButton { "Settings..." };
    std::unique_ptr<SettingsWindow> settingsWindow;
    void showSettings();
    juce::File mimicFolderFor (const juce::File& saveTo, const juce::String& kit) const;
    /** After a recorded kit converted: removes its WAV hits when the setting says so and every piece built. */
    juce::String afterConverting (const juce::File& kitFolder, const juce::File& outDir, bool allBuilt);
    emk::PieceDefaults pieceDefaults() const { return pieceSettings; }
    emk::PieceDefaults pieceSettings;        // as saved in settings, read again after each change
    int maxHitsFor (int row) const;   // Most hits per zone, or the row's piece defaults
    juce::ToggleButton allButton { "All" }, noneButton { "None" };   // ticked while every row / no row is ticked
    void showSelection();
    juce::GroupComponent midiGroup { {}, "MIDI" }, rowsGroup { {}, "ROWS" }, selectGroup { {}, "SELECT" },
        builderGroup { {}, "BUILDER" }, settingsGroup { {}, "EXPORT SETTINGS" }, exportGroup { {}, "EXPORT" };
    std::unique_ptr<juce::Component> helpOverlay;                       // over the window while Help is on
    std::vector<std::pair<juce::Component*, juce::String>> helpTexts;   // "Title\nWhat it does"
    std::map<int, juce::String> columnHelp;                              // the same, by table column
    juce::Label stateNote { {}, "Want to add your plugin to our database?\nYou can create a save state, and open a request on our GitHub." };
    juce::Image logo;
    juce::Rectangle<int> logoArea;
    juce::Label saveToLabel { {}, "Save to" }, saveToPath;
    juce::ToggleButton fitLimits { "Fit Editor limits" },
                     lighter { "Stock sound limits" };
    // Separate mics: which plugin outputs carry the close mics, overheads and room (by bus name).
    juce::TextButton micsButton;
    juce::Slider listenVelocity;   // the velocity Listen to zone plays at
    /** Where Listen to zone was clicked, left (soft) to right (hard), for the velocity it plays at. */
    struct ClickPosition final : juce::MouseListener
    {
        void mouseDown (const juce::MouseEvent& e) override
        {
            at = e.position.x / (float) juce::jmax (1, e.eventComponent->getWidth());
            clicked = true;
        }
        float at = 1.0f;
        bool clicked = false;   // false when the button was pressed from the keyboard
    } listenClick;
    void chooseMics();
    void nameOutputs();
    // Settings > Files and folders > Rename a library: a library's instruments, kits and mimic.txt.
    void renameLibrary();
    std::unique_ptr<juce::AlertWindow> renameDialog;
    // Names given to the loaded plugin's outputs ("Stereo 2" -> "Overheads"), for the Mics menu.
    juce::StringPairArray outputNames() const;
    void startRecording (const emk::KitMap&, const emk::BatchRecorder::Settings&);
    emk::BatchRecorder::Settings recordSettings();
    // Kits queued to record one after another (RecordQueue), say overnight.
    void showQueue();
    void addToQueue();
    void runQueue();
    void showMics();
    emk::HitRenderer::Settings::MicBuses micBuses() const;   // for the loaded plugin; none when off
    emk::HitRenderer::Settings renderSettings() const;       // the app's rate and block size, and the mics
    juce::ComboBox pluginChoice, mapChoice;
    juce::Label kitLabel { {}, "Kit name" }, hitsLabel { {}, "Most hits per zone" };
    juce::TextEditor kitName, hitsPerZone, pluginSearch;
    juce::TableListBox table { {}, this };
    juce::Label status;
    juce::TooltipWindow tooltips { this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

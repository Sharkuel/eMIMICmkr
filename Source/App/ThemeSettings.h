#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

/** The Theme page: Dark or Light, and a tile per palette drawn in its own colours, as on
    Mimic OS 2's Settings > THEME. A pick is saved and shown at once. */
class ThemeSettingsEditor : public juce::Component
{
public:
    explicit ThemeSettingsEditor (juce::PropertiesFile& settings);
    ~ThemeSettingsEditor() override;
    void resized() override;

private:
    class Tile;
    void pick (const juce::String& name, bool light);

    juce::PropertiesFile& settings;
    juce::String name;
    bool light = false;
    juce::TextButton darkButton { "Dark" }, lightButton { "Light" };
    juce::OwnedArray<Tile> tiles;
    juce::Label note;
};

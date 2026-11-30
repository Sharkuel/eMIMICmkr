#include "ThemeSettings.h"
#include "Theme.h"

class ThemeSettingsEditor::Tile : public juce::Component
{
public:
    Tile (ThemeSettingsEditor& o, const juce::String& n) : owner (o), name (n)
    {
        setTitle (name);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        const auto s = Theme::swatch (name, owner.light);
        auto area = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (s.background);
        g.fillRect (area);
        // A panel with a line of text and an accent bar, as the palette draws a page.
        auto inside = area.reduced (8.0f);
        const auto title = inside.removeFromTop (20.0f);
        g.setColour (s.text);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText (name, title, juce::Justification::centredLeft, true);
        inside.removeFromTop (4.0f);
        g.setColour (s.panel);
        g.fillRect (inside);
        auto bar = inside.reduced (6.0f);
        g.setColour (s.accent);
        g.fillRect (bar.removeFromLeft (bar.getWidth() * 0.4f).withHeight (8.0f));
        g.setColour (s.text.withAlpha (0.6f));
        g.fillRect (bar.removeFromBottom (4.0f).withWidth (bar.getWidth() * 0.7f));

        const bool picked = owner.name == name;
        g.setColour (picked ? Theme::current().accent : findColour (juce::ComboBox::outlineColourId));
        g.drawRect (area, picked ? 3.0f : 1.0f);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()))
            owner.pick (name, owner.light);
    }

private:
    ThemeSettingsEditor& owner;
    juce::String name;
};

ThemeSettingsEditor::ThemeSettingsEditor (juce::PropertiesFile& s) : settings (s)
{
    const auto saved = settings.getValue (Theme::settingsKey(), Theme::toSaved ("eMIMICmkr", false));
    name = saved.upToLastOccurrenceOf (" ", false, false);
    light = saved.endsWith (" light");
    if (! Theme::names().contains (name))
        name = "eMIMICmkr";

    for (auto* b : { &darkButton, &lightButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        addAndMakeVisible (b);
    }
    (light ? lightButton : darkButton).setToggleState (true, juce::dontSendNotification);
    darkButton.onClick = [this] { pick (name, false); };
    lightButton.onClick = [this] { pick (name, true); };

    for (const auto& n : Theme::names())
        addAndMakeVisible (tiles.add (new Tile (*this, n)));

    note.setText ("eMIMICmkr is the app's own look. The others are Mimic OS 2's themes: Pearl, Anthropic and the "
                  "palettes of the Noctalia shell.",
                  juce::dontSendNotification);
    note.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (note);
    setSize (760, 548);
}

ThemeSettingsEditor::~ThemeSettingsEditor() = default;

void ThemeSettingsEditor::pick (const juce::String& newName, bool newLight)
{
    name = newName;
    light = newLight;
    settings.setValue (Theme::settingsKey(), Theme::toSaved (name, light));
    settings.saveIfNeeded();
    Theme::apply (name, light);
    for (auto* t : tiles)
        t->repaint();
}

void ThemeSettingsEditor::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (30);
    darkButton.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (6);
    lightButton.setBounds (top.removeFromLeft (100));
    area.removeFromTop (10);
    note.setBounds (area.removeFromBottom (40));
    area.removeFromBottom (6);

    constexpr int columns = 4, gap = 8;
    const int rows = (tiles.size() + columns - 1) / columns;
    const int w = (area.getWidth() - gap * (columns - 1)) / columns;
    const int h = juce::jmin (90, (area.getHeight() - gap * (rows - 1)) / juce::jmax (1, rows));
    for (int i = 0; i < tiles.size(); ++i)
        tiles[i]->setBounds (area.getX() + (i % columns) * (w + gap), area.getY() + (i / columns) * (h + gap), w, h);
}

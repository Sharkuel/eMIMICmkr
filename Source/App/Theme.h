#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

/** The app's colours, as Mimic OS 2's Settings > THEME has them: a palette, in dark or light.

    "eMIMICmkr" is the app's own look (JUCE's dark or light scheme) and the default. The others
    are Mimic OS 2's (tools/mimic-ui/theme.c): Pearl, Anthropic, and the built-in palettes of the
    Noctalia shell (MIT licence, (c) noctalia-dev). Their in-between shades are mixed the same way,
    and the accent and status colours made darker (light) or lighter (dark) until they read. */
namespace Theme
{
    struct Colours
    {
        juce::Colour text, accent, ink, red, green, blue;
        juce::Colour good, warn, bad;   // the kit memory meter
        bool light = false;
    };

    juce::StringArray names();
    /** The colours in use now. */
    const Colours& current();
    /** Puts a palette on the default look and every open window. An unknown name is "eMIMICmkr". */
    void apply (const juce::String& name, bool light);

    /** A palette's main colours, for its tile on the Theme page. */
    struct Swatch
    {
        juce::Colour background, panel, text, accent;
    };
    Swatch swatch (const juce::String& name, bool light);

    /** The theme as the settings keep it: "Nord light". */
    inline juce::String settingsKey() { return "theme"; }
    void applySaved (const juce::String& saved);
    juce::String toSaved (const juce::String& name, bool light);
}

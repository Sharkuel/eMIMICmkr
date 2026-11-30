#include "Theme.h"
#include <cmath>

namespace Theme
{
namespace
{
// What a palette gives; the rest is mixed from it (as Mimic OS 2's theme.c does).
struct Base
{
    juce::uint32 bg, panel, text, dim, outline, accent, ink, blue, green, red;
};
struct Palette
{
    const char* name;
    Base dark, light;
};

const Palette palettes[] {
    { "Pearl",
      { 0x070707, 0x151515, 0xf4f4f4, 0xa6a6a6, 0x3a3a3a, 0xe3222a, 0xffffff, 0x4aa3df, 0x4cc38a, 0xff7a6e },
      { 0xefefef, 0xffffff, 0x111111, 0x545454, 0xc2c2c2, 0xb5141c, 0xffffff, 0x1f6fa8, 0x1d7f4c, 0x8c1f3c } },
    { "Anthropic",
      { 0x121417, 0x1b1e22, 0xe8e6e1, 0xa3a8ae, 0x3a3f45, 0xf2a33a, 0x15120c, 0x5ab0e6, 0x4cc38a, 0xe5534b },
      { 0xe6e4df, 0xf7f6f3, 0x1b1d20, 0x4d5258, 0xa8a49c, 0xb4660a, 0xffffff, 0x1f6fa8, 0x1d7f4c, 0xc0302a } },
    { "Noctalia",
      { 0x15162e, 0x20213d, 0xece9f4, 0xa5a7c6, 0x3e4166, 0xf7e9a8, 0x302c1e, 0xa0ddc0, 0xa5d19c, 0xed8296 },
      { 0xdcddea, 0xcfd2e4, 0x292b45, 0x414765, 0xa4aac9, 0x5058b1, 0xf0eff7, 0x3b4168, 0x39683a, 0xa53c59 } },
    { "Ayu",
      { 0x0b0e14, 0x1e222a, 0xd1d1c7, 0x8e959e, 0x565b66, 0xe6b450, 0x0b0e14, 0x39bae6, 0x7fd962, 0xd95757 },
      { 0xf8f9fa, 0xe4e6e9, 0x42474c, 0x6e757c, 0x8a9199, 0xff8f40, 0xf8f9fa, 0x55b4d4, 0x6cbf43, 0xe65050 } },
    { "Catppuccin",
      { 0x1e1e2e, 0x313244, 0xcdd6f4, 0xa3b4eb, 0x4c4f69, 0xcba6f7, 0x11111b, 0x94e2d5, 0xa6e3a1, 0xf38ba8 },
      { 0xeff1f5, 0xccd0da, 0x4c4f69, 0x6c6f85, 0xa5adcb, 0x8839ef, 0xeff1f5, 0x40a02b, 0x40a02b, 0xd20f39 } },
    { "Dracula",
      { 0x282a36, 0x44475a, 0xf8f8f2, 0xd6d8e0, 0x5a5e77, 0xbd93f9, 0x282a36, 0x8be9fd, 0x50fa7b, 0xff5555 },
      { 0xf8f8f2, 0xe6e6ea, 0x282a36, 0x44475a, 0xcacad3, 0x8332f4, 0xffffff, 0x0398b9, 0x50fa7b, 0xff5555 } },
    { "Eldritch",
      { 0x212337, 0x292e42, 0xebfafa, 0xabb4da, 0x3b4261, 0x37f499, 0x171928, 0xa48cf2, 0x37f499, 0xf16c75 },
      { 0xf0f3f4, 0xd5d9db, 0x1e2029, 0x1e2029, 0xc9cbcd, 0xfb5bb6, 0x1e2029, 0x8a69f7, 0x1a9960, 0xfb5b66 } },
    { "Gruvbox",
      { 0x282828, 0x3c3836, 0xfbf1c7, 0xebdbb2, 0x57514e, 0xb8bb26, 0x282828, 0x83a598, 0x98971a, 0xfb4934 },
      { 0xfbf1c7, 0xebdbb2, 0x3c3836, 0x7c6f64, 0xbdae93, 0x98971a, 0xfbf1c7, 0x458588, 0x98971a, 0xcc241d } },
    { "Kanagawa",
      { 0x1f1f28, 0x2a2a37, 0xc8c093, 0x717c7c, 0x363646, 0x76946a, 0x1f1f28, 0x7e9cd8, 0x76946a, 0xc34043 },
      { 0xf2ecbc, 0xe5ddb0, 0x545464, 0x8a8980, 0xcfc49c, 0x6f894e, 0xf2ecbc, 0x4d699b, 0x6f894e, 0xc84053 } },
    { "Nord",
      { 0x2e3440, 0x3b4252, 0xeceff4, 0xd8dee9, 0x505a70, 0x8fbcbb, 0x2e3440, 0x5e81ac, 0xa3be8c, 0xbf616a },
      { 0xeceff4, 0xe5e9f0, 0x2e3440, 0x4c566a, 0xc5cedd, 0x5e81ac, 0xeceff4, 0x6fa9a8, 0x96b17f, 0xbf616a } },
    { "Rose Pine",
      { 0x191724, 0x26233a, 0xe0def4, 0x908caa, 0x403d52, 0xebbcba, 0x191724, 0x9ccfd8, 0x31748f, 0xeb6f92 },
      { 0xfffaf3, 0xf2e9e1, 0x575279, 0x797593, 0xdfdad9, 0xd7827e, 0xfaf4ed, 0x286983, 0x286983, 0xb4637a } },
    { "Tokyo Night",
      { 0x1a1b26, 0x24283b, 0xc0caf5, 0x9aa5ce, 0x353d57, 0x7aa2f7, 0x16161e, 0x9ece6a, 0x9ece6a, 0xf7768e },
      { 0xe1e2e7, 0xd0d5e3, 0x3760bf, 0x6172b0, 0xb4b5b9, 0x2e7de9, 0xe1e2e7, 0x587539, 0x587539, 0xf52a65 } },
};
const juce::String appLook = "eMIMICmkr";

Colours now;   // set by apply(), which the main window calls first

juce::Colour rgb (juce::uint32 c) { return juce::Colour (0xff000000 | c); }

juce::Colour mix (juce::Colour a, juce::Colour b, float t) { return a.interpolatedWith (b, t); }

double luminance (juce::Colour c)
{
    auto lin = [] (juce::uint8 v)
    {
        const double x = v / 255.0;
        return x <= 0.03928 ? x / 12.92 : std::pow ((x + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin (c.getRed()) + 0.7152 * lin (c.getGreen()) + 0.0722 * lin (c.getBlue());
}

double contrast (juce::Colour a, juce::Colour b)
{
    const double x = luminance (a), y = luminance (b);
    return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05);
}

/** c, moved towards black or white until it has `want` contrast on both backgrounds. */
juce::Colour readable (juce::Colour c, juce::Colour bg1, juce::Colour bg2, double want, bool light)
{
    for (int i = 0; i < 20 && (contrast (c, bg1) < want || contrast (c, bg2) < want); ++i)
        c = mix (c, light ? juce::Colours::black : juce::Colours::white, 0.1f);
    return c;
}

juce::Colour inkOn (juce::Colour fill, juce::Colour preferred)
{
    if (contrast (preferred, fill) >= 4.5)
        return preferred;
    return contrast (juce::Colours::black, fill) > contrast (juce::Colours::white, fill) ? juce::Colours::black
                                                                                         : juce::Colours::white;
}

void repaintEverything (juce::LookAndFeel& look)
{
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* c = desktop.getComponent (i))
        {
            if (auto* window = dynamic_cast<juce::ResizableWindow*> (c))
                window->setBackgroundColour (look.findColour (juce::ResizableWindow::backgroundColourId));
            c->sendLookAndFeelChange();
            c->repaint();
        }
}
} // namespace

juce::StringArray names()
{
    juce::StringArray result { appLook };
    for (const auto& p : palettes)
        result.add (p.name);
    return result;
}

const Colours& current() { return now; }

void apply (const juce::String& name, bool light)
{
    auto* look = dynamic_cast<juce::LookAndFeel_V4*> (&juce::LookAndFeel::getDefaultLookAndFeel());
    if (look == nullptr)
        return;

    const Palette* palette = nullptr;
    for (const auto& p : palettes)
        if (name == p.name)
            palette = &p;

    if (palette == nullptr)
    {
        // The app's own look: JUCE's schemes, and the colours the app has always used on them.
        look->setColourScheme (light ? juce::LookAndFeel_V4::getLightColourScheme()
                                     : juce::LookAndFeel_V4::getDarkColourScheme());
        Colours c;
        c.light = light;
        c.text = light ? juce::Colours::black : juce::Colours::white;
        c.accent = juce::Colour (0xffffc107);
        c.ink = juce::Colours::black;
        c.red = juce::Colour (0xffe20000);
        c.green = light ? juce::Colour (0xff2e7d32) : juce::Colour (0xff8fd18f);
        c.blue = juce::Colour (0xff3d7ea6);
        c.good = c.green;
        c.warn = light ? juce::Colour (0xff9a6b00) : juce::Colour (0xffe8c15a);
        c.bad = light ? juce::Colour (0xffc62828) : juce::Colour (0xffe86a5a);
        now = c;
    }
    else
    {
        const auto& b = light ? palette->light : palette->dark;
        const auto bg = rgb (b.bg), panel = rgb (b.panel);
        Colours c;
        c.light = light;
        c.text = readable (rgb (b.text), bg, panel, 7.0, light);
        c.accent = readable (rgb (b.accent), bg, panel, 3.2, light);
        c.blue = readable (rgb (b.blue), bg, panel, 3.2, light);
        c.green = readable (rgb (b.green), bg, panel, 3.2, light);
        c.red = readable (rgb (b.red), bg, panel, 3.2, light);
        c.ink = inkOn (c.accent, rgb (b.ink));
        c.good = c.green;
        c.warn = c.accent;
        c.bad = c.red;
        now = c;

        const auto line = mix (panel, rgb (b.outline), 0.55f);
        look->setColourScheme ({ bg,           // window background
                                 panel,        // widget background
                                 panel,        // menu background
                                 line,         // outline
                                 c.text,       // default text
                                 c.accent,     // default fill
                                 c.ink,        // highlighted text
                                 c.accent,     // highlighted fill
                                 c.text });    // menu text
        // Selected rows and text: the accent, faintly, as Mimic OS 2 tints its selected rows.
        look->setColour (juce::TextEditor::highlightColourId, mix (panel, c.accent, 0.3f));
        look->setColour (juce::TextEditor::highlightedTextColourId, c.text);
        look->setColour (juce::ListBox::backgroundColourId, bg);
        look->setColour (juce::TableHeaderComponent::textColourId, c.text);
        look->setColour (juce::TooltipWindow::textColourId, c.text);
        look->setColour (juce::Label::textWhenEditingColourId, c.text);
        look->setColour (juce::TextEditor::textColourId, c.text);
        look->setColour (juce::CaretComponent::caretColourId, c.accent);
    }
    repaintEverything (*look);
}

Swatch swatch (const juce::String& name, bool light)
{
    for (const auto& p : palettes)
        if (name == p.name)
        {
            const auto& b = light ? p.light : p.dark;
            return { rgb (b.bg), rgb (b.panel), rgb (b.text), rgb (b.accent) };
        }
    using S = juce::LookAndFeel_V4::ColourScheme;
    const auto scheme = light ? juce::LookAndFeel_V4::getLightColourScheme() : juce::LookAndFeel_V4::getDarkColourScheme();
    return { scheme.getUIColour (S::windowBackground), scheme.getUIColour (S::widgetBackground),
             scheme.getUIColour (S::defaultText), juce::Colour (0xffe20000) };
}

juce::String toSaved (const juce::String& name, bool light)
{
    return name + (light ? " light" : " dark");
}

void applySaved (const juce::String& saved)
{
    // Names have spaces ("Tokyo Night"): the mode is the last word.
    const auto mode = saved.fromLastOccurrenceOf (" ", false, false);
    apply (saved.upToLastOccurrenceOf (" ", false, false), mode == "light");
}
} // namespace Theme

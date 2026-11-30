#include "PieceDefaultsEditor.h"
#include "Theme.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include "../Core/WavToMci.h"

namespace
{
using emk::PieceDefaults;

const juce::Colour red (0xffe20000);   // the logo's red, as on Record kit

/** The converter's own length for a kind of piece, as WavToMci::maxSeconds gives it. */
double pearlLength (PieceDefaults::Type t)
{
    switch (t)
    {
        case PieceDefaults::kick:   return emk::WavToMci::maxSeconds ("kick", false);
        case PieceDefaults::snare:  return emk::WavToMci::maxSeconds ("snare", false);
        case PieceDefaults::tom:    return emk::WavToMci::maxSeconds ("tom", false);
        case PieceDefaults::hiHat:  return emk::WavToMci::maxSeconds ("hat", false);
        case PieceDefaults::ride:   return emk::WavToMci::maxSeconds ("cymbal", true);
        case PieceDefaults::cymbal: return emk::WavToMci::maxSeconds ("cymbal", false);
        case PieceDefaults::perc:
        case PieceDefaults::typeCount:
        default:                    return emk::WavToMci::maxSeconds ("perc", false);
    }
}

juce::String seconds (double s)
{
    return juce::String (s, juce::exactlyEqual (s, std::floor (s)) ? 0 : 1) + " s";
}

void numberSlider (juce::Slider& s, double low, double high, double step, double home)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 150, 20);
    s.setRange (low, high, step);
    s.setDoubleClickReturnValue (true, home);
}

juce::String decibels (double gain)
{
    if (gain <= 0.0001)
        return "-inf dB";
    const auto db = juce::Decibels::gainToDecibels (gain);
    return (db >= 0.05 ? "+" : "") + juce::String (db, 1) + " dB";
}
} // namespace

PieceDefaults PieceDefaultsEditor::load (juce::PropertiesFile& settings)
{
    return PieceDefaults::fromXmlString (settings.getValue (settingsKey));
}

void PieceDefaultsEditor::save (juce::PropertiesFile& settings, const PieceDefaults& d)
{
    const auto text = d.toXmlString();
    if (text.isEmpty())
        settings.removeValue (settingsKey);
    else
        settings.setValue (settingsKey, text);
    settings.saveIfNeeded();
}

PieceDefaultsEditor::PieceDefaultsEditor (juce::PropertiesFile& s)
    : settings (s), defaults (load (s))
{
    addAndMakeVisible (piecesGroup);
    for (int t = 0; t < PieceDefaults::typeCount; ++t)
    {
        auto* b = typeButtons.add (new juce::TextButton());
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        b->setColour (juce::TextButton::buttonOnColourId, red);
        b->onClick = [this, t] { select ((PieceDefaults::Type) t); };
        addAndMakeVisible (b);
    }
    showTypeNames();

    for (auto* g : { &recordGroup, &instrumentGroup, &kitGroup })
        addAndMakeVisible (g);
    title.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    addAndMakeVisible (title);

    numberSlider (hits, 0, 300, 1, 0);
    hits.textFromValueFunction = [] (double v)
        { return v < 1 ? juce::String ("Main window's") : juce::String ((int) v); };
    softest.textFromValueFunction = hardest.textFromValueFunction = [] (double v) { return juce::String ((int) v); };
    hits.valueFromTextFunction = [] (const juce::String& t) { return (double) t.getIntValue(); };
    hits.setTooltip ("The most velocities recorded per zone of this kind of piece, in place of the main window's "
                     "Most hits per zone. Fit Editor limits still keeps the piece within what the Mimic holds. "
                     "Double-click: the main window's.");

    numberSlider (softest, 1, 127, 1, 1);
    numberSlider (hardest, 1, 127, 1, 127);
    softest.setTooltip ("The softest hit recorded. Hits are spread evenly from the hardest down to this. "
                        "Double-click: 1.");
    hardest.setTooltip ("The hardest hit recorded. Double-click: 127.");

    numberSlider (recordSeconds, 0, 60, 0.5, 0);
    recordSeconds.textFromValueFunction = [] (double v)
        { return v <= 0 ? juce::String ("Until it rings out (30 s)") : seconds (v); };
    recordSeconds.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
    recordSeconds.setTooltip ("The longest each hit is recorded for. A hit stops sooner once it has rung down "
                              "to 90 dB below its peak. Double-click: up to 30 s.");

    numberSlider (openings, 2, 5, 1, 5);
    openings.textFromValueFunction = [] (double v)
    {
        const int n = juce::roundToInt (v);
        return n >= 5 ? juce::String ("5 (the map's own)")
                      : juce::String (n) + (n == 2 ? " (closed, open)" : n == 3 ? " (closed, half, open)" : "");
    };
    openings.valueFromTextFunction = [] (const juce::String& t) { return (double) juce::jlimit (2, 5, t.getIntValue()); };
    openings.setTooltip ("How many pedal positions each hi-hat area (bow, edge, bell) is recorded at, from closed to "
                         "open on CC4. Fewer take less time and disk; the Mimic's five steps are then shared out "
                         "between them (with 3: closed, closed, half, open, open). Rows whose openings are notes of "
                         "their own (ML Drums) aren't changed. Double-click: 5.");

    numberSlider (keepSeconds, 0, 60, 0.5, 0);
    keepSeconds.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
    keepSeconds.setTooltip ("How long each hit is kept in the Mimic instrument; longer hits are cut and faded "
                            "out (cymbals over the second half). Pearl-like keeps them close to Pearl's own "
                            "sounds. Double-click: Pearl-like.");

    hatPad.addItem ("A hi-hat, for the hi-hat pad and its pedal", 1 + PieceDefaults::hatOnly);
    hatPad.addItem ("That, and a closed hi-hat for a cymbal pad", 1 + PieceDefaults::hatAndPad);
    hatPad.addItem ("Only a closed hi-hat for a cymbal pad", 1 + PieceDefaults::padOnly);
    hatPad.setTooltip ("A closed hi-hat for a 2- or 3-zone cymbal pad, e.g. a second hat pad for double bass: a "
                       "ride-type instrument made from the closed hits, bow on the bow, edge on the edge, and the "
                       "hat's bell on the bell (its edge when no bell was recorded). With both, it is named "
                       "\"<hi-hat> 3-zone\". With Only, just the closed hits are recorded: the openings, pedal "
                       "and foot splash rows are skipped.");
    hatPad.onChange = [this] { store(); };
    addAndMakeVisible (hatPad);
    addAndMakeVisible (hatPadLabel);

    numberSlider (volume, 0, 3, 0.001, 1);
    volume.setSkewFactorFromMidPoint (1.0);
    volume.textFromValueFunction = [] (double v) { return decibels (v); };
    volume.valueFromTextFunction = [] (const juce::String& t)
    {
        return t.containsIgnoreCase ("inf") ? 0.0 : juce::Decibels::decibelsToGain (t.retainCharacters ("-+.0123456789").getDoubleValue());
    };
    volume.setTooltip ("The slot's volume when this kind of piece is put in a kit (iv in the .kit). "
                       "Double-click: 0 dB, the kit's own.");

    numberSlider (tune, 0, 1, 0.005, 0.5);
    tune.textFromValueFunction = [] (double v)
    {
        const auto n = juce::roundToInt ((v - 0.5) * 200.0);
        return n == 0 ? juce::String ("0") : (n > 0 ? "+" : "") + juce::String (n);
    };
    tune.valueFromTextFunction = [] (const juce::String& t) { return 0.5 + t.getDoubleValue() / 200.0; };
    tune.setTooltip ("The slot's tuning, -100 to +100 like the Mimic's own knob (tn in the .kit). "
                     "Double-click: as recorded.");

    numberSlider (pan, 0, 1, 0.005, 0.5);
    pan.textFromValueFunction = [] (double v)
    {
        const auto amount = juce::roundToInt ((v - 0.5) * 200.0);
        return amount == 0 ? juce::String ("C") : (amount < 0 ? "L " : "R ") + juce::String (std::abs (amount));
    };
    pan.valueFromTextFunction = [] (const juce::String& t)
    {
        const auto n = t.retainCharacters ("0123456789").getDoubleValue() / 200.0;
        return t.containsIgnoreCase ("L") ? 0.5 - n : t.containsIgnoreCase ("R") ? 0.5 + n : 0.5;
    };
    pan.setTooltip ("Pans every mic of the slot. Double-click: centre.");

    for (auto* sl : { &hits, &softest, &hardest, &recordSeconds, &openings, &keepSeconds, &volume, &tune, &pan })
    {
        addAndMakeVisible (sl);
        sl->onValueChange = [this] { store(); };
    }
    for (auto* l : { &hitsLabel, &softestLabel, &hardestLabel, &recordLabel, &openingsLabel, &keepLabel, &volumeLabel,
                     &tuneLabel, &panLabel })
        addAndMakeVisible (l);

    resetButton.onClick = [this]
    {
        defaults[selected] = {};
        save (settings, defaults);
        show();
        if (onChange) onChange();
    };
    resetAllButton.onClick = [this]
    {
        defaults = {};
        save (settings, defaults);
        show();
        if (onChange) onChange();
    };
    addAndMakeVisible (resetButton);
    addAndMakeVisible (resetAllButton);

    note.setText ("Recording settings apply to the rows of this kind of piece when you record a kit. The longest "
                  "hit kept applies when WAV hits are built into Mimic instruments. The kit slot settings apply "
                  "when Build Mimic kit or the Kit editor puts this kind of instrument in an empty slot; a slot "
                  "that already holds something keeps its own mixer settings. A piece marked * has its own "
                  "settings; a value at its default (double-click a fader) leaves the app as before.",
                  juce::dontSendNotification);
    note.setJustificationType (juce::Justification::topLeft);
    lookAndFeelChanged();
    addAndMakeVisible (note);

    select (PieceDefaults::kick);
    setSize (760, 548);
}

void PieceDefaultsEditor::showTypeNames()
{
    for (int t = 0; t < typeButtons.size(); ++t)
    {
        const auto type = (PieceDefaults::Type) t;
        typeButtons[t]->setButtonText (PieceDefaults::nameOf (type) + (defaults[type].isNeutral() ? "" : " *"));
    }
}

void PieceDefaultsEditor::select (PieceDefaults::Type t)
{
    selected = t;
    typeButtons[(int) t]->setToggleState (true, juce::dontSendNotification);
    show();
}

void PieceDefaultsEditor::show()
{
    const juce::ScopedValueSetter<bool> guard (showing, true);
    const auto& d = defaults[selected];
    title.setText (PieceDefaults::nameOf (selected), juce::dontSendNotification);
    const auto pearl = pearlLength (selected);
    const bool hat = selected == PieceDefaults::hiHat;
    keepSeconds.textFromValueFunction = [pearl, hat] (double v)
    {
        return v > 0 ? seconds (v)
                     : "Pearl-like (" + seconds (pearl) + (hat ? ", open 8 s)" : ")");
    };
    hits.setValue (d.hits, juce::dontSendNotification);
    softest.setValue (d.softest, juce::dontSendNotification);
    hardest.setValue (d.hardest, juce::dontSendNotification);
    recordSeconds.setValue (d.recordSeconds, juce::dontSendNotification);
    openings.setValue (d.hatOpenings > 0 ? d.hatOpenings : 5, juce::dontSendNotification);
    openings.setVisible (selected == PieceDefaults::hiHat);
    openingsLabel.setVisible (selected == PieceDefaults::hiHat);
    keepSeconds.setValue (d.keepSeconds, juce::dontSendNotification);
    hatPad.setSelectedId (1 + d.hatPad, juce::dontSendNotification);
    hatPad.setVisible (hat);
    hatPadLabel.setVisible (hat);
    for (auto* sl : { &hits, &softest, &hardest, &recordSeconds, &openings, &keepSeconds, &volume, &tune, &pan })
        sl->updateText();   // a value that didn't change keeps its old text otherwise
    volume.setValue (d.volume, juce::dontSendNotification);
    tune.setValue (d.tune, juce::dontSendNotification);
    pan.setValue (d.pan, juce::dontSendNotification);
    showTypeNames();
}

void PieceDefaultsEditor::store()
{
    if (showing)
        return;
    auto& d = defaults[selected];
    d.hits = (int) hits.getValue();
    d.softest = (int) softest.getValue();
    d.hardest = (int) hardest.getValue();
    // Softest above hardest: the other end follows.
    if (d.softest > d.hardest)
    {
        if (softest.isMouseButtonDown())
            d.hardest = d.softest;
        else
            d.softest = d.hardest;
        const juce::ScopedValueSetter<bool> guard (showing, true);
        softest.setValue (d.softest, juce::dontSendNotification);
        hardest.setValue (d.hardest, juce::dontSendNotification);
    }
    d.recordSeconds = recordSeconds.getValue();
    if (selected == PieceDefaults::hiHat)
    {
        const int n = juce::roundToInt (openings.getValue());
        d.hatOpenings = n >= 5 ? 0 : n;
        d.hatPad = juce::jmax (1, hatPad.getSelectedId()) - 1;
    }
    d.keepSeconds = keepSeconds.getValue();
    // Near the neutral value counts as it, so a fader dragged back leaves the kit alone.
    d.volume = std::abs (volume.getValue() - 1.0) < 0.0015 ? 1.0f : (float) volume.getValue();
    d.tune = (float) tune.getValue();
    d.pan = (float) pan.getValue();
    save (settings, defaults);
    showTypeNames();
    if (onChange)
        onChange();
}

void PieceDefaultsEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void PieceDefaultsEditor::lookAndFeelChanged()
{
    note.setColour (juce::Label::textColourId, Theme::current().text.withAlpha (0.7f));
}

void PieceDefaultsEditor::resized()
{
    constexpr int gap = 10, rowH = 28, frameTop = 22, frameSide = 10;
    auto area = getLocalBounds().reduced (gap);

    auto left = area.removeFromLeft (220);
    piecesGroup.setBounds (left);
    auto inside = left.withTrimmedTop (frameTop).reduced (frameSide, 0);
    for (auto* b : typeButtons)
    {
        b->setBounds (inside.removeFromTop (32).reduced (0, 2));
    }
    inside.removeFromTop (gap);
    resetButton.setBounds (inside.removeFromTop (30).reduced (0, 2));
    resetAllButton.setBounds (inside.removeFromTop (30).reduced (0, 2));
    area.removeFromLeft (gap);

    title.setBounds (area.removeFromTop (30));
    area.removeFromTop (4);

    auto rows = [&] (juce::GroupComponent& group, std::initializer_list<std::pair<juce::Label*, juce::Component*>> list)
    {
        auto frame = area.removeFromTop (frameTop + (int) list.size() * rowH + 8);
        group.setBounds (frame);
        auto in = frame.withTrimmedTop (frameTop).reduced (frameSide, 0);
        for (const auto& [label, control] : list)
        {
            auto row = in.removeFromTop (rowH).reduced (0, 2);
            label->setBounds (row.removeFromLeft (130));
            control->setBounds (row);
        }
        area.removeFromTop (6);
    };
    rows (recordGroup, { { &hitsLabel, &hits }, { &softestLabel, &softest }, { &hardestLabel, &hardest },
                         { &recordLabel, &recordSeconds }, { &openingsLabel, &openings } });
    rows (instrumentGroup, { { &keepLabel, &keepSeconds }, { &hatPadLabel, &hatPad } });
    rows (kitGroup, { { &volumeLabel, &volume }, { &tuneLabel, &tune }, { &panLabel, &pan } });
    note.setBounds (area);
}

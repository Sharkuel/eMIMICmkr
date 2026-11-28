#include "InstrumentEditor.h"

namespace
{
const juce::Colour red (0xffe20000);   // the logo's red, as on Record kit
constexpr int zoneH = 28, layerH = 24, cellW = 19, labelW = 68, gap = 10, frameTop = 22, frameSide = 10, buttonH = 30;

juce::String padZoneName (const std::optional<int>& type)
{
    if (! type.has_value())
        return "played by the hi-hat pedal";
    for (const auto& [name, id] : emk::mci::zoneTypes())
        if (id == *type)
            return "pad zone: " + name;
    return "pad zone " + juce::String (*type);
}
} // namespace

//==============================================================================
class InstrumentEditor::CellGrid : public juce::Component
{
public:
    struct Pick
    {
        int zone = -1, layer = -1, cell = -1;   // layer and cell -1: the zone itself
    };

    const emk::InstrumentEdit* edit = nullptr;
    Pick pick;
    std::function<void()> onPick;

    void layOut (int width)
    {
        int h = 0;
        if (edit != nullptr)
            for (const auto& z : edit->zones)
                h += zoneH + layerH * juce::jmax (1, (int) z.layers.size()) + 6;
        setSize (width, juce::jmax (h, 10));
    }

    void paint (juce::Graphics& g) override
    {
        if (edit == nullptr)
            return;
        int y = 0;
        for (int z = 0; z < (int) edit->zones.size(); ++z)
        {
            const auto& zone = edit->zones[(size_t) z];
            const juce::Rectangle<int> head (0, y, getWidth(), zoneH);
            const bool zonePicked = pick.zone == z && pick.layer < 0;
            g.setColour (zonePicked ? red : juce::Colours::white.withAlpha (0.08f));
            g.fillRect (head.reduced (0, 2));
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
            const auto name = zone.name().isNotEmpty() ? zone.name() : "Zone " + juce::String (z + 1);
            g.drawText (name, head.reduced (6, 0), juce::Justification::centredLeft);
            g.setFont (juce::FontOptions (13.0f));
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.drawText (padZoneName (zone.zoneType) + ", " + juce::String (zone.cellCount()) + " cells",
                        head.reduced (6, 0), juce::Justification::centredRight);
            y += zoneH;
            if (zone.layers.empty())
            {
                g.drawText ("no cells", juce::Rectangle<int> (labelW, y, getWidth() - labelW, layerH), juce::Justification::centredLeft);
                y += layerH;
            }
            for (int l = 0; l < (int) zone.layers.size(); ++l)
            {
                const auto& layer = zone.layers[(size_t) l];
                g.setColour (juce::Colours::white.withAlpha (0.7f));
                g.drawText ("vel " + juce::String (layer.minVelocity()) + "+", juce::Rectangle<int> (6, y, labelW - 6, layerH),
                            juce::Justification::centredLeft);
                for (int c = 0; c < (int) layer.cells.size(); ++c)
                {
                    const auto box = cellBox (y, c);
                    const bool picked = pick.zone == z && pick.layer == l && pick.cell == c;
                    g.setColour (picked ? red : juce::Colour (0xff3d7ea6));
                    g.fillRect (box);
                    g.setColour (juce::Colours::white);
                    g.drawText (juce::String (c + 1), box, juce::Justification::centred);
                }
                y += layerH;
            }
            y += 6;
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (edit == nullptr)
            return;
        int y = 0;
        for (int z = 0; z < (int) edit->zones.size(); ++z)
        {
            const auto& zone = edit->zones[(size_t) z];
            if (e.y >= y && e.y < y + zoneH)
                return choose ({ z, -1, -1 });
            y += zoneH;
            for (int l = 0; l < (int) zone.layers.size(); ++l, y += layerH)
                for (int c = 0; c < (int) zone.layers[(size_t) l].cells.size(); ++c)
                    if (cellBox (y, c).contains (e.getPosition()))
                        return choose ({ z, l, c });
            if (zone.layers.empty())
                y += layerH;
            y += 6;
        }
    }

private:
    static juce::Rectangle<int> cellBox (int y, int c)
    {
        return { labelW + c * (cellW + 2), y + 3, cellW, layerH - 6 };
    }

    void choose (Pick p)
    {
        pick = p;
        repaint();
        if (onPick)
            onPick();
    }
};

//==============================================================================
InstrumentEditor::InstrumentEditor (juce::PropertiesFile& s)
    : settings (s), leftGrid (std::make_unique<CellGrid>()), rightGrid (std::make_unique<CellGrid>())
{
    for (auto* c : std::initializer_list<juce::Component*> { &leftGroup, &rightGroup, &openButton, &saveButton, &saveAsButton,
                                                             &openOtherButton, &leftTitle, &rightTitle, &leftView, &rightView,
                                                             &copyZoneButton, &copyCellButton, &wavButton, &removeButton,
                                                             &downButton, &upButton, &status })
        addAndMakeVisible (c);
    leftView.setViewedComponent (leftGrid.get(), false);
    rightView.setViewedComponent (rightGrid.get(), false);
    leftView.setScrollBarsShown (true, false);
    rightView.setScrollBarsShown (true, false);
    for (auto* t : { &leftTitle, &rightTitle })
    {
        t->setFont (juce::FontOptions (16.0f, juce::Font::bold));
        t->setMinimumHorizontalScale (0.6f);
    }
    status.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.8f));

    // Picking a cell plays it, as clicking one in the Editor does.
    auto playPick = [this] (const std::unique_ptr<emk::InstrumentEdit>& e, const CellGrid& grid)
    {
        if (e != nullptr && grid.pick.cell >= 0 && onPlay)
            onPlay (e->preview (grid.pick.zone, grid.pick.layer, grid.pick.cell));
        refresh();
    };
    leftGrid->onPick = [this, playPick] { playPick (edit, *leftGrid); };
    rightGrid->onPick = [this, playPick] { playPick (source, *rightGrid); };

    openButton.onClick = [this] { choose (false); };
    openOtherButton.onClick = [this] { choose (true); };
    saveButton.onClick = [this] { save (false); };
    saveAsButton.onClick = [this] { save (true); };
    copyZoneButton.onClick = [this] { copyZone(); };
    copyCellButton.onClick = [this] { copyCell(); };
    wavButton.onClick = [this] { addWavs(); };
    removeButton.onClick = [this] { removeCell(); };
    downButton.onClick = [this] { changeLevel (-1.0); };
    upButton.onClick = [this] { changeLevel (1.0); };

    openButton.setTooltip ("Opens the Mimic instrument (.mci) to edit.");
    openOtherButton.setTooltip ("Opens another instrument to take zones and cells from, such as a similar drum from "
                                "another library that has the zone this one lacks.");
    saveButton.setTooltip ("Writes the edited instrument over its file. The Mimic finds an instrument by its name "
                           "and library, so kits using it play the edited one.");
    saveAsButton.setTooltip ("Writes the edited instrument to a new .mci file.");
    copyZoneButton.setTooltip ("Puts the zone picked on the right in this instrument: in place of the zone the same "
                               "pad zone plays, else as a new zone.");
    copyCellButton.setTooltip ("Adds the cell picked on the right to the layer picked on the left, as one more round "
                               "robin (16 at most). Pick a cell on the left to choose its layer.");
    wavButton.setTooltip ("Adds WAV hits (44.1 kHz) to the picked layer as round robins, as recorded.");
    removeButton.setTooltip ("Takes the picked cell out. A layer left empty goes.");
    downButton.setTooltip ("Turns every cell of the picked zone down 1 dB, to sit a zone taken from another "
                           "instrument at this one's level.");
    upButton.setTooltip ("Turns every cell of the picked zone up 1 dB.");

    refresh();
    setSize (1000, 640);
}

InstrumentEditor::~InstrumentEditor()
{
    leftView.setViewedComponent (nullptr, false);
    rightView.setViewedComponent (nullptr, false);
}

void InstrumentEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void InstrumentEditor::resized()
{
    auto area = getLocalBounds().reduced (gap);
    status.setBounds (area.removeFromBottom (24));
    area.removeFromBottom (6);

    auto middle = area.withSizeKeepingCentre (130, area.getHeight());
    auto left = area.removeFromLeft (middle.getX() - area.getX() - gap);
    auto right = area.removeFromRight (area.getRight() - middle.getRight() - gap);

    auto pane = [] (juce::Rectangle<int> r, juce::GroupComponent& group, juce::Label& title, juce::Viewport& view,
                    std::initializer_list<juce::Button*> buttons)
    {
        group.setBounds (r);
        auto in = r.withTrimmedTop (frameTop).reduced (frameSide, 0).withTrimmedBottom (frameSide);
        auto row = in.removeFromTop (buttonH);
        for (auto* b : buttons)
        {
            b->setBounds (row.removeFromLeft (110).reduced (0, 1));
            row.removeFromLeft (6);
        }
        title.setBounds (in.removeFromTop (28));
        view.setBounds (in);
    };
    pane (left, leftGroup, leftTitle, leftView, { &openButton, &saveButton, &saveAsButton });
    pane (right, rightGroup, rightTitle, rightView, { &openOtherButton });
    leftGrid->layOut (leftView.getMaximumVisibleWidth());
    rightGrid->layOut (rightView.getMaximumVisibleWidth());

    auto buttons = middle.withTrimmedTop (frameTop + buttonH + 34);
    for (auto* b : { &copyZoneButton, &copyCellButton })
        b->setBounds (buttons.removeFromTop (buttonH + 4).reduced (0, 2));
    buttons.removeFromTop (24);
    for (auto* b : { &wavButton, &removeButton, &downButton, &upButton })
        b->setBounds (buttons.removeFromTop (buttonH + 4).reduced (0, 2));
}

juce::File InstrumentEditor::startFolder() const
{
    if (file != juce::File())
        return file.getParentDirectory();
    const juce::File remembered (settings.getValue ("instrumentEditorFolder"));
    return remembered.isDirectory() ? remembered : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
}

void InstrumentEditor::choose (bool other)
{
    chooser = std::make_unique<juce::FileChooser> (other ? "Open an instrument to take zones and cells from"
                                                         : "Open a Mimic instrument to edit",
                                                   other && sourceFile != juce::File() ? sourceFile.getParentDirectory() : startFolder(),
                                                   "*.mci;*.MCI");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, other] (const juce::FileChooser& fc)
    {
        if (fc.getResult().existsAsFile())
            open (fc.getResult(), other);
    });
}

bool InstrumentEditor::open (const juce::File& f, bool other)
{
    try
    {
        auto opened = std::make_unique<emk::InstrumentEdit> (emk::mci::readMci (f));
        settings.setValue ("instrumentEditorFolder", f.getParentDirectory().getFullPathName());
        if (other)
        {
            source = std::move (opened);
            sourceFile = f;
            rightGrid->pick = {};
        }
        else
        {
            edit = std::move (opened);
            file = f;
            dirty = false;
            leftGrid->pick = {};
            if (onTitleChange)
                onTitleChange (f.getFileName());
        }
        setStatus ("Opened " + f.getFileName() + ".");
        refresh();
        return true;
    }
    catch (const std::exception& e)
    {
        setStatus (f.getFileName() + " can't be opened: " + e.what());
        return false;
    }
}

void InstrumentEditor::save (bool askWhere)
{
    if (edit == nullptr)
        return;
    if (! askWhere && file != juce::File())
        return writeTo (file);
    chooser = std::make_unique<juce::FileChooser> ("Save the instrument as", file != juce::File() ? file : startFolder(), "*.mci");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult() != juce::File())
            writeTo (fc.getResult().withFileExtension ("mci"));
    });
}

void InstrumentEditor::writeTo (const juce::File& f)
{
    try
    {
        const auto result = emk::mci::writeMciFile (edit->save(), f);
        if (result.failed())
            return setStatus ("Couldn't save: " + result.getErrorMessage());
        file = f;
        dirty = false;
        if (onTitleChange)
            onTitleChange (f.getFileName());
        setStatus ("Saved " + f.getFullPathName() + ".");
    }
    catch (const std::exception& e)
    {
        setStatus (juce::String ("Couldn't save: ") + e.what());
    }
}

void InstrumentEditor::copyZone()
{
    if (edit == nullptr || source == nullptr || rightGrid->pick.zone < 0)
        return setStatus ("Pick a zone (or a cell of it) on the right first.");
    try
    {
        const auto done = edit->copyZone (*source, rightGrid->pick.zone);
        leftGrid->pick = {};
        changed();
        setStatus (done + ". Listen to it against the other zones, and use Zone -1 dB / +1 dB to match them.");
    }
    catch (const std::exception& e)
    {
        setStatus (juce::String ("Can't copy that zone: ") + e.what());
    }
}

void InstrumentEditor::copyCell()
{
    const auto& from = rightGrid->pick;
    const auto& to = leftGrid->pick;
    if (edit == nullptr || source == nullptr || from.cell < 0)
        return setStatus ("Pick a cell on the right first.");
    if (to.zone < 0)
        return setStatus ("Pick a cell on the left: the copy goes in its layer.");
    try
    {
        edit->copyCell (*source, from.zone, from.layer, from.cell, to.zone, juce::jmax (0, to.layer));
        changed();
        setStatus ("Added the cell to " + edit->zones[(size_t) to.zone].name() + ".");
    }
    catch (const std::exception& e)
    {
        setStatus (juce::String ("Can't copy that cell: ") + e.what());
    }
}

void InstrumentEditor::addWavs()
{
    const auto to = leftGrid->pick;
    if (edit == nullptr || to.zone < 0)
        return setStatus ("Pick a cell on the left first: the WAVs go in its layer.");
    chooser = std::make_unique<juce::FileChooser> ("Pick WAV hits to add", startFolder(), "*.wav;*.WAV");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, to] (const juce::FileChooser& fc)
    {
        int added = 0;
        juce::String problem;
        for (const auto& f : fc.getResults())
        {
            try
            {
                edit->addWav (f, to.zone, juce::jmax (0, to.layer));
                ++added;
            }
            catch (const std::exception& e)
            {
                problem = e.what();
            }
        }
        if (added > 0)
            changed();
        setStatus ("Added " + juce::String (added) + " WAV" + (added == 1 ? "" : "s") + "."
                   + (problem.isNotEmpty() ? " Not added: " + problem : juce::String()));
    });
}

void InstrumentEditor::removeCell()
{
    const auto p = leftGrid->pick;
    if (edit == nullptr || p.cell < 0)
        return setStatus ("Pick a cell on the left first.");
    edit->removeCell (p.zone, p.layer, p.cell);
    leftGrid->pick = {};
    changed();
    setStatus ("Removed the cell.");
}

void InstrumentEditor::changeLevel (double decibels)
{
    const auto p = leftGrid->pick;
    if (edit == nullptr || p.zone < 0)
        return setStatus ("Pick a zone on the left first.");
    edit->changeLevel (p.zone, decibels);
    changed();
    setStatus (edit->zones[(size_t) p.zone].name() + (decibels > 0 ? " up " : " down ") + juce::String (std::abs (decibels), 0)
               + " dB. Click its cells to hear it.");
}

void InstrumentEditor::changed()
{
    dirty = true;
    if (onTitleChange)
        onTitleChange ((file != juce::File() ? file.getFileName() : juce::String ("new instrument")) + " *");
    refresh();
}

void InstrumentEditor::refresh()
{
    leftGrid->edit = edit.get();
    rightGrid->edit = source.get();
    auto describe = [] (const std::unique_ptr<emk::InstrumentEdit>& e, const juce::String& none)
    {
        return e == nullptr ? none
                            : e->name() + "  (" + e->type() + ", " + juce::String (e->cellCount()) + " cells, "
                                  + juce::String (e->channels()) + (e->channels() == 1 ? " channel)" : " channels)");
    };
    leftTitle.setText (describe (edit, "Open an instrument to edit."), juce::dontSendNotification);
    rightTitle.setText (describe (source, "Open another instrument to take from."), juce::dontSendNotification);
    const bool both = edit != nullptr && source != nullptr;
    copyZoneButton.setEnabled (both && rightGrid->pick.zone >= 0);
    copyCellButton.setEnabled (both && rightGrid->pick.cell >= 0 && leftGrid->pick.zone >= 0);
    wavButton.setEnabled (edit != nullptr && leftGrid->pick.zone >= 0);
    removeButton.setEnabled (edit != nullptr && leftGrid->pick.cell >= 0);
    downButton.setEnabled (edit != nullptr && leftGrid->pick.zone >= 0);
    upButton.setEnabled (edit != nullptr && leftGrid->pick.zone >= 0);
    saveButton.setEnabled (edit != nullptr && dirty);
    saveAsButton.setEnabled (edit != nullptr);
    leftGrid->layOut (leftView.getMaximumVisibleWidth());
    rightGrid->layOut (rightView.getMaximumVisibleWidth());
    leftGrid->repaint();
    rightGrid->repaint();
}

void InstrumentEditor::setStatus (const juce::String& s)
{
    status.setText (s, juce::dontSendNotification);
}

//==============================================================================
InstrumentEditorWindow::InstrumentEditorWindow (juce::PropertiesFile& settings, std::function<void()> onClosed)
    : DocumentWindow ("Cell editor", juce::Desktop::getInstance().getDefaultLookAndFeel()
                                               .findColour (juce::ResizableWindow::backgroundColourId),
                      DocumentWindow::closeButton | DocumentWindow::minimiseButton | DocumentWindow::maximiseButton),
      closed (std::move (onClosed))
{
    setUsingNativeTitleBar (true);
    page = new InstrumentEditor (settings);
    page->onTitleChange = [this] (const juce::String& name) { setName ("Cell editor - " + name); };
    setContentOwned (page, true);
    setResizable (true, true);
    setResizeLimits (860, 480, 4000, 3000);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void InstrumentEditorWindow::closeButtonPressed()
{
    if (! page->hasUnsavedChanges())
        return closed();
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                       .withTitle ("Cell editor")
                       .withMessage ("The instrument has changes you haven't saved. Close it anyway?")
                       .withButton ("Close without saving")
                       .withButton ("Keep editing")
                       .withAssociatedComponent (this);
    juce::Component::SafePointer<InstrumentEditorWindow> self (this);
    juce::AlertWindow::showAsync (options, [self] (int button)
    {
        if (self != nullptr && button == 1)
            self->closed();
    });
}

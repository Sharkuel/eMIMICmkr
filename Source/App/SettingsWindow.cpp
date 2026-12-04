#include "SettingsWindow.h"
#include "ThemeSettings.h"

SettingsWindow::SettingsWindow (juce::PropertiesFile& settings, std::function<void()> onPiecesChange,
                                std::function<void()> onClosed, std::function<void()> onRenameLibrary)
    : DocumentWindow ("Settings", juce::Desktop::getInstance().getDefaultLookAndFeel()
                                      .findColour (juce::ResizableWindow::backgroundColourId),
                      DocumentWindow::closeButton | DocumentWindow::minimiseButton),
      closed (std::move (onClosed))
{
    setUsingNativeTitleBar (true);
    tabs = new juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop);
    tabs->setTabBarDepth (32);
    const auto background = getBackgroundColour();
    auto* pieces = new PieceDefaultsEditor (settings);
    pieces->onChange = std::move (onPiecesChange);
    tabs->addTab ("Kit pieces", background, pieces, true);
    auto* files = new FileSettingsEditor (settings);
    files->onRenameLibrary = std::move (onRenameLibrary);
    tabs->addTab ("Files and folders", background, files, true);
    tabs->addTab ("Theme", background, new ThemeSettingsEditor (settings), true);
    tabs->setSize (760, 580);
    setContentOwned (tabs, true);
    setResizable (true, false);
    setResizeLimits (680, 580, 2000, 1400);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void SettingsWindow::lookAndFeelChanged()
{
    DocumentWindow::lookAndFeelChanged();
    if (tabs != nullptr)
        for (int i = 0; i < tabs->getNumTabs(); ++i)
            tabs->setTabBackgroundColour (i, getBackgroundColour());
}

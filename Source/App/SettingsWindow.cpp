#include "SettingsWindow.h"

SettingsWindow::SettingsWindow (juce::PropertiesFile& settings, std::function<void()> onPiecesChange,
                                std::function<void()> onClosed)
    : DocumentWindow ("Settings", juce::Desktop::getInstance().getDefaultLookAndFeel()
                                      .findColour (juce::ResizableWindow::backgroundColourId),
                      DocumentWindow::closeButton | DocumentWindow::minimiseButton),
      closed (std::move (onClosed))
{
    setUsingNativeTitleBar (true);
    auto* tabs = new juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop);
    tabs->setTabBarDepth (32);
    const auto background = getBackgroundColour();
    auto* pieces = new PieceDefaultsEditor (settings);
    pieces->onChange = std::move (onPiecesChange);
    tabs->addTab ("Kit pieces", background, pieces, true);
    tabs->addTab ("Files and folders", background, new FileSettingsEditor (settings), true);
    tabs->setSize (760, 552);
    setContentOwned (tabs, true);
    setResizable (true, false);
    setResizeLimits (680, 552, 2000, 1400);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

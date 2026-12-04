#pragma once
#include "PieceDefaultsEditor.h"
#include "FileSettings.h"

/** The Settings window: Kit pieces (PieceDefaultsEditor), Files and folders (FileSettingsEditor) and
    Theme (ThemeSettingsEditor). */
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow (juce::PropertiesFile& settings, std::function<void()> onPiecesChange, std::function<void()> onClosed,
                    std::function<void()> onRenameLibrary);
    void closeButtonPressed() override { closed(); }
    void lookAndFeelChanged() override;

private:
    juce::TabbedComponent* tabs = nullptr;
    std::function<void()> closed;
};

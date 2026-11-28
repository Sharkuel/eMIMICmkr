#pragma once
#include "PieceDefaultsEditor.h"
#include "FileSettings.h"

/** The Settings window: Kit pieces (PieceDefaultsEditor) and Files and folders (FileSettingsEditor). */
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow (juce::PropertiesFile& settings, std::function<void()> onPiecesChange, std::function<void()> onClosed);
    void closeButtonPressed() override { closed(); }

private:
    std::function<void()> closed;
};

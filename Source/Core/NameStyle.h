#pragma once
#include <juce_core/juce_core.h>

namespace emk
{
/** How instrument names are written when hits are built into Mimic instruments: the name the
    Mimic shows (INST0insnam) and the .mci file's name. Set in the Settings window's Files and
    folders page. Default: names as they are. Mimic kits find instruments by name, so a style
    applies to instruments built from now on; kits built from them match. */
struct NameStyle
{
    enum class Case { asTyped, upper, lower, title };
    enum class Library { none, before, after };

    Case letterCase = Case::asTyped;
    Library library = Library::none;   // add the piece's library name: "SD3 - Kick" / "Kick - SD3"
    int maxLength = 0;                 // shorten longer names to this many characters; 0 = never

    bool isPlain() const { return letterCase == Case::asTyped && library == Library::none && maxLength <= 0; }

    /** name styled: library added (when the piece has one, and it isn't in the name already),
        letter case, then shortened at a word break where one is close, else cut. */
    juce::String apply (const juce::String& name, const juce::String& library) const;

    /** name, or "name 2", "name 3"... the first not in used (case-insensitive), which it is added to. */
    static juce::String unique (const juce::String& name, juce::StringArray& used, int maxLength = 0);
};
} // namespace emk

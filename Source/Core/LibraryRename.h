#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <map>

/** Renames a library: every .mci instrument under some folders whose library (INST0libnam) is
    `from` gets `to`, as does its name where the library was added to it ("SD3 - Kick"), and its
    file name with it. The kits there that load a renamed instrument (a slot finds its instrument
    by name and library) and the recordings' mimic.txt files follow, so nothing loses its pieces.
    Pointed at a Mimic's folder (~/Mimic), it renames on the Mimic, which picks the files up. */
namespace emk::LibraryRename
{
/** keepGoing (fraction done) returns false to stop. */
using Progress = std::function<bool (double)>;

/** The libraries of the .mci instruments under the folders, with how many each has. */
std::map<juce::String, int> libraries (const juce::Array<juce::File>& folders, const Progress& keepGoing = {});

/** name with the library `from` before or after it ("SD3 - Kick", "Kick - SD3", in any letter
    case) given `to` in the same case; any other name as it is. */
juce::String renamedName (const juce::String& name, const juce::String& from, const juce::String& to);

struct Report
{
    juce::StringArray instruments, kits, infoFiles, failed;
    bool stopped = false;
    juce::String toString() const;
};

Report rename (const juce::Array<juce::File>& folders, const juce::String& from, const juce::String& to,
               const Progress& keepGoing = {});
} // namespace emk::LibraryRename

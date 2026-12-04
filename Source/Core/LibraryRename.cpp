#include "LibraryRename.h"
#include "Mci.h"
#include "NameStyle.h"
#include "WavToMci.h"
#include <set>

namespace emk::LibraryRename
{
namespace
{
/** Files under the folders matching the pattern, without hidden ones (the Mimic's ".part" copies). */
juce::Array<juce::File> filesIn (const juce::Array<juce::File>& folders, const juce::String& pattern)
{
    juce::Array<juce::File> out;
    for (const auto& folder : folders)
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, pattern))
            if (! f.getFileName().startsWithChar ('.'))
                out.addIfNotAlreadyThere (f);
    return out;
}

/** The file name the converter gives an instrument (WavToMci::convert). */
juce::String fileNameOf (const juce::String& name)
{
    return name.replaceCharacters ("/\\:", "   ").removeCharacters ("\"*?<>|").trim();
}

/** `to` in the letter case `found` (the library as written in a name) has against `from`. */
juce::String inCaseOf (const juce::String& found, const juce::String& from, const juce::String& to)
{
    if (found == from)
        return to;
    if (found == from.toUpperCase())
        return to.toUpperCase();
    if (found == from.toLowerCase())
        return to.toLowerCase();
    NameStyle title;
    title.letterCase = NameStyle::Case::title;
    return found == title.apply (from, {}) ? title.apply (to, {}) : to;
}
} // namespace

std::map<juce::String, int> libraries (const juce::Array<juce::File>& folders, const Progress& keepGoing)
{
    std::map<juce::String, int> out;
    const auto files = filesIn (folders, "*.mci");
    for (int i = 0; i < files.size(); ++i)
    {
        if (keepGoing && ! keepGoing ((double) i / files.size()))
            break;
        try
        {
            ++out[mci::readSettings (files[i]).getString ("INST0libnam")];
        }
        catch (const std::exception&)
        {
        }
    }
    return out;
}

juce::String renamedName (const juce::String& name, const juce::String& from, const juce::String& to)
{
    const auto f = from.trim();
    if (f.isEmpty())
        return name;
    if (name.startsWithIgnoreCase (f + " - "))
        return inCaseOf (name.substring (0, f.length()), f, to.trim()) + name.substring (f.length());
    if (name.endsWithIgnoreCase (" - " + f))
    {
        const auto at = name.length() - f.length();
        return name.substring (0, at) + inCaseOf (name.substring (at), f, to.trim());
    }
    return name;
}

juce::String Report::toString() const
{
    juce::String s;
    auto list = [&s] (const juce::String& title, const juce::StringArray& items)
    {
        if (items.isEmpty())
            return;
        s << title << " (" << items.size() << "):\n";
        for (const auto& i : items)
            s << "  " << i << "\n";
    };
    list ("Instruments renamed", instruments);
    list ("Kits updated", kits);
    list ("mimic.txt updated", infoFiles);
    list ("Not done", failed);
    if (stopped)
        s << "Stopped before the end.\n";
    if (s.isEmpty())
        s = "Nothing had that library.\n";
    return s;
}

Report rename (const juce::Array<juce::File>& folders, const juce::String& fromLibrary, const juce::String& toLibrary,
               const Progress& keepGoing)
{
    Report report;
    const auto from = fromLibrary.trim(), to = toLibrary.trim();
    if (from.isEmpty() || to.isEmpty() || from == to)
        return report;

    // Every instrument's name and library first: a renamed one must not meet another.
    struct Found
    {
        juce::File file;
        juce::String name, library;
    };
    std::vector<Found> found;
    std::set<std::pair<juce::String, juce::String>> taken;
    for (const auto& file : filesIn (folders, "*.mci"))
    {
        try
        {
            const auto s = mci::readSettings (file);
            found.push_back ({ file, s.getString ("INST0insnam"), s.getString ("INST0libnam") });
            taken.emplace (found.back().name, found.back().library);
        }
        catch (const std::exception& e)
        {
            report.failed.add (file.getFullPathName() + ": " + e.what());
        }
    }

    std::map<juce::String, juce::String> newNames;   // old name -> new name, of the instruments renamed
    std::vector<const Found*> todo;
    for (const auto& in : found)
        if (in.library == from)
            todo.push_back (&in);
    for (size_t i = 0; i < todo.size(); ++i)
    {
        if (keepGoing && ! keepGoing ((double) i / (double) todo.size()))
        {
            report.stopped = true;
            return report;
        }
        const auto& in = *todo[i];
        const auto name = renamedName (in.name, from, to);
        if (taken.count ({ name, to }) > 0)
        {
            report.failed.add (in.file.getFullPathName() + ": an instrument named " + name + " in " + to + " is already there");
            continue;
        }
        try
        {
            auto f = mci::readMci (in.file);
            f.set ("INST0libnam", mci::Value::ofString (to));
            f.set ("INST0insnam", mci::Value::ofString (name));
            // The file follows the name when it was named after it and the new name is free.
            auto target = in.file;
            if (name != in.name && in.file.getFileNameWithoutExtension() == fileNameOf (in.name))
                if (const auto renamed = in.file.getSiblingFile (fileNameOf (name) + in.file.getFileExtension());
                    ! renamed.exists())
                    target = renamed;
            const auto result = mci::writeMciFile (f, target);
            if (result.failed())
                throw mci::Error (result.getErrorMessage().toStdString());
            if (target != in.file)
                in.file.deleteFile();
            taken.emplace (name, to);
            newNames[in.name] = name;
            report.instruments.add (target.getFullPathName() + (name != in.name ? "  (" + in.name + " -> " + name + ")" : ""));
        }
        catch (const std::exception& e)
        {
            report.failed.add (in.file.getFullPathName() + ": " + e.what());
        }
    }

    // Kit slots: insstCS<slot>lsin / lsln, the instrument's name and library.
    const juce::String prefix ("insstCS"), libKey ("lsln");
    for (const auto& file : filesIn (folders, "*.kit;*.KIT"))
    {
        try
        {
            auto kit = mci::readSettings (file);
            bool changed = false;
            for (auto& [key, value] : kit.meta)
            {
                const juce::String k (key);
                if (! k.startsWith (prefix) || ! k.endsWith (libKey) || kit.getString (key) != from)
                    continue;
                const auto nameKey = (k.dropLastCharacters (libKey.length()) + "lsin").toStdString();
                const auto it = newNames.find (kit.getString (nameKey));
                if (it == newNames.end())
                    continue;   // an instrument of that library that wasn't renamed (not in these folders)
                value = mci::Value::ofString (to);
                kit.set (nameKey, mci::Value::ofString (it->second));
                changed = true;
            }
            if (! changed)
                continue;
            const auto result = mci::writeKitFile (kit, file);
            if (result.failed())
                throw mci::Error (result.getErrorMessage().toStdString());
            report.kits.add (file.getFullPathName());
        }
        catch (const std::exception& e)
        {
            report.failed.add (file.getFullPathName() + ": " + e.what());
        }
    }

    // The recordings' mimic.txt, so building them again keeps the new library.
    for (const auto& file : filesIn (folders, WavToMci::infoFile))
    {
        auto lines = juce::StringArray::fromLines (file.loadFileAsString());
        bool changed = false;
        for (auto& line : lines)
            if (line.upToFirstOccurrenceOf (":", false, false).trim().equalsIgnoreCase ("library")
                && line.fromFirstOccurrenceOf (":", false, false).trim() == from)
            {
                line = "library: " + to;
                changed = true;
            }
        if (! changed)
            continue;
        if (file.replaceWithText (lines.joinIntoString ("\n").trimEnd() + "\n", false, false, "\n"))
            report.infoFiles.add (file.getFullPathName());
        else
            report.failed.add (file.getFullPathName() + ": cannot write");
    }
    return report;
}
} // namespace emk::LibraryRename

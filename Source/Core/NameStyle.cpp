#include "NameStyle.h"

namespace emk
{
namespace
{
juce::String shorten (juce::String s, int maxLength)
{
    s = s.trim();
    if (maxLength <= 0 || s.length() <= maxLength)
        return s;
    // Cut at the last space that keeps at least two thirds of what fits, else mid-word.
    auto cut = s.substring (0, maxLength + 1).lastIndexOfChar (' ');
    if (cut < maxLength * 2 / 3)
        cut = maxLength;
    return s.substring (0, cut).trimEnd().trimCharactersAtEnd ("-_.,'(").trimEnd();
}

juce::String titleCase (const juce::String& s)
{
    juce::String out;
    bool start = true;
    for (auto c : s)
    {
        out << (start ? juce::CharacterFunctions::toUpperCase (c) : juce::CharacterFunctions::toLowerCase (c));
        start = juce::CharacterFunctions::isWhitespace (c) || c == '-' || c == '_' || c == '(' || c == '/';
    }
    return out;
}
} // namespace

juce::String NameStyle::apply (const juce::String& name, const juce::String& lib) const
{
    auto s = name.trim();
    const auto l = lib.trim();
    if (library != Library::none && l.isNotEmpty() && ! s.containsIgnoreCase (l))
    {
        // The name gives way first, so a shortened name still shows its library.
        const int room = maxLength > 0 ? maxLength - l.length() - 3 : 0;
        if (room >= 4)
            s = shorten (s, room);
        s = library == Library::before ? l + " - " + s : s + " - " + l;
    }
    switch (letterCase)
    {
        case Case::upper: s = s.toUpperCase(); break;
        case Case::lower: s = s.toLowerCase(); break;
        case Case::title: s = titleCase (s); break;
        case Case::asTyped: break;
    }
    const auto out = shorten (s, maxLength);
    return out.isEmpty() ? name.trim() : out;
}

juce::String NameStyle::unique (const juce::String& name, juce::StringArray& used, int maxLength)
{
    auto candidate = name;
    for (int n = 2; used.contains (candidate, true); ++n)
    {
        const auto suffix = " " + juce::String (n);
        candidate = (maxLength > 0 ? shorten (name, juce::jmax (1, maxLength - suffix.length())) : name) + suffix;
    }
    used.add (candidate);
    return candidate;
}
} // namespace emk

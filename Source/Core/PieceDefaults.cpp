#include "PieceDefaults.h"

namespace emk
{
bool PieceDefaults::Settings::operator== (const Settings& o) const
{
    using juce::exactlyEqual;
    return hits == o.hits && hatOpenings == o.hatOpenings && softest == o.softest && hardest == o.hardest && exactlyEqual (recordSeconds, o.recordSeconds)
           && exactlyEqual (keepSeconds, o.keepSeconds) && hatPad == o.hatPad && exactlyEqual (volume, o.volume) && exactlyEqual (tune, o.tune)
           && exactlyEqual (pan, o.pan);
}

bool PieceDefaults::Settings::isNeutral() const
{
    return *this == Settings{};
}

bool PieceDefaults::isNeutral() const
{
    for (const auto& s : types)
        if (! s.isNeutral())
            return false;
    return true;
}

juce::String PieceDefaults::nameOf (Type t)
{
    switch (t)
    {
        case kick:   return "Kick";
        case snare:  return "Snare";
        case tom:    return "Toms";
        case hiHat:  return "Hi-hat";
        case ride:   return "Ride";
        case cymbal: return "Crashes, splashes, chinas";
        case perc:
        case typeCount:
        default:     return "Percussion";
    }
}

PieceDefaults::Type PieceDefaults::ofLabel (const juce::String& zoneLabel)
{
    // The first word's letters, as KitMap reads a row's family: "TOM2 CENTER" -> "TOM".
    const auto f = zoneLabel.toUpperCase().upToFirstOccurrenceOf (" ", false, false)
                       .retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    if (f == "KICK" || f == "BD")
        return kick;
    if (f == "SNARE" || f == "SD")
        return snare;
    if (f == "TOM" || f == "FLOOR" || f == "FTOM" || f == "RACKTOM")
        return tom;
    if (f == "HATS" || f == "HAT" || f == "HH" || f == "HIHAT")
        return hiHat;
    if (f == "RIDE")
        return ride;
    if (f == "CRASH" || f == "SPLASH" || f == "CHINA" || f == "STACK" || f == "CYMBAL")
        return cymbal;
    return perc;
}

PieceDefaults::Type PieceDefaults::ofFamily (const juce::String& family, bool hasBell)
{
    if (family == "kick")   return kick;
    if (family == "snare")  return snare;
    if (family == "tom")    return tom;
    if (family == "hat")    return hiHat;
    if (family == "cymbal") return hasBell ? ride : cymbal;
    return perc;
}

PieceDefaults::Type PieceDefaults::ofInstrumentType (const juce::String& t)
{
    if (t == "Kick")   return kick;
    if (t == "Snare")  return snare;
    if (t == "Tom")    return tom;
    if (t == "Hat")    return hiHat;
    if (t == "Ride")   return ride;
    if (t == "Cymbal") return cymbal;
    return perc;
}

namespace
{
const char* const typeIds[] = { "kick", "snare", "tom", "hihat", "ride", "cymbal", "perc" };
}

juce::ValueTree PieceDefaults::toValueTree() const
{
    juce::ValueTree tree ("PIECE_DEFAULTS");
    const Settings neutral;
    for (int t = 0; t < typeCount; ++t)
    {
        const auto& s = types[(size_t) t];
        if (s.isNeutral())
            continue;
        juce::ValueTree v ("TYPE");
        v.setProperty ("id", typeIds[t], nullptr);
        if (s.hits != neutral.hits)                 v.setProperty ("hits", s.hits, nullptr);
        if (s.hatOpenings != neutral.hatOpenings)   v.setProperty ("hatOpenings", s.hatOpenings, nullptr);
        if (s.softest != neutral.softest)           v.setProperty ("softest", s.softest, nullptr);
        if (s.hardest != neutral.hardest)           v.setProperty ("hardest", s.hardest, nullptr);
        if (! juce::exactlyEqual (s.recordSeconds, neutral.recordSeconds)) v.setProperty ("recordSeconds", s.recordSeconds, nullptr);
        if (! juce::exactlyEqual (s.keepSeconds, neutral.keepSeconds))   v.setProperty ("keepSeconds", s.keepSeconds, nullptr);
        if (s.hatPad != neutral.hatPad)             v.setProperty ("hatPad", s.hatPad, nullptr);
        if (! juce::exactlyEqual (s.volume, neutral.volume))             v.setProperty ("volume", s.volume, nullptr);
        if (! juce::exactlyEqual (s.tune, neutral.tune))                 v.setProperty ("tune", s.tune, nullptr);
        if (! juce::exactlyEqual (s.pan, neutral.pan))                   v.setProperty ("pan", s.pan, nullptr);
        tree.appendChild (v, nullptr);
    }
    return tree;
}

PieceDefaults PieceDefaults::fromValueTree (const juce::ValueTree& tree)
{
    PieceDefaults d;
    for (const auto& v : tree)
    {
        const auto id = v.getProperty ("id").toString();
        for (int t = 0; t < typeCount; ++t)
            if (id == typeIds[t])
            {
                auto& s = d.types[(size_t) t];
                const Settings n;
                s.hits = juce::jlimit (0, 999, (int) v.getProperty ("hits", n.hits));
                s.hatOpenings = (int) v.getProperty ("hatOpenings", n.hatOpenings);
                s.hatOpenings = s.hatOpenings < 2 || s.hatOpenings > 5 ? 0 : s.hatOpenings;
                s.softest = juce::jlimit (1, 127, (int) v.getProperty ("softest", n.softest));
                s.hardest = juce::jlimit (1, 127, (int) v.getProperty ("hardest", n.hardest));
                s.recordSeconds = juce::jlimit (0.0, 60.0, (double) v.getProperty ("recordSeconds", n.recordSeconds));
                s.keepSeconds = juce::jlimit (0.0, 60.0, (double) v.getProperty ("keepSeconds", n.keepSeconds));
                s.hatPad = juce::jlimit ((int) hatOnly, (int) padOnly, (int) v.getProperty ("hatPad", n.hatPad));
                s.volume = juce::jlimit (0.0f, 4.0f, (float) (double) v.getProperty ("volume", n.volume));
                s.tune = juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("tune", n.tune));
                s.pan = juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("pan", n.pan));
            }
    }
    return d;
}

juce::String PieceDefaults::toXmlString() const
{
    if (isNeutral())
        return {};
    if (auto xml = toValueTree().createXml())
        return xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
    return {};
}

PieceDefaults PieceDefaults::fromXmlString (const juce::String& text)
{
    if (auto xml = juce::parseXML (text))
        return fromValueTree (juce::ValueTree::fromXml (*xml));
    return {};
}
} // namespace emk

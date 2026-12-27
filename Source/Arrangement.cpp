#include "Arrangement.h"

namespace
{
    const juce::StringArray settingNames { "x", "y", "kickSnare", "ksVar", "ksTime", "timePiece", "timeOn", "timeVar",
                                           "tambourine", "shaker", "clap", "percVar", "fills", "swing", "swingGrid",
                                           "feel", "ghost", "hatAuto", "hatOpen" };
    const juce::StringArray timePieces { "hihat", "ride", "toms" };
}

SectionSettings Arrangement::settingsOf (const juce::ValueTree& v)
{
    SectionSettings s;
    auto f = [&] (const char* n, float& out) { out = (float) v.getProperty (n, out); };
    auto i = [&] (const char* n, int& out) { out = (int) v.getProperty (n, out); };
    auto b = [&] (const char* n, bool& out) { out = (bool) v.getProperty (n, out); };
    f ("x", s.x); f ("y", s.y);
    b ("kickSnare", s.kickSnare); i ("ksVar", s.ksVar); i ("ksTime", s.ksTime);
    s.timePiece = juce::jmax (0, timePieces.indexOf (v.getProperty ("timePiece", "hihat").toString()));
    b ("timeOn", s.timeOn); i ("timeVar", s.timeVar);
    b ("tambourine", s.tambourine); b ("shaker", s.shaker); b ("clap", s.clap); i ("percVar", s.percVar);
    f ("fills", s.fills); f ("swing", s.swing); i ("swingGrid", s.swingGrid);
    f ("feel", s.feel); f ("ghost", s.ghost); b ("hatAuto", s.hatAuto); f ("hatOpen", s.hatOpen);
    i ("seed", s.seed);
    return s;
}

void Arrangement::applyPreset (juce::ValueTree section, const juce::var& preset, bool fillsLocked, bool swingLocked,
                               juce::UndoManager* um)
{
    auto locked = [&] (const juce::String& n)
    {
        return (fillsLocked && n == "fills") || (swingLocked && (n == "swing" || n == "swingGrid"));
    };
    for (const auto& n : settingNames)
        if (! locked (n))
            section.removeProperty (n, um);
    if (auto* o = preset.getDynamicObject())
        for (const auto& p : o->getProperties())
            if (settingNames.contains (p.name.toString()) && ! locked (p.name.toString()))
                section.setProperty (p.name, p.value, um);
    section.setProperty (id::preset, preset["name"], um);
}

juce::ValueTree Arrangement::makeDefault (const DrummerStyle* style)
{
    juce::ValueTree a (id::arrangement);
    a.setProperty (id::drummer, style != nullptr ? style->id : juce::String(), nullptr);
    const char* names[] = { "Verse", "Chorus" };
    for (int k = 0; k < 2; ++k)
    {
        juce::ValueTree s (id::section);
        s.setProperty (id::name, names[k], nullptr)
         .setProperty (id::start, k * 8, nullptr)
         .setProperty (id::length, 8, nullptr)
         .setProperty (id::seed, k + 1, nullptr);
        if (style != nullptr && k < style->presets.size())
            applyPreset (s, style->presets[k], false, false, nullptr);
        a.appendChild (s, nullptr);
    }
    return a;
}

std::shared_ptr<Performance> Arrangement::render (const juce::ValueTree& arrangement, const DrummerLibrary& library)
{
    auto perf = std::make_shared<Performance>();
    const auto* style = library.find (arrangement[id::drummer]);
    if (style == nullptr && ! library.drummers().empty())
        style = &library.drummers().front();
    if (style == nullptr)
        return perf;

    std::vector<juce::ValueTree> sections;
    for (const auto& child : arrangement)
        if (child.hasType (id::section) && (int) child[id::length] > 0)
            sections.push_back (child);
    std::stable_sort (sections.begin(), sections.end(),
                      [] (const auto& a, const auto& b) { return (int) a[id::start] < (int) b[id::start]; });

    int previousEnd = -1;
    bool previousFill = false;
    for (const auto& section : sections)
    {
        const int start = section[id::start], bars = section[id::length];
        const auto s = settingsOf (section);
        for (auto e : PerformanceEngine::renderSection (*style, library.percussion(), s, bars,
                                                        previousFill && start == previousEnd))
        {
            e.ppq += start * 4.0;
            perf->events.push_back (e);
        }
        previousEnd = start + bars;
        previousFill = PerformanceEngine::fillBeats (s, bars - 1, bars) > 0;
        perf->lengthPpq = std::max (perf->lengthPpq, previousEnd * 4.0);
    }
    PerformanceEngine::finish (*perf);
    return perf;
}

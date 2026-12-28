#include "Arrangement.h"
#include <limits>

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
    b ("follow", s.follow);   // not a preset setting: presets keep it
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

    const auto map = followMap (arrangement);
    int previousEnd = -1;
    bool previousFill = false;
    for (const auto& section : sections (arrangement))
    {
        const int start = section[id::start], bars = section[id::length];
        if (bars <= 0)
            continue;
        const auto s = settingsOf (section);
        if (section.hasProperty (id::clip))
            perf->linked.push_back ({ start * 4.0, (start + bars) * 4.0 });
        std::vector<juce::uint16> heard;
        if (s.follow)
            for (int bar = start; bar < start + bars; ++bar)
                heard.push_back ((juce::uint16) (bar < (int) map.size() ? std::max (0, map[(size_t) bar]) : 0));
        for (auto e : PerformanceEngine::renderSection (*style, library.percussion(), s, bars,
                                                        previousFill && start == previousEnd, heard))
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

juce::MidiFile Arrangement::toMidi (const Performance& p, double fromPpq, double toPpq, double bpm)
{
    constexpr int ticksPerBeat = 960, channel = 10;
    auto ticks = [&] (double ppq) { return (double) std::llround ((ppq - fromPpq) * ticksPerBeat); };
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, "The Drummer"), 0.0);
    if (bpm > 0.0)
    {
        track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / bpm)), 0.0);
        track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    }

    // a note-off belongs to the note-on before it; one past the end is moved to the end
    std::array<bool, 128> sounding {};
    for (const auto& e : p.events)
    {
        if (e.ppq < fromPpq - 1.0e-9)
            continue;
        if (e.ppq > toPpq + 1.0)   // past the last note-off that can still belong to a note in range
            break;
        if (e.velocity > 0)
        {
            if (e.ppq >= toPpq)
                continue;
            sounding[e.note] = true;
            track.addEvent (juce::MidiMessage::noteOn (channel, e.note, e.velocity), ticks (e.ppq));
        }
        else if (sounding[e.note])
        {
            sounding[e.note] = false;
            track.addEvent (juce::MidiMessage::noteOff (channel, e.note), ticks (std::min (e.ppq, toPpq)));
        }
    }
    for (int note = 0; note < 128; ++note)
        if (sounding[(size_t) note])
            track.addEvent (juce::MidiMessage::noteOff (channel, note), ticks (toPpq));
    track.addEvent (juce::MidiMessage::endOfTrack(), ticks (toPpq));
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerBeat);
    file.addTrack (track);
    return file;
}

std::vector<int> Arrangement::followMap (const juce::ValueTree& arrangement)
{
    std::vector<int> map;
    for (const auto& token : juce::StringArray::fromTokens (arrangement[id::followMap].toString(), " ", {}))
        map.push_back (token == "." ? -1 : (token.getHexValue32() & 0xffff));
    return map;
}

void Arrangement::setFollowBar (juce::ValueTree arrangement, int bar, int steps)
{
    constexpr int maxBars = 2048;   // ponytail: a plain string, fine for songs of a few hundred bars
    if (bar < 0 || bar >= maxBars)
        return;
    auto map = followMap (arrangement);
    if (bar < (int) map.size() && map[(size_t) bar] == steps)
        return;
    map.resize ((size_t) std::max ((int) map.size(), bar + 1), -1);
    map[(size_t) bar] = steps;
    juce::StringArray tokens;
    for (int m : map)
        tokens.add (m < 0 ? juce::String (".") : juce::String::toHexString (m));
    arrangement.setProperty (id::followMap, tokens.joinIntoString (" "), nullptr);
}

std::vector<juce::ValueTree> Arrangement::sections (const juce::ValueTree& arrangement)
{
    std::vector<juce::ValueTree> out;
    for (const auto& child : arrangement)
        if (child.hasType (id::section))
            out.push_back (child);
    std::stable_sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return (int) a[id::start] < (int) b[id::start]; });
    return out;
}

int Arrangement::nextSeed (const juce::ValueTree& arrangement)
{
    int seed = 0;
    for (const auto& s : sections (arrangement))
        seed = std::max (seed, (int) s[id::seed]);
    return seed + 1;
}

juce::ValueTree Arrangement::addSection (juce::ValueTree arrangement, int bar, juce::UndoManager* um)
{
    juce::ValueTree before, after;
    for (const auto& s : sections (arrangement))
    {
        const int start = s[id::start], end = start + (int) s[id::length];
        if (bar >= start && bar < end)
            return {};
        if (end <= bar)
            before = s;
        else if (! after.isValid())
            after = s;
    }
    const int room = after.isValid() ? (int) after[id::start] - bar : 8;
    juce::ValueTree s = before.isValid() ? before.createCopy() : (after.isValid() ? after.createCopy() : juce::ValueTree (id::section));
    s.setProperty (id::name, "Section", nullptr)
     .setProperty (id::start, juce::jmax (0, bar), nullptr)
     .setProperty (id::length, juce::jmin (8, room), nullptr)
     .setProperty (id::seed, nextSeed (arrangement), nullptr);
    s.removeProperty (id::clip, nullptr);
    arrangement.appendChild (s, um);
    return s;
}

juce::ValueTree Arrangement::duplicateSection (juce::ValueTree arrangement, juce::ValueTree section, juce::UndoManager* um)
{
    const int end = (int) section[id::start] + (int) section[id::length], length = section[id::length];
    for (const auto& s : sections (arrangement))
        if ((int) s[id::start] >= end && s.hasProperty (id::clip))
            return {};
    for (auto& s : sections (arrangement))
        if ((int) s[id::start] >= end)
            s.setProperty (id::start, (int) s[id::start] + length, um);
    auto copy = section.createCopy();
    copy.setProperty (id::start, end, nullptr);
    copy.removeProperty (id::clip, nullptr);
    arrangement.appendChild (copy, um);
    return copy;
}

void Arrangement::setSpan (juce::ValueTree arrangement, juce::ValueTree section, int start, int end, juce::UndoManager* um)
{
    if (section.hasProperty (id::clip))
        return;
    const int current = section[id::start], length = section[id::length];
    int previousEnd = 0, nextStart = std::numeric_limits<int>::max();
    for (const auto& s : sections (arrangement))
        if (s != section)
        {
            const int sStart = s[id::start];
            if (sStart < current)
                previousEnd = std::max (previousEnd, sStart + (int) s[id::length]);
            else
                nextStart = std::min (nextStart, sStart);
        }
    if (end - start == length)   // a move
    {
        start = juce::jlimit (previousEnd, std::max (previousEnd, nextStart - length), start);
        end = start + length;
    }
    else                         // a resize: one edge stays
    {
        start = juce::jlimit (previousEnd, std::max (previousEnd, end - 1), start);
        end = juce::jlimit (start + 1, std::max (start + 1, nextStart), end);
    }
    if (start != current)
        section.setProperty (id::start, start, um);
    if (end - start != length)
        section.setProperty (id::length, end - start, um);
}

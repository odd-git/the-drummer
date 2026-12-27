#pragma once

#include "JuceHeader.h"
#include <array>
#include <vector>

// One hit of a bar. pos and dt in quarter notes from the bar start; importance
// is how often the hit occurs in its variation (0 = ghost note or unknown).
struct StyleHit
{
    float pos;
    juce::uint8 note, vel;
    float dt, importance;
};
using StyleBar = std::vector<StyleHit>;

// A step of a row's variation slider: real bars, the most typical first and
// the busiest last.
struct Variation
{
    std::vector<StyleBar> bars;
};

// A drummer from Drummers/<id>.json (see tools/build_styles.py).
struct DrummerStyle
{
    enum Row { kickSnare, hihat, ride };

    juce::String id, name, genre, description, kit;
    int tempo = 120;                                  // median of the recordings
    std::array<std::vector<Variation>, 3> rows;       // by Row
    std::vector<StyleBar> fills;                      // one bar each, no pickup
    std::array<std::vector<int>, 3> fillsByBeats;     // fills usable as 1, 2, 4 beats, simple -> busy
    juce::Array<juce::var> presets;                   // { name, x, y, ksVar, ... }
};

// Tambourine, shaker, clap: bars per variation step.
struct PercussionStyle
{
    std::array<std::vector<StyleBar>, 3> layers;
};

// Every drummer, loaded once and shared by all plugin instances
// (juce::SharedResourcePointer). Message thread only.
class DrummerLibrary
{
public:
    void load (const juce::File& dir);
    const std::vector<DrummerStyle>& drummers() const { return list; }
    const DrummerStyle* find (const juce::String& id) const;
    const PercussionStyle& percussion() const { return perc; }

    static const juce::StringArray& genres();   // in library order

private:
    std::vector<DrummerStyle> list;
    PercussionStyle perc;
};

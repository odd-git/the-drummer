#pragma once

#include "DrummerStyle.h"
#include "Performance.h"

// What one section asks of the drummer, with the defaults of a new section.
struct SectionSettings
{
    float x = 0.4f, y = 0.5f;                 // simple -> complex, soft -> loud
    bool kickSnare = true;
    int ksVar = 0, ksTime = 0;                // ksTime: -1 half time, 0, 1 double time
    int timePiece = 0;                        // 0 hi-hat, 1 ride, 2 toms
    bool timeOn = true;
    int timeVar = 0;
    bool tambourine = false, shaker = false, clap = false;
    int percVar = 0;
    float fills = 0.3f;                       // 0 = no fills
    float swing = 0.0f;                       // 0 = as played, 1 = full triplet swing
    int swingGrid = 8;                        // 8ths or 16ths
    float feel = 0.0f;                        // -1 push (ahead) .. 1 pull (behind)
    float ghost = 0.5f;
    bool hatAuto = true;                      // hi-hat as played (opens a little when loud)
    float hatOpen = 0.5f;                     // used when not auto: 0 closed .. 1 open
    bool follow = false;                      // the kick plays what Follow heard
    int seed = 1;
};

namespace PerformanceEngine
{
    constexpr int ghostVelocity = 45;         // snare hits below this are ghost notes

    // Length in beats of the fill ending `bar` (0 = none): 1, 2 or 4.
    int fillBeats (const SectionSettings&, int bar, int bars);

    // Note-ons of one section, ppq from the section start, unsorted. Pure:
    // the same arguments give the same notes. afterFill = the section right
    // before ends with a fill, so this one lands on a crash. heard = for each
    // bar the 16th steps Follow heard (bit n = step n, 0 = nothing heard).
    std::vector<DrumEvent> renderSection (const DrummerStyle&, const PercussionStyle&,
                                          const SectionSettings&, int bars, bool afterFill,
                                          const std::vector<juce::uint16>& heard = {});

    // Soft (y = 0) to loud (y = 1): in the middle the velocity stays as recorded.
    juce::uint8 loudness (float velocity, float y);

    // Sorts the note-ons and adds a note-off after each.
    void finish (Performance&);
}

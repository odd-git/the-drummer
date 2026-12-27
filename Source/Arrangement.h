#pragma once

#include "PerformanceEngine.h"

// The drummer's part as a ValueTree, saved with the project and edited
// through an UndoManager:
//
//   Arrangement { drummer, fillsLocked, swingLocked }
//     Section { name, start (bar, 0-based), length (bars), seed, preset, <settings> } ...
//
// A setting missing from a Section has the SectionSettings default.
namespace Arrangement
{
    namespace id
    {
        static const juce::Identifier arrangement ("Arrangement"), section ("Section"),
            drummer ("drummer"), fillsLocked ("fillsLocked"), swingLocked ("swingLocked"),
            name ("name"), start ("start"), length ("length"), seed ("seed"), preset ("preset");
    }

    SectionSettings settingsOf (const juce::ValueTree& section);

    // Resets the section's settings and applies the preset's; locked fills or
    // swing keep their values.
    void applyPreset (juce::ValueTree section, const juce::var& preset, bool fillsLocked, bool swingLocked,
                      juce::UndoManager*);

    // A verse and a chorus of 8 bars, on the drummer's first two presets.
    juce::ValueTree makeDefault (const DrummerStyle*);

    // Every section rendered into one performance (message thread).
    std::shared_ptr<Performance> render (const juce::ValueTree& arrangement, const DrummerLibrary&);
}

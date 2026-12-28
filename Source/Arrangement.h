#pragma once

#include "PerformanceEngine.h"

// The drummer's part as a ValueTree, saved with the project and edited
// through an UndoManager:
//
//   Arrangement { drummer, fillsLocked, swingLocked, followMap, clipTrack }
//     Section { name, start (bar, 0-based), length (bars), seed, preset, clip, <settings> } ...
//
// A setting missing from a Section has the SectionSettings default. A section
// with `clip` is linked to a SoundCraft clip on track `clipTrack`, which plays
// it while the host plays; `clip` holds the hash of the notes last written
// there ("new" until then). A linked section does not move.
namespace Arrangement
{
    namespace id
    {
        static const juce::Identifier arrangement ("Arrangement"), section ("Section"),
            drummer ("drummer"), fillsLocked ("fillsLocked"), swingLocked ("swingLocked"),
            name ("name"), start ("start"), length ("length"), seed ("seed"), preset ("preset"),
            follow ("follow"), followMap ("followMap"), clip ("clip"), clipTrack ("clipTrack");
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

    // What Follow heard, bar by bar from the start of the song: the 16th steps
    // with a hit, -1 where it has not listened yet. Not undoable: it is what the
    // track plays, not an edit.
    std::vector<int> followMap (const juce::ValueTree& arrangement);
    void setFollowBar (juce::ValueTree arrangement, int bar, int steps);

    // The notes of [fromPpq, toPpq) as a one-track MIDI file starting at 0, on
    // channel 10 at `bpm`: what the drummer plays there, for the DAW. With bpm 0
    // the file has no tempo nor meter and takes the song's where it lands.
    juce::MidiFile toMidi (const Performance&, double fromPpq, double toPpq, double bpm);

    // Editing. Sections never overlap; the gaps between them are silence.
    std::vector<juce::ValueTree> sections (const juce::ValueTree& arrangement);   // by start
    int nextSeed (const juce::ValueTree& arrangement);
    // A section at `bar` (up to 8 bars, as much as fits) with the settings of
    // the section before it; invalid if `bar` is inside a section.
    juce::ValueTree addSection (juce::ValueTree arrangement, int bar, juce::UndoManager*);
    // A copy right after the section; the sections after it move along.
    // Invalid when a linked section would have to move.
    juce::ValueTree duplicateSection (juce::ValueTree arrangement, juce::ValueTree section, juce::UndoManager*);
    // Moves (same length) or resizes a section within the free space around it;
    // a linked section stays.
    void setSpan (juce::ValueTree arrangement, juce::ValueTree section, int start, int end, juce::UndoManager*);
}

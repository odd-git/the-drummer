#pragma once

#include "JuceHeader.h"
#include <array>

// Follow listens to the sidechain while the host plays. For every bar it hears
// from the first beat to the last, it reports the 16th-note steps where the
// track has a hit; the drummer's kick then plays on those steps.
//
// ponytail: energy-rise onsets (+5 dB within 4 hops of 256 samples); legato
// notes without an attack are missed. Spectral flux if that turns out to matter.
class FollowListener
{
public:
    struct HeardBar { int bar; juce::uint16 steps; };

    void prepare (double sampleRate) { rate = sampleRate; listening = false; }

    // Audio thread: one block of sidechain audio, `ppq` at its first sample.
    // Blocks must follow each other: call stop() at a jump.
    void process (const juce::AudioBuffer<float>& input, double ppq, double samplesPerPpq);

    // Audio thread: playback stopped or jumped where the last block ended. A
    // bar heard up to its end still counts; the bar in progress is dropped.
    void stop (double endPpq);

    // Message thread: the bars completed since the last call.
    template <typename Fn> void forEachHeardBar (Fn&& fn)
    {
        fifo.read (fifo.getNumReady()).forEach ([&] (int i) { fn (heard[(size_t) i]); });
    }

private:
    void startHop (double ppq);
    void endHop();
    void commit();

    static constexpr int hop = 256;
    double rate = 44100.0;

    bool listening = false, fromBarStart = false;
    int bar = 0;
    juce::uint16 steps = 0, nextSteps = 0;   // hits in this bar, and early hits quantized to the next one

    float sumSquares = 0.0f;
    int inHop = 0;
    double hopPpq = 0.0;
    std::array<float, 4> levels {};          // dB of the last hops
    int levelIndex = 0, samplesSinceOnset = 0;

    juce::AbstractFifo fifo { 64 };
    std::array<HeardBar, 64> heard {};
};

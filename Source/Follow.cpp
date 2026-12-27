#include "Follow.h"

void FollowListener::process (const juce::AudioBuffer<float>& input, double ppq, double samplesPerPpq)
{
    const int channels = input.getNumChannels(), n = input.getNumSamples();
    if (channels == 0 || n == 0)
        return;

    if (! listening)
    {
        listening = true;
        bar = (int) std::floor (ppq / 4.0);
        fromBarStart = ppq - bar * 4.0 < 0.05;   // started on the bar line
        steps = nextSteps = 0;
        sumSquares = 0.0f;
        inHop = 0;
        levels.fill (-120.0f);
        samplesSinceOnset = 1 << 30;
    }

    for (int i = 0; i < n; ++i)
    {
        if (inHop == 0)
            startHop (ppq + i / samplesPerPpq);
        float x = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            x += input.getSample (ch, i);
        x /= (float) channels;
        sumSquares += x * x;
        ++samplesSinceOnset;
        if (++inHop == hop)
            endHop();
    }
}

void FollowListener::startHop (double ppq)
{
    hopPpq = ppq;
    const int b = (int) std::floor (ppq / 4.0);
    if (b == bar)
        return;
    if (b == bar + 1)
    {
        commit();
        steps = nextSteps;
        fromBarStart = true;
    }
    else
    {
        steps = 0;
        fromBarStart = false;
    }
    nextSteps = 0;
    bar = b;
}

void FollowListener::endHop()
{
    const float level = 10.0f * std::log10 (sumSquares / hop + 1.0e-12f);
    const float quietest = *std::min_element (levels.begin(), levels.end());
    levels[(size_t) levelIndex] = level;
    levelIndex = (levelIndex + 1) % (int) levels.size();
    sumSquares = 0.0f;
    inHop = 0;

    // a hit: louder than -50 dBFS, 5 dB above the quietest recent hop, 60 ms after the last one
    if (level < -50.0f || level - quietest < 5.0f || samplesSinceOnset < (int) (0.06 * rate))
        return;
    samplesSinceOnset = 0;
    const auto q = (juce::int64) std::llround (hopPpq * 4.0);   // nearest 16th
    const auto b = (int) std::floor ((double) q / 16.0);
    const auto bit = (juce::uint16) (1u << (q - (juce::int64) b * 16));
    if (b == bar)
        steps |= bit;
    else if (b == bar + 1)
        nextSteps |= bit;
}

void FollowListener::stop (double endPpq)
{
    if (listening && endPpq >= (bar + 1) * 4.0 - 1.0e-3)
        commit();
    listening = false;
}

void FollowListener::commit()
{
    if (fromBarStart && bar >= 0)
        fifo.write (1).forEach ([&] (int i) { heard[(size_t) i] = { bar, steps }; });
}

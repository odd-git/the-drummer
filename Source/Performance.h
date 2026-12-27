#pragma once

#include "JuceHeader.h"
#include <memory>
#include <vector>

// One drum event at an absolute position in quarter notes (ppq 0 = bar 1 beat 1).
// velocity 0 = note-off.
struct DrumEvent
{
    double ppq;
    juce::uint8 note;
    juce::uint8 velocity;
};

// A rendered performance: events sorted by ppq. Immutable once published.
struct Performance
{
    std::vector<DrumEvent> events;
    double lengthPpq = 0;   // end of the last section, used to loop the preview

    void sort()
    {
        std::stable_sort (events.begin(), events.end(),
                          [] (const DrumEvent& a, const DrumEvent& b) { return a.ppq < b.ppq; });
    }
};

// Hands performances from the message thread to the audio thread without
// locks on the audio side and without ever freeing memory there: the pool
// keeps a reference to every published performance and drops it on the
// message thread once nobody else holds it.
class PerformanceExchange
{
public:
    void publish (std::shared_ptr<const Performance> p)   // message thread
    {
        pool.push_back (p);
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            live = std::move (p);
        }
        pool.erase (std::remove_if (pool.begin(), pool.end(),
                                    [] (const auto& q) { return q.use_count() == 1; }),
                    pool.end());
    }

    // Audio thread: refreshes `current` if a newer performance is available.
    void update (std::shared_ptr<const Performance>& current)
    {
        const juce::SpinLock::ScopedTryLockType tl (lock);
        if (tl.isLocked() && current != live)
            current = live;
    }

private:
    juce::SpinLock lock;
    std::shared_ptr<const Performance> live;
    std::vector<std::shared_ptr<const Performance>> pool;
};

// ponytail: temporary 8-bar rock groove with a fill, repeated, so the
// transport can be heard before the performance engine exists (phase 3).
inline std::shared_ptr<const Performance> makeTestGroove (int bars = 32)
{
    auto p = std::make_shared<Performance>();
    auto hit = [&] (double ppq, int note, int vel)
    {
        p->events.push_back ({ ppq, (juce::uint8) note, (juce::uint8) vel });
        p->events.push_back ({ ppq + 0.1, (juce::uint8) note, 0 });
    };

    for (int bar = 0; bar < bars; ++bar)
    {
        const double b = bar * 4.0;
        const bool fillBar = bar % 8 == 7;
        if (bar % 8 == 0)
            hit (b, 49, 110);
        for (int e = 0; e < 8; ++e)
            if (! fillBar || e < 4)
                hit (b + e * 0.5, 42, e % 2 ? 70 : 95);
        hit (b, 36, 115);
        hit (b + 1, 38, 112);
        hit (b + 2, 36, 110);
        if (bar % 2)
            hit (b + 2.5, 36, 95);
        if (! fillBar)
            hit (b + 3, 38, 115);
        else
            for (int s = 0; s < 8; ++s)   // 16ths over beats 3-4: snare, then toms down
                hit (b + 2 + s * 0.25, s < 2 ? 38 : (s < 4 ? 48 : (s < 6 ? 45 : 43)), 85 + s * 4);
    }
    p->lengthPpq = bars * 4.0;
    p->sort();
    return p;
}

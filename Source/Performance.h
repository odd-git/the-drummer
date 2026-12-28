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
    std::vector<std::pair<double, double>> linked;   // [from, to) a DAW clip plays while the host does

    bool isLinked (double ppq) const
    {
        return std::any_of (linked.begin(), linked.end(), [ppq] (const auto& r) { return ppq >= r.first && ppq < r.second; });
    }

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

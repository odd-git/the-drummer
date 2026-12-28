#include "PerformanceEngine.h"
#include <cmath>

namespace
{
    // A fixed random number per (seed, bar, what): changing one setting never
    // re-rolls the choices made for the others.
    float hash01 (int seed, int a, int b, int c = 0)
    {
        auto h = (juce::uint32) seed * 0x9E3779B1u;
        h ^= ((juce::uint32) a + 0x7F4A7C15u) * 0x85EBCA77u;
        h ^= ((juce::uint32) b + 0x165667B1u) * 0xC2B2AE3Du;
        h ^= ((juce::uint32) c + 0x27D4EB2Fu) * 0x27D4EB2Fu;
        h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
        return (float) (h >> 8) / 16777216.0f;
    }

    bool isGhost (const StyleHit& h)
    {
        return h.note == 38 && h.vel < PerformanceEngine::ghostVelocity;
    }

    double swung (double pos, const SectionSettings& s)
    {
        if (s.swing <= 0.0f)
            return pos;
        const double unit = s.swingGrid == 16 ? 0.25 : 0.5;
        const double k = pos / unit;
        const auto i = std::lround (k);
        return std::abs (k - (double) i) < 1.0e-3 && (i & 1) ? pos + s.swing * unit / 3.0 : pos;
    }

    const Variation* variationOf (const std::vector<Variation>& row, int index)
    {
        return row.empty() ? nullptr : &row[(size_t) juce::jlimit (0, (int) row.size() - 1, index)];
    }

    bool onStrongBeat (float pos)   // beats, 8ths and swung 8ths
    {
        const float f = pos - std::floor (pos);
        return f < 0.01f || std::abs (f - 0.5f) < 0.01f || std::abs (f - 2.0f / 3.0f) < 0.01f || f > 0.99f;
    }

    bool contains (const StyleBar& bar, const StyleHit& h)
    {
        return std::any_of (bar.begin(), bar.end(), [&] (const StyleHit& o) { return o.note == h.note && std::abs (o.pos - h.pos) < 0.01f; });
    }

    // What a row plays in one bar, as use (hit): the variation's most typical
    // bar (the second or third one every 2-4 bars), whose 16th-note
    // decorations come in as x grows, then, past the middle of the pad, what
    // the busiest bar (the last) adds. A hit played at some x is played at
    // every higher x.
    template <typename Use>
    void rowHits (const Variation& v, const SectionSettings& s, int bar, int row, Use&& use)
    {
        const int n = (int) v.bars.size();
        int i = 0;
        if (bar % 2 == 1 && hash01 (s.seed, bar, row, 1) < 0.5f)
            i = hash01 (s.seed, bar, row, 2) < 0.5f ? 1 : 2;
        const auto& base = v.bars[(size_t) juce::jmin (i, std::max (0, n - 2))];
        const auto& busy = v.bars[(size_t) (n - 1)];

        const float weakThreshold = juce::jmax (0.0f, 0.6f - 1.2f * s.x);
        for (const auto& h : base)
            if (isGhost (h) || onStrongBeat (h.pos) || h.importance >= weakThreshold)
                use (h);
        if (s.x >= 0.5f && &busy != &base)
            for (const auto& h : busy)
                if (! contains (base, h) && (isGhost (h) || h.importance >= 2.0f * (1.0f - s.x)))
                    use (h);
    }

    // How open a hand-played hat gets as hatOpen rises: opened by the drummer
    // first, then the off-beat 8ths, the beats, the rest.
    float openingOrder (const StyleHit& h)
    {
        if (h.note == 46)
            return 0.3f;
        const float inBeat = h.pos - std::floor (h.pos);
        return std::abs (inBeat - 0.5f) < 0.01f ? 0.6f : (inBeat < 0.01f ? 0.8f : 0.9f);
    }

    bool isKickSnare (int note) { return note == 36 || note == 37 || note == 38; }
    bool isTimeKeeping (int note) { return note == 42 || note == 44 || note == 46 || note == 51 || note == 53; }
}

int PerformanceEngine::fillBeats (const SectionSettings& s, int bar, int bars)
{
    if (s.fills <= 0.0f || bar < 0 || bar >= bars)
        return 0;
    const int atEnd = s.fills < 0.3f ? 1 : (s.fills < 0.6f ? 2 : 4);
    if (bar == bars - 1)
        return atEnd;
    const int every = s.fills >= 0.85f ? 2 : (s.fills >= 0.6f ? 4 : (s.fills >= 0.35f ? 8 : 0));
    if (every == 0 || (bar + 1) % every != 0)
        return 0;
    return (bar + 1) % 8 == 0 ? std::max (1, atEnd / 2) : 1;   // longer at the end of 8 bars
}

std::vector<DrumEvent> PerformanceEngine::renderSection (const DrummerStyle& style, const PercussionStyle& perc,
                                                         const SectionSettings& s, int bars, bool afterFill,
                                                         const std::vector<juce::uint16>& heard)
{
    std::vector<DrumEvent> out;
    const float percThreshold = 0.35f * (1.0f - s.x);
    const float ghostChance = juce::jmin (1.0f, s.ghost * (0.3f + 0.7f * s.x) * 1.4f);
    const float hatOpen = s.hatAuto ? 0.5f + juce::jmax (0.0f, s.y - 0.75f) * 0.8f : s.hatOpen;
    const double feel = s.feel * 0.04;              // up to ~20 ms at 120 BPM

    const auto* ks = variationOf (style.rows[DrummerStyle::kickSnare], s.ksVar);
    const int timeRow = s.timePiece == 1 && ! style.rows[DrummerStyle::ride].empty() ? DrummerStyle::ride : DrummerStyle::hihat;
    const auto* tv = variationOf (style.rows[(size_t) timeRow], s.timeVar);

    for (int bar = 0; bar < bars; ++bar)
    {
        const int fill = fillBeats (s, bar, bars);
        const double grooveEnd = 4.0 - fill - 1.0e-3;
        const bool landing = bar == 0 ? (afterFill || s.y >= 0.6f) : fillBeats (s, bar - 1, bars) > 0;

        auto place = [&] (double pos, int note, float vel, double dt)
        {
            if (pos < grooveEnd)
                out.push_back ({ bar * 4.0 + swung (pos, s) + dt + feel, (juce::uint8) note, loudness (vel, s.y) });
        };
        auto ghostKept = [&] (const StyleHit& h, int srcBar)
        {
            return s.ghost > 0.0f && hash01 (s.seed, srcBar, juce::roundToInt (h.pos * 48.0f), h.note) < ghostChance;
        };
        auto ghostVel = [&] (const StyleHit& h) { return isGhost (h) ? h.vel * (0.6f + 0.8f * s.ghost) : (float) h.vel; };

        if (s.kickSnare && ks != nullptr)
        {
            // Follow: the track's hits replace the drummer's kick, at its usual loudness
            const juce::uint16 follow = s.follow && bar < (int) heard.size() ? heard[(size_t) bar] : 0;
            float kickSum = 0.0f;
            int kicks = 0;

            // half time: a source bar stretched over two bars; double: twice in one
            const int srcBar = s.ksTime < 0 ? bar - bar % 2 : bar;
            rowHits (*ks, s, srcBar, DrummerStyle::kickSnare, [&] (const StyleHit& h)
            {
                if (isGhost (h) && ! ghostKept (h, srcBar))
                    return;
                const float vel = ghostVel (h);
                if (follow != 0 && h.note == 36)
                {
                    kickSum += vel;
                    ++kicks;
                    return;
                }
                auto put = [&] (double pos, double dt)
                {
                    if (! (landing && h.note == 36 && pos < 0.01))
                        place (pos, h.note, vel, dt);
                };
                if (s.ksTime < 0)
                {
                    const double from = (bar % 2) * 2.0;
                    if (h.pos >= from && h.pos < from + 2.0)
                        put ((h.pos - from) * 2.0, h.dt * 2.0);
                }
                else if (s.ksTime > 0)
                {
                    put (h.pos / 2.0, h.dt / 2.0);
                    put (h.pos / 2.0 + 2.0, h.dt / 2.0);
                }
                else
                    put (h.pos, h.dt);
            });

            const float kickVel = kicks > 0 ? kickSum / (float) kicks : 100.0f;
            for (int step = 0; step < 16; ++step)   // simple keeps the 8ths, complex adds the 16ths
                if (((follow >> step) & 1) != 0 && (step % 2 == 0 || s.x >= 0.5f) && ! (landing && step == 0))
                    place (step * 0.25, 36, step % 4 == 0 ? kickVel : kickVel * 0.85f, 0.0);
        }

        if (s.timeOn && tv != nullptr)
            rowHits (*tv, s, bar, timeRow, [&] (const StyleHit& h)
            {
                if (landing && h.pos < 0.01f)
                    return;
                int note = h.note;
                if (s.timePiece == 2)    // toms keep the hi-hat's pattern, accents on the mid tom
                {
                    if (note == 44)
                        return;
                    note = h.vel >= 100 ? 45 : 43;
                }
                else if (note == 42 || note == 46)
                    note = openingOrder (h) < hatOpen ? 46 : 42;
                place (h.pos, note, h.vel, h.dt);
            });

        const bool percOn[] = { s.tambourine, s.shaker, s.clap };
        for (size_t k = 0; k < 3; ++k)
            if (percOn[k] && ! perc.layers[k].empty())
                for (const auto& h : perc.layers[k][(size_t) juce::jlimit (0, (int) perc.layers[k].size() - 1, s.percVar)])
                    if (h.importance >= percThreshold)
                        place (h.pos, h.note, h.vel, h.dt);

        if (landing)
        {
            if (s.timeOn)
                place (0.0, 49, 112.0f, 0.0);
            if (s.kickSnare)
                place (0.0, 36, 110.0f, 0.0);
        }

        if (fill > 0)
        {
            const auto& pool = style.fillsByBeats[fill == 1 ? 0 : (fill == 2 ? 1 : 2)];
            if (! pool.empty())
            {
                const float t = juce::jlimit (0.0f, 1.0f, 0.15f + 0.6f * s.x + 0.25f * s.fills
                                                               + (hash01 (s.seed, bar, 3) - 0.5f) * 0.2f);
                const auto& f = style.fills[(size_t) pool[(size_t) juce::roundToInt (t * (float) (pool.size() - 1))]];
                for (const auto& h : f)
                {
                    if (h.pos < 4.0 - fill || (isKickSnare (h.note) && ! s.kickSnare) || (isTimeKeeping (h.note) && ! s.timeOn))
                        continue;
                    if (isGhost (h) && ! ghostKept (h, bar))
                        continue;
                    out.push_back ({ bar * 4.0 + swung (h.pos, s) + h.dt + feel, h.note, loudness (ghostVel (h), s.y) });
                }
            }
        }
    }
    return out;
}

juce::uint8 PerformanceEngine::loudness (float vel, float y)
{
    // Tuning: how far soft goes down, how far loud lifts the quiet hits. The
    // kit plays velocity as linear gain, so a hit of 100 is 35 when soft and
    // 115 when loud: about 10 dB.
    constexpr float softDb = -9.0f, loudExponent = 0.4f;
    float v = juce::jlimit (1.0f, 127.0f, vel);
    if (y < 0.5f)
        v *= juce::Decibels::decibelsToGain (softDb * (1.0f - 2.0f * y));                         // accents kept
    else
        v = 127.0f * std::pow (v / 127.0f, 1.0f + (loudExponent - 1.0f) * (2.0f * y - 1.0f));   // quiet hits rise
    return (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (v));
}

void PerformanceEngine::finish (Performance& p)
{
    for (auto& e : p.events)
        e.ppq = std::max (0.0, e.ppq);
    p.sort();

    // A 32nd-note long note-off, cut short by the next hit of the same note;
    // a second hit of the same note at the same time is dropped.
    std::array<double, 128> nextOn;
    nextOn.fill (1.0e9);
    std::vector<DrumEvent> kept;
    kept.reserve (p.events.size() * 2);
    for (auto it = p.events.rbegin(); it != p.events.rend(); ++it)
    {
        if (nextOn[it->note] - it->ppq < 1.0e-3)
            continue;
        kept.push_back (*it);
        kept.push_back ({ std::min (it->ppq + 0.125, nextOn[it->note] - 1.0e-4), it->note, 0 });
        nextOn[it->note] = it->ppq;
    }
    p.events = std::move (kept);
    p.sort();
}

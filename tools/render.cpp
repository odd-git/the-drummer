// Offline host for The Drummer.
//   jdrummer_render --check                  run the self-checks (exit 1 on failure)
//   jdrummer_render --snapshot ui.png        save a PNG of the editor
//   jdrummer_render --drummer <id> out.wav   one 4-bar section per preset, at the
//                                            drummer's tempo, with its kit
//   jdrummer_render --soundcraft-check PORT  link clips in a SoundCraft started with
//                                            --control PORT, on its first track playing
//                                            The Drummer (a test session: it edits it)
//   jdrummer_render [seconds] [bpm] [out.wav] render the default arrangement with
//                                            the host transport playing from bar 1
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

struct FakePlayHead : juce::AudioPlayHead
{
    double bpm = 120, ppq = 0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        p.setIsPlaying (playing);
        p.setTimeSignature (TimeSignature { 4, 4 });
        return p;
    }
};

struct Host
{
    JdrummerAudioProcessor proc;
    FakePlayHead head;
    juce::AudioBuffer<float> buf { 2, kBlock };
    juce::AudioBuffer<float> out;
    std::vector<std::pair<juce::int64, juce::MidiMessage>> midiOut;   // absolute sample
    juce::int64 sample = 0;
    std::function<void (juce::AudioBuffer<float>&, juce::int64)> input;   // fills the sidechain, if on

    Host()
    {
        proc.setPlayHead (&head);
        proc.prepareToPlay (kRate, kBlock);
    }

    double samplesPerPpq() const { return kRate * 60.0 / head.bpm; }

    // Runs `blocks` blocks; the host ppq follows the sample clock unless the
    // caller moves it between calls.
    void run (int blocks, bool keep = false)
    {
        for (int i = 0; i < blocks; ++i)
        {
            juce::MidiBuffer midi;
            buf.clear();
            if (input)
                input (buf, sample);
            proc.processBlock (buf, midi);
            for (const auto m : midi)
                midiOut.push_back ({ sample + m.samplePosition, m.getMessage() });
            if (keep)
            {
                out.setSize (2, (int) (sample + kBlock), true);
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, (int) sample, buf, ch, 0, kBlock);
            }
            sample += kBlock;
            head.ppq += kBlock / samplesPerPpq();
        }
    }

    int noteOns() const
    {
        int n = 0;
        for (auto& [s, m] : midiOut)
            n += m.isNoteOn();
        return n;
    }
};

// A fixed 8-bar rock groove with a fill, for the transport checks.
std::shared_ptr<const Performance> makeTestGroove (int bars = 32)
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
        if (! fillBar)
            hit (b + 3, 38, 115);
        else
            for (int s = 0; s < 8; ++s)
                hit (b + 2 + s * 0.25, s < 2 ? 38 : (s < 4 ? 48 : (s < 6 ? 45 : 43)), 85 + s * 4);
    }
    p->lengthPpq = bars * 4.0;
    p->sort();
    return p;
}

int failures = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    failures += ok ? 0 : 1;
}

void checkSampleAccuracy()
{
    Host h;
    const auto groove = h.proc.getPerformance();   // the default arrangement
    h.run (750);   // 8 s at 120 BPM = 4 bars
    const double spp = h.samplesPerPpq();
    double worst = 0;
    int matched = 0;
    for (auto& [s, m] : h.midiOut)
    {
        if (! m.isNoteOn())
            continue;
        // the groove event this note-on belongs to: same note, nearest ppq
        double best = 1e9;
        for (const auto& e : groove->events)
            if (e.velocity > 0 && e.note == m.getNoteNumber())
                best = std::min (best, std::abs (e.ppq * spp - (double) s));
        if (best > 0.5 && std::getenv ("JD_DEBUG")) std::printf ("  off by %.2f: note %d at %lld\n", best, m.getNoteNumber(), (long long) s);
        worst = std::max (worst, best);
        ++matched;
    }
    expect (matched > 30, "arrangement plays through MIDI out (" + juce::String (matched) + " note-ons)");
    expect (worst <= 0.5, "every note-on within half a sample of its position (worst " + juce::String (worst, 2) + ")");
}

void checkSeek()
{
    Host h;
    h.run (100);
    const int before = h.noteOns();
    h.midiOut.clear();
    h.head.ppq = 0.0;   // host jumps back to bar 1
    h.run (1);
    const double spp = h.samplesPerPpq(), half = 0.5 / spp;
    int expected = 0;
    for (const auto& e : h.proc.getPerformance()->events)
        expected += e.velocity > 0 && e.ppq >= -half && e.ppq < kBlock / spp - half;
    expect (h.noteOns() == expected, "seek back plays only the events of the new position ("
                                         + juce::String (h.noteOns()) + " of " + juce::String (expected) + ")");
    expect (before > 0, "events before the seek");
}

void checkPan()
{
    Host h;
    h.proc.setPerformance (makeTestGroove());
    auto& kit = h.proc.getSoundFontManager();
    kit.loadKit ("Standard");   // mono kick: a stereo sample keeps its own pan on top of the channel's
    kit.setGroupSolo (SoundFontManager::groupForNote (36), true);
    kit.setGroupPan (SoundFontManager::groupForNote (36), 1.0f);
    h.run (100, true);
    const double left = h.out.getRMSLevel (0, 0, h.out.getNumSamples());
    const double right = h.out.getRMSLevel (1, 0, h.out.getNumSamples());
    expect (right > 0.0 && left < right * 0.05, "kick panned right ends up on the right (L " + juce::String (left, 4) + " R " + juce::String (right, 4) + ")");
}

void checkPreviewLoop()
{
    Host h;
    h.head.playing = false;
    h.proc.setPerformance (makeTestGroove());
    h.proc.setPreviewTempo (120.0);
    h.proc.setPreviewLoop (0.0, 4.0);   // one bar
    h.proc.setPreviewPlaying (true);
    h.run (560);   // just under 3 bars (one bar = 187.5 blocks)
    int kicksOnOne = 0;
    const double barSamples = 4.0 * h.samplesPerPpq();
    for (auto& [s, m] : h.midiOut)
        if (m.isNoteOn() && m.getNoteNumber() == 36 && std::fmod ((double) s, barSamples) < 1.0)
            ++kicksOnOne;
    expect (kicksOnOne == 3, "preview loops bar 1 (kick on beat 1 heard " + juce::String (kicksOnOne) + " times)");
}

void checkEditor()
{
    Host h;
    std::unique_ptr<juce::AudioProcessorEditor> ed (h.proc.createEditor());
    h.run (10);
    expect (ed != nullptr && ed->getWidth() > 0, "editor opens while playing and closes");
}

// Saves a PNG of the editor, for looking at the UI without a host.
void snapshot (const juce::File& png)
{
    Host h;
    std::unique_ptr<juce::AudioProcessorEditor> ed (h.proc.createEditor());
    h.run (50);
    auto save = [&] (const juce::File& file)
    {
        auto image = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (image, out);
        std::printf ("wrote %s (%dx%d)\n", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    };
    save (png);

    // The Kit view too, next to it as <name>-kit.png
    std::function<juce::Button*(juce::Component&)> find = [&] (juce::Component& c) -> juce::Button*
    {
        for (auto* child : c.getChildren())
        {
            if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == "Kit")
                return b;
            if (auto* b = find (*child))
                return b;
        }
        return nullptr;
    };
    if (auto* kitButton = find (*ed); kitButton != nullptr && kitButton->onClick)
    {
        kitButton->onClick();
        h.run (10);
        save (png.getSiblingFile (png.getFileNameWithoutExtension() + "-kit.png"));
    }
}

void checkKitSwap()
{
    Host h;
    auto& kit = h.proc.getSoundFontManager();
    const auto kits = kit.getAvailableKits();
    for (int i = 0; i < std::min (4, kits.size()); ++i)
    {
        kit.loadKit (kits[i]);
        h.run (20, true);
    }
    expect (h.out.getMagnitude (0, h.out.getNumSamples()) > 0.0f, "kit swaps while playing keep sounding");
}
// ---- engine ----------------------------------------------------------------

using Notes = std::vector<DrumEvent>;

Notes renderNotes (const DrummerStyle& st, const PercussionStyle& pc, const SectionSettings& s, int bars, bool afterFill = false)
{
    auto n = PerformanceEngine::renderSection (st, pc, s, bars, afterFill);
    std::stable_sort (n.begin(), n.end(), [] (const DrumEvent& a, const DrumEvent& b) { return a.ppq < b.ppq; });
    return n;
}

template <typename Pred> int countIf (const Notes& n, Pred p) { return (int) std::count_if (n.begin(), n.end(), p); }
bool same (const Notes& a, const Notes& b)
{
    return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const DrumEvent& x, const DrumEvent& y)
                                               { return x.ppq == y.ppq && x.note == y.note && x.velocity == y.velocity; });
}
bool isKs (int n) { return n == 36 || n == 37 || n == 38; }
bool isTime (int n) { return n == 42 || n == 44 || n == 46 || n == 51 || n == 53; }
bool isTom (int n) { return n == 43 || n == 45 || n == 48; }

void checkEngine()
{
    Host h;   // loads the library
    const auto& lib = h.proc.getLibrary();
    const auto& pc = lib.percussion();
    expect (lib.drummers().size() >= 18, "library loads the drummers (" + juce::String ((int) lib.drummers().size()) + ")");

    int sameSeed = 0, otherSeed = 0, monotonic = 0, noFill = 0, lastBarFill = 0, noGhost = 0, ghosts = 0,
        ksOff = 0, timeOff = 0, tomsTime = 0, halfDouble = 0, n = 0;
    juce::StringArray bad;
    for (const auto& st : lib.drummers())
    {
        ++n;
        SectionSettings s;
        sameSeed += same (renderNotes (st, pc, s, 8), renderNotes (st, pc, s, 8));
        auto s2 = s; s2.seed = 2;
        otherSeed += ! same (renderNotes (st, pc, s, 8), renderNotes (st, pc, s2, 8));

        // more complex = at least as many notes, for every variation of both rows
        bool mono = true;
        for (int var = 0; var < 5; ++var)
            for (int piece = 0; piece < 2; ++piece)
            {
                SectionSettings m; m.fills = 0; m.ksVar = var; m.timeVar = var; m.timePiece = piece;
                size_t prev = 0;
                for (float x : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                {
                    m.x = x;
                    const auto c = renderNotes (st, pc, m, 8).size();
                    if (c < prev) { mono = false; bad.add (st.id + " var " + juce::String (var) + " piece " + juce::String (piece) + " x " + juce::String (x)); }
                    prev = c;
                }
            }
        monotonic += mono;

        // fills: none at 0; at 0.2 only the last beat of the section changes
        SectionSettings f0; f0.fills = 0;
        SectionSettings f1; f1.fills = 0.2f;
        const auto a = renderNotes (st, pc, f0, 8), b = renderNotes (st, pc, f1, 8);
        noFill += countIf (a, [] (const DrumEvent& e) { return isTom (e.note); }) == 0;
        Notes aHead, bHead, aTail, bTail;
        for (auto& e : a) (e.ppq < 30.8 ? aHead : aTail).push_back (e);
        for (auto& e : b) (e.ppq < 30.8 ? bHead : bTail).push_back (e);
        lastBarFill += same (aHead, bHead) && ! same (aTail, bTail);

        // ghost notes: none at 0, some at 1
        for (float x : { 0.0f, 1.0f })
        {
            SectionSettings g; g.ghost = 0; g.x = x; g.fills = 0.9f;
            noGhost += countIf (renderNotes (st, pc, g, 8), [] (const DrumEvent& e)
                                { return e.note == 38 && e.velocity < PerformanceEngine::ghostVelocity; }) == 0;
        }
        SectionSettings g1; g1.ghost = 1; g1.x = 1;
        ghosts += countIf (renderNotes (st, pc, g1, 8), [] (const DrumEvent& e)
                           { return e.note == 38 && e.velocity < PerformanceEngine::ghostVelocity; }) > 0;

        // a piece turned off plays nothing, fills and landings included
        SectionSettings off; off.fills = 0.9f; off.y = 0.8f; off.kickSnare = false;
        ksOff += countIf (renderNotes (st, pc, off, 8, true), [] (const DrumEvent& e) { return isKs (e.note); }) == 0;
        off.kickSnare = true; off.timeOn = false;
        timeOff += countIf (renderNotes (st, pc, off, 8, true), [] (const DrumEvent& e) { return isTime (e.note) || e.note == 49; }) == 0;
        SectionSettings toms; toms.timePiece = 2; toms.fills = 0;
        const auto t = renderNotes (st, pc, toms, 8);
        tomsTime += countIf (t, [] (const DrumEvent& e) { return isTime (e.note); }) == 0
                    && countIf (t, [] (const DrumEvent& e) { return isTom (e.note); }) > 0;

        // half and double time halve and double the kick & snare hits
        SectionSettings k; k.x = 1; k.ghost = 0; k.fills = 0; k.timeOn = false;
        const auto normal = renderNotes (st, pc, k, 1).size();
        k.ksTime = -1; const auto halfTime = renderNotes (st, pc, k, 2).size();
        k.ksTime = 1;  const auto doubleTime = renderNotes (st, pc, k, 1).size();
        halfDouble += normal > 0 && halfTime == normal && doubleTime == 2 * normal;
    }
    auto all = [n] (int c) { return " (" + juce::String (c) + "/" + juce::String (n) + ")"; };
    expect (sameSeed == n, "same seed, same notes" + all (sameSeed));
    expect (otherSeed == n, "another seed changes the part" + all (otherSeed));
    expect (monotonic == n, "more complex never plays fewer notes" + all (monotonic) + " " + bad.joinIntoString (", ").substring (0, 200));
    expect (noFill == n, "fills at 0: no fill" + all (noFill));
    expect (lastBarFill == n, "low fills: a fill in the last beat only" + all (lastBarFill));
    expect (noGhost == 2 * n, "ghost at 0: no ghost notes" + all (noGhost / 2));
    expect (ghosts >= n / 2, "ghost at 1: ghost notes" + all (ghosts));
    expect (ksOff == n, "kick & snare off: none, even in fills" + all (ksOff));
    expect (timeOff == n, "hi-hat/ride off: none, even in fills" + all (timeOff));
    expect (tomsTime == n, "toms keep time instead of the hi-hat" + all (tomsTime));
    expect (halfDouble == n, "half and double time halve and double kick & snare" + all (halfDouble));

    // soft to loud: as recorded in the middle, never quieter as y rises, ~10 dB on a typical hit
    {
        bool identity = true, rising = true;
        for (int v = 1; v <= 127; ++v)
        {
            identity = identity && PerformanceEngine::loudness ((float) v, 0.5f) == v;
            int prev = 0;
            for (float y = 0.0f; y <= 1.0001f; y += 0.05f)
            {
                const int now = PerformanceEngine::loudness ((float) v, y);
                rising = rising && now >= prev;
                prev = now;
            }
        }
        const int soft = PerformanceEngine::loudness (100.0f, 0.0f), loud = PerformanceEngine::loudness (100.0f, 1.0f);
        const double db = 20.0 * std::log10 ((double) loud / soft);
        expect (identity && rising && db >= 9.0 && db <= 11.5,
                "dynamics: a hit of 100 goes " + juce::String (soft) + " soft to " + juce::String (loud) + " loud ("
                    + juce::String (db, 1) + " dB), as recorded in the middle");
    }

    // swing moves only the odd 8ths (or 16ths): a quantized drummer shows it exactly
    const auto* kai = lib.find ("elec-kai");
    bool swingOk = kai != nullptr;
    int moved = 0;
    for (int grid : { 8, 16 })
    {
        if (kai == nullptr)
            break;
        SectionSettings sw; sw.swingGrid = grid; sw.x = 1;
        const auto straight = renderNotes (*kai, pc, sw, 8);
        sw.swing = 1;
        const auto swung = renderNotes (*kai, pc, sw, 8);
        const double unit = grid == 16 ? 0.25 : 0.5;
        swingOk = swingOk && straight.size() == swung.size();
        for (size_t i = 0; swingOk && i < straight.size(); ++i)
        {
            const double k = straight[i].ppq / unit;
            const bool odd = std::abs (k - std::round (k)) < 1e-6 && ((long) std::round (k) & 1);
            const double expectedPpq = straight[i].ppq + (odd ? unit / 3.0 : 0.0);
            swingOk = std::abs (swung[i].ppq - expectedPpq) < 1e-9 && swung[i].note == straight[i].note;
            moved += odd;
        }
    }
    expect (swingOk && moved > 0, "swing delays only the odd 8ths and 16ths (" + juce::String (moved) + " moved)");

    // presets: locked fills and swing survive a preset change
    auto section = h.proc.getArrangement().getChild (0);
    section.setProperty ("fills", 0.9, nullptr).setProperty ("swing", 0.7, nullptr).setProperty ("ghost", 0.1, nullptr);
    const auto& presets = lib.find (h.proc.getArrangement()[Arrangement::id::drummer])->presets;
    Arrangement::applyPreset (section, presets[0], true, true, nullptr);
    const auto locked = Arrangement::settingsOf (section);
    Arrangement::applyPreset (section, presets[0], false, false, nullptr);
    const auto unlocked = Arrangement::settingsOf (section);
    expect (locked.fills == 0.9f && locked.swing == 0.7f && locked.ghost == 0.5f
                && unlocked.fills == (float) presets[0]["fills"] && unlocked.swing == 0.0f,
            "a preset resets the settings, locked fills and swing stay");

    // editing: add in a gap, duplicate pushes the rest, moves and resizes stop at the neighbours
    {
        auto arr = Arrangement::makeDefault (lib.find ("rock-wren"));   // verse 0-8, chorus 8-16
        auto secs = Arrangement::sections (arr);
        const bool inside = ! Arrangement::addSection (arr, 3, nullptr).isValid();
        auto added = Arrangement::addSection (arr, 20, nullptr);
        auto copy = Arrangement::duplicateSection (arr, secs[0], nullptr);   // verse copy at 8, chorus to 16-24, added to 28
        const bool dup = (int) copy[Arrangement::id::start] == 8 && (int) secs[1][Arrangement::id::start] == 16
                         && (int) added[Arrangement::id::start] == 28 && copy[Arrangement::id::seed] == secs[0][Arrangement::id::seed];
        Arrangement::setSpan (arr, added, 10, 18, nullptr);      // move into the chorus: stops at its end
        const bool move = (int) added[Arrangement::id::start] == 24;
        Arrangement::setSpan (arr, secs[0], 0, 12, nullptr);     // grow into the copy: stops at 8
        const bool grow = (int) secs[0][Arrangement::id::length] == 8;
        Arrangement::setSpan (arr, secs[0], 6, 8, nullptr);      // shrink from the left
        const bool shrink = (int) secs[0][Arrangement::id::start] == 6 && (int) secs[0][Arrangement::id::length] == 2;
        expect (inside && dup && move && grow && shrink, "sections: add, duplicate, move and resize without overlaps");
    }

    // the project state brings the part back
    section.setProperty ("x", 0.9, nullptr);
    h.proc.setDrummer ("latin-paz");
    h.proc.rebuildPerformance();
    juce::MemoryBlock state;
    h.proc.getStateInformation (state);
    JdrummerAudioProcessor restored;
    restored.setStateInformation (state.getData(), (int) state.getSize());
    const auto& pa = h.proc.getPerformance()->events;
    const auto& pb = restored.getPerformance()->events;
    expect (pa.size() > 100 && same (Notes (pa.begin(), pa.end()), Notes (pb.begin(), pb.end()))
                && restored.getSoundFontManager().getCurrentKitName() == h.proc.getSoundFontManager().getCurrentKitName(),
            "saved state restores drummer, sections and kit (" + juce::String ((int) pa.size()) + " events)");
}

// Follow: hits on known 16ths in the sidechain end up in the follow map, and
// a section that follows plays its kick there.
void checkFollow()
{
    Host h;
    auto layout = h.proc.getBusesLayout();
    layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    expect (h.proc.setBusesLayout (layout) && h.proc.isSidechainOn(), "the sidechain input turns on");
    h.proc.prepareToPlay (kRate, kBlock);

    const juce::uint16 a = 0b0000'0100'0100'1001, b = 0b0100'1001'0000'0001;   // steps 0 3 6 10 | 0 8 11 14
    const double perStep = h.samplesPerPpq() / 4.0;
    juce::Random noise (7);
    h.input = [&] (juce::AudioBuffer<float>& buf, juce::int64 at)
    {
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            const auto step = (juce::int64) ((double) (at + i) / perStep);
            const double into = (double) (at + i) - (double) step * perStep;
            const auto steps = (step / 16) % 2 == 0 ? a : b;
            const float x = ((steps >> (step % 16)) & 1) != 0 && into < 1500.0
                                ? 0.5f * (noise.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-into / 400.0) : 0.0f;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                buf.setSample (ch, i, x);
        }
    };
    h.run ((int) (17.0 * h.samplesPerPpq() / kBlock));   // 4 bars and a beat from bar 1
    h.proc.pollFollow();

    auto arr = h.proc.getArrangement();
    const auto map = Arrangement::followMap (arr);
    const bool heard = map.size() >= 4 && map[0] == a && map[1] == b && map[2] == a && map[3] == b;
    juce::String got;
    for (int m : map)
        got << juce::String::toHexString (m) << " ";
    expect (heard, "follow hears the sidechain's hits bar by bar (" + got.trim() + ")");

    // kicks of the verse, by bar, as 16th steps
    auto kicks = [&] (float x)
    {
        auto verse = Arrangement::sections (arr)[0];
        verse.setProperty (Arrangement::id::follow, true, nullptr);
        for (auto [n, v] : { std::pair<const char*, float> { "x", x }, { "fills", 0.0f }, { "swing", 0.0f }, { "feel", 0.0f } })
            verse.setProperty (n, v, nullptr);
        h.proc.rebuildPerformance();
        std::array<int, 8> steps {};
        for (const auto& e : h.proc.getPerformance()->events)
            if (e.note == 36 && e.velocity > 0 && e.ppq < 32.0)
                steps[(size_t) (e.ppq / 4.0)] |= 1 << ((int) std::lround (e.ppq * 4.0) % 16);
        return steps;
    };
    const auto complex = kicks (1.0f);
    expect (complex[0] == a && complex[1] == b && complex[2] == a && complex[3] == b && complex[5] != 0,
            "a section that follows kicks on what was heard, its own kick where nothing was");
    const auto simple = kicks (0.0f);
    expect (simple[0] == (a & 0x5555) && simple[1] == (b & 0x5555), "simple follows only the 8ths");
}

// Drag to the DAW: the MIDI file of a section has exactly its notes, each
// with a note-off, at the host's tempo.
void checkMidiExport()
{
    Host h;
    h.proc.rebuildPerformance();
    const auto& perf = *h.proc.getPerformance();
    const double from = 8 * 4.0, to = 16 * 4.0;   // the chorus
    juce::MemoryOutputStream out;
    expect (Arrangement::toMidi (perf, from, to, 97.0).writeTo (out), "the MIDI file is written");

    juce::MidiFile file;
    juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
    file.readFrom (in);
    const auto* track = file.getNumTracks() == 1 ? file.getTrack (0) : nullptr;
    std::vector<std::pair<int, int>> got, want;   // (tick, note)
    bool paired = track != nullptr, tempo = false;
    if (track != nullptr)
        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& m = track->getEventPointer (i)->message;
            if (m.isNoteOn())
            {
                got.push_back ({ (int) m.getTimeStamp(), m.getNoteNumber() });
                paired = paired && track->getIndexOfMatchingKeyUp (i) >= 0 && m.getChannel() == 10;
            }
            tempo = tempo || (m.isTempoMetaEvent() && std::abs (m.getTempoSecondsPerQuarterNote() - 60.0 / 97.0) < 1.0e-4);
        }
    for (const auto& e : perf.events)
        if (e.velocity > 0 && e.ppq >= from && e.ppq < to)
            want.push_back ({ (int) std::llround ((e.ppq - from) * 960.0), e.note });
    std::sort (got.begin(), got.end());
    std::sort (want.begin(), want.end());
    expect (! want.empty() && got == want && paired && tempo && file.getTimeFormat() == 960,
            "dragged MIDI has the section's notes, note-offs and tempo (" + juce::String ((int) got.size()) + " notes)");
}

// One 4-bar section per preset, at the drummer's tempo and with its kit.
// (tick, note, velocity) of every note-on in a one-track MIDI file
std::vector<std::array<int, 3>> notesOf (const juce::MemoryBlock& midi)
{
    juce::MidiFile file;
    juce::MemoryInputStream in (midi, false);
    file.readFrom (in);
    std::vector<std::array<int, 3>> notes;
    if (const auto* track = file.getNumTracks() == 1 ? file.getTrack (0) : nullptr)
        for (const auto* e : *track)
            if (e->message.isNoteOn())
                notes.push_back ({ (int) e->message.getTimeStamp(), e->message.getNoteNumber(), e->message.getVelocity() });
    std::sort (notes.begin(), notes.end());
    return notes;
}

void checkLinked()
{
    namespace id = Arrangement::id;
    Host h;
    auto arrangement = h.proc.getArrangement();
    const auto all = Arrangement::sections (arrangement);
    auto verse = all[0], chorus = all[1];
    chorus.setProperty (id::clip, "new", nullptr);
    h.proc.rebuildPerformance();
    const auto& perf = *h.proc.getPerformance();
    expect (perf.linked.size() == 1 && perf.linked[0] == std::pair (32.0, 64.0) && perf.isLinked (32.0)
                && ! perf.isLinked (64.0) && ! perf.isLinked (31.99),
            "a linked section's bars are marked for its clip");

    const auto clips = SoundCraftLink::clipsOf (arrangement, perf);
    juce::MidiFile file;
    juce::MemoryInputStream in (clips.count (8) ? clips.at (8).midi : juce::MemoryBlock(), false);
    file.readFrom (in);
    bool tempo = false;
    for (const auto* e : file.getNumTracks() == 1 ? *file.getTrack (0) : juce::MidiMessageSequence())
        tempo = tempo || e->message.isTempoMetaEvent() || e->message.isTimeSignatureMetaEvent();
    expect (clips.size() == 1 && clips.at (8).bars == 8 && clips.at (8).written == "new" && ! tempo
                && ! notesOf (clips.at (8).midi).empty(),
            "the linked clip has the chorus's notes and no tempo, which would set the song's");

    Arrangement::setSpan (arrangement, chorus, 10, 18, nullptr);
    const bool stays = (int) chorus[id::start] == 8 && (int) chorus[id::length] == 8;
    const bool noDuplicate = ! Arrangement::duplicateSection (arrangement, verse, nullptr).isValid();
    const auto copy = Arrangement::duplicateSection (arrangement, chorus, nullptr);
    const auto added = Arrangement::addSection (arrangement, 30, nullptr);   // after the copy (16-24)
    expect (stays && noDuplicate && copy.isValid() && ! copy.hasProperty (id::clip) && added.isValid() && ! added.hasProperty (id::clip),
            "a linked section stays put, and copies of it are not linked");
}

// SoundCraft's control channel, from outside: the check's own view of the session.
struct SoundCraftClient
{
    juce::StreamingSocket socket;
    bool connect (int port) { return socket.connect ("127.0.0.1", port, 2000); }
    juce::var call (const juce::String& method, const juce::var& params = {})
    {
        return SoundCraftLink::request (socket, method, params, 10000)["result"];
    }
    juce::var execute (const juce::String& command, const juce::var& params)
    {
        return call ("engine.execute", SoundCraftLink::object ({ { "command", command }, { "params", params } }));
    }
    // track's clips by start sample: id, and the notes as (tick, note, velocity)
    std::map<juce::int64, std::pair<int, std::vector<std::array<int, 3>>>> clips (int track)
    {
        std::map<juce::int64, std::pair<int, std::vector<std::array<int, 3>>>> out;
        const auto session = call ("session.inspect");   // kept: getArray() points into it
        if (auto* tracks = session["tracks"].getArray())
            for (const auto& t : *tracks)
                if ((int) t["id"] == track)
                    if (auto* cs = t["clips"].getArray())
                        for (const auto& c : *cs)
                        {
                            std::vector<std::array<int, 3>> notes;
                            const auto listed = execute ("midi.notes", SoundCraftLink::object ({ { "clip", c["id"] } }));
                            if (auto* ns = listed["notes"].getArray())
                                for (const auto& n : *ns)
                                    notes.push_back ({ (int) n["start"], (int) n["pitch"], (int) n["velocity"] });
                            std::sort (notes.begin(), notes.end());
                            out[(juce::int64) c["start"]] = { (int) c["id"], notes };
                        }
        return out;
    }
};

// The newest `n` steps of SoundCraft's undo history (oldest first, 64 at most).
juce::String newestSteps (const juce::var& history, int n)
{
    juce::StringArray steps;
    for (int i = std::max (0, history.size() - n); i < history.size(); ++i)
        steps.add (history[i].toString());
    return steps.joinIntoString (", ");
}

int soundcraftCheck (int port)
{
    namespace id = Arrangement::id;
    SoundCraftClient sc;
    SoundCraftLink link (port);
    std::map<int, juce::String> written;
    std::set<int> gone;
    int writes = 0;
    link.onWritten = [&] (int bar, const juce::String& w) { written[bar] = w; ++writes; };
    link.onGone = [&] (int bar) { gone.insert (bar); };
    auto waitFor = [&] (auto done, int ms)
    {
        for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; ! done() && juce::Time::getMillisecondCounter() < end;)
        {
            juce::Thread::sleep (10);
            link.handleUpdateNowIfNeeded();
        }
        return done();
    };

    std::vector<SoundCraftLink::Track> tracks;
    expect (sc.connect (port) && waitFor ([&] { return ! (tracks = link.tracks()).empty(); }, 5000),
            "SoundCraft answers on port " + juce::String (port) + " and has a track playing The Drummer");
    if (tracks.empty())
        return 1;
    const int track = tracks[0].id;
    const auto session = sc.call ("session.inspect");
    const auto tempoBefore = juce::JSON::toString (session["tempo"], true);
    const double samplesPerBar = 4.0 * 60.0 / (double) session["tempo"][0]["bpm"] * (double) session["sample_rate"];
    auto startOf = [&] (int bar) { return (juce::int64) std::llround (bar * samplesPerBar); };
    sc.execute ("edit.clear", SoundCraftLink::object ({ { "tracks", juce::Array<juce::var> { track } },
                                                        { "start", "bars_beats:1|1|000" }, { "end", "bars_beats:33|1|000" } }));

    // the default song, both sections linked
    Host h;
    auto arrangement = h.proc.getArrangement();
    auto verse = Arrangement::sections (arrangement)[0];
    for (auto s : Arrangement::sections (arrangement))
        s.setProperty (id::clip, "new", nullptr);
    auto push = [&]
    {
        h.proc.rebuildPerformance();
        auto clips = SoundCraftLink::clipsOf (arrangement, *h.proc.getPerformance());
        link.setClips (track, clips);
        return clips;
    };
    auto same = [&] (const std::map<int, SoundCraftLink::Clip>& want, int bar)
    {
        const auto got = sc.clips (track);
        const auto it = got.find (startOf (bar));
        return it != got.end() && it->second.second == notesOf (want.at (bar).midi);
    };

    auto t0 = juce::Time::getMillisecondCounter();
    auto want = push();
    bool done = waitFor ([&] { return written.size() == 2; }, 10000) && same (want, 0) && same (want, 8);
    expect (done, "both sections are written as clips, note for note (" + juce::String (juce::Time::getMillisecondCounter() - t0) + " ms)");
    const int chorusClip = sc.clips (track)[startOf (8)].first;

    verse.setProperty ("x", 0.9f, nullptr);
    const auto before = written[0];
    t0 = juce::Time::getMillisecondCounter();
    want = push();
    done = waitFor ([&] { return written[0] != before; }, 10000) && same (want, 0) && sc.clips (track)[startOf (8)].first == chorusClip;
    expect (done, "an edit rewrites only its clip (" + juce::String (juce::Time::getMillisecondCounter() - t0) + " ms"
                + "; undo: " + newestSteps (sc.execute ("engine.history", {})["undo"], 4) + ")");

    const int writesBefore = writes;
    for (int i = 0; i < 10; ++i)   // a drag: a new X every 20 ms
    {
        verse.setProperty ("x", 0.1f + 0.08f * (float) i, nullptr);
        want = push();
        waitFor ([] { return false; }, 20);
    }
    const auto last = SoundCraftLink::hashOf (want.at (0).midi);
    done = waitFor ([&] { return written[0] == last; }, 10000) && same (want, 0) && writes - writesBefore < 10;
    expect (done, "a drag ends on its last notes, skipping the ones in between (" + juce::String (writes - writesBefore) + " writes for 10 moves)");
    expect (juce::JSON::toString (sc.call ("session.inspect")["tempo"], true) == tempoBefore, "the session keeps its tempo");

    // the chorus unlinked: its clip goes
    arrangement.getChild (1).removeProperty (id::clip, nullptr);   // sections are in order in the default song
    push();
    expect (waitFor ([&] { return sc.clips (track).count (startOf (8)) == 0; }, 5000), "unlinking removes the clip");

    // the verse's clip deleted in SoundCraft: the next edit finds it gone
    sc.execute ("edit.clear", SoundCraftLink::object ({ { "tracks", juce::Array<juce::var> { track } },
                                                        { "start", "bars_beats:1|1|000" }, { "end", "bars_beats:9|1|000" } }));
    verse.setProperty ("x", 0.5f, nullptr);
    push();
    expect (waitFor ([&] { return gone.count (0) > 0; }, 5000), "a clip deleted in SoundCraft unlinks its section");

    std::printf ("%s\n", failures == 0 ? "all checks passed" : "CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}

int renderDrummer (const juce::String& drummerId, const juce::File& wavFile)
{
    Host h;
    const auto* st = h.proc.getLibrary().find (drummerId);
    if (st == nullptr)
    {
        std::printf ("no drummer %s\n", drummerId.toRawUTF8());
        return 1;
    }
    h.proc.setDrummer (drummerId);
    auto arrangement = h.proc.getArrangement();
    arrangement.removeAllChildren (nullptr);
    for (int k = 0; k < st->presets.size(); ++k)
    {
        juce::ValueTree s (Arrangement::id::section);
        s.setProperty (Arrangement::id::name, st->presets[k]["name"], nullptr)
         .setProperty (Arrangement::id::start, k * 4, nullptr)
         .setProperty (Arrangement::id::length, 4, nullptr)
         .setProperty (Arrangement::id::seed, k + 1, nullptr);
        Arrangement::applyPreset (s, st->presets[k], false, false, nullptr);
        arrangement.appendChild (s, nullptr);
        std::printf ("  bar %2d  %s\n", k * 4 + 1, st->presets[k]["name"].toString().toRawUTF8());
    }
    h.proc.rebuildPerformance();
    if (std::getenv ("JD_DEBUG"))
        for (const auto& e : h.proc.getPerformance()->events)
            if (e.velocity > 0 && std::fmod (e.ppq, 16.0) < 4.0)
                std::printf ("    %6.3f  %2d  %3d\n", e.ppq, e.note, e.velocity);
    h.head.bpm = st->tempo;
    h.run ((int) ((h.proc.getPerformance()->lengthPpq + 4.0) * h.samplesPerPpq() / kBlock), true);
    wavFile.deleteFile();
    juce::WavAudioFormat wav;
    if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (new juce::FileOutputStream (wavFile), kRate, 2, 24, {}, 0)))
        w->writeFromAudioSampleBuffer (h.out, 0, h.out.getNumSamples());
    std::printf ("%s: %s, %d BPM, kit %s, peak %.1f dBFS\n", wavFile.getFileName().toRawUTF8(), st->name.toRawUTF8(), st->tempo,
                 h.proc.getSoundFontManager().getCurrentKitName().toRawUTF8(),
                 juce::Decibels::gainToDecibels (h.out.getMagnitude (0, h.out.getNumSamples()), -144.0f));
    return 0;
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String first = argc > 1 ? argv[1] : "";

    if (first == "--check")
    {
        checkSampleAccuracy();
        checkSeek();
        checkPan();
        checkPreviewLoop();
        checkKitSwap();
        checkEditor();
        checkEngine();
        checkFollow();
        checkMidiExport();
        checkLinked();
        std::printf ("%s\n", failures == 0 ? "all checks passed" : "CHECKS FAILED");
        return failures == 0 ? 0 : 1;
    }

    if (first == "--soundcraft-check" && argc > 2)
        return soundcraftCheck (juce::String (argv[2]).getIntValue());

    if (first == "--drummer" && argc > 3)
        return renderDrummer (argv[2], juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]));

    if (first == "--snapshot" && argc > 2)
    {
        snapshot (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        return 0;
    }

    Host h;
    h.head.bpm = argc > 2 ? std::atof (argv[2]) : 120.0;
    const double seconds = argc > 1 ? std::atof (argv[1]) : 4.0;
    h.run ((int) (seconds * kRate / kBlock), true);
    const int n = h.out.getNumSamples();
    std::printf ("peak %.1f dBFS  rms %.1f dBFS\n",
                 juce::Decibels::gainToDecibels (h.out.getMagnitude (0, n), -144.0f),
                 juce::Decibels::gainToDecibels (h.out.getRMSLevel (0, 0, n), -144.0f));
    if (argc > 3)
    {
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]);
        f.deleteFile();
        juce::WavAudioFormat wav;
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (new juce::FileOutputStream (f), kRate, 2, 24, {}, 0)))
            w->writeFromAudioSampleBuffer (h.out, 0, n);
    }
    return 0;
}

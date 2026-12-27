// Offline host for jdrummer.
//   jdrummer_render --check                  run the self-checks (exit 1 on failure)
//   jdrummer_render --snapshot ui.png        save a PNG of the editor
//   jdrummer_render --midi in.mid out.wav [kit]  play a MIDI file with the kit
//   jdrummer_render [seconds] [bpm] [out.wav] render the current performance with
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

int failures = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    failures += ok ? 0 : 1;
}

void checkSampleAccuracy()
{
    Host h;
    const auto groove = makeTestGroove();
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
    expect (matched > 30, "groove plays through MIDI out (" + juce::String (matched) + " note-ons)");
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
    // The first block from bar 1 holds only what sits in [0, blockPpq): kick, hat, crash.
    expect (h.noteOns() <= 3, "seek back plays only the events of the new position (" + juce::String (h.noteOns()) + ")");
    expect (before > 0, "events before the seek");
}

void checkPan()
{
    Host h;
    auto& kit = h.proc.getSoundFontManager();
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
    auto image = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    png.deleteFile();
    juce::FileOutputStream out (png);
    juce::PNGImageFormat().writeImageToStream (image, out);
    std::printf ("wrote %s (%dx%d)\n", png.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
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
        std::printf ("%s\n", failures == 0 ? "all checks passed" : "CHECKS FAILED");
        return failures == 0 ? 0 : 1;
    }

    if (first == "--midi" && argc > 3)   // plays a MIDI file with the kit, writes a WAV
    {
        juce::MidiFile file;
        juce::FileInputStream in (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        if (! in.openedOk() || ! file.readFrom (in))
            return 1;
        const double ppqTicks = file.getTimeFormat();
        auto perf = std::make_shared<Performance>();
        double bpm = 120.0;
        for (int t = 0; t < file.getNumTracks(); ++t)
            for (const auto* e : *file.getTrack (t))
            {
                const auto& m = e->message;
                if (m.isTempoMetaEvent())
                    bpm = 60.0 / m.getTempoSecondsPerQuarterNote();
                else if (m.isNoteOnOrOff())
                    perf->events.push_back ({ m.getTimeStamp() / ppqTicks, (juce::uint8) m.getNoteNumber(),
                                              (juce::uint8) (m.isNoteOn() ? m.getVelocity() : 0) });
            }
        perf->sort();
        perf->lengthPpq = perf->events.empty() ? 0.0 : perf->events.back().ppq + 2.0;
        Host h;
        h.head.bpm = bpm;
        if (argc > 4)
            h.proc.getSoundFontManager().loadKit (argv[4]);
        h.proc.setPerformance (perf);
        h.run ((int) (perf->lengthPpq * h.samplesPerPpq() / kBlock) + 1, true);
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]);
        f.deleteFile();
        juce::WavAudioFormat wav;
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (new juce::FileOutputStream (f), kRate, 2, 24, {}, 0)))
            w->writeFromAudioSampleBuffer (h.out, 0, h.out.getNumSamples());
        std::printf ("%s: %.0f BPM, peak %.1f dBFS\n", argv[3], bpm,
                     juce::Decibels::gainToDecibels (h.out.getMagnitude (0, h.out.getNumSamples()), -144.0f));
        return 0;
    }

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

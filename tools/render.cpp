// Offline host for jdrummer: instantiates the processor, drives a fake
// transport, feeds optional MIDI and reports the output level.
// Usage: jdrummer_render [seconds=4] [bpm=120] [out.wav] [--midi]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

struct FakePlayHead : juce::AudioPlayHead
{
    double bpm = 120, ppq = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        return p;
    }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const double seconds = argc > 1 ? std::atof (argv[1]) : 4.0;
    const double bpm = argc > 2 ? std::atof (argv[2]) : 120.0;
    const juce::String outPath = argc > 3 ? argv[3] : "";
    const bool sendMidi = argc > 4 && juce::String (argv[4]) == "--midi";
    const double sr = 48000; const int block = 512;

    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());
    FakePlayHead head; head.bpm = bpm;
    proc->setPlayHead (&head);
    proc->setRateAndBufferSizeDetails (sr, block);
    proc->prepareToPlay (sr, block);

    const int total = (int) (seconds * sr);
    juce::AudioBuffer<float> out (2, total); out.clear();
    juce::AudioBuffer<float> buf (proc->getTotalNumOutputChannels(), block);
    const double samplesPerBeat = sr * 60.0 / bpm;

    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        head.ppq = pos / samplesPerBeat;
        juce::MidiBuffer midi;
        if (sendMidi)   // kick on 1/3, snare on 2/4, at their exact sample
            for (int i = 0; i < n; ++i)
                if (std::fmod (pos + i, samplesPerBeat) < 1.0)
                {
                    const int beat = (int) std::llround ((pos + i) / samplesPerBeat);
                    midi.addEvent (juce::MidiMessage::noteOn (10, beat % 2 ? 38 : 36, (juce::uint8) 110), i);
                }
        buf.clear();
        proc->processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, pos, buf, ch, 0, n);
    }
    proc->releaseResources();

    const float peak = out.getMagnitude (0, total);
    std::printf ("peak %.1f dBFS  rms %.1f dBFS\n",
                 juce::Decibels::gainToDecibels (peak, -144.0f),
                 juce::Decibels::gainToDecibels (out.getRMSLevel (0, 0, total), -144.0f));

    if (outPath.isNotEmpty())
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (outPath));
        f.deleteFile();
        juce::WavAudioFormat wav;
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (
                new juce::FileOutputStream (f), sr, 2, 24, {}, 0)))
            w->writeFromAudioSampleBuffer (out, 0, total);
    }
    return peak > 0 ? 0 : 1;
}

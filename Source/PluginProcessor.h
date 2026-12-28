#pragma once

#include "JuceHeader.h"
#include "SoundFontManager.h"
#include "Arrangement.h"
#include "Follow.h"
#include "SoundCraftLink.h"
#include <array>
#include <atomic>

class JdrummerAudioProcessor : public juce::AudioProcessor,
                               private juce::ValueTree::Listener,
                               private juce::AsyncUpdater,
                               private juce::Timer
{
public:
    JdrummerAudioProcessor();
    ~JdrummerAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    SoundFontManager& getSoundFontManager() { return soundFontManager; }

    // The drummer's part (message thread). Edits re-render it asynchronously;
    // rebuildPerformance() does it now.
    const DrummerLibrary& getLibrary() const { return *library; }
    juce::ValueTree getArrangement() { return arrangement; }
    juce::UndoManager& getUndoManager() { return undoManager; }
    void setDrummer (const juce::String& id);   // also loads the drummer's kit
    void rebuildPerformance();

    // Message thread: replaces what the drummer plays.
    void setPerformance (std::shared_ptr<const Performance> p) { performance = p; exchange.publish (std::move (p)); }
    std::shared_ptr<const Performance> getPerformance() const { return performance; }

    // Preview transport, used when the host is stopped (and in the standalone).
    void setPreviewPlaying (bool shouldPlay) { previewPlaying = shouldPlay; }
    bool isPreviewPlaying() const { return previewPlaying; }
    void setPreviewTempo (double bpm) { previewTempo = juce::jlimit (30.0, 300.0, bpm); }
    double getPreviewTempo() const { return previewTempo; }
    void setPreviewLoop (double startPpq, double endPpq) { loopStart = startPpq; loopEnd = endPpq; }

    // What is playing now, for the UI.
    bool isPlaying() const { return playing; }
    double getPlayPositionPpq() const { return playPositionPpq; }
    double getTempo() const { return currentTempo; }

    // Pads in the UI: queued and played at the start of the next block.
    void triggerNote (int note, float velocity);
    void releaseNote (int note) { triggerNote (note, 0.0f); }
    // Calls fn(note) for every note heard since the last call (UI thread).
    template <typename Fn> void forEachTriggeredNote (Fn&& fn)
    {
        for (int word = 0; word < 2; ++word)
        {
            const auto bits = triggered[(size_t) word].exchange (0);
            for (int b = 0; b < 64; ++b)
                if ((bits >> b) & 1)
                    fn (word * 64 + b);
        }
    }

    std::function<void()> onKitLoaded;   // after setStateInformation loaded a kit

    // Follow: the sidechain input is on, and the bars heard so far go into
    // the arrangement's follow map (a timer calls this; tests call it directly).
    bool isSidechainOn() const { auto* bus = getBus (true, 0); return bus != nullptr && bus->isEnabled(); }
    void pollFollow();
    juce::VST3ClientExtensions* getVST3ClientExtensions() override;

    // Clips in SoundCraft that play linked sections (see Arrangement.h).
    SoundCraftLink& getSoundCraftLink() { return link; }

    // Editor size relative to its base size, kept with the project.
    void setUiScale (float s) { uiScale = s; }
    float getUiScale() const { return uiScale; }

private:
    struct BlockEvent { int offset; juce::uint8 note, velocity; bool toMidiOut; };

    void collectGenerated (double fromPpq, double toPpq, double samplesPerPpq, int sampleBase, bool skipLinked = false);
    void handleAsyncUpdate() override { rebuildPerformance(); }
    void timerCallback() override { pollFollow(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { triggerAsyncUpdate(); }
    void addBlockEvent (BlockEvent e);

    SoundFontManager soundFontManager;
    FollowListener follow;
    juce::SharedResourcePointer<DrummerLibrary> library;
    juce::UndoManager undoManager;
    juce::ValueTree arrangement;
    std::shared_ptr<const Performance> performance;   // message thread's copy of the live one
    PerformanceExchange exchange;
    std::shared_ptr<const Performance> audioPerformance;

    // Audio-thread scratch, sized in prepareToPlay
    std::array<BlockEvent, 1024> blockEvents;
    int numBlockEvents = 0;
    juce::MidiBuffer midiOut;
    double sampleRate = 44100.0;
    double expectedPpq = -1.0;   // where the previous block ended, -1 = not playing
    double previewPpq = 0.0;
    bool wasRunning = false;

    std::atomic<bool> previewPlaying { false }, playing { false };
    std::atomic<double> previewTempo { 120.0 }, currentTempo { 120.0 }, playPositionPpq { 0.0 };
    std::atomic<double> loopStart { 0.0 }, loopEnd { 0.0 };

    // Pad triggers: single producer (message thread), single consumer (audio thread).
    struct PadEvent { juce::uint8 note, velocity; };
    juce::AbstractFifo padFifo { 64 };
    std::array<PadEvent, 64> padEvents;

    std::array<std::atomic<juce::uint64>, 2> triggered {};
    std::atomic<float> uiScale { 1.0f };

    SoundCraftLink link;   // last: its worker stops before anything it reports to goes

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JdrummerAudioProcessor)
};

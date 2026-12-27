#pragma once

#include "JuceHeader.h"
#include "PluginProcessor.h"
#include "Components/DrumPadGrid.h"
#include "Components/PadControls.h"

// Phase 1: kit view only (pads + per-piece mixer) and a preview transport.
// The Drummer view (sections + editor) arrives in phase 4.
class JdrummerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit JdrummerAudioProcessorEditor (JdrummerAudioProcessor&);
    ~JdrummerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void populateKits();
    void populatePresets();
    void showSelectedPiece();

    JdrummerAudioProcessor& processor;
    SoundFontManager& kit;

    juce::Label titleLabel, positionLabel;
    juce::TextButton playButton { "Play" };
    juce::Slider tempoSlider;
    juce::ComboBox kitBox, presetBox;
    DrumPadGrid pads;
    PadControls padControls;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JdrummerAudioProcessorEditor)
};

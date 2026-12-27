#pragma once

#include "JuceHeader.h"
#include "PluginProcessor.h"
#include "Components/DrumPadGrid.h"
#include "Components/PadControls.h"

// Kit view (pads + per-piece mixer), a preview transport and a drummer menu.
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
    void populateDrummers();
    void populatePresets();
    void showSelectedPiece();

    JdrummerAudioProcessor& processor;
    SoundFontManager& kit;

    juce::Label titleLabel, positionLabel;
    juce::TextButton playButton { "Play" };
    juce::Slider tempoSlider;
    juce::ComboBox drummerBox, kitBox, presetBox;
    DrumPadGrid pads;
    PadControls padControls;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JdrummerAudioProcessorEditor)
};

#pragma once

#include "../JuceHeader.h"

// Mixer strip for the kit piece of the selected pad: volume (dB), pan, mute, solo.
class PadControls : public juce::Component
{
public:
    PadControls();

    void paint (juce::Graphics& g) override;
    void resized() override;

    void setPiece (const juce::String& name, float volumeDb, float pan, bool muted, bool soloed);

    std::function<void (float volumeDb)> onVolumeChanged;
    std::function<void (float pan)> onPanChanged;
    std::function<void (bool)> onMuteChanged;
    std::function<void (bool)> onSoloChanged;

private:
    juce::Label titleLabel, volumeLabel, panLabel;
    juce::Slider volumeSlider, panSlider;
    juce::TextButton muteButton { "M" }, soloButton { "S" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadControls)
};

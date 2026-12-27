#include "PadControls.h"

PadControls::PadControls()
{
    titleLabel.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xFFE8C547));
    addAndMakeVisible (titleLabel);

    for (auto* l : { &volumeLabel, &panLabel })
    {
        l->setFont (juce::Font (juce::FontOptions (13.0f)));
        l->setColour (juce::Label::textColourId, juce::Colour (0xFFCCCCCC));
        addAndMakeVisible (l);
    }
    volumeLabel.setText ("Volume", juce::dontSendNotification);
    panLabel.setText ("Pan", juce::dontSendNotification);

    volumeSlider.setRange (-48.0, 6.0, 0.1);
    volumeSlider.setSkewFactorFromMidPoint (-12.0);
    volumeSlider.setTextValueSuffix (" dB");
    volumeSlider.setDoubleClickReturnValue (true, 0.0);
    volumeSlider.onValueChange = [this] { if (onVolumeChanged) onVolumeChanged ((float) volumeSlider.getValue()); };

    panSlider.setRange (-1.0, 1.0, 0.01);
    panSlider.setDoubleClickReturnValue (true, 0.0);
    panSlider.onValueChange = [this] { if (onPanChanged) onPanChanged ((float) panSlider.getValue()); };

    for (auto* s : { &volumeSlider, &panSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        s->setColour (juce::Slider::trackColourId, juce::Colour (0xFFE8C547));
        addAndMakeVisible (s);
    }

    muteButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xFFCC3333));
    soloButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xFFE8C547));
    soloButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    for (auto* b : { &muteButton, &soloButton })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (b);
    }
    muteButton.onClick = [this] { if (onMuteChanged) onMuteChanged (muteButton.getToggleState()); };
    soloButton.onClick = [this] { if (onSoloChanged) onSoloChanged (soloButton.getToggleState()); };
}

void PadControls::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xFF222226));
    g.setColour (juce::Colour (0xFF3A3A40));
    g.drawRect (getLocalBounds(), 1);
}

void PadControls::resized()
{
    auto b = getLocalBounds().reduced (12);
    auto top = b.removeFromTop (26);
    soloButton.setBounds (top.removeFromRight (32));
    top.removeFromRight (6);
    muteButton.setBounds (top.removeFromRight (32));
    titleLabel.setBounds (top);
    b.removeFromTop (8);
    auto row = b.removeFromTop (26);
    volumeLabel.setBounds (row.removeFromLeft (60));
    volumeSlider.setBounds (row);
    b.removeFromTop (6);
    row = b.removeFromTop (26);
    panLabel.setBounds (row.removeFromLeft (60));
    panSlider.setBounds (row);
}

void PadControls::setPiece (const juce::String& name, float volumeDb, float pan, bool muted, bool soloed)
{
    titleLabel.setText (name, juce::dontSendNotification);
    volumeSlider.setValue (volumeDb, juce::dontSendNotification);
    panSlider.setValue (pan, juce::dontSendNotification);
    muteButton.setToggleState (muted, juce::dontSendNotification);
    soloButton.setToggleState (soloed, juce::dontSendNotification);
}

#include "PluginEditor.h"

JdrummerAudioProcessorEditor::JdrummerAudioProcessorEditor (JdrummerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), kit (p.getSoundFontManager())
{
    titleLabel.setText ("jdrummer", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (24.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xFFE8C547));
    addAndMakeVisible (titleLabel);

    playButton.setClickingTogglesState (true);
    playButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xFFE8C547));
    playButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    playButton.onClick = [this] { processor.setPreviewPlaying (playButton.getToggleState()); };
    addAndMakeVisible (playButton);

    tempoSlider.setSliderStyle (juce::Slider::IncDecButtons);
    tempoSlider.setRange (30.0, 300.0, 1.0);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.setValue (processor.getPreviewTempo(), juce::dontSendNotification);
    tempoSlider.setTooltip ("Preview tempo (the host tempo wins when it provides one)");
    tempoSlider.onValueChange = [this] { processor.setPreviewTempo (tempoSlider.getValue()); };
    addAndMakeVisible (tempoSlider);

    positionLabel.setFont (juce::Font (juce::FontOptions (16.0f)));
    positionLabel.setColour (juce::Label::textColourId, juce::Colour (0xFFCCCCCC));
    addAndMakeVisible (positionLabel);

    drummerBox.setTextWhenNothingSelected ("Drummer");
    drummerBox.onChange = [this]
    {
        const auto& drummers = processor.getLibrary().drummers();
        const int i = drummerBox.getSelectedId() - 1;
        if (i < 0 || i >= (int) drummers.size())
            return;
        processor.setDrummer (drummers[(size_t) i].id);
        populateKits();
        tempoSlider.setValue (processor.getPreviewTempo(), juce::dontSendNotification);
    };
    addAndMakeVisible (drummerBox);
    populateDrummers();

    kitBox.onChange = [this]
    {
        if (kitBox.getText().isNotEmpty() && kitBox.getText() != kit.getCurrentKitName())
        {
            kit.loadKit (kitBox.getText());
            populatePresets();
        }
    };
    presetBox.onChange = [this] { kit.setPreset (presetBox.getSelectedItemIndex()); };
    addAndMakeVisible (kitBox);
    addChildComponent (presetBox);
    populateKits();

    pads.onPadPressed = [this] (int note, float velocity) { processor.triggerNote (note, velocity); };
    pads.onPadReleased = [this] (int note) { processor.releaseNote (note); };
    pads.onPadSelected = [this] (int) { showSelectedPiece(); };
    addAndMakeVisible (pads);

    auto group = [this] { return SoundFontManager::groupForNote (pads.getSelectedNote()); };
    padControls.onVolumeChanged = [this, group] (float db) { kit.setGroupGain (group(), juce::Decibels::decibelsToGain (db, -48.0f)); };
    padControls.onPanChanged = [this, group] (float pan) { kit.setGroupPan (group(), pan); };
    padControls.onMuteChanged = [this, group] (bool m) { kit.setGroupMute (group(), m); };
    padControls.onSoloChanged = [this, group] (bool s) { kit.setGroupSolo (group(), s); };
    addAndMakeVisible (padControls);
    showSelectedPiece();

    juce::Component::SafePointer<JdrummerAudioProcessorEditor> safe (this);
    processor.onKitLoaded = [safe]
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr)
            {
                safe->populateKits();
                safe->populateDrummers();
                safe->showSelectedPiece();
            }
        });
    };

    setSize (950, 600);
    startTimerHz (30);
}

JdrummerAudioProcessorEditor::~JdrummerAudioProcessorEditor()
{
    processor.onKitLoaded = nullptr;
}

void JdrummerAudioProcessorEditor::populateKits()
{
    kitBox.clear (juce::dontSendNotification);
    const auto kits = kit.getAvailableKits();
    for (int i = 0; i < kits.size(); ++i)
        kitBox.addItem (kits[i], i + 1);
    kitBox.setSelectedItemIndex (std::max (0, kits.indexOf (kit.getCurrentKitName())), juce::dontSendNotification);
    populatePresets();
}

void JdrummerAudioProcessorEditor::populateDrummers()
{
    drummerBox.clear (juce::dontSendNotification);
    const auto& drummers = processor.getLibrary().drummers();
    const juce::String current = processor.getArrangement()[Arrangement::id::drummer];
    juce::String genre;
    for (int i = 0; i < (int) drummers.size(); ++i)
    {
        if (drummers[(size_t) i].genre != genre)
            drummerBox.addSectionHeading (genre = drummers[(size_t) i].genre);
        drummerBox.addItem (drummers[(size_t) i].name, i + 1);
        if (drummers[(size_t) i].id == current)
            drummerBox.setSelectedId (i + 1, juce::dontSendNotification);
    }
}

void JdrummerAudioProcessorEditor::populatePresets()
{
    presetBox.clear (juce::dontSendNotification);
    const auto presets = kit.getAvailablePresets();
    for (const auto& preset : presets)
        presetBox.addItem (preset.name, preset.index + 1);
    presetBox.setSelectedItemIndex (kit.getCurrentPresetIndex(), juce::dontSendNotification);
    presetBox.setVisible (presets.size() > 1);
    resized();
}

void JdrummerAudioProcessorEditor::showSelectedPiece()
{
    const int g = SoundFontManager::groupForNote (pads.getSelectedNote());
    padControls.setPiece (SoundFontManager::groupName (g),
                          juce::Decibels::gainToDecibels (kit.getGroupGain (g), -48.0f),
                          kit.getGroupPan (g), kit.getGroupMute (g), kit.getGroupSolo (g));
}

void JdrummerAudioProcessorEditor::timerCallback()
{
    processor.forEachTriggeredNote ([this] (int note) { pads.triggerPadVisual (note); });

    const double ppq = processor.getPlayPositionPpq();
    positionLabel.setText (processor.isPlaying()
                               ? juce::String ((int) (ppq / 4.0) + 1) + "." + juce::String ((int) std::fmod (ppq, 4.0) + 1)
                               : juce::String ("-.-"),
                           juce::dontSendNotification);
    if (playButton.getToggleState() != processor.isPreviewPlaying())
        playButton.setToggleState (processor.isPreviewPlaying(), juce::dontSendNotification);
}

void JdrummerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xFF1B1B1E));
    g.setColour (juce::Colour (0xFF2E2E33));
    g.fillRect (0, 0, getWidth(), 56);
}

void JdrummerAudioProcessorEditor::resized()
{
    auto b = getLocalBounds();
    auto header = b.removeFromTop (56).reduced (14, 12);
    titleLabel.setBounds (header.removeFromLeft (115));
    playButton.setBounds (header.removeFromLeft (70));
    header.removeFromLeft (10);
    tempoSlider.setBounds (header.removeFromLeft (130));
    header.removeFromLeft (10);
    positionLabel.setBounds (header.removeFromLeft (70));
    if (presetBox.isVisible())
    {
        presetBox.setBounds (header.removeFromRight (150));
        header.removeFromRight (8);
    }
    kitBox.setBounds (header.removeFromRight (170));
    header.removeFromRight (8);
    drummerBox.setBounds (header.removeFromRight (150));

    padControls.setBounds (b.removeFromBottom (130).reduced (14, 8));
    pads.setBounds (b.reduced (4));
}

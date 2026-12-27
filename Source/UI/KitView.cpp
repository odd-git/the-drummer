#include "KitView.h"

KitView::KitView (JdrummerAudioProcessor& p) : processor (p), kit (p.getSoundFontManager())
{
    selector.onKitSelected = [this] (const juce::String& name)
    {
        if (name != kit.getCurrentKitName())
            kit.loadKit (name);
        refreshKit();
    };
    selector.onPresetSelected = [this] (int index) { kit.setPreset (index); };
    addAndMakeVisible (selector);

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

    refreshKit();
}

void KitView::refreshKit()
{
    selector.setAvailableKits (kit.getAvailableKits());
    selector.selectKit (kit.getCurrentKitName());
    juce::StringArray presets;
    for (const auto& preset : kit.getAvailablePresets())
        presets.add (preset.name);
    selector.setAvailablePresets (presets);
    selector.selectPreset (kit.getCurrentPresetIndex());
    showSelectedPiece();
}

void KitView::showSelectedPiece()
{
    const int g = SoundFontManager::groupForNote (pads.getSelectedNote());
    padControls.setPiece (SoundFontManager::groupName (g),
                          juce::Decibels::gainToDecibels (kit.getGroupGain (g), -48.0f),
                          kit.getGroupPan (g), kit.getGroupMute (g), kit.getGroupSolo (g));
}

void KitView::resized()
{
    auto b = getLocalBounds().reduced (10);
    selector.setBounds (b.removeFromLeft (230).withHeight (170));
    b.removeFromLeft (10);
    padControls.setBounds (b.removeFromBottom (120));
    b.removeFromBottom (8);
    pads.setBounds (b);
}

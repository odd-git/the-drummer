#pragma once

#include "PluginProcessor.h"
#include "Components/DrumPadGrid.h"
#include "Components/KitSelector.h"
#include "Components/PadControls.h"

// The kit: choose and search kits, play the pads, mix each piece.
class KitView : public juce::Component
{
public:
    explicit KitView (JdrummerAudioProcessor&);

    void refreshKit();                                   // after the kit changed elsewhere
    void showHit (int note) { pads.triggerPadVisual (note); }

    void resized() override;

private:
    void showSelectedPiece();

    JdrummerAudioProcessor& processor;
    SoundFontManager& kit;
    KitSelector selector;
    DrumPadGrid pads;
    PadControls padControls;
};

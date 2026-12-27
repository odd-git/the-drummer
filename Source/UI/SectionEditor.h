#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

// Everything a section asks of the drummer: presets, the XY pad, the kit
// pieces with their pattern variations, fills, swing and the details.
// Shows the first selected section; a change applies to every selected one.
class SectionEditor : public juce::Component,
                      private juce::ValueTree::Listener
{
public:
    explicit SectionEditor (JdrummerAudioProcessor&);
    ~SectionEditor() override;

    void setSections (const juce::Array<juce::ValueTree>&);
    void refresh();   // controls from the first section (also after a drummer change)
    void updateFollowStatus();   // timer: the sidechain can be turned on in the host at any time

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { refresh(); }

    void begin() { processor.getUndoManager().beginNewTransaction(); }
    void set (const juce::Identifier&, const juce::var&);   // on every selected section
    void knob (juce::Slider&, double min, double max, const juce::Identifier&, const juce::String& tooltip);
    const DrummerStyle* style() const;

    JdrummerAudioProcessor& processor;
    juce::ValueTree arrangement;
    juce::Array<juce::ValueTree> sections;

    juce::OwnedArray<juce::TextButton> presets;
    XYPad pad;
    juce::TextButton tambourine, shaker, clap, hihat, ride, toms, kickSnare, half, twice;
    StepSlider percVar, timeVar, ksVar;
    juce::Slider fills, swing, feel, ghost, hatOpen;
    LockButton fillsLock, swingLock;
    juce::TextButton swing8, swing16, hatAuto, refreshButton { "Refresh" }, followButton;
    juce::Label followStatus;

    std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels;   // headings (upper case) and knob names
};

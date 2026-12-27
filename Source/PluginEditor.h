#pragma once

#include "PluginProcessor.h"
#include "UI/Widgets.h"
#include "UI/SectionLane.h"
#include "UI/SectionEditor.h"
#include "UI/Library.h"
#include "UI/KitView.h"

// Two views: Drummer (the sections and the selected section's editor, with
// the library on the side) and Kit (kits, pads, mixer). The whole window
// scales with its size.
class JdrummerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer,
                                      private juce::ValueTree::Listener
{
public:
    explicit JdrummerAudioProcessorEditor (JdrummerAudioProcessor&);
    ~JdrummerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr int baseWidth = 1200, baseHeight = 560;   // wide and low, like a DAW's bottom panel

private:
    struct Header : juce::Component
    {
        explicit Header (JdrummerAudioProcessorEditor& e) : editor (e) {}
        void paint (juce::Graphics&) override;
        JdrummerAudioProcessorEditor& editor;
    };

    void timerCallback() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { updateLoop(); }
    void layout();
    void showView (bool kit);
    void updateLoop();   // the preview plays the selected sections

    JdrummerAudioProcessor& processor;
    DrummerLook look;
    juce::TooltipWindow tooltips { this, 700 };
    juce::Component content;   // laid out at the base size, scaled to the window

    Header header { *this };
    juce::Rectangle<int> drummerInfo;
    juce::TextButton libraryButton, drummerViewButton, kitViewButton, undoButton { "Undo" }, redoButton { "Redo" },
                     playButton;
    juce::Slider tempoSlider;
    juce::Label positionLabel;

    Library library;
    SectionLane lane;
    SectionEditor sectionEditor;
    KitView kitView;
    bool kitShown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JdrummerAudioProcessorEditor)
};

#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

// The drummer's sections along the song: a ruler, the sections with a small
// picture of what they play and where their fills fall, the playhead.
// Click selects (shift adds), edges resize by whole bars, the body moves,
// a double click in a gap adds a section, right click opens a menu.
// Dragging a section out of the window drops the selected sections into the
// DAW as a MIDI clip.
class SectionLane : public juce::Component,
                    public juce::SettableTooltipClient,
                    private juce::ValueTree::Listener
{
public:
    explicit SectionLane (JdrummerAudioProcessor&);
    ~SectionLane() override;

    std::function<void()> onSelectionChanged;
    const juce::Array<juce::ValueTree>& getSelection() const { return selection; }
    void deleteSelected();
    void update();   // timer: playhead and the latest performance

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    enum class Drag { none, move, left, right };

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { pruneSelection(); repaint(); }   // a restored project selects its first section
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { pruneSelection(); repaint(); }

    int totalBars() const;
    float barX (double bar) const;
    double barAt (float x) const;
    juce::Rectangle<float> sectionBounds (const juce::ValueTree&) const;
    juce::ValueTree sectionAt (juce::Point<float>) const;
    Drag dragKind (const juce::ValueTree&, float x) const;
    void select (const juce::ValueTree&, bool add);
    void pruneSelection();
    void showMenu (const juce::ValueTree& section, int bar);
    void dragOut();
    void startRename (const juce::ValueTree&);
    void paintSection (juce::Graphics&, const juce::ValueTree&);

    JdrummerAudioProcessor& processor;
    juce::ValueTree arrangement;
    juce::UndoManager& undo;
    juce::Array<juce::ValueTree> selection;
    juce::TextButton addButton { "+" };
    juce::TextEditor renameBox;
    juce::ValueTree renaming;

    Drag drag = Drag::none;
    juce::ValueTree dragged;
    int dragStart = 0, dragLength = 0;

    std::shared_ptr<const Performance> shownPerformance;
    bool shownPlaying = false;
    double shownPpq = 0.0;

    static constexpr int rulerHeight = 20;
};

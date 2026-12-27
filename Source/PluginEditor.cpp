#include "PluginEditor.h"

namespace id = Arrangement::id;

JdrummerAudioProcessorEditor::JdrummerAudioProcessorEditor (JdrummerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), library (p.getLibrary()), lane (p), sectionEditor (p), kitView (p)
{
    const float scale = juce::jlimit (0.6f, 1.6f, processor.getUiScale());   // read before the size limits move it
    setLookAndFeel (&look);
    content.setSize (baseWidth, baseHeight);
    addAndMakeVisible (content);
    content.addAndMakeVisible (header);

    makePill (libraryButton, "Library", "Choose the drummer");
    libraryButton.setToggleState (true, juce::dontSendNotification);
    libraryButton.onClick = [this] { layout(); };

    makePill (drummerViewButton, "Drummer");
    makePill (kitViewButton, "Kit");
    drummerViewButton.setClickingTogglesState (false);
    kitViewButton.setClickingTogglesState (false);
    drummerViewButton.onClick = [this] { showView (false); };
    kitViewButton.onClick = [this] { showView (true); };

    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };

    makePill (playButton, "Play", "Play the selected sections in a loop (when the host is stopped)");
    playButton.onClick = [this] { processor.setPreviewPlaying (playButton.getToggleState()); };

    tempoSlider.setSliderStyle (juce::Slider::IncDecButtons);
    tempoSlider.setRange (30.0, 300.0, 1.0);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 64, 28);
    tempoSlider.setValue (processor.getPreviewTempo(), juce::dontSendNotification);
    tempoSlider.setTooltip ("Tempo of the preview; the host's tempo wins when it plays");
    tempoSlider.onValueChange = [this] { processor.setPreviewTempo (tempoSlider.getValue()); };

    positionLabel.setFont (Theme::font (15.0f, true));
    positionLabel.setJustificationType (juce::Justification::centred);

    for (juce::Component* c : { (juce::Component*) &libraryButton, (juce::Component*) &undoButton, (juce::Component*) &redoButton,
                                (juce::Component*) &drummerViewButton, (juce::Component*) &kitViewButton, (juce::Component*) &playButton,
                                (juce::Component*) &tempoSlider, (juce::Component*) &positionLabel })
        content.addAndMakeVisible (c);

    library.onChoose = [this] (const juce::String& drummerId)
    {
        processor.getUndoManager().beginNewTransaction();
        processor.setDrummer (drummerId);
        kitView.refreshKit();
        tempoSlider.setValue (processor.getPreviewTempo(), juce::dontSendNotification);
    };
    library.setCurrent (processor.getArrangement()[id::drummer]);
    content.addAndMakeVisible (library);

    lane.onSelectionChanged = [this]
    {
        sectionEditor.setSections (lane.getSelection());
        updateLoop();
    };
    content.addAndMakeVisible (lane);
    content.addAndMakeVisible (sectionEditor);
    content.addChildComponent (kitView);
    sectionEditor.setSections (lane.getSelection());
    updateLoop();
    showView (false);

    processor.getArrangement().addListener (this);
    juce::Component::SafePointer<JdrummerAudioProcessorEditor> safe (this);
    processor.onKitLoaded = [safe]   // the host restored a project
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr)
                return;
            safe->kitView.refreshKit();
            safe->library.setCurrent (safe->processor.getArrangement()[id::drummer]);
            safe->header.repaint();
        });
    };

    setResizable (true, true);
    setResizeLimits (baseWidth * 6 / 10, baseHeight * 6 / 10, baseWidth * 16 / 10, baseHeight * 16 / 10);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setSize (juce::roundToInt (baseWidth * scale), juce::roundToInt (baseHeight * scale));
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

JdrummerAudioProcessorEditor::~JdrummerAudioProcessorEditor()
{
    processor.getArrangement().removeListener (this);
    processor.onKitLoaded = nullptr;
    setLookAndFeel (nullptr);
}

void JdrummerAudioProcessorEditor::showView (bool kit)
{
    kitShown = kit;
    drummerViewButton.setToggleState (! kit, juce::dontSendNotification);
    kitViewButton.setToggleState (kit, juce::dontSendNotification);
    layout();
}

void JdrummerAudioProcessorEditor::updateLoop()
{
    int start = std::numeric_limits<int>::max(), end = 0;
    for (const auto& s : lane.getSelection())
    {
        start = std::min (start, (int) s[id::start]);
        end = std::max (end, (int) s[id::start] + (int) s[id::length]);
    }
    if (end > 0)
        processor.setPreviewLoop (start * 4.0, end * 4.0);
}

void JdrummerAudioProcessorEditor::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (property == id::drummer)
    {
        library.setCurrent (tree[id::drummer]);
        header.repaint();
    }
    else if (property == id::start || property == id::length)
        updateLoop();
}

void JdrummerAudioProcessorEditor::timerCallback()
{
    processor.forEachTriggeredNote ([this] (int note) { if (kitShown) kitView.showHit (note); });
    lane.update();
    sectionEditor.updateFollowStatus();

    const double ppq = processor.getPlayPositionPpq();
    positionLabel.setText (processor.isPlaying()
                               ? juce::String ((int) (ppq / 4.0) + 1) + "." + juce::String ((int) std::fmod (ppq, 4.0) + 1)
                               : juce::String ("-.-"),
                           juce::dontSendNotification);
    playButton.setToggleState (processor.isPreviewPlaying(), juce::dontSendNotification);
    undoButton.setEnabled (processor.getUndoManager().canUndo());
    redoButton.setEnabled (processor.getUndoManager().canRedo());
}

bool JdrummerAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    auto& undo = processor.getUndoManager();
    const auto mods = key.getModifiers();
    const auto letter = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());
    if (mods.isCommandDown() && letter == 'Z')
        return mods.isShiftDown() ? undo.redo() : undo.undo(), true;
    if (mods.isCommandDown() && letter == 'Y')
        return undo.redo(), true;
    if (! kitShown && (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey))
        return lane.deleteSelected(), true;
    if (key == juce::KeyPress::spaceKey)
        return processor.setPreviewPlaying (! processor.isPreviewPlaying()), true;
    return false;
}

void JdrummerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
}

void JdrummerAudioProcessorEditor::resized()
{
    if (getWidth() == 0)
        return;
    const float scale = (float) getWidth() / (float) baseWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    processor.setUiScale (scale);
}

void JdrummerAudioProcessorEditor::layout()
{
    auto b = content.getLocalBounds();
    auto top = b.removeFromTop (64);
    header.setBounds (top);
    top.reduce (12, 14);
    libraryButton.setBounds (top.removeFromLeft (84));
    top.removeFromLeft (14);
    positionLabel.setBounds (top.removeFromRight (56));
    tempoSlider.setBounds (top.removeFromRight (124));
    top.removeFromRight (6);
    playButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (18);
    kitViewButton.setBounds (top.removeFromRight (56));
    top.removeFromRight (4);
    drummerViewButton.setBounds (top.removeFromRight (84));
    top.removeFromRight (18);
    redoButton.setBounds (top.removeFromRight (54));
    top.removeFromRight (4);
    undoButton.setBounds (top.removeFromRight (54));
    top.removeFromRight (18);
    drummerInfo = top;
    header.repaint();

    library.setVisible (libraryButton.getToggleState() && ! kitShown);
    if (library.isVisible())
        library.setBounds (b.removeFromLeft (260));

    lane.setVisible (! kitShown);
    sectionEditor.setVisible (! kitShown);
    kitView.setVisible (kitShown);
    libraryButton.setVisible (! kitShown);
    if (kitShown)
        kitView.setBounds (b);
    else
    {
        lane.setBounds (b.removeFromTop (128));
        sectionEditor.setBounds (b);
    }
}

void JdrummerAudioProcessorEditor::Header::paint (juce::Graphics& g)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::line);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

    const auto* s = editor.processor.getLibrary().find (editor.processor.getArrangement()[id::drummer]);
    if (s == nullptr)
        return;
    auto r = editor.drummerInfo;
    Library::drawAvatar (g, r.removeFromLeft (40).withSizeKeepingCentre (40, 40).toFloat(), *s, true);
    r.removeFromLeft (10);
    g.setColour (Theme::text);
    g.setFont (Theme::font (17.0f, true));
    g.drawText (s->name, r.removeFromTop (r.getHeight() / 2), juce::Justification::bottomLeft);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (12.5f));
    g.drawText (s->genre + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + s->description, r,
                juce::Justification::topLeft, true);
}

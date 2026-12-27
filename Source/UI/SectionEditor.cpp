#include "SectionEditor.h"

namespace
{
    namespace id = Arrangement::id;
    const char* timePieces[] = { "hihat", "ride", "toms" };
}

SectionEditor::SectionEditor (JdrummerAudioProcessor& p)
    : processor (p), arrangement (p.getArrangement())
{
    arrangement.addListener (this);

    pad.onDragStart = [this] { begin(); };
    pad.onChange = [this] (float x, float y) { set ("x", x); set ("y", y); };
    pad.setTooltip ("Drag towards Complex for busier patterns, up for a harder hitting drummer");
    addAndMakeVisible (pad);

    // percussion and kick & snare: each pill turns its piece on and off
    auto toggle = [this] (juce::TextButton& b, const juce::String& text, const char* setting)
    {
        makePill (b, text);
        b.onClick = [this, &b, setting] { begin(); set (setting, b.getToggleState()); };
        addAndMakeVisible (b);
    };
    toggle (tambourine, "Tambourine", "tambourine");
    toggle (shaker, "Shaker", "shaker");
    toggle (clap, "Clap", "clap");
    toggle (kickSnare, "Kick & Snare", "kickSnare");

    // time keeping: one piece at a time; clicking the lit one turns the row off
    for (int i = 0; i < 3; ++i)
    {
        auto& b = *std::array<juce::TextButton*, 3> { &hihat, &ride, &toms }[(size_t) i];
        makePill (b, juce::StringArray { "Hi-Hat", "Ride", "Toms" }[i]);
        b.setClickingTogglesState (false);
        b.onClick = [this, i]
        {
            if (sections.isEmpty())
                return;
            const auto s = Arrangement::settingsOf (sections[0]);
            begin();
            if (s.timeOn && s.timePiece == i)
                set ("timeOn", false);
            else
            {
                set ("timePiece", timePieces[i]);
                set ("timeOn", true);
            }
        };
        addAndMakeVisible (b);
    }

    // half and double time for kick & snare; clicking the lit one goes back to normal
    makePill (half, juce::CharPointer_UTF8 ("\xc2\xbd"), "Half time");
    makePill (twice, "2x", "Double time");
    for (auto* b : { &half, &twice })
    {
        b->setClickingTogglesState (false);
        b->onClick = [this, b]
        {
            if (sections.isEmpty())
                return;
            const int want = b == &half ? -1 : 1;
            begin();
            set ("ksTime", Arrangement::settingsOf (sections[0]).ksTime == want ? 0 : want);
        };
        addAndMakeVisible (b);
    }

    auto variation = [this] (StepSlider& v, const char* setting)
    {
        v.onChange = [this, setting] (int value) { begin(); set (setting, value); };
        v.setTooltip ("Pattern variation");
        addAndMakeVisible (v);
    };
    variation (percVar, "percVar");
    variation (timeVar, "timeVar");
    variation (ksVar, "ksVar");

    knob (fills, 0.0, 1.0, "fills", "How many fills, and how long. At 0 there are none");
    knob (swing, 0.0, 1.0, "swing", "Delays the off-beat 8ths or 16ths. At 0 the drummer plays as recorded");
    knob (feel, -1.0, 1.0, "feel", "Left: push ahead of the beat. Right: lay back behind it");
    knob (ghost, 0.0, 1.0, "ghost", "Quiet snare notes between the main hits");
    knob (hatOpen, 0.0, 1.0, "hatOpen", "How open the hi-hat is played");
    fills.setDoubleClickReturnValue (true, SectionSettings().fills);
    swing.setDoubleClickReturnValue (true, 0.0);
    feel.setDoubleClickReturnValue (true, 0.0);
    ghost.setDoubleClickReturnValue (true, SectionSettings().ghost);
    hatOpen.setDoubleClickReturnValue (true, 0.5);

    auto lock = [this] (LockButton& b, const juce::Identifier& setting)
    {
        b.onClick = [this, &b, setting]
        {
            begin();
            arrangement.setProperty (setting, b.getToggleState(), &processor.getUndoManager());
        };
        addAndMakeVisible (b);
    };
    lock (fillsLock, id::fillsLocked);
    lock (swingLock, id::swingLocked);

    makePill (swing8, "8ths", "Swing the off-beat 8ths");
    makePill (swing16, "16ths", "Swing the off-beat 16ths");
    for (auto* b : { &swing8, &swing16 })
    {
        b->setClickingTogglesState (false);
        b->onClick = [this, b] { begin(); set ("swingGrid", b == &swing16 ? 16 : 8); };
        addAndMakeVisible (b);
    }
    makePill (hatAuto, "Auto", "The hi-hat opens where the drummer opened it, a little more when playing loud");
    hatAuto.onClick = [this] { begin(); set ("hatAuto", hatAuto.getToggleState()); };
    addAndMakeVisible (hatAuto);

    refreshButton.setTooltip ("Same settings, played another way");
    refreshButton.onClick = [this]
    {
        begin();
        for (auto s : sections)
            s.setProperty (id::seed, Arrangement::nextSeed (arrangement), &processor.getUndoManager());
    };
    addAndMakeVisible (refreshButton);

    makePill (followButton, "Follow", "The kick follows the track routed to the sidechain input; the snare keeps the backbeat. "
                                      "The drummer learns a bar by hearing it once, from start to end");
    followButton.onClick = [this]
    {
        begin();
        for (auto s : sections)   // not a preset setting: the preset stays lit
            s.setProperty (id::follow, followButton.getToggleState(), &processor.getUndoManager());
    };
    addAndMakeVisible (followButton);
    followStatus.setFont (Theme::font (12.0f));
    followStatus.setColour (juce::Label::textColourId, Theme::dim);
    addAndMakeVisible (followStatus);
}

void SectionEditor::updateFollowStatus()
{
    juce::String text = "No sidechain input";
    if (processor.isSidechainOn() && ! sections.isEmpty())
    {
        const int start = sections[0][id::start], length = sections[0][id::length];
        const auto map = Arrangement::followMap (arrangement);
        int heard = 0;
        for (int bar = start; bar < start + length && bar < (int) map.size(); ++bar)
            heard += map[(size_t) bar] >= 0;
        text = "Heard " + juce::String (heard) + " of " + juce::String (length) + " bars";
    }
    followStatus.setText (text, juce::dontSendNotification);
}

SectionEditor::~SectionEditor()
{
    arrangement.removeListener (this);
}

const DrummerStyle* SectionEditor::style() const
{
    return processor.getLibrary().find (arrangement[id::drummer]);
}

void SectionEditor::knob (juce::Slider& k, double min, double max, const juce::Identifier& setting, const juce::String& tooltip)
{
    k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k.setRange (min, max, 0.0);
    k.setTooltip (tooltip);
    k.onDragStart = [this] { begin(); };
    k.onValueChange = [this, &k, setting] { set (setting, k.getValue()); };
    addAndMakeVisible (k);
}

void SectionEditor::setSections (const juce::Array<juce::ValueTree>& s)
{
    sections = s;
    refresh();
}

void SectionEditor::set (const juce::Identifier& setting, const juce::var& value)
{
    auto* um = &processor.getUndoManager();
    for (auto s : sections)
    {
        s.setProperty (setting, value, um);
        s.removeProperty (id::preset, um);   // no longer exactly the preset
    }
}

void SectionEditor::refresh()
{
    const auto* st = style();

    // presets of the current drummer
    juce::StringArray names;
    if (st != nullptr)
        for (const auto& preset : st->presets)
            names.add (preset["name"].toString());
    if (names.size() != presets.size() || ! std::equal (names.begin(), names.end(), presets.begin(),
                                                        [] (const juce::String& n, juce::TextButton* b) { return b->getButtonText() == n; }))
    {
        presets.clear();
        for (int i = 0; i < names.size(); ++i)
        {
            auto* b = presets.add (new juce::TextButton (names[i]));
            b->setClickingTogglesState (false);
            b->onClick = [this, i]
            {
                const auto* s = style();
                if (s == nullptr || i >= s->presets.size())
                    return;
                begin();
                for (auto section : sections)
                    Arrangement::applyPreset (section, s->presets[i], arrangement[id::fillsLocked], arrangement[id::swingLocked],
                                              &processor.getUndoManager());
            };
            addAndMakeVisible (b);
        }
        resized();
    }

    for (auto* c : getChildren())
        c->setEnabled (! sections.isEmpty());
    if (sections.isEmpty())
        return;

    const auto& first = sections.getReference (0);
    const auto s = Arrangement::settingsOf (first);
    const auto none = juce::dontSendNotification;
    for (auto* b : presets)
        b->setToggleState (b->getButtonText() == first[id::preset].toString(), none);

    pad.setXY (s.x, s.y);

    tambourine.setToggleState (s.tambourine, none);
    shaker.setToggleState (s.shaker, none);
    clap.setToggleState (s.clap, none);
    percVar.setSteps ((int) processor.getLibrary().percussion().layers[0].size());
    percVar.setValue (s.percVar);
    percVar.setEnabled (s.tambourine || s.shaker || s.clap);

    const bool hasRide = st != nullptr && ! st->rows[DrummerStyle::ride].empty();
    hihat.setToggleState (s.timeOn && s.timePiece == 0, none);
    ride.setToggleState (s.timeOn && s.timePiece == 1, none);
    toms.setToggleState (s.timeOn && s.timePiece == 2, none);
    ride.setEnabled (hasRide);
    const auto timeRow = s.timePiece == 1 && hasRide ? DrummerStyle::ride : DrummerStyle::hihat;
    timeVar.setSteps (st != nullptr ? (int) st->rows[(size_t) timeRow].size() : 1);
    timeVar.setValue (s.timeVar);
    timeVar.setEnabled (s.timeOn);

    kickSnare.setToggleState (s.kickSnare, none);
    ksVar.setSteps (st != nullptr ? (int) st->rows[DrummerStyle::kickSnare].size() : 1);
    ksVar.setValue (s.ksVar);
    half.setToggleState (s.ksTime < 0, none);
    twice.setToggleState (s.ksTime > 0, none);
    for (juce::Component* c : { (juce::Component*) &ksVar, (juce::Component*) &half, (juce::Component*) &twice })
        c->setEnabled (s.kickSnare);

    fills.setValue (s.fills, none);
    swing.setValue (s.swing, none);
    feel.setValue (s.feel, none);
    ghost.setValue (s.ghost, none);
    hatOpen.setValue (s.hatOpen, none);
    hatOpen.setEnabled (! s.hatAuto);
    hatAuto.setToggleState (s.hatAuto, none);
    swing8.setToggleState (s.swingGrid != 16, none);
    swing16.setToggleState (s.swingGrid == 16, none);
    followButton.setToggleState (s.follow, none);
    updateFollowStatus();
    fillsLock.setToggleState ((bool) arrangement[id::fillsLocked], none);
    swingLock.setToggleState ((bool) arrangement[id::swingLocked], none);
}

void SectionEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
    for (const auto& [r, text] : labels)
    {
        const bool heading = text == text.toUpperCase();
        g.setColour (Theme::dim);
        g.setFont (Theme::font (heading ? 11.0f : 12.0f, heading));
        g.drawText (text, r, heading ? juce::Justification::bottomLeft : juce::Justification::centred);
    }
}

void SectionEditor::resized()
{
    labels.clear();
    auto b = getLocalBounds().reduced (14, 12);
    auto heading = [this] (juce::Rectangle<int>& area, const juce::String& text)
    {
        labels.push_back ({ area.removeFromTop (16), text });
        area.removeFromTop (6);
    };

    auto presetCol = b.removeFromLeft (120);
    heading (presetCol, "PRESETS");
    for (auto* p : presets)
    {
        p->setBounds (presetCol.removeFromTop (30));
        presetCol.removeFromTop (6);
    }
    b.removeFromLeft (18);

    auto knobCol = b.removeFromRight (230);
    b.removeFromRight (18);
    auto rows = b.removeFromRight (250);
    b.removeFromRight (18);

    // the XY pad takes the rest: the full height, at most half again as wide
    heading (b, "PATTERN");
    pad.setBounds (b.withWidth (std::min (b.getWidth(), b.getHeight() * 3 / 2)));

    const int rowHeight = rows.getHeight() / 3;
    auto row = [&] (const juce::String& title, std::initializer_list<juce::Component*> pills, StepSlider& variation)
    {
        auto r = rows.removeFromTop (rowHeight);
        heading (r, title);
        auto line = r.removeFromTop (28);
        const int w = (line.getWidth() - 6 * ((int) pills.size() - 1)) / (int) pills.size();
        for (auto* c : pills)
        {
            c->setBounds (line.removeFromLeft (w));
            line.removeFromLeft (6);
        }
        r.removeFromTop (8);
        variation.setBounds (r.removeFromTop (12));
    };
    row ("PERCUSSION", { &tambourine, &shaker, &clap }, percVar);
    row ("HI-HAT, RIDE OR TOMS", { &hihat, &ride, &toms }, timeVar);
    heading (rows, "KICK & SNARE");
    auto line = rows.removeFromTop (28);
    twice.setBounds (line.removeFromRight (44));
    line.removeFromRight (6);
    half.setBounds (line.removeFromRight (44));
    line.removeFromRight (6);
    kickSnare.setBounds (line);
    rows.removeFromTop (8);
    ksVar.setBounds (rows.removeFromTop (12));

    // knobs: fills and swing, then the details
    auto placeKnob = [this] (juce::Rectangle<int> area, juce::Slider& k, const juce::String& name, int size)
    {
        k.setBounds (area.removeFromTop (size).withSizeKeepingCentre (size, size));
        labels.push_back ({ area.removeFromTop (16), name });
        return area;
    };
    heading (knobCol, "FILLS AND SWING");
    auto top = knobCol.removeFromTop (110);
    auto fillsArea = top.removeFromLeft (top.getWidth() / 2);
    placeKnob (fillsArea, fills, "Fills", 64);
    fillsLock.setBounds (fills.getRight(), fills.getY(), 18, 18);
    auto swingRest = placeKnob (top, swing, "Swing", 64);
    swingLock.setBounds (swing.getRight(), swing.getY(), 18, 18);
    auto grid = swingRest.removeFromTop (22).withSizeKeepingCentre (104, 22);
    swing8.setBounds (grid.removeFromLeft (50));
    swing16.setBounds (grid.removeFromRight (50));

    knobCol.removeFromTop (10);
    heading (knobCol, "DETAILS");
    auto details = knobCol.removeFromTop (100);
    const int third = details.getWidth() / 3;
    placeKnob (details.removeFromLeft (third), feel, "Feel", 52);
    placeKnob (details.removeFromLeft (third), ghost, "Ghost notes", 52);
    auto hatRest = placeKnob (details, hatOpen, "Hi-Hat", 52);
    hatAuto.setBounds (hatRest.removeFromTop (22).withSizeKeepingCentre (56, 22));

    refreshButton.setBounds (knobCol.removeFromBottom (30).withSizeKeepingCentre (120, 30));
    knobCol.removeFromBottom (8);
    auto followRow = knobCol.removeFromBottom (28);
    followButton.setBounds (followRow.removeFromLeft (84));
    followRow.removeFromLeft (8);
    followStatus.setBounds (followRow);
}

#include "SectionLane.h"

namespace
{
    namespace id = Arrangement::id;

    int startOf (const juce::ValueTree& s) { return s[id::start]; }
    int endOf (const juce::ValueTree& s) { return (int) s[id::start] + (int) s[id::length]; }

    // which line of the small picture a note goes on: cymbals on top, kick at the bottom
    int lineOf (int note)
    {
        switch (note)
        {
            case 42: case 44: case 46: case 51: case 53: case 49: case 57: return 0;
            case 37: case 38: case 39: return 1;
            case 43: case 45: case 48: return 2;
            case 36: return 3;
            default: return 0;
        }
    }
}

SectionLane::SectionLane (JdrummerAudioProcessor& p)
    : processor (p), arrangement (p.getArrangement()), undo (p.getUndoManager())
{
    arrangement.addListener (this);
    const auto all = Arrangement::sections (arrangement);
    if (! all.empty())
        selection.add (all.front());
    update();
    processor.getSoundCraftLink().tracks();   // look again, for the menu

    setTooltip ("Drag a section's edges to resize it, its body to move it, or out of the window to drop it "
                "in your DAW as MIDI. Double-click a gap to add a section. A section marked SC plays from "
                "its SoundCraft clip, which follows your edits; it stays where it is");
    addButton.setTooltip ("Add a section after the last one");
    addButton.onClick = [this]
    {
        int end = 0;
        for (const auto& s : Arrangement::sections (arrangement))
            end = std::max (end, endOf (s));
        undo.beginNewTransaction();
        if (auto s = Arrangement::addSection (arrangement, end, &undo); s.isValid())
            select (s, false);
    };
    addAndMakeVisible (addButton);

    renameBox.setFont (Theme::font (13.0f, true));
    renameBox.onReturnKey = [this]
    {
        if (renaming.isValid() && renameBox.getText().trim().isNotEmpty())
        {
            undo.beginNewTransaction();
            renaming.setProperty (id::name, renameBox.getText().trim(), &undo);
        }
        renameBox.setVisible (false);
    };
    renameBox.onEscapeKey = renameBox.onFocusLost = [this] { renameBox.setVisible (false); };
    addChildComponent (renameBox);
}

SectionLane::~SectionLane()
{
    arrangement.removeListener (this);
}

int SectionLane::totalBars() const
{
    int end = 0;
    for (const auto& s : Arrangement::sections (arrangement))
        end = std::max (end, endOf (s));
    // ponytail: the lane always fits the song; add zoom and scrolling when songs get long
    return std::max (16, (end + 4 + 3) / 4 * 4);
}

float SectionLane::barX (double bar) const
{
    const float width = (float) (getWidth() - 44);
    return 4.0f + (float) bar * width / (float) totalBars();
}

double SectionLane::barAt (float x) const
{
    return (x - 4.0f) * totalBars() / (double) (getWidth() - 44);
}

juce::Rectangle<float> SectionLane::sectionBounds (const juce::ValueTree& s) const
{
    const float x0 = barX (startOf (s)), x1 = barX (endOf (s));
    return { x0 + 1.0f, (float) rulerHeight + 4.0f, x1 - x0 - 2.0f, (float) getHeight() - rulerHeight - 8.0f };
}

juce::ValueTree SectionLane::sectionAt (juce::Point<float> p) const
{
    for (const auto& s : Arrangement::sections (arrangement))
        if (sectionBounds (s).contains (p))
            return s;
    return {};
}

SectionLane::Drag SectionLane::dragKind (const juce::ValueTree& s, float x) const
{
    const auto r = sectionBounds (s);
    const float edge = std::min (7.0f, r.getWidth() / 4.0f);
    return x < r.getX() + edge ? Drag::left : (x > r.getRight() - edge ? Drag::right : Drag::move);
}

void SectionLane::select (const juce::ValueTree& s, bool add)
{
    if (add && selection.contains (s))
    {
        if (selection.size() > 1)
            selection.removeAllInstancesOf (s);
    }
    else
    {
        if (! add)
            selection.clear();
        selection.addIfNotAlreadyThere (s);
    }
    repaint();
    if (onSelectionChanged)
        onSelectionChanged();
}

void SectionLane::pruneSelection()
{
    const auto all = Arrangement::sections (arrangement);
    const int before = selection.size();
    selection.removeIf ([&] (const juce::ValueTree& s) { return std::find (all.begin(), all.end(), s) == all.end(); });
    if (selection.isEmpty() && ! all.empty())
        selection.add (all.front());
    if (selection.size() != before && onSelectionChanged)
        onSelectionChanged();
}

void SectionLane::deleteSelected()
{
    undo.beginNewTransaction();
    for (const auto& s : juce::Array<juce::ValueTree> (selection))
        arrangement.removeChild (s, &undo);
}

void SectionLane::update()
{
    const auto perf = processor.getPerformance();
    const bool playing = processor.isPlaying();
    const double ppq = processor.getPlayPositionPpq();
    if (perf != shownPerformance || playing != shownPlaying || (playing && std::abs (ppq - shownPpq) > 0.02))
    {
        shownPerformance = perf;
        shownPlaying = playing;
        shownPpq = ppq;
        repaint();
    }
}

void SectionLane::resized()
{
    addButton.setBounds (getWidth() - 36, rulerHeight + 4, 32, getHeight() - rulerHeight - 8);
}

void SectionLane::paint (juce::Graphics& g)
{
    g.fillAll (Theme::panel);

    // ruler: a tick per bar, numbers far enough apart to read
    const int bars = totalBars();
    const float perBar = barX (1) - barX (0);
    int every = 1;
    while (every * perBar < 26.0f)
        every *= 2;
    g.setFont (Theme::font (11.0f));
    for (int b = 0; b <= bars; ++b)
    {
        const float x = barX (b);
        g.setColour (Theme::line);
        g.drawVerticalLine ((int) x, b % every == 0 ? 4.0f : 12.0f, (float) rulerHeight);
        if (b % every == 0 && b < bars)
        {
            g.setColour (Theme::dim);
            g.drawText (juce::String (b + 1), juce::Rectangle<float> (x + 3.0f, 2.0f, 30.0f, 14.0f), juce::Justification::left);
        }
    }

    for (const auto& s : Arrangement::sections (arrangement))
        paintSection (g, s);

    if (shownPlaying)
    {
        g.setColour (Theme::text);
        g.drawVerticalLine ((int) barX (shownPpq / 4.0), 0.0f, (float) getHeight());
    }
}

void SectionLane::paintSection (juce::Graphics& g, const juce::ValueTree& s)
{
    const auto r = sectionBounds (s);
    const bool selected = selection.contains (s);
    g.setColour (selected ? Theme::raised.brighter (0.12f) : Theme::raised);
    g.fillRoundedRectangle (r, 5.0f);

    // fills: shaded at the end of their bar, with an F
    const auto settings = Arrangement::settingsOf (s);
    const int length = s[id::length];
    for (int b = 0; b < length; ++b)
        if (const int beats = PerformanceEngine::fillBeats (settings, b, length); beats > 0)
        {
            const float x1 = barX (startOf (s) + b + 1), x0 = barX (startOf (s) + b + 1 - beats / 4.0);
            const auto fill = juce::Rectangle<float> (x0, r.getY(), x1 - x0, r.getHeight()).getIntersection (r);
            g.setColour (Theme::accent.withAlpha (0.18f));
            g.fillRect (fill);
            if (fill.getWidth() > 9.0f)
            {
                g.setColour (Theme::accent);
                g.setFont (Theme::font (10.0f, true));
                g.drawText ("F", fill.withHeight (14.0f), juce::Justification::centred);
            }
        }

    // what it plays, four lines from cymbals to kick
    if (shownPerformance != nullptr)
    {
        const auto roll = r.reduced (4.0f).withTrimmedTop (18.0f);
        const double from = startOf (s) * 4.0, to = endOf (s) * 4.0;
        g.setColour ((selected ? Theme::text : Theme::dim).withAlpha (0.8f));
        for (const auto& e : shownPerformance->events)
            if (e.velocity > 0 && e.ppq >= from && e.ppq < to)
            {
                const float x = barX (e.ppq / 4.0);
                const float y = roll.getY() + roll.getHeight() * (lineOf (e.note) + 0.5f) / 4.0f;
                const float size = 1.5f + e.velocity / 64.0f;
                g.fillRect (x - size / 2.0f, y - size / 2.0f, size, size);
            }
    }

    g.setColour (selected ? Theme::accent : Theme::line);
    g.drawRoundedRectangle (r, 5.0f, selected ? 2.0f : 1.0f);
    g.setColour (Theme::text);
    g.setFont (Theme::font (12.0f, true));
    g.drawText (s[id::name].toString(), r.reduced (6.0f, 2.0f).withHeight (16.0f), juce::Justification::left, true);
    if (s.hasProperty (id::clip))   // linked: "SC...", until SoundCraft has the notes
    {
        g.setColour (Theme::accent);
        g.setFont (Theme::font (10.0f, true));
        g.drawText (s[id::clip].toString() == "new" ? "SC..." : "SC", r.reduced (6.0f, 3.0f).withHeight (14.0f),
                    juce::Justification::right);
    }
}

void SectionLane::mouseMove (const juce::MouseEvent& e)
{
    const auto s = sectionAt (e.position);
    const auto kind = s.isValid() && ! s.hasProperty (id::clip) ? dragKind (s, e.position.x) : Drag::none;
    setMouseCursor (kind == Drag::left || kind == Drag::right ? juce::MouseCursor::LeftRightResizeCursor
                                                              : juce::MouseCursor::NormalCursor);
}

void SectionLane::mouseDown (const juce::MouseEvent& e)
{
    renameBox.setVisible (false);
    const auto s = sectionAt (e.position);
    drag = Drag::none;
    if (e.mods.isPopupMenu())
    {
        if (s.isValid() && ! selection.contains (s))
            select (s, false);
        showMenu (s, (int) std::floor (barAt (e.position.x)));
        return;
    }
    if (! s.isValid())
        return;
    if (e.mods.isShiftDown())
        select (s, true);
    else if (! selection.contains (s) || selection.size() > 1)
        select (s, false);

    undo.beginNewTransaction();
    dragged = s;
    dragStart = startOf (s);
    dragLength = s[id::length];
    drag = dragKind (s, e.position.x);
}

void SectionLane::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none || ! dragged.isValid())
        return;
    if (drag == Drag::move && (e.position.y < -24.0f || e.position.y > (float) getHeight() + 24.0f))
    {
        undo.undoCurrentTransactionOnly();   // out of the lane: the section goes back where it was
        drag = Drag::none;
        dragOut();
        return;
    }
    const int delta = juce::roundToInt ((e.position.x - e.mouseDownPosition.x) / (barX (1) - barX (0)));
    const int end = dragStart + dragLength;
    if (drag == Drag::move)
        Arrangement::setSpan (arrangement, dragged, dragStart + delta, end + delta, &undo);
    else if (drag == Drag::left)
        Arrangement::setSpan (arrangement, dragged, std::min (dragStart + delta, end - 1), end, &undo);
    else
        Arrangement::setSpan (arrangement, dragged, dragStart, std::max (end + delta, dragStart + 1), &undo);
}

void SectionLane::dragOut()
{
    int from = std::numeric_limits<int>::max(), to = 0;
    juce::StringArray names;
    for (const auto& s : Arrangement::sections (arrangement))   // in song order
        if (selection.contains (s))
        {
            from = std::min (from, startOf (s));
            to = std::max (to, endOf (s));
            names.add (s[id::name].toString());
        }
    if (to <= from)
        return;

    processor.rebuildPerformance();   // with the latest edits, exactly as it plays
    const auto* style = processor.getLibrary().find (arrangement[id::drummer]);
    const auto name = (style != nullptr ? style->name + " - " : juce::String()) + names.joinIntoString (", ");
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("the-drummer").getChildFile (juce::File::createLegalFileName (name) + ".mid");
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    {
        juce::FileOutputStream out (file);
        if (! out.openedOk() || ! Arrangement::toMidi (*processor.getPerformance(), from * 4.0, to * 4.0, processor.getTempo()).writeTo (out))
            return;
    }
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void SectionLane::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (sectionAt (e.position).isValid() || e.position.y < rulerHeight)
        return;
    undo.beginNewTransaction();
    if (auto s = Arrangement::addSection (arrangement, (int) std::floor (barAt (e.position.x)), &undo); s.isValid())
        select (s, false);
}

void SectionLane::showMenu (const juce::ValueTree& section, int bar)
{
    juce::PopupMenu menu;
    if (! section.isValid())
    {
        menu.addItem ("Add a section here", [this, bar]
        {
            undo.beginNewTransaction();
            if (auto s = Arrangement::addSection (arrangement, bar, &undo); s.isValid())
                select (s, false);
        });
    }
    else
    {
        juce::PopupMenu names;
        for (const char* name : { "Intro", "Verse", "Pre-Chorus", "Chorus", "Bridge", "Solo", "Outro" })
            names.addItem (name, [this, section, name]
            {
                undo.beginNewTransaction();
                juce::ValueTree (section).setProperty (id::name, name, &undo);
            });
        names.addSeparator();
        names.addItem ("Other name...", [this, section] { startRename (section); });
        menu.addSubMenu ("Rename", names);
        const auto all = Arrangement::sections (arrangement);
        const bool movesLinked = std::any_of (all.begin(), all.end(), [&] (const juce::ValueTree& s)
                                              { return startOf (s) >= endOf (section) && s.hasProperty (id::clip); });
        menu.addItem (movesLinked ? "Duplicate (a linked section after it can't move)" : "Duplicate", ! movesLinked, false,
                      [this, section]
        {
            undo.beginNewTransaction();
            if (auto copy = Arrangement::duplicateSection (arrangement, section, &undo); copy.isValid())
                select (copy, false);
        });
        menu.addItem ("Refresh (play it another way)", [this]
        {
            undo.beginNewTransaction();
            for (auto s : selection)
                s.setProperty (id::seed, Arrangement::nextSeed (arrangement), &undo);
        });
        menu.addSeparator();
        auto setLinked = [this] (int track)   // 0 unlinks: SoundCraft loses the clip
        {
            undo.beginNewTransaction();
            if (track > 0)
                arrangement.setProperty (id::clipTrack, track, &undo);
            for (auto s : selection)
                if (track == 0)
                    s.removeProperty (id::clip, &undo);
                else if (! s.hasProperty (id::clip))
                    s.setProperty (id::clip, "new", &undo);
        };
        auto& link = processor.getSoundCraftLink();
        if (section.hasProperty (id::clip))
            menu.addItem ("Unlink from SoundCraft (removes the clip)", [setLinked] { setLinked (0); });
        else if (! link.isEnabled())
            menu.addItem ("Link to a SoundCraft clip (needs SoundCraft with a control port)", false, false, nullptr);
        else if (const auto tracks = link.tracks(); tracks.empty())
            menu.addItem ("Link to a SoundCraft clip (SoundCraft is not answering)", false, false, nullptr);
        else if (tracks.size() == 1)
            menu.addItem ("Link to a SoundCraft clip", [setLinked, track = tracks[0].id] { setLinked (track); });
        else
        {
            juce::PopupMenu on;
            for (const auto& t : tracks)
                on.addItem (t.name, [setLinked, track = t.id] { setLinked (track); });
            menu.addSubMenu ("Link to a SoundCraft clip on", on);
        }
        menu.addSeparator();
        menu.addItem (selection.size() > 1 ? "Delete sections" : "Delete", [this] { deleteSelected(); });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void SectionLane::startRename (const juce::ValueTree& s)
{
    renaming = s;
    const auto r = sectionBounds (s).reduced (3.0f).withHeight (22.0f);
    renameBox.setBounds (r.getSmallestIntegerContainer().withWidth (std::max (120, (int) r.getWidth())));
    renameBox.setText (s[id::name].toString(), false);
    renameBox.selectAll();
    renameBox.setVisible (true);
    renameBox.grabKeyboardFocus();
}

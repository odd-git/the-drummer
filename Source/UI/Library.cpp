#include "Library.h"

namespace
{
    juce::AttributedString describe (const DrummerStyle& s)
    {
        juce::AttributedString text;
        text.append (s.name + "\n", Theme::font (15.0f, true), Theme::text);
        text.append (s.description, Theme::font (12.5f), Theme::dim);
        text.setLineSpacing (2.0f);
        return text;
    }
}

Library::Library (const DrummerLibrary& lib) : drummers (lib)
{
    for (const auto& g : DrummerLibrary::genres())
    {
        auto* b = genreButtons.add (new juce::TextButton (g));
        b->setClickingTogglesState (false);
        b->onClick = [this, g] { showGenre (g); };
        addAndMakeVisible (b);
    }
    viewport.setViewedComponent (&cardHolder, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    showGenre (DrummerLibrary::genres()[0]);
}

void Library::setCurrent (const juce::String& id)
{
    current = id;
    if (const auto* s = drummers.find (id))
        showGenre (s->genre);
    repaint();
}

void Library::showGenre (const juce::String& g)
{
    genre = g;
    for (auto* b : genreButtons)
        b->setToggleState (b->getButtonText() == g, juce::dontSendNotification);
    cards.clear();
    for (const auto& s : drummers.drummers())
        if (s.genre == g)
            cardHolder.addAndMakeVisible (cards.add (new Card (*this, s)));
    resized();
}

void Library::paint (juce::Graphics& g)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::line);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());
}

void Library::resized()
{
    auto b = getLocalBounds().reduced (10);
    // genre pills, wrapped
    juce::Rectangle<int> line;
    int lineY = b.getY();
    int x = b.getX();
    for (auto* button : genreButtons)
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (Theme::font (13.0f), button->getButtonText()) + 22;
        if (x + w > b.getRight())
        {
            x = b.getX();
            lineY += 32;
        }
        button->setBounds (x, lineY, w, 26);
        x += w + 6;
    }
    b.setTop (lineY + 38);
    viewport.setBounds (b);

    const int width = b.getWidth() - viewport.getScrollBarThickness() - 2;
    int y = 0;
    for (auto* c : cards)
    {
        const int h = c->heightFor (width);
        c->setBounds (0, y, width, h);
        y += h + 8;
    }
    cardHolder.setSize (width, y);
}

int Library::Card::heightFor (int width) const
{
    juce::TextLayout layout;
    layout.createLayout (describe (style), (float) (width - 64));
    return std::max (60, (int) std::ceil (layout.getHeight()) + 20);
}

void Library::Card::paint (juce::Graphics& g)
{
    const bool chosen = style.id == library.current;
    const auto r = getLocalBounds().toFloat();
    g.setColour (chosen ? Theme::raised.brighter (0.1f) : Theme::raised);
    g.fillRoundedRectangle (r, 6.0f);
    if (chosen)
    {
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f);
    }
    drawAvatar (g, { 10.0f, 10.0f, 40.0f, 40.0f }, style, chosen);
    juce::TextLayout layout;
    layout.createLayout (describe (style), r.getWidth() - 64.0f);
    layout.draw (g, r.withTrimmedLeft (58.0f).withTrimmedTop (10.0f));
}

void Library::Card::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && library.onChoose)
        library.onChoose (style.id);
}

void Library::drawAvatar (juce::Graphics& g, juce::Rectangle<float> r, const DrummerStyle& s, bool highlighted)
{
    // one colour per genre, amber for the chosen drummer
    const float hue = (float) DrummerLibrary::genres().indexOf (s.genre) / (float) DrummerLibrary::genres().size();
    g.setColour (highlighted ? Theme::accent : juce::Colour::fromHSV (hue, 0.35f, 0.55f, 1.0f));
    g.fillEllipse (r);
    g.setColour (highlighted ? juce::Colours::black : Theme::text);
    g.setFont (Theme::font (r.getHeight() * 0.5f, true));
    g.drawText (s.name.substring (0, 1), r, juce::Justification::centred);
}

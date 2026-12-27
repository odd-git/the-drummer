#pragma once

#include "JuceHeader.h"

namespace Theme
{
    inline const juce::Colour background { 0xFF1B1B1E }, panel { 0xFF232327 }, raised { 0xFF2F2F35 },
                              line { 0xFF3E3E46 }, text { 0xFFE8E8EA }, dim { 0xFF8C8C95 }, accent { 0xFFE8C547 };

    inline juce::Font font (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }
}

// Dark look with amber accents: knobs, pill buttons, menus.
class DrummerLook : public juce::LookAndFeel_V4
{
public:
    DrummerLook()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, Theme::background);
        setColour (TextButton::buttonColourId, Theme::raised);
        setColour (TextButton::buttonOnColourId, Theme::accent);
        setColour (TextButton::textColourOffId, Theme::text);
        setColour (TextButton::textColourOnId, Colours::black);
        setColour (ComboBox::backgroundColourId, Theme::raised);
        setColour (ComboBox::outlineColourId, Theme::line);
        setColour (ComboBox::textColourId, Theme::text);
        setColour (ComboBox::arrowColourId, Theme::dim);
        setColour (PopupMenu::backgroundColourId, Theme::panel);
        setColour (PopupMenu::textColourId, Theme::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent);
        setColour (PopupMenu::highlightedTextColourId, Colours::black);
        setColour (PopupMenu::headerTextColourId, Theme::dim);
        setColour (Label::textColourId, Theme::text);
        setColour (Slider::textBoxTextColourId, Theme::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (TextEditor::backgroundColourId, Theme::raised);
        setColour (TextEditor::outlineColourId, Theme::line);
        setColour (TextEditor::focusedOutlineColourId, Theme::accent);
        setColour (TextEditor::textColourId, Theme::text);
        setColour (CaretComponent::caretColourId, Theme::accent);
        setColour (ScrollBar::thumbColourId, Theme::line);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider& s) override
    {
        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
        const auto c = r.getCentre();
        const float radius = std::min (r.getWidth(), r.getHeight()) / 2.0f, thick = 4.0f;
        const float angle = start + pos * (end - start);
        const float from = s.getMinimum() < 0.0 ? (start + end) / 2.0f : start;   // bipolar knobs start at the top

        const juce::PathStrokeType stroke (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path track, value;
        track.addCentredArc (c.x, c.y, radius - thick, radius - thick, 0.0f, start, end, true);
        value.addCentredArc (c.x, c.y, radius - thick, radius - thick, 0.0f, std::min (from, angle), std::max (from, angle), true);
        g.setColour (Theme::line);
        g.strokePath (track, stroke);
        g.setColour (s.isEnabled() ? Theme::accent : Theme::dim);
        g.strokePath (value, stroke);

        const float cap = radius * 0.62f;
        g.setColour (Theme::raised);
        g.fillEllipse (c.x - cap, c.y - cap, cap * 2.0f, cap * 2.0f);
        g.setColour (s.isEnabled() ? Theme::text : Theme::dim);
        g.drawLine ({ c.getPointOnCircumference (cap * 0.25f, angle), c.getPointOnCircumference (cap * 0.85f, angle) }, 2.0f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const float corner = std::min (r.getHeight() / 2.0f, 8.0f);
        g.setColour (colour.brighter (over ? 0.08f : 0.0f).darker (down ? 0.15f : 0.0f).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle (r, corner);
        if (! b.getToggleState())
        {
            g.setColour (Theme::line);
            g.drawRoundedRectangle (r, corner, 1.0f);
        }
    }

    juce::Font getTextButtonFont (juce::TextButton&, int height) override { return Theme::font (std::min (14.0f, height * 0.55f)); }
};

// A toggle button with a text label: amber when on.
inline void makePill (juce::TextButton& b, const juce::String& text, const juce::String& tooltip = {})
{
    b.setButtonText (text);
    b.setClickingTogglesState (true);
    b.setTooltip (tooltip);
}

// One of n steps, drawn as a row of segments filled up to the chosen one:
// a kit piece's pattern variation.
class StepSlider : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onChange;

    void setSteps (int n) { steps = std::max (1, n); value = std::min (value, steps - 1); repaint(); }
    void setValue (int v) { value = juce::jlimit (0, steps - 1, v); repaint(); }
    int getValue() const { return value; }

    void paint (juce::Graphics& g) override
    {
        const float gap = 4.0f, w = (getWidth() - gap * (steps - 1)) / (float) steps;
        for (int i = 0; i < steps; ++i)
        {
            const juce::Rectangle<float> r (i * (w + gap), 0.0f, w, (float) getHeight());
            g.setColour (i <= value ? (isEnabled() ? Theme::accent : Theme::dim) : Theme::raised);
            g.fillRoundedRectangle (r, 3.0f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override { pick (e.x); }
    void mouseDrag (const juce::MouseEvent& e) override { pick (e.x); }

private:
    void pick (int x)
    {
        const int v = juce::jlimit (0, steps - 1, x * steps / std::max (1, getWidth()));
        if (v != value && isEnabled())
        {
            setValue (v);
            if (onChange) onChange (v);
        }
    }
    int steps = 1, value = 0;
};

// Simple <-> complex across, soft <-> loud upwards.
class XYPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onDragStart;
    std::function<void (float, float)> onChange;

    void setXY (float newX, float newY) { x = newX; y = newY; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (Theme::line);
        for (int i = 1; i < 4; ++i)
        {
            g.drawVerticalLine ((int) (r.getWidth() * i / 4), 6.0f, r.getHeight() - 6.0f);
            g.drawHorizontalLine ((int) (r.getHeight() * i / 4), 6.0f, r.getWidth() - 6.0f);
        }
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.0f));
        g.drawText ("Loud", r.reduced (8.0f), juce::Justification::centredTop);
        g.drawText ("Soft", r.reduced (8.0f), juce::Justification::centredBottom);
        g.drawText ("Simple", r.reduced (8.0f), juce::Justification::centredLeft);
        g.drawText ("Complex", r.reduced (8.0f), juce::Justification::centredRight);

        const auto p = puck();
        g.setColour (Theme::accent.withAlpha (0.25f));
        g.fillEllipse (p.x - 16.0f, p.y - 16.0f, 32.0f, 32.0f);
        g.setColour (Theme::accent);
        g.fillEllipse (p.x - 8.0f, p.y - 8.0f, 16.0f, 16.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onDragStart) onDragStart();
        move (e.position);
    }
    void mouseDrag (const juce::MouseEvent& e) override { move (e.position); }

private:
    juce::Point<float> puck() const
    {
        const float m = 12.0f;
        return { m + x * (getWidth() - 2 * m), m + (1.0f - y) * (getHeight() - 2 * m) };
    }
    void move (juce::Point<float> p)
    {
        const float m = 12.0f;
        x = juce::jlimit (0.0f, 1.0f, (p.x - m) / (getWidth() - 2 * m));
        y = juce::jlimit (0.0f, 1.0f, 1.0f - (p.y - m) / (getHeight() - 2 * m));
        repaint();
        if (onChange) onChange (x, y);
    }
    float x = 0.5f, y = 0.5f;
};

// A padlock toggle: a locked setting keeps its value when a preset is chosen.
class LockButton : public juce::Button
{
public:
    LockButton() : juce::Button ("lock")
    {
        setClickingTogglesState (true);
        setTooltip ("Keep this value when you choose a preset");
    }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f);
        const auto body = r.withTrimmedTop (r.getHeight() * 0.45f);
        const float shackleW = body.getWidth() * 0.6f;
        juce::Path shackle;
        const float lift = getToggleState() ? 0.0f : r.getHeight() * 0.12f;   // open when unlocked
        shackle.addCentredArc (body.getCentreX() + (getToggleState() ? 0.0f : shackleW * 0.3f), body.getY() - lift,
                               shackleW / 2.0f, r.getHeight() * 0.32f, 0.0f, -juce::MathConstants<float>::halfPi,
                               juce::MathConstants<float>::halfPi, true);
        const auto colour = getToggleState() ? Theme::accent : (over ? Theme::text : Theme::dim);
        g.setColour (colour);
        g.strokePath (shackle, juce::PathStrokeType (1.6f));
        g.fillRoundedRectangle (body, 2.0f);
    }
};

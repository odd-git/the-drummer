#pragma once

#include "DrummerStyle.h"
#include "Widgets.h"

// Genres, then the drummers of the chosen genre with their description.
// Clicking a drummer chooses it.
class Library : public juce::Component
{
public:
    explicit Library (const DrummerLibrary&);

    std::function<void (const juce::String& id)> onChoose;
    void setCurrent (const juce::String& id);   // highlights it and shows its genre

    void paint (juce::Graphics&) override;
    void resized() override;

    // The round picture with the drummer's initial, also used in the header.
    static void drawAvatar (juce::Graphics&, juce::Rectangle<float>, const DrummerStyle&, bool highlighted);

private:
    struct Card : juce::Component
    {
        Card (Library& l, const DrummerStyle& s) : library (l), style (s) {}
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override;
        int heightFor (int width) const;
        Library& library;
        const DrummerStyle& style;
    };

    void showGenre (const juce::String&);

    const DrummerLibrary& drummers;
    juce::OwnedArray<juce::TextButton> genreButtons;
    juce::OwnedArray<Card> cards;
    juce::Component cardHolder;
    juce::Viewport viewport;
    juce::String genre, current;
};

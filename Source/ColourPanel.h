#pragma once

#include "Widgets.h"

/** A palette of ready-made colours, and the hex code of the colour in use to copy or to paste over. */
class ColourPalette final : public juce::Component
{
public:
    static constexpr int numColours = 16, width = 300, height = 142;

    ColourPalette (const juce::String& name, const std::array<juce::uint32, numColours>& colours);

    std::function<void (juce::Colour)> onChange;

    void setColour (juce::Colour newColour);

    /** The colour written as RRGGBB, with or without a # in front. */
    static std::optional<juce::Colour> parse (const juce::String& text);

    static juce::String toHex (juce::Colour colour)     { return "#" + colour.toDisplayString (false); }

    void resized() override;

private:
    struct Swatch final : public juce::Button
    {
        explicit Swatch (juce::Colour);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        juce::Colour colour;
    };

    void choose (juce::Colour newColour);

    juce::Colour colour;
    juce::Label title, message;
    juce::OwnedArray<Swatch> swatches;
    juce::TextEditor hexField;
    FlatButton copyButton, pasteButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ColourPalette)
};

/** The two palettes of the display: one for the background and one for the waveform. */
class ColourPanel final : public juce::Component
{
public:
    ColourPanel (juce::Colour background, juce::Colour waveform);

    std::function<void (juce::Colour background, juce::Colour waveform)> onChange;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Colour background, waveform;
    ColourPalette backgroundPalette, waveformPalette;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ColourPanel)
};

#pragma once

#include "Kit.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace Colours
{
    const juce::Colour frame      { 0xffc6c9c7 }, panel      { 0xffd9dbd9 }, padTray   { 0xffaeb2b0 },
                       text       { 0xff222426 }, bezel      { 0xff26282a }, lcd       { 0xffb9d6d0 },
                       lcdText    { 0xff12292b }, lcdLine    { 0xff2f4f52 }, lcdError  { 0xffa3201a },
                       button     { 0xffe6e7e5 }, border     { 0xff8b8e8d }, field     { 0xfff1f2f0 },
                       accent     { 0xffb3261e }, accentEdge { 0xff8e1c16 }, divider   { 0xffa5a9a7 },
                       pad        { 0xff3b3e41 }, padSilent  { 0xff62666a }, padShadow { 0xff1d1f21 },
                       padText    { 0xffe3e5e6 }, padButton  { 0xff4d5053 }, mute      { 0xfff0a020 },
                       solo       { 0xff7fd0e8 }, onBright   { 0xff1b1c1d }, knob      { 0xff34373a },
                       knobEdge   { 0xff9da19f }, curve      { 0xffff6a5e }, wave      { 0xffa9c9c3 },
                       loopZone   { 0xff7fb0ab }, zeroLine   { 0xff4d7375 };
}

/** The colours of the display. The user chooses the background and the waveform; the others go with the background. */
struct LcdColours
{
    static LcdColours make (juce::Colour background, juce::Colour waveform);

    juce::Colour background, waveform, text, line, error, waveArea, loopZone, zeroLine;

    bool operator== (const LcdColours&) const = default;
};

juce::Font uiFont (float height, bool bold = false);
juce::Font lcdFont (float height);
juce::String dbText (float db);

class BDrumpcLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    BDrumpcLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
};

/** A flat button with a border, drawn in the colours it is given. */
class FlatButton final : public juce::Button
{
public:
    struct Style
    {
        juce::Colour background, border, text, backgroundOn, borderOn, textOn;
    };

    FlatButton (const juce::String& label, Style style, juce::Font font);

    /** Shows a second, smaller line under the text. */
    void setSubtitle (const juce::String& newSubtitle);

    void setStyle (const Style& newStyle);

    static Style panelStyle();
    static Style lcdStyle (const LcdColours& colours);
    static Style padStyle (juce::Colour onColour);

private:
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    Style style;
    juce::Font font;
    juce::String subtitle;
};

/** A row of buttons of which one is on, such as LP / HP / BP. */
class ChoiceRow final : public juce::Component
{
public:
    /** Each width is in pixels. The names are read by screen readers. */
    ChoiceRow (const juce::StringArray& labels, const juce::StringArray& names, int buttonWidth, int gap);

    std::function<void (int)> onChange;

    void setSelected (int index);       // -1 for none
    void setButtonEnabled (int index, bool enabled);
    void resized() override;

private:
    int buttonWidth, gap;
    juce::OwnedArray<FlatButton> buttons;
};

/** A knob with its name, its value and, if it can be modulated, the buttons that assign the 4 LFOs. */
class KnobCell final : public juce::Component
{
public:
    KnobCell (const juce::String& name, bool canBeModulated);

    static constexpr int width = 74, height = 126;

    std::function<void()> onChange;
    std::function<void (int)> onAssign;     // called with the index of the LFO

    /** A slider that can be drawn in another position than its value. */
    struct Knob final : public juce::Slider
    {
        using Slider::Slider;
        std::optional<float> shownPosition;     // 0 to 1
    };

    Knob slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };

    void setValueText (const juce::String& text);
    void setAssigned (int lfo, bool assigned);

    /** Positions of the knob from 0 to 1: the furthest that the LFOs reach, and where they are now. */
    struct Modulation
    {
        float lowest, highest, now;
        bool operator== (const Modulation&) const = default;
    };

    /** Shows the range as an arc around the knob, which turns to follow the movement. Its value stays the same. */
    void setModulation (std::optional<Modulation>);

    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    juce::Label nameLabel, valueLabel;
    juce::OwnedArray<FlatButton> lfoButtons;
    std::optional<Modulation> modulation;
};

/** The ADSR as a curve, with the longer attack of the lightest hit as a dashed line. */
class EnvelopeView final : public juce::Component
{
public:
    void setSettings (const Dsp::Envelope::Settings& settings, float extraAttack);
    void paint (juce::Graphics&) override;

private:
    Dsp::Envelope::Settings settings {};
    float extraAttack = 0.0f;
};

/** The velocity curve. Dragging its point changes it. */
class VelocityView final : public juce::Component
{
public:
    std::function<void (float, float)> onChange;

    void setPoint (float x, float y);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> plot() const     { return getLocalBounds().toFloat().reduced (6.0f); }

    juce::Point<float> point { 0.5f, 0.5f };
};

/** The shape and the intensity of an LFO. */
class LfoView final : public juce::Component
{
public:
    void setShape (Dsp::Wave wave, float intensity);
    void paint (juce::Graphics&) override;

private:
    Dsp::Wave wave = Dsp::Wave::sine;
    float intensity = 0.0f;
};

/** One of the 16 pads. */
class PadButton final : public juce::Component
{
public:
    PadButton();

    std::function<void()> onHit, onRelease;
    FlatButton muteButton, soloButton;

    struct Content
    {
        juce::String id, note, sampleName, output;
        bool selected = false, silent = false, mute = false, solo = false;
        bool dropTarget = false;            // a slice is being dragged over the pad

        bool operator== (const Content&) const = default;
    };

    void setContent (const Content& newContent);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    Content content;
};

/** The list opened by "Choked by": the other 63 pads, any number of which can be ticked. */
class ChokeList final : public juce::Component
{
public:
    ChokeList();

    std::function<void (uint64_t)> onChange;
    std::function<void()> onClose;

    void show (int pad, uint64_t chokedBy, const Kit& kit);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    uint64_t mask = 0;
    FlatButton noneButton, closeButton;
    juce::Viewport viewport;
    juce::Component rows;
    juce::OwnedArray<juce::ToggleButton> toggles;
};

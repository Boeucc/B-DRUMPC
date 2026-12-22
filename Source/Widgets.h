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
                       knobEdge   { 0xff9da19f };
}

juce::Font uiFont (float height, bool bold = false);
juce::Font lcdFont (float height);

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

    static Style panelStyle();
    static Style lcdStyle();
    static Style padStyle (juce::Colour onColour);

private:
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    Style style;
    juce::Font font;
};

/** One of the 16 pads. */
class PadButton final : public juce::Component
{
public:
    PadButton();

    std::function<void()> onHit;
    FlatButton muteButton, soloButton;

    struct Content
    {
        juce::String id, note, sampleName, output;
        bool selected = false, silent = false, mute = false, solo = false;

        bool operator== (const Content&) const = default;
    };

    void setContent (const Content& newContent);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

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

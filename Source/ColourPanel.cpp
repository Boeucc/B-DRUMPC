#include "ColourPanel.h"

namespace
{
    // Each palette starts with the original colour.
    const std::array<juce::uint32, ColourPalette::numColours> backgrounds {
        0xffb9d6d0, 0xffc8d5a0, 0xff9fc54d, 0xffe8c15a, 0xfff0a55a, 0xffe6e7e5, 0xffa9c7e8, 0xffd9b8d8,
        0xff12292b, 0xff101820, 0xff000000, 0xff26282a, 0xff1b2a4a, 0xff2b1b3d, 0xff3a1512, 0xff17331f
    };
    const std::array<juce::uint32, ColourPalette::numColours> waveforms {
        0xff12292b, 0xff000000, 0xff3b3e41, 0xff1f3f8f, 0xff0f6b3a, 0xff6a1f7a, 0xffb3261e, 0xffc75a00,
        0xffffffff, 0xff7fe0d0, 0xff6cf06c, 0xffd8f04a, 0xffffc928, 0xffff8a3c, 0xffff6a5e, 0xff5cc8ff
    };
}

//==============================================================================
ColourPalette::Swatch::Swatch (juce::Colour c) : Button (toHex (c)), colour (c) {}

void ColourPalette::Swatch::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto area = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (colour);
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (getToggleState() ? Colours::accent : highlighted ? Colours::text : Colours::border);
    g.drawRoundedRectangle (area, 4.0f, getToggleState() ? 3.0f : 1.0f);
}

ColourPalette::ColourPalette (const juce::String& name, const std::array<juce::uint32, numColours>& colours)
    : copyButton ("Copy", FlatButton::panelStyle(), uiFont (14.0f, true)),
      pasteButton ("Paste", FlatButton::panelStyle(), uiFont (14.0f, true))
{
    for (auto* label : { &title, &message })
    {
        label->setBorderSize ({});
        label->setFont (uiFont (label == &title ? 16.0f : 13.0f, true));
        addAndMakeVisible (label);
    }

    title.setText (name, juce::dontSendNotification);
    message.setJustificationType (juce::Justification::centredRight);
    message.setColour (juce::Label::textColourId, Colours::accent);

    for (const auto c : colours)
    {
        auto* swatch = swatches.add (new Swatch (juce::Colour (c)));
        swatch->onClick = [this, swatch] { choose (swatch->colour); };
        addAndMakeVisible (swatch);
    }

    hexField.setTitle (name + " hex colour");
    hexField.setFont (uiFont (15.0f));
    hexField.setJustification (juce::Justification::centredLeft);
    hexField.setSelectAllWhenFocused (true);

    // A whole code counts as soon as it is there. Anything else goes back to the colour in use.
    hexField.onTextChange = [this]
    {
        if (const auto typed = parse (hexField.getText()); typed.has_value() && *typed != colour)
            choose (*typed);
    };
    hexField.onReturnKey = hexField.onFocusLost = [this] { hexField.setText (toHex (colour), false); };
    addAndMakeVisible (hexField);

    copyButton.setTitle ("Copy the " + name.toLowerCase() + " colour");
    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (toHex (colour));
        message.setText ("Copied", juce::dontSendNotification);
    };
    addAndMakeVisible (copyButton);

    pasteButton.setTitle ("Paste the " + name.toLowerCase() + " colour");
    pasteButton.onClick = [this]
    {
        if (const auto pasted = parse (juce::SystemClipboard::getTextFromClipboard()))
            choose (*pasted);
        else
            message.setText ("Not a hex color", juce::dontSendNotification);
    };
    addAndMakeVisible (pasteButton);

    setSize (width, height);
}

std::optional<juce::Colour> ColourPalette::parse (const juce::String& text)
{
    const auto digits = text.trim().trimCharactersAtStart ("#");

    if (digits.length() != 6 || ! digits.containsOnly ("0123456789abcdefABCDEF"))
        return {};

    return juce::Colour (0xff000000u | (juce::uint32) digits.getHexValue32());
}

void ColourPalette::setColour (juce::Colour newColour)
{
    colour = newColour;
    message.setText ({}, juce::dontSendNotification);

    if (parse (hexField.getText()) != colour)
        hexField.setText (toHex (colour), false);

    for (auto* swatch : swatches)
        swatch->setToggleState (swatch->colour == colour, juce::dontSendNotification);
}

void ColourPalette::choose (juce::Colour newColour)
{
    setColour (newColour);
    onChange (newColour);
}

void ColourPalette::resized()
{
    title.setBounds (0, 0, 130, 22);
    message.setBounds (130, 0, width - 130, 22);

    for (int i = 0; i < swatches.size(); ++i)
        swatches[i]->setBounds (i % 8 * 38 - 2, 26 + i / 8 * 38, 36, 36);

    hexField.setBounds (0, 110, 130, 28);
    copyButton.setBounds (140, 110, 76, 28);
    pasteButton.setBounds (224, 110, 76, 28);
}

//==============================================================================
ColourPanel::ColourPanel (juce::Colour b, juce::Colour w)
    : background (b), waveform (w), backgroundPalette ("Background", backgrounds), waveformPalette ("Waveform", waveforms)
{
    backgroundPalette.setColour (background);
    waveformPalette.setColour (waveform);
    backgroundPalette.onChange = [this] (juce::Colour c) { background = c; onChange (background, waveform); };
    waveformPalette.onChange = [this] (juce::Colour c) { waveform = c; onChange (background, waveform); };
    addAndMakeVisible (backgroundPalette);
    addAndMakeVisible (waveformPalette);
    setSize (ColourPalette::width * 2 + 56, ColourPalette::height + 24);
}

void ColourPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::divider);
    g.fillRect (getWidth() / 2, 12, 1, getHeight() - 24);
}

void ColourPanel::resized()
{
    backgroundPalette.setTopLeftPosition (14, 12);
    waveformPalette.setTopLeftPosition (getWidth() - 14 - ColourPalette::width, 12);
}

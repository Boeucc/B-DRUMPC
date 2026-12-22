#include "Widgets.h"

juce::Font uiFont (float height, bool bold)
{
    return juce::Font (juce::FontOptions ("Arial Narrow", height * 1.15f, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font lcdFont (float height)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height * 1.15f, juce::Font::plain));
}

//==============================================================================
BDrumpcLookAndFeel::BDrumpcLookAndFeel()
{
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::PopupMenu::backgroundColourId, Colours::field);
    setColour (juce::PopupMenu::textColourId, Colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::ToggleButton::textColourId, Colours::text);
    setColour (juce::ToggleButton::tickColourId, Colours::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, Colours::border);
    setColour (juce::Slider::trackColourId, Colours::accent);
    setColour (juce::Slider::backgroundColourId, Colours::border);
    setColour (juce::Slider::thumbColourId, Colours::accent);
    setColour (juce::ScrollBar::thumbColourId, Colours::border);
}

void BDrumpcLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                           float startAngle, float endAngle, juce::Slider&)
{
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto size = juce::jmin (area.getWidth(), area.getHeight());
    const auto unit = size / 48.0f;
    const auto circle = area.withSizeKeepingCentre (size, size);
    const auto centre = juce::Point<float> (circle.getCentreX(), circle.getY() + 23.0f * unit);

    g.setColour (Colours::knobEdge);
    g.fillEllipse (juce::Rectangle<float> (42.0f * unit, 42.0f * unit).withCentre (centre.translated (0.0f, 2.0f * unit)));
    g.setColour (Colours::knob);
    g.fillEllipse (juce::Rectangle<float> (40.0f * unit, 40.0f * unit).withCentre (centre));

    const auto angle = startAngle + position * (endAngle - startAngle);
    juce::Path pointer;
    pointer.startNewSubPath (centre.getPointOnCircumference (8.0f * unit, angle));
    pointer.lineTo (centre.getPointOnCircumference (17.0f * unit, angle));
    g.setColour (juce::Colours::white);
    g.strokePath (pointer, { 3.0f * unit, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
}

void BDrumpcLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox&)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
    g.setColour (Colours::field);
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (Colours::border);
    g.drawRoundedRectangle (area, 4.0f, 1.0f);

    juce::Path arrow;
    const auto x = static_cast<float> (width) - 17.0f, y = static_cast<float> (height) * 0.5f - 2.0f;
    arrow.startNewSubPath (x, y);
    arrow.lineTo (x + 4.5f, y + 4.5f);
    arrow.lineTo (x + 9.0f, y);
    g.setColour (Colours::text);
    g.strokePath (arrow, juce::PathStrokeType (1.8f));
}

juce::Font BDrumpcLookAndFeel::getComboBoxFont (juce::ComboBox&)   { return uiFont (13.0f, true); }
juce::Font BDrumpcLookAndFeel::getPopupMenuFont()                  { return uiFont (14.0f); }

void BDrumpcLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (18));
    label.setFont (getComboBoxFont (box));
    label.setBorderSize ({ 0, 2, 0, 0 });
}

//==============================================================================
FlatButton::FlatButton (const juce::String& label, Style s, juce::Font f)
    : Button (label), style (s), font (std::move (f))
{
    setButtonText (label);
}

FlatButton::Style FlatButton::panelStyle()
{
    return { Colours::button, Colours::border, Colours::text, Colours::accent, Colours::accentEdge, juce::Colours::white };
}

FlatButton::Style FlatButton::lcdStyle()
{
    return { juce::Colours::transparentBlack, Colours::lcdLine, Colours::lcdText, Colours::lcdText, Colours::lcdLine, Colours::lcd };
}

FlatButton::Style FlatButton::padStyle (juce::Colour onColour)
{
    return { Colours::padButton, Colours::padButton, juce::Colours::white, onColour, onColour, Colours::onBright };
}

void FlatButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto on = getToggleState();
    const auto area = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (on ? style.backgroundOn : style.background);
    g.fillRoundedRectangle (area, 4.0f);

    if (highlighted || down)
    {
        g.setColour (juce::Colours::black.withAlpha (down ? 0.2f : 0.07f));
        g.fillRoundedRectangle (area, 4.0f);
    }

    g.setColour (on ? style.borderOn : style.border);
    g.drawRoundedRectangle (area, 4.0f, 1.0f);
    g.setColour (on ? style.textOn : style.text);
    g.setFont (font);
    g.drawText (getButtonText(), getLocalBounds().reduced (3, 0), juce::Justification::centred);
}

//==============================================================================
PadButton::PadButton()
    : muteButton ("M", FlatButton::padStyle (Colours::mute), uiFont (12.0f, true)),
      soloButton ("S", FlatButton::padStyle (Colours::solo), uiFont (12.0f, true))
{
    addAndMakeVisible (muteButton);
    addAndMakeVisible (soloButton);
}

void PadButton::setContent (const Content& newContent)
{
    if (content == newContent)
        return;

    content = newContent;
    setTitle ("Pad " + content.id + " " + content.sampleName);
    muteButton.setTitle ("Mute " + content.id);
    soloButton.setTitle ("Solo " + content.id);
    muteButton.setToggleState (content.mute, juce::dontSendNotification);
    soloButton.setToggleState (content.solo, juce::dontSendNotification);
    repaint();
}

void PadButton::paint (juce::Graphics& g)
{
    // The component is 4 px larger than the pad on every side, to leave room for the selection ring.
    const auto area = getLocalBounds().toFloat().reduced (4.0f);

    g.setColour (Colours::padShadow);
    g.fillRoundedRectangle (area.translated (0.0f, 3.0f), 6.0f);

    if (content.selected)
    {
        g.setColour (Colours::accent);
        g.fillRoundedRectangle (area.expanded (3.0f), 8.0f);
    }

    g.setColour (content.silent ? Colours::padSilent : Colours::pad);
    g.fillRoundedRectangle (area, 6.0f);

    auto inner = area.reduced (10.0f, 8.0f);
    const auto top = inner.removeFromTop (16.0f);
    g.setColour (Colours::padText);
    g.setFont (uiFont (12.0f, true));
    g.drawText (content.id, top, juce::Justification::centredLeft);
    g.drawText (content.note, top, juce::Justification::centredRight);
    g.drawText (content.output, inner.removeFromBottom (24.0f), juce::Justification::centredLeft);

    g.setColour (juce::Colours::white);
    g.setFont (uiFont (16.0f, true));
    g.drawFittedText (content.sampleName, inner.withTrimmedTop (3.0f).toNearestInt(), juce::Justification::topLeft, 2, 0.9f);
}

void PadButton::resized()
{
    auto row = getLocalBounds().reduced (12).removeFromBottom (24);
    soloButton.setBounds (row.removeFromRight (26));
    row.removeFromRight (4);
    muteButton.setBounds (row.removeFromRight (26));
}

void PadButton::mouseDown (const juce::MouseEvent&)
{
    if (onHit != nullptr)
        onHit();
}

//==============================================================================
ChokeList::ChokeList()
    : noneButton ("None", FlatButton::panelStyle(), uiFont (13.0f, true)),
      closeButton ("Close", FlatButton::panelStyle(), uiFont (13.0f, true))
{
    addAndMakeVisible (noneButton);
    addAndMakeVisible (closeButton);
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&rows, false);
    viewport.setScrollBarsShown (true, false);

    for (int i = 0; i < Kit::numPads; ++i)
    {
        auto* toggle = toggles.add (new juce::ToggleButton());
        rows.addAndMakeVisible (toggle);
        toggle->onClick = [this, i, toggle]
        {
            mask = toggle->getToggleState() ? (mask | Kit::bit (i)) : (mask & ~Kit::bit (i));
            onChange (mask);
        };
    }

    noneButton.onClick = [this]
    {
        for (auto* toggle : toggles)
            toggle->setToggleState (false, juce::dontSendNotification);

        mask = 0;
        onChange (mask);
    };

    closeButton.onClick = [this] { onClose(); };
}

void ChokeList::show (int pad, uint64_t chokedBy, const Kit& kit)
{
    mask = chokedBy;
    int y = 0;

    for (int i = 0; i < Kit::numPads; ++i)
    {
        const auto sample = kit.getSample (i);
        auto* toggle = toggles[i];
        toggle->setButtonText (Kit::padName (i) + " " + (sample != nullptr ? sample->name : juce::String ("Empty")));
        toggle->setToggleState ((mask & Kit::bit (i)) != 0, juce::dontSendNotification);
        toggle->setVisible (i != pad);
        toggle->setBounds (0, y, 200, 28);

        if (i != pad)
            y += 28;
    }

    rows.setSize (200, y);
    viewport.setViewPosition (0, 0);
    setVisible (true);
    toFront (false);
}

void ChokeList::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Colours::field);
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (Colours::border);
    g.drawRoundedRectangle (area, 4.0f, 1.0f);
}

void ChokeList::resized()
{
    auto area = getLocalBounds().reduced (8);
    auto top = area.removeFromTop (28);
    noneButton.setBounds (top.removeFromLeft (56));
    closeButton.setBounds (top.removeFromRight (56));
    area.removeFromTop (6);
    viewport.setBounds (area);
}

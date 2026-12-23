#include "Widgets.h"

LcdColours LcdColours::make (juce::Colour background, juce::Colour waveform)
{
    if (background == Colours::lcd)
        return { background, waveform, Colours::lcdText, Colours::lcdLine, Colours::lcdError, Colours::wave, Colours::loopZone, Colours::zeroLine };

    // The text stays readable on any background.
    const auto isDark = background.getPerceivedBrightness() < 0.5f;
    const auto text = isDark ? juce::Colour (0xffeaf3f1) : Colours::lcdText;

    return { background, waveform, text,
             text.interpolatedWith (background, 0.2f),
             isDark ? juce::Colour (0xffff8a80) : Colours::lcdError,
             background.interpolatedWith (text, 0.09f),
             background.interpolatedWith (text, 0.3f),
             background.interpolatedWith (text, 0.6f) };
}

juce::Font uiFont (float height, bool bold)
{
    return juce::Font (juce::FontOptions ("Arial Narrow", height * 1.15f, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font lcdFont (float height)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height * 1.15f, juce::Font::plain));
}

juce::String dbText (float db)
{
    return db <= Kit::minDb ? "-inf dB" : (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
}

//==============================================================================
BDrumpcLookAndFeel::BDrumpcLookAndFeel()
{
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::ComboBox::backgroundColourId, Colours::field);
    setColour (juce::ComboBox::outlineColourId, Colours::border);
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
    setColour (juce::TextEditor::backgroundColourId, Colours::field);
    setColour (juce::TextEditor::textColourId, Colours::text);
    setColour (juce::TextEditor::outlineColourId, Colours::border);
    setColour (juce::TextEditor::focusedOutlineColourId, Colours::accent);
    setColour (juce::TextEditor::highlightColourId, Colours::accent.withAlpha (0.3f));
    setColour (juce::CaretComponent::caretColourId, Colours::text);
}

namespace
{
    struct KnobCircle { juce::Point<float> centre; float unit; };

    /** The centre of a knob, and the size of its drawing: its radius is 20 units. */
    KnobCircle knobCircle (juce::Rectangle<float> area)
    {
        const auto size = juce::jmin (area.getWidth(), area.getHeight());
        const auto square = area.withSizeKeepingCentre (size, size);
        return { { square.getCentreX(), square.getY() + 23.0f * size / 48.0f }, size / 48.0f };
    }
}

void BDrumpcLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                           float startAngle, float endAngle, juce::Slider& slider)
{
    if (const auto* knob = dynamic_cast<const KnobCell::Knob*> (&slider))
        position = knob->shownPosition.value_or (position);

    const auto [centre, unit] = knobCircle (juce::Rectangle<int> (x, y, width, height).toFloat());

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

void BDrumpcLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (area, 4.0f, 1.0f);

    juce::Path arrow;
    const auto x = static_cast<float> (width) - 17.0f, y = static_cast<float> (height) * 0.5f - 2.0f;
    arrow.startNewSubPath (x, y);
    arrow.lineTo (x + 4.5f, y + 4.5f);
    arrow.lineTo (x + 9.0f, y);
    g.setColour (box.findColour (juce::ComboBox::textColourId));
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

FlatButton::Style FlatButton::lcdStyle (const LcdColours& colours)
{
    return { juce::Colours::transparentBlack, colours.line, colours.text, colours.text, colours.line, colours.background };
}

void FlatButton::setStyle (const Style& newStyle)
{
    style = newStyle;
    repaint();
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

    auto textArea = getLocalBounds().reduced (3, 0);

    if (subtitle.isNotEmpty())
    {
        textArea = textArea.withSizeKeepingCentre (textArea.getWidth(), 34);
        g.drawText (getButtonText(), textArea.removeFromTop (18), juce::Justification::centred);
        g.setFont (font.withHeight (font.getHeight() * 0.8f));
    }

    g.drawFittedText (subtitle.isNotEmpty() ? subtitle : getButtonText(), textArea, juce::Justification::centred, 1, 0.75f);
}

void FlatButton::setSubtitle (const juce::String& newSubtitle)
{
    if (subtitle != newSubtitle)
    {
        subtitle = newSubtitle;
        repaint();
    }
}

//==============================================================================
ChoiceRow::ChoiceRow (const juce::StringArray& labels, const juce::StringArray& names, int widthOfButton, int gapBetween)
    : buttonWidth (widthOfButton), gap (gapBetween)
{
    for (int i = 0; i < labels.size(); ++i)
    {
        auto* button = buttons.add (new FlatButton (labels[i], FlatButton::panelStyle(), uiFont (13.0f, true)));
        button->setTitle (names[i]);
        button->onClick = [this, i] { onChange (i); };
        addAndMakeVisible (button);
    }

    setSize (labels.size() * (buttonWidth + gap) - gap, 28);
}

void ChoiceRow::setSelected (int index)
{
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState (i == index, juce::dontSendNotification);
}

void ChoiceRow::setButtonEnabled (int index, bool enabled)
{
    buttons[index]->setEnabled (enabled);
    buttons[index]->setAlpha (enabled ? 1.0f : 0.45f);
}

void ChoiceRow::resized()
{
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds (i * (buttonWidth + gap), 0, buttonWidth, getHeight());
}

//==============================================================================
KnobCell::KnobCell (const juce::String& name, bool canBeModulated)
{
    for (auto* label : { &nameLabel, &valueLabel })
    {
        label->setJustificationType (juce::Justification::centred);
        label->setBorderSize ({});
        label->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    }

    nameLabel.setText (name, juce::dontSendNotification);
    nameLabel.setFont (uiFont (14.0f, true));
    valueLabel.setFont (uiFont (13.0f, true));

    slider.setTitle (name);
    slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    slider.onValueChange = [this] { onChange(); };
    addAndMakeVisible (slider);

    if (canBeModulated)
        for (int i = 0; i < Pad::numLfos; ++i)
        {
            const auto number = juce::String (i + 1);
            auto* button = lfoButtons.add (new FlatButton (number, FlatButton::panelStyle(), uiFont (12.0f, true)));
            button->setTitle ("Assign LFO " + number + " to " + name);
            button->onClick = [this, i] { onAssign (i); };
            addAndMakeVisible (button);
        }

    setSize (width, height);
}

void KnobCell::setValueText (const juce::String& text)      { valueLabel.setText (text, juce::dontSendNotification); }

void KnobCell::setAssigned (int lfo, bool assigned)
{
    if (auto* button = lfoButtons[lfo])
        button->setToggleState (assigned, juce::dontSendNotification);
}

void KnobCell::setModulation (std::optional<Modulation> newModulation)
{
    if (std::exchange (modulation, newModulation) == newModulation)
        return;

    slider.shownPosition = modulation.has_value() ? std::optional (modulation->now) : std::nullopt;
    repaint (slider.getBounds());
}

void KnobCell::paintOverChildren (juce::Graphics& g)
{
    if (! modulation.has_value())
        return;

    const auto [centre, unit] = knobCircle (slider.getBounds().toFloat());
    const auto range = slider.getRotaryParameters();
    const auto radius = 21.7f * unit;

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                       juce::jmap (modulation->lowest, range.startAngleRadians, range.endAngleRadians),
                       juce::jmap (modulation->highest, range.startAngleRadians, range.endAngleRadians), true);
    g.setColour (Colours::accent);
    g.strokePath (arc, { 2.4f * unit, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
}

void KnobCell::resized()
{
    const auto centre = getWidth() / 2;
    nameLabel.setBounds (0, 0, getWidth(), 17);
    slider.setBounds (centre - 32, 20, 64, 64);
    valueLabel.setBounds (0, 86, getWidth(), 16);

    for (int i = 0; i < lfoButtons.size(); ++i)
        lfoButtons[i]->setBounds (centre - 35 + i * 18, 105, 16, 20);
}

//==============================================================================
namespace
{
    void drawScreen (juce::Graphics& g, juce::Rectangle<int> bounds)
    {
        g.setColour (Colours::bezel);
        g.fillRoundedRectangle (bounds.toFloat(), 4.0f);
    }
}

void EnvelopeView::setSettings (const Dsp::Envelope::Settings& newSettings, float newExtraAttack)
{
    settings = newSettings;
    extraAttack = newExtraAttack;
    repaint();
}

void EnvelopeView::paint (juce::Graphics& g)
{
    drawScreen (g, getLocalBounds());

    const auto area = getLocalBounds().toFloat().reduced (8.0f, 7.0f);
    const auto unit = area.getWidth() / 4.0f;       // attack, decay, sustain and release get a quarter each
    const auto level = [&area] (float value) { return area.getBottom() - value * area.getHeight(); };

    const auto draw = [&] (float attack)
    {
        const auto a = area.getX() + unit * juce::jmin (1.0f, Scale::timeToKnob (attack, Scale::maxAttack));
        const auto d = a + unit * Scale::timeToKnob (settings.decay, Scale::maxDecay);
        const auto s = d + unit;
        juce::Path path;
        path.startNewSubPath (area.getX(), level (0.0f));
        path.lineTo (a, level (1.0f));
        path.lineTo (d, level (settings.sustain));
        path.lineTo (s, level (settings.sustain));
        path.lineTo (s + unit * Scale::timeToKnob (settings.release, Scale::maxRelease), level (0.0f));
        return path;
    };

    const auto path = draw (settings.attack);
    g.setColour (juce::Colour (0xff4a3230));
    g.fillPath (path);
    g.setColour (Colours::curve);
    g.strokePath (path, juce::PathStrokeType (2.0f));

    if (extraAttack > 0.0f)
    {
        const float dashes[] = { 5.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, draw (settings.attack + extraAttack), dashes, 2);
        g.setColour (juce::Colours::white);
        g.fillPath (dashed);
    }
}

//==============================================================================
void VelocityView::setPoint (float x, float y)
{
    point = { x, y };
    repaint();
}

void VelocityView::paint (juce::Graphics& g)
{
    drawScreen (g, getLocalBounds());

    const auto area = plot();
    g.setColour (Colours::padButton);
    g.drawVerticalLine (juce::roundToInt (area.getCentreX()), area.getY(), area.getBottom());
    g.drawHorizontalLine (juce::roundToInt (area.getCentreY()), area.getX(), area.getRight());

    const auto place = [&area] (float x, float y) { return juce::Point<float> (area.getX() + x * area.getWidth(), area.getBottom() - y * area.getHeight()); };

    juce::Path curve;
    curve.startNewSubPath (place (0.0f, 0.0f));

    for (int i = 1; i <= 64; ++i)
        curve.lineTo (place ((float) i / 64.0f, Dsp::velocityCurve ((float) i / 64.0f, point.x, point.y)));

    g.setColour (Colours::curve);
    g.strokePath (curve, juce::PathStrokeType (2.0f));
    g.setColour (juce::Colours::white);
    g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (place (point.x, point.y)));
}

void VelocityView::mouseDown (const juce::MouseEvent& e)    { mouseDrag (e); }

void VelocityView::mouseDrag (const juce::MouseEvent& e)
{
    const auto area = plot();
    onChange (juce::jlimit (0.26f, 0.74f, (e.position.x - area.getX()) / area.getWidth()),
              juce::jlimit (0.26f, 0.74f, (area.getBottom() - e.position.y) / area.getHeight()));
}

//==============================================================================
void LfoView::setShape (Dsp::Wave newWave, float newIntensity)
{
    wave = newWave;
    intensity = newIntensity;
    repaint();
}

void LfoView::paint (juce::Graphics& g)
{
    drawScreen (g, getLocalBounds());

    const auto area = getLocalBounds().toFloat().reduced (6.0f, 8.0f);
    const auto cycles = wave == Dsp::Wave::sampleAndHold ? 8.0 : 2.0;
    const auto points = juce::roundToInt (area.getWidth()) * 2;
    juce::Path path;

    for (int i = 0; i < points; ++i)
    {
        const auto value = Dsp::lfo (wave, cycles * i / points, 5) * intensity;
        const juce::Point<float> p (area.getX() + area.getWidth() * (float) i / (float) points, area.getCentreY() - value * area.getHeight() * 0.5f);
        i == 0 ? path.startNewSubPath (p) : path.lineTo (p);
    }

    g.setColour (Colours::curve);
    g.strokePath (path, juce::PathStrokeType (2.0f));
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

    if (content.selected || content.dropTarget)
    {
        g.setColour (content.dropTarget ? Colours::mute : Colours::accent);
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

void PadButton::mouseUp (const juce::MouseEvent&)
{
    if (onRelease != nullptr)
        onRelease();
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

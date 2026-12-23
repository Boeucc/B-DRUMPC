#include "SampleDisplay.h"
#include "ColourPanel.h"

namespace
{
    constexpr float margin = 20.0f, waveWidth = WaveView::width - 2.0f * margin;
    constexpr float middle = WaveView::height * 0.5f, bottom = (float) WaveView::height;

    // Shortest slice that a cut can be dragged to.
    constexpr double minSliceSeconds = 0.005;

    juce::StringArray modeNames()   { return { "Transients", "1/4", "1/8", "1/16", "1/32" }; }

    /** The mode in use: without a tempo there is no grid. */
    int modeInUse (const SampleEdit& edit)
    {
        return edit.bpm > 0.0 ? edit.sliceMode : (int) SampleEdit::transients;
    }

    /** Converts a length in the original file to seconds as they are heard at the original pitch. */
    juce::String secondsText (int length, const SampleEdit& edit, const SampleData* played)
    {
        const auto seconds = played != nullptr && edit.length > 0
                                 ? length * played->lengthInSeconds() / edit.length : 0.0;
        return juce::String (seconds, 3) + " s";
    }
}

//==============================================================================
void WaveView::setContent (SampleData::Ptr playedSample, const Playback& newPlayback, const SampleEdit& newEdit, int newSelectedCut)
{
    sample = std::move (playedSample);
    playback = newPlayback;
    edit = newEdit;
    selectedCut = newSelectedCut;
    repaint();
}

void WaveView::setColours (const LcdColours& newColours)
{
    colours = newColours;
    repaint();
}

void WaveView::setZoom (double newZoom, double newPosition)
{
    zoom = newZoom;
    position = newPosition;
    repaint();
}

float WaveView::toX (double p) const
{
    const auto fraction = edit.length > 0 ? p / edit.length : 0.0;
    const auto offset = position * (width - width / zoom);
    return static_cast<float> ((margin + (edit.reverse ? 1.0 - fraction : fraction) * waveWidth - offset) * zoom);
}

double WaveView::fromX (float x) const
{
    const auto offset = position * (width - width / zoom);
    const auto fraction = (x / zoom + offset - margin) / waveWidth;
    return (edit.reverse ? 1.0 - fraction : fraction) * edit.length;
}

std::vector<WaveView::Grip> WaveView::getGrips() const
{
    if (edit.length == 0)
        return {};

    std::vector<Grip> grips {
        { Handle::start, { toX (leftEnd()), 6.0f } },
        { Handle::end, { toX (rightEnd()), 6.0f } }
    };

    if (playback.loop)
    {
        grips.push_back ({ Handle::loopStart, { toX (edit.reverse ? edit.loopEnd : edit.loopStart), middle } });
        grips.push_back ({ Handle::loopEnd, { toX (edit.reverse ? edit.loopStart : edit.loopEnd), middle } });
    }

    const auto longest = edit.end - edit.start;

    if (edit.fadeIn)
        grips.push_back ({ Handle::fadeIn, { toX (leftEnd() + direction() * juce::jmin (edit.fadeInLength, longest)), 5.0f } });

    if (edit.fadeOut)
        grips.push_back ({ Handle::fadeOut, { toX (rightEnd() - direction() * juce::jmin (edit.fadeOutLength, longest)), 5.0f } });

    if (edit.slice)
        for (int i = 0; i < (int) edit.cuts.size(); ++i)
            grips.push_back ({ Handle::cut, { toX (edit.cuts[(size_t) i]), bottom - 5.0f }, i });

    return grips;
}

WaveView::Grip WaveView::findGrip (juce::Point<float> mouse) const
{
    // A point can be taken anywhere along its line. Where lines are close, the nearest grip wins.
    constexpr auto reach = 9.0f;
    Grip best;
    auto bestDistance = std::numeric_limits<float>::max();

    for (const auto& grip : getGrips())
    {
        const auto delta = grip.position - mouse;
        const auto distance = delta.x * delta.x + delta.y * delta.y / 16.0f;

        // The last of equals wins, so that a fade can be taken from the start or the end.
        if (std::abs (delta.x) <= reach && distance <= bestDistance)
        {
            best = grip;
            bestDistance = distance;
        }
    }

    return best;
}

int WaveView::findSlice (juce::Point<float> mouse) const
{
    const auto p = juce::roundToInt (fromX (mouse.x));

    if (edit.slice)
        for (int i = 0; i < edit.getNumSlices(); ++i)
            if (edit.getSlice (i).contains (p))
                return i;

    return -1;
}

void WaveView::mouseDown (const juce::MouseEvent& event)
{
    dragged = findGrip (event.position);

    if (edit.slice)
        onSelectCut (dragged.cut);

    if (dragged.handle != Handle::none)
    {
        grabOffset = event.position.x - dragged.position.x;
    }
    else
    {
        draggedSlice = findSlice (event.position);

        if (draggedSlice >= 0)
            onDragSlice (draggedSlice, event.getScreenPosition(), false);
    }
}

void WaveView::mouseDrag (const juce::MouseEvent& event)
{
    if (draggedSlice >= 0)
    {
        onDragSlice (draggedSlice, event.getScreenPosition(), false);
        return;
    }

    if (dragged.handle == Handle::none || sample == nullptr)
        return;

    const auto p = juce::roundToInt (fromX (event.position.x - grabOffset));
    const auto longest = edit.end - edit.start;
    const auto reversed = edit.reverse;
    auto changed = edit;

    switch (dragged.handle)
    {
        case Handle::start:         reversed ? changed.moveEnd (p) : changed.moveStart (p); break;
        case Handle::end:           reversed ? changed.moveStart (p) : changed.moveEnd (p); break;
        case Handle::loopStart:     reversed ? changed.moveLoopEnd (p) : changed.moveLoopStart (p); break;
        case Handle::loopEnd:       reversed ? changed.moveLoopStart (p) : changed.moveLoopEnd (p); break;
        case Handle::fadeIn:        changed.fadeInLength = juce::jlimit (0, longest, (p - leftEnd()) * direction()); break;
        case Handle::fadeOut:       changed.fadeOutLength = juce::jlimit (0, longest, (rightEnd() - p) * direction()); break;
        case Handle::cut:           changed.moveCut (dragged.cut, p, juce::roundToInt (sample->sampleRate * minSliceSeconds)); break;
        case Handle::none:          break;
    }

    if (changed != edit)
        onDrag (changed);
}

void WaveView::mouseUp (const juce::MouseEvent& event)
{
    const auto slice = std::exchange (draggedSlice, -1);
    const auto handle = std::exchange (dragged, {}).handle;

    if (slice >= 0)
        onDragSlice (slice, event.getScreenPosition(), true);
    else if (handle != Handle::none && event.mouseWasDraggedSinceMouseDown())
        onDrop (handle == Handle::start || handle == Handle::end);
}

void WaveView::mouseMove (const juce::MouseEvent& event)
{
    setMouseCursor (findGrip (event.position).handle != Handle::none ? juce::MouseCursor::LeftRightResizeCursor
                    : findSlice (event.position) >= 0                ? juce::MouseCursor::DraggingHandCursor
                                                                     : juce::MouseCursor::NormalCursor);
}

void WaveView::paint (juce::Graphics& g)
{
    g.fillAll (colours.waveArea);

    const auto drawLine = [&g] (float x, float thickness)
    {
        g.fillRect (x - thickness * 0.5f, 0.0f, thickness, bottom);
    };

    const auto loopLeft = toX (edit.reverse ? edit.loopEnd : edit.loopStart), loopRight = toX (edit.reverse ? edit.loopStart : edit.loopEnd);

    if (playback.loop)
    {
        g.setColour (colours.loopZone);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (loopLeft, 0.0f, loopRight, bottom));
    }

    g.setColour (colours.zeroLine);
    g.fillRect (0.0f, middle - 0.5f, (float) width, 1.0f);

    if (sample == nullptr || edit.length == 0)
        return;

    // The waveform: two columns for each pixel, for screens with double resolution.
    const auto left = toX (leftEnd()), right = toX (rightEnd());
    const auto playedLength = sample->audio.getNumSamples();
    const auto toPlayed = [&] (float x) { return fromX (x) * playedLength / edit.length; };
    juce::RectangleList<float> inside, outside;

    for (int column = 0; column < width * 2; ++column)
    {
        const auto x = (float) column * 0.5f;
        auto a = toPlayed (x), b = toPlayed (x + 0.5f);

        if (a > b)
            std::swap (a, b);

        const auto from = juce::jmax (0, (int) std::floor (a)), to = juce::jmin (playedLength, juce::jmax ((int) std::floor (b), (int) std::floor (a) + 1));

        if (from >= to)
            continue;

        const auto extremes = sample->getExtremes (from, to);
        const auto high = juce::jlimit (-1.0f, 1.0f, extremes.getEnd() * playback.gain), low = juce::jlimit (-1.0f, 1.0f, extremes.getStart() * playback.gain);
        constexpr auto scale = middle - 3.0f;
        auto& list = x >= left && x < right ? inside : outside;
        list.addWithoutMerging ({ x, middle - high * scale - 0.5f, 0.5f, (high - low) * scale + 1.0f });
    }

    g.setColour (colours.waveform.withAlpha (0.3f));
    g.fillRectList (outside);
    g.setColour (colours.waveform);
    g.fillRectList (inside);

    // Slices.
    if (edit.slice)
    {
        g.setColour (colours.error);

        for (int i = 0; i < (int) edit.cuts.size(); ++i)
        {
            const auto x = toX (edit.cuts[(size_t) i]);

            if (i == selectedCut)
            {
                drawLine (x, 3.0f);
            }
            else
            {
                const float dashes[] { 4.0f, 3.0f };
                g.drawDashedLine ({ x, 0.0f, x, bottom }, dashes, 2, 1.5f);
            }

            juce::Path grip;
            grip.addTriangle (x - 5.0f, bottom, x + 5.0f, bottom, x, bottom - 9.0f);
            g.fillPath (grip);
        }

        if (draggedSlice >= 0 && draggedSlice < edit.getNumSlices())
        {
            const auto slice = edit.getSlice (draggedSlice);
            const auto a = toX (slice.getStart()), b = toX (slice.getEnd());
            g.setColour (colours.error.withAlpha (0.28f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (a, b), 0.0f, juce::jmax (a, b), bottom));
        }
    }

    // Fades.
    g.setColour (colours.error);

    for (const auto& grip : getGrips())
        if (grip.handle == Handle::fadeIn || grip.handle == Handle::fadeOut)
        {
            g.drawLine ({ { grip.handle == Handle::fadeIn ? left : right, bottom - 2.0f }, grip.position }, 2.0f);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (grip.position));
        }

    g.setColour (colours.text);

    // Loop: an arrow for each direction in which it plays, and a grip on each side.
    if (playback.loop)
    {
        const auto drawArrow = [&g] (float from, float to, float y)
        {
            const auto back = from < to ? -8.0f : 8.0f;
            juce::Path arrow;
            arrow.startNewSubPath (from, y);
            arrow.lineTo (to, y);
            arrow.startNewSubPath (to + back, y - 6.0f);
            arrow.lineTo (to, y);
            arrow.lineTo (to + back, y + 6.0f);
            g.strokePath (arrow, juce::PathStrokeType (2.0f));
        };

        if (loopRight - loopLeft > 24.0f)
        {
            drawArrow (loopLeft + 6.0f, loopRight - 6.0f, 20.0f);

            if (playback.alternate)
                drawArrow (loopRight - 6.0f, loopLeft + 6.0f, bottom - 18.0f);
        }

        for (const auto x : { loopLeft, loopRight })
        {
            drawLine (x, 1.0f);
            g.fillRoundedRectangle (juce::Rectangle<float> (8.0f, 22.0f).withCentre ({ x, middle }), 3.0f);
        }
    }

    // Start and end.
    drawLine (left, 2.0f);
    drawLine (right, 2.0f);
    g.fillRect (left, 0.0f, 12.0f, 12.0f);
    g.fillRect (right - 12.0f, 0.0f, 12.0f, 12.0f);
}

//==============================================================================
SampleDisplay::SampleDisplay (BDrumpcProcessor& p)
    : processor (p),
      halveButton (":2", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      doubleButton ("x2", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      clearButton ("Clear pad", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      loadButton ("Load sample", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      assignButton ("Assign to pads", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      loopButton ("Loop", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      reverseButton ("Reverse", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      normalizeButton ("Normalize", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      fadeInButton ("Fade in", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      fadeOutButton ("Fade out", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      sliceButton ("Slice", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      zoomOutButton ("-", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      zoomInButton ("+", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      colourButton ("Color", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      deleteButton ("Delete", FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      yesButton ({}, FlatButton::lcdStyle (colours), lcdFont (14.0f)),
      cancelButton ("Cancel", FlatButton::lcdStyle (colours), lcdFont (14.0f))
{
    const auto addLabel = [this] (juce::Label& label, const juce::String& text, float fontHeight, juce::Justification justification)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (lcdFont (fontHeight));
        label.setJustificationType (justification);
        label.setBorderSize ({});
        label.setInterceptsMouseClicks (false, false);
        label.setMinimumHorizontalScale (0.75f);
        addAndMakeVisible (label);
    };

    using Justify = juce::Justification;
    addLabel (nameLabel, {}, 18.0f, Justify::centredLeft);
    addLabel (bpmLabel, {}, 18.0f, Justify::centredRight);
    addLabel (channelsLabel, {}, 14.0f, Justify::centredRight);
    addLabel (volumeLabel, "Volume", 14.0f, Justify::centredRight);
    addLabel (volumeValue, {}, 14.0f, Justify::centredRight);
    addLabel (startLabel, {}, 14.0f, Justify::centredLeft);
    addLabel (endLabel, {}, 14.0f, Justify::centredRight);
    addLabel (infoLabel, {}, 14.0f, Justify::centred);
    addLabel (fromLabel, "from", 14.0f, Justify::centred);
    addLabel (messageLabel, {}, 14.0f, Justify::centred);
    addLabel (zoomLabel, "Zoom", 14.0f, Justify::centredRight);
    addLabel (zoomValue, {}, 14.0f, Justify::centred);
    addLabel (sensitivityLabel, "Sensitivity", 14.0f, Justify::centredRight);
    addLabel (sensitivityValue, {}, 14.0f, Justify::centredRight);
    addLabel (questionLabel, {}, 14.0f, Justify::centredLeft);

    for (auto* button : { &halveButton, &doubleButton, &clearButton, &loadButton, &assignButton, &loopButton, &reverseButton, &normalizeButton,
                          &fadeInButton, &fadeOutButton, &sliceButton, &zoomOutButton, &zoomInButton, &colourButton,
                          &deleteButton, &yesButton, &cancelButton })
        addAndMakeVisible (button);

    halveButton.setTitle ("Halve BPM");
    doubleButton.setTitle ("Double BPM");
    zoomOutButton.setTitle ("Zoom out");
    zoomInButton.setTitle ("Zoom in");
    deleteButton.setTitle ("Delete the selected cut");

    colourButton.setTitle ("Colors of the display");
    colourButton.onClick = [this] { showColours(); };
    loadButton.onClick = [this] { onLoad(); };
    clearButton.onClick = [this] { onClear (clearButton); };

    const auto setFactor = [this] (float factor)
    {
        auto edit = getEdit();
        edit.bpmFactor = juce::exactlyEqual (edit.bpmFactor, factor) ? 1.0f : factor;
        selectedCut = -1;
        change (edit, modeInUse (edit) == SampleEdit::transients ? Kit::Detect::nothing : Kit::Detect::cuts);
    };
    halveButton.onClick = [setFactor] { setFactor (0.5f); };
    doubleButton.onClick = [setFactor] { setFactor (2.0f); };

    //==============================================================================
    addAndMakeVisible (wave);
    wave.onDrag = [this] (const SampleEdit& edit) { change (edit); };
    wave.onDrop = [this] (bool changesTempo)
    {
        if (changesTempo)
        {
            selectedCut = -1;
            change (getEdit(), Kit::Detect::tempoAndCuts);
        }
    };
    wave.onSelectCut = [this] (int cut) { selectedCut = cut; refresh(); };
    wave.onDragSlice = [this] (int slice, juce::Point<int> screenPosition, bool dropped)
    {
        const auto pad = onDragOverPads (screenPosition, dropped);
        draggedSlice = dropped ? -1 : slice;

        if (dropped && pad >= 0)
            requestAssign ({ { slice, pad } }, 0);
        else
            refresh();
    };

    positionSlider.setRange (0.0, 1.0);
    positionSlider.setTitle ("Waveform position");
    positionSlider.onValueChange = [this] { wave.setZoom (zoom, positionSlider.getValue()); };
    addAndMakeVisible (positionSlider);

    // The level of the sample alone. The volume of the pad is in the panel on the right.
    volumeSlider.setRange (Kit::minDb, Kit::maxDb, 0.1);
    volumeSlider.setSkewFactorFromMidPoint (-12.0);
    volumeSlider.setDoubleClickReturnValue (true, 0.0);
    volumeSlider.setTitle ("Sample volume");
    volumeSlider.onValueChange = [this]
    {
        processor.kit.pads[(size_t) processor.selectedPad].sampleDb = (float) volumeSlider.getValue();
        onEdit();
    };
    addAndMakeVisible (volumeSlider);

    zoomOutButton.onClick = [this] { setZoom (zoom / 2.0); };
    zoomInButton.onClick = [this] { setZoom (zoom * 2.0); };

    //==============================================================================
    const auto addSwitch = [this] (FlatButton& button, auto toggle)
    {
        button.onClick = [this, toggle]
        {
            auto edit = getEdit();
            toggle (edit);
            change (edit);
        };
    };
    // The same setting as in the panel on the right.
    loopButton.onClick = [this]
    {
        auto& mode = processor.kit.pads[(size_t) processor.selectedPad].playbackMode;
        mode = mode == Pad::loopMode ? Pad::adsrMode : Pad::loopMode;
        onEdit();
    };
    addSwitch (reverseButton, [] (SampleEdit& e) { e.reverse = ! e.reverse; });
    addSwitch (normalizeButton, [] (SampleEdit& e) { e.normalize = ! e.normalize; });
    addSwitch (fadeInButton, [] (SampleEdit& e) { e.setFadeIn (! e.fadeIn); });
    addSwitch (fadeOutButton, [] (SampleEdit& e) { e.setFadeOut (! e.fadeOut); });
    addSwitch (sliceButton, [this] (SampleEdit& e) { e.slice = ! e.slice; selectedCut = -1; });

    for (int i = 0; i < SampleEdit::numSliceModes; ++i)
    {
        auto* button = modeButtons.add (new FlatButton (modeNames()[i], FlatButton::lcdStyle (colours), lcdFont (14.0f)));
        button->setTitle (i == 0 ? "Slice on transients" : "Slice on a grid of " + modeNames()[i]);
        button->onClick = [this, i]
        {
            auto edit = getEdit();
            edit.sliceMode = i;
            selectedCut = -1;
            change (edit, Kit::Detect::cuts);
        };
        addAndMakeVisible (button);
    }

    deleteButton.onClick = [this]
    {
        auto edit = getEdit();

        if (juce::isPositiveAndBelow (selectedCut, (int) edit.cuts.size()))
            edit.cuts.erase (edit.cuts.begin() + selectedCut);

        selectedCut = -1;
        change (edit);
    };

    sensitivitySlider.setRange (0.0, 100.0, 5.0);
    sensitivitySlider.setTitle ("Sensitivity");
    sensitivitySlider.onValueChange = [this]
    {
        auto edit = getEdit();
        edit.sensitivity = juce::roundToInt (sensitivitySlider.getValue());
        selectedCut = -1;
        change (edit, Kit::Detect::cuts);
    };
    addAndMakeVisible (sensitivitySlider);

    //==============================================================================
    for (int i = 0; i < Kit::numPads; ++i)
        fromBox.addItem (Kit::padName (i), i + 1);

    fromBox.setTitle ("First pad for the slices");
    fromBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    fromBox.onChange = [this]
    {
        processor.firstSlicePad = fromBox.getSelectedId() - 1;
        question.reset();
        refresh();
    };
    addAndMakeVisible (fromBox);

    assignButton.onClick = [this]
    {
        const auto numSlices = getEdit().getNumSlices(), firstPad = processor.firstSlicePad;
        const auto numThatFit = juce::jmin (numSlices, Kit::numPads - firstPad);
        std::vector<Kit::SliceTarget> targets;

        for (int i = 0; i < numThatFit; ++i)
            targets.push_back ({ i, firstPad + i });

        requestAssign (targets, numSlices - numThatFit);
    };

    yesButton.onClick = [this]
    {
        if (const auto answered = std::exchange (question, std::nullopt))
            answered->onYes();
    };
    cancelButton.onClick = [this] { question.reset(); refresh(); };
    yesButton.setToggleState (true, juce::dontSendNotification);

    setSize (width, height);
    applyColours();
    reset();
}

void SampleDisplay::applyColours()
{
    wave.setColours (colours);

    for (auto* child : getChildren())
    {
        if (auto* button = dynamic_cast<FlatButton*> (child))
            button->setStyle (FlatButton::lcdStyle (colours));
        else if (auto* label = dynamic_cast<juce::Label*> (child))
            label->setColour (juce::Label::textColourId, label == &messageLabel ? colours.error : colours.text);
    }

    for (auto* slider : { &positionSlider, &volumeSlider, &sensitivitySlider })
    {
        slider->setColour (juce::Slider::trackColourId, colours.text);
        slider->setColour (juce::Slider::thumbColourId, colours.text);
        slider->setColour (juce::Slider::backgroundColourId, colours.zeroLine);
    }

    fromBox.setColour (juce::ComboBox::outlineColourId, colours.line);
    fromBox.setColour (juce::ComboBox::textColourId, colours.text);
}

void SampleDisplay::showColours()
{
    auto* parent = getParentComponent();

    if (parent == nullptr)
        return;

    auto colourPanel = std::make_unique<ColourPanel> (colours.background, colours.waveform);
    colourPanel->onChange = [display = juce::Component::SafePointer (this)] (juce::Colour background, juce::Colour waveform)
    {
        if (display == nullptr)
            return;

        display->processor.setDisplayColours (background, waveform);
        display->onEdit();
    };

    // The box opens under the display, which stays in sight.
    const auto button = parent->getLocalArea (this, colourButton.getBounds());
    juce::CallOutBox::launchAsynchronously (std::move (colourPanel), button.withBottom (parent->getLocalArea (this, getLocalBounds()).getBottom()), parent);
}

void SampleDisplay::reset()
{
    zoom = 1.0;
    selectedCut = -1;
    draggedSlice = -1;
    question.reset();
    messageLabel.setText ({}, juce::dontSendNotification);
    positionSlider.setValue (0.0, juce::dontSendNotification);
    setZoom (1.0);
}

void SampleDisplay::showMessage (const juce::String& message)
{
    messageLabel.setText (message, juce::dontSendNotification);
    refresh();
}

void SampleDisplay::ask (const juce::String& text, const juce::String& yes, std::function<void()> onYes)
{
    messageLabel.setText ({}, juce::dontSendNotification);
    question = Question { text, yes, std::move (onYes) };
    refresh();
}

void SampleDisplay::change (const SampleEdit& edit, Kit::Detect detect)
{
    question.reset();
    messageLabel.setText ({}, juce::dontSendNotification);
    processor.kit.setEdit (processor.selectedPad, edit, detect);
    onEdit();
}

void SampleDisplay::setZoom (double newZoom)
{
    zoom = juce::jlimit (1.0, WaveView::maxZoom, newZoom);

    if (zoom <= 1.0)
        positionSlider.setValue (0.0, juce::dontSendNotification);

    wave.setZoom (zoom, positionSlider.getValue());
    refresh();
}

void SampleDisplay::requestAssign (const std::vector<Kit::SliceTarget>& targets, int numLeftOut)
{
    const auto replaces = std::any_of (targets.begin(), targets.end(), [this] (auto& t) { return processor.kit.getSample (t.pad) != nullptr; });

    if (numLeftOut > 0 || replaces)
        ask (describeAssign (targets, numLeftOut), replaces ? "Replace" : "Assign", [this, targets] { assign (targets); });
    else
        assign (targets);
}

void SampleDisplay::assign (const std::vector<Kit::SliceTarget>& targets)
{
    if (targets.empty())
        return;

    if (const auto error = processor.assignSlices (processor.selectedPad, targets); error.isNotEmpty())
        showMessage (error);
    else
        onAssigned (targets.front().pad);
}

juce::String SampleDisplay::describeAssign (const std::vector<Kit::SliceTarget>& targets, int numLeftOut) const
{
    const auto first = targets.front();
    const auto numReplaced = std::count_if (targets.begin(), targets.end(), [this] (auto& t) { return processor.kit.getSample (t.pad) != nullptr; });
    const auto count = [] (auto number) { return juce::String ((int) number); };

    juce::String text;

    if (numLeftOut > 0)
        text << "Only " << count (targets.size()) << " of " << count ((int) targets.size() + numLeftOut) << " slices fit from "
             << Kit::padName (first.pad) << ": " << count (numLeftOut) << " left out. ";

    if (targets.size() == 1 && numLeftOut == 0)
        text << "Pad " << Kit::padName (first.pad) << " already holds " << processor.kit.getSample (first.pad)->name
             << ". Replace it with slice " << count (first.slice + 1) << "?";
    else if (numReplaced > 0)
        text << (numReplaced == 1 ? juce::String ("1 pad already has") : count (numReplaced) + " pads already have") << " a sample. Replace?";
    else
        text << "Assign these?";

    return text;
}

void SampleDisplay::refresh()
{
    if (const auto chosen = processor.getDisplayColours(); std::exchange (colours, chosen) != chosen)
        applyColours();

    constexpr auto quietly = juce::dontSendNotification;
    const auto& kit = processor.kit;
    const auto pad = processor.selectedPad;
    const auto sample = kit.getSample (pad);
    const auto [played, playback] = kit.getPlayable (pad);
    const auto sampleDb = kit.pads[(size_t) pad].sampleDb.load();
    const auto edit = getEdit();
    const auto hasAudio = playback.length > 0;
    const auto hasTempo = hasAudio && edit.bpm > 0.0;

    nameLabel.setText (Kit::padName (pad) + " " + (sample != nullptr ? sample->name : juce::String ("Empty")), quietly);
    channelsLabel.setText (! hasAudio ? "" : played->audio.getNumChannels() == 1 ? "Mono" : "Stereo", quietly);

    if (hasTempo)
        bpmLabel.setText (juce::String (edit.bpm * edit.bpmFactor * edit.length / played->audio.getNumSamples(), 1) + " BPM", quietly);

    for (auto* component : std::initializer_list<juce::Component*> { &bpmLabel, &halveButton, &doubleButton })
        component->setVisible (hasTempo);

    halveButton.setToggleState (edit.bpmFactor < 1.0f, quietly);
    doubleButton.setToggleState (edit.bpmFactor > 1.0f, quietly);

    // The waveform is as high as the sample sounds.
    auto shown = playback;
    shown.gain *= Kit::dbToGain (sampleDb);
    wave.setContent (played, shown, edit, selectedCut);
    wave.setInterceptsMouseClicks (! question.has_value(), false);
    positionSlider.setEnabled (zoom > 1.0);
    positionSlider.setAlpha (zoom > 1.0 ? 1.0f : 0.5f);

    // Start and end as they are seen, from left to right.
    startLabel.setText ("Start " + secondsText (edit.reverse ? edit.length - edit.end : edit.start, edit, played.get()), quietly);
    endLabel.setText ("End " + secondsText (edit.reverse ? edit.length - edit.start : edit.end, edit, played.get()), quietly);

    const auto numSlices = edit.getNumSlices();
    const auto slicing = hasAudio && edit.slice;
    infoLabel.setText (draggedSlice >= 0 ? "Slice " + juce::String (draggedSlice + 1) + ": drop it on a pad"
                       : slicing         ? juce::String (numSlices) + (numSlices == 1 ? " slice" : " slices")
                                             + (numSlices == SampleEdit::maxSlices ? " (maximum)" : "")
                       : playback.loop   ? juce::String (playback.alternate ? "S950 loop: forward and backward" : "Forward loop")
                                         : juce::String(), quietly);

    const auto hasMessage = messageLabel.getText().isNotEmpty();
    const auto canAssign = slicing && draggedSlice < 0 && ! hasMessage;
    infoLabel.setVisible (! hasMessage);
    infoLabel.setBounds (canAssign ? juce::Rectangle<int> (140, 204, 136, 28) : juce::Rectangle<int> (140, 204, 402, 28));

    for (auto* component : std::initializer_list<juce::Component*> { &assignButton, &fromLabel, &fromBox })
        component->setVisible (canAssign);

    fromBox.setSelectedId (processor.firstSlicePad + 1, quietly);

    // The question takes the place of the last two rows.
    const auto asking = question.has_value();

    for (auto* component : std::initializer_list<juce::Component*> { &loopButton, &reverseButton, &normalizeButton, &fadeInButton,
                                                                     &fadeOutButton, &sliceButton, &zoomLabel, &zoomValue, &zoomOutButton,
                                                                     &zoomInButton, &colourButton, &deleteButton, &sensitivityLabel, &sensitivityValue,
                                                                     &sensitivitySlider })
        component->setVisible (! asking);

    for (auto* button : modeButtons)
        button->setVisible (! asking);

    for (auto* component : std::initializer_list<juce::Component*> { &questionLabel, &yesButton, &cancelButton })
        component->setVisible (asking);

    if (asking)
    {
        questionLabel.setText (question->text, quietly);
        yesButton.setButtonText (question->yes);
    }

    const auto enable = [] (juce::Component& component, bool enabled)
    {
        component.setEnabled (enabled);
        component.setAlpha (enabled ? 1.0f : 0.5f);
    };

    const auto showSwitch = [&] (FlatButton& button, bool on)
    {
        button.setToggleState (on, quietly);
        enable (button, hasAudio);
    };
    showSwitch (loopButton, playback.loop);
    showSwitch (reverseButton, edit.reverse);
    showSwitch (normalizeButton, edit.normalize);
    showSwitch (fadeInButton, edit.fadeIn);
    showSwitch (fadeOutButton, edit.fadeOut);
    showSwitch (sliceButton, edit.slice);

    zoomValue.setText ("x" + juce::String ((int) zoom), quietly);

    const auto mode = modeInUse (edit);

    for (int i = 0; i < modeButtons.size(); ++i)
    {
        modeButtons[i]->setToggleState (slicing && i == mode, quietly);
        enable (*modeButtons[i], slicing && (i == SampleEdit::transients || hasTempo));
    }

    volumeSlider.setValue (sampleDb, quietly);
    volumeValue.setText (dbText (sampleDb), quietly);

    for (auto* component : std::initializer_list<juce::Component*> { &volumeLabel, &volumeSlider, &volumeValue })
        enable (*component, hasAudio);

    enable (deleteButton, slicing && selectedCut >= 0);

    const auto usesSensitivity = slicing && mode == SampleEdit::transients;
    sensitivitySlider.setValue (edit.sensitivity, quietly);
    sensitivityValue.setText (juce::String (edit.sensitivity) + "%", quietly);

    for (auto* component : std::initializer_list<juce::Component*> { &sensitivityLabel, &sensitivitySlider, &sensitivityValue })
        enable (*component, usesSensitivity);

    repaint();
}

void SampleDisplay::paint (juce::Graphics& g)
{
    g.setColour (colours.background);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);

    if (question.has_value())
    {
        g.setColour (colours.error);
        g.drawRoundedRectangle (13.0f, 240.0f, 656.0f, 62.0f, 3.0f, 2.0f);
    }
}

void SampleDisplay::resized()
{
    nameLabel.setBounds (12, 10, 212, 28);
    bpmLabel.setBounds (226, 10, 100, 28);
    halveButton.setBounds (332, 10, 34, 28);
    doubleButton.setBounds (370, 10, 34, 28);
    channelsLabel.setBounds (406, 10, 54, 28);
    clearButton.setBounds (470, 10, 88, 28);
    loadButton.setBounds (564, 10, 106, 28);

    wave.setBounds (12, 46, WaveView::width, WaveView::height);
    positionSlider.setBounds (12, 183, 388, 14);
    volumeLabel.setBounds (410, 180, 54, 20);
    volumeSlider.setBounds (468, 180, 130, 20);
    volumeValue.setBounds (602, 180, 68, 20);

    startLabel.setBounds (12, 204, 126, 28);
    endLabel.setBounds (544, 204, 126, 28);
    messageLabel.setBounds (140, 204, 402, 28);
    assignButton.setBounds (282, 204, 130, 28);
    fromLabel.setBounds (416, 204, 44, 28);
    fromBox.setBounds (464, 204, 62, 28);

    int x = 12;

    for (auto [button, buttonWidth] : std::initializer_list<std::pair<FlatButton*, int>> { { &loopButton, 50 }, { &reverseButton, 74 },
             { &normalizeButton, 90 }, { &fadeInButton, 74 }, { &fadeOutButton, 82 }, { &sliceButton, 58 } })
    {
        button->setBounds (x, 240, buttonWidth, 28);
        x += buttonWidth + 6;
    }

    colourButton.setBounds (x, 240, 50, 28);
    zoomLabel.setBounds (530, 240, 38, 28);
    zoomOutButton.setBounds (572, 240, 28, 28);
    zoomValue.setBounds (602, 240, 38, 28);
    zoomInButton.setBounds (642, 240, 28, 28);

    x = 12;

    for (auto* button : modeButtons)
    {
        const auto buttonWidth = button == modeButtons.getFirst() ? 98 : 48;
        button->setBounds (x, 276, buttonWidth, 28);
        x += buttonWidth + 6;
    }

    deleteButton.setBounds (x + 8, 276, 66, 28);
    sensitivityLabel.setBounds (408, 276, 100, 28);
    sensitivitySlider.setBounds (512, 276, 112, 28);
    sensitivityValue.setBounds (626, 276, 44, 28);

    questionLabel.setBounds (26, 242, 440, 58);
    yesButton.setBounds (480, 257, 88, 28);
    cancelButton.setBounds (576, 257, 80, 28);
}

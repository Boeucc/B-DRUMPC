#include "PadPanel.h"

namespace
{
    // Left edge and width of the content, and the lines that separate the sections.
    constexpr int left = 18, contentWidth = PadPanel::width - 36;
    constexpr int s950Top = 150, soundTop = 239, adsrTop = 424, touchTop = 680, lfoTop = 767;

    struct VelocityPreset { const char* name; float x, y; };
    constexpr std::array<VelocityPreset, 3> velocityPresets { { { "Linear", 0.5f, 0.5f }, { "Soft", 0.32f, 0.68f }, { "Hard", 0.68f, 0.32f } } };

    juce::Font bold (float height)      { return uiFont (height, true); }

    juce::String withSign (int value)   { return (value > 0 ? "+" : "") + juce::String (value); }

    juce::String percentText (float value)   { return juce::String (juce::roundToInt (value * 100.0f)) + "%"; }

    juce::String timeText (float seconds)
    {
        return seconds < 1.0f ? juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms"
                              : juce::String (seconds, 2) + " s";
    }

    juce::String frequencyText (float hz)
    {
        return hz < 1000.0f ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000.0f, 1) + " kHz";
    }

    juce::String panText (float pan)
    {
        const auto amount = juce::roundToInt (std::abs (pan) * 50.0f);
        return amount == 0 ? juce::String ("C") : (pan < 0.0f ? "L" : "R") + juce::String (amount);
    }

    juce::String chokeText (uint64_t mask)
    {
        juce::StringArray names;

        for (int i = 0; i < Kit::numPads; ++i)
            if ((mask & Kit::bit (i)) != 0)
                names.add (Kit::padName (i));

        return names.isEmpty() ? juce::String ("None") : names.joinIntoString (", ");
    }

    void setActive (juce::Component& component, bool active)
    {
        component.setEnabled (active);
        component.setAlpha (active ? 1.0f : 0.5f);
    }
}

PadPanel::PadPanel (BDrumpcProcessor& p)
    : processor (p),
      playbackMode ({ "ADSR", "Touch", "Loop", "One Shot" }, { "ADSR mode", "Touch mode", "Loop mode", "One Shot mode" }, 60, 4),
      chokeButton ("None", FlatButton::panelStyle(), bold (13.0f)),
      s950Button ("S950 on this pad", FlatButton::panelStyle(), bold (13.0f)),
      autoDButton ("Auto-D", FlatButton::panelStyle(), bold (13.0f)),
      applyButton ("Apply", FlatButton::panelStyle(), bold (13.0f)),
      stretchMode ({ "Mono", "Poly" }, { "Mono stretch", "Poly stretch" }, 42, 4),
      filterType ({ "LP", "HP", "BP" }, { "Low-pass", "High-pass", "Band-pass" }, 30, 4),
      velocityPreset ({ "Lin", "Log", "Exp" }, { "Linear curve", "Soft curve", "Hard curve" }, 33, 5),
      velocityToFilterButton ("Also on filter", FlatButton::panelStyle(), bold (13.0f)),
      touchButton ("Drummer Touch", FlatButton::panelStyle(), bold (13.0f)),
      slope ({ "6", "12", "24" }, { "6 dB per octave", "12 dB per octave", "24 dB per octave" }, 32, 4),
      lfoWave ({ "Sine", "Saw", "Square", "S&H" }, { "Sine", "Saw", "Square", "Sample and hold" }, 50, 4),
      syncButton ("Sync", FlatButton::panelStyle(), bold (13.0f)),
      feel ({ ".", "T" }, { "Dotted", "Triplet" }, 28, 4)
{
    const auto edited = [this] { onEdit(); };

    //==============================================================================
    addLabel (title, {}, 22.0f);
    addLabel (noteLabel, "Note", 14.0f);

    playbackMode.onChange = [this, edited] (int index) { pad().playbackMode = index; edited(); };
    addAndMakeVisible (playbackMode);
    addLabel (outputLabel, "Output", 14.0f);
    addLabel (chokeLabel, "Choked by", 14.0f);

    for (int i = 0; i < 128; ++i)
        noteBox.addItem (Kit::noteName (i), i + 1);

    noteBox.setTitle ("Note");
    noteBox.onChange = [this, edited] { pad().note = noteBox.getSelectedId() - 1; edited(); };
    addAndMakeVisible (noteBox);

    for (int i = 0; i < Outputs::total; ++i)
        outputBox.addItem (Outputs::name (i), i + 1);

    outputBox.setTitle ("Output");
    outputBox.onChange = [this, edited] { pad().output = outputBox.getSelectedId() - 1; edited(); };
    addAndMakeVisible (outputBox);

    chokeButton.setTitle ("Choked by");
    chokeButton.onClick = [this]
    {
        if (chokeList.isVisible())
            chokeList.setVisible (false);
        else
            chokeList.show (processor.selectedPad, pad().chokedBy, processor.kit);
    };
    addAndMakeVisible (chokeButton);

    chokeList.onChange = [this, edited] (uint64_t mask) { pad().chokedBy = mask; edited(); };
    chokeList.onClose = [this] { chokeList.setVisible (false); };

    //==============================================================================
    for (int i = 0; i < Pad::numSends; ++i)
    {
        const auto name = "FX " + juce::String (i + 1) + " Send";
        addLabel (sendLabels[(size_t) i], name, 14.0f);
        addLabel (sendValues[(size_t) i], {}, 14.0f, juce::Justification::centredRight);
        auto* slider = sendSliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox));
        addSlider (*slider, name, 0.0, 1.0, 0.01);
        slider->setDoubleClickReturnValue (true, 0.0);
        slider->onValueChange = [this, edited, slider, i] { pad().sends[(size_t) i] = (float) slider->getValue(); edited(); };
    }

    //==============================================================================
    s950Button.onClick = [this, edited] { pad().s950 = ! pad().s950; edited(); };
    addAndMakeVisible (s950Button);

    addLabel (bandwidthLabel, "Bandwidth", 14.0f);
    addLabel (bandwidthValue, {}, 14.0f);
    addLabel (converterLabel, {}, 14.0f, juce::Justification::centredRight);
    addSlider (bandwidthSlider, "Bandwidth", 3000.0, 19200.0, 100.0);
    bandwidthSlider.onValueChange = [this, edited] { pad().bandwidth = (float) bandwidthSlider.getValue(); edited(); };

    addLabel (stretchLabel, "Stretch", 14.0f);
    addLabel (percentLabel, "%", 14.0f);
    addLabel (dTimeLabel, "D-Time", 14.0f);
    addField (stretchField, "Stretch");
    addField (dTimeField, "D-Time");

    autoDButton.onClick = [this]
    {
        if (const auto sample = processor.kit.getSample (processor.selectedPad))
            dTimeField.setText (juce::String (TimeStretch::findDTime (sample->audio)), false);
    };
    addAndMakeVisible (autoDButton);

    stretchMode.onChange = [this] (int index)
    {
        stretchIsPoly = index == 1;
        stretchMode.setSelected (index);
    };
    addAndMakeVisible (stretchMode);

    applyButton.onClick = [this]
    {
        const auto settings = readFields();
        showFields (settings);
        onMessage (processor.applyStretch (processor.selectedPad, settings));
    };
    addAndMakeVisible (applyButton);

    //==============================================================================
    addLabel (soundTitle, "Sound", 16.0f);
    addLabel (filterTitle, "Filter", 16.0f);

    addKnob (pitch, Lfo::pitch);
    pitch.slider.setRange (-24.0, 24.0, 1.0);
    pitch.slider.setDoubleClickReturnValue (true, 0.0);
    pitch.onChange = [this, edited] { pad().pitch = juce::roundToInt (pitch.slider.getValue()); edited(); };

    addKnob (fine, Lfo::fine);
    fine.slider.setRange (-100.0, 100.0, 1.0);
    fine.slider.setDoubleClickReturnValue (true, 0.0);
    fine.onChange = [this, edited] { pad().fine = juce::roundToInt (fine.slider.getValue()); edited(); };

    addKnob (volume, Lfo::volume);
    volume.slider.setRange (Kit::minDb, Kit::maxDb, 0.1);
    volume.slider.setSkewFactorFromMidPoint (-12.0);
    volume.slider.setDoubleClickReturnValue (true, 0.0);
    volume.onChange = [this, edited] { pad().volumeDb = (float) volume.slider.getValue(); edited(); };

    addKnob (pan, Lfo::none);
    pan.slider.setRange (-1.0, 1.0, 0.02);
    pan.slider.setDoubleClickReturnValue (true, 0.0);
    pan.onChange = [this, edited] { pad().pan = (float) pan.slider.getValue(); edited(); };

    filterType.onChange = [this, edited] (int index) { pad().filterType = index; edited(); };
    addAndMakeVisible (filterType);

    // These knobs run from 0 to 1, and Scale converts them.
    addKnob (cutoff, Lfo::cutoff);
    cutoff.slider.setRange (0.0, 1.0, 0.0);
    cutoff.slider.setDoubleClickReturnValue (true, 1.0);
    cutoff.onChange = [this, edited] { pad().cutoff = Scale::knobToCutoff ((float) cutoff.slider.getValue()); edited(); };

    addKnob (resonance, Lfo::resonance);
    resonance.slider.setRange (0.0, 1.0, 0.01);
    resonance.slider.setDoubleClickReturnValue (true, 0.0);
    resonance.onChange = [this, edited] { pad().resonance = (float) resonance.slider.getValue(); edited(); };

    //==============================================================================
    addLabel (adsrTitle, "ADSR", 16.0f);
    addLabel (assignHint, "Buttons 1-4: assign LFO", 13.0f, juce::Justification::centredRight);
    addAndMakeVisible (envelopeView);

    addKnob (attack, Lfo::attack);
    attack.slider.setRange (0.0, 1.0, 0.0);
    attack.onChange = [this, edited] { pad().attack = Scale::knobToTime ((float) attack.slider.getValue(), Scale::maxAttack); edited(); };

    addKnob (decay, Lfo::decay);
    decay.slider.setRange (0.0, 1.0, 0.0);
    decay.onChange = [this, edited] { pad().decay = Scale::knobToTime ((float) decay.slider.getValue(), Scale::maxDecay); edited(); };

    addKnob (sustain, Lfo::sustain);
    sustain.slider.setRange (0.0, 1.0, 0.01);
    sustain.onChange = [this, edited] { pad().sustain = (float) sustain.slider.getValue(); edited(); };

    addKnob (release, Lfo::release);
    release.slider.setRange (0.0, 1.0, 0.0);
    release.onChange = [this, edited] { pad().release = Scale::knobToTime ((float) release.slider.getValue(), Scale::maxRelease); edited(); };

    //==============================================================================
    addLabel (velocityTitle, "Velocity", 16.0f);
    addLabel (velocityName, {}, 13.0f);

    velocityView.setTitle ("Velocity curve");
    velocityView.onChange = [this, edited] (float x, float y)
    {
        pad().velocityX = x;
        pad().velocityY = y;
        edited();
    };
    addAndMakeVisible (velocityView);

    velocityPreset.onChange = [this] (int index)
    {
        const auto& preset = velocityPresets[(size_t) index];
        velocityView.onChange (preset.x, preset.y);
    };
    addAndMakeVisible (velocityPreset);

    velocityToFilterButton.onClick = [this, edited] { pad().velocityToFilter = ! pad().velocityToFilter; edited(); };
    addAndMakeVisible (velocityToFilterButton);

    //==============================================================================
    touchButton.onClick = [this, edited] { pad().touch = ! pad().touch; edited(); };
    addAndMakeVisible (touchButton);

    addLabel (touchAttackLabel, "Attack", 14.0f);
    addLabel (touchAttackValue, {}, 14.0f);
    addSlider (touchAttackSlider, "Drummer Touch attack", 0.0, 50.0, 1.0);
    touchAttackSlider.onValueChange = [this, edited] { pad().touchAttackMs = (float) touchAttackSlider.getValue(); edited(); };

    addLabel (lowCutLabel, "Low cut", 14.0f);
    addLabel (lowCutValue, {}, 14.0f);
    addSlider (lowCutSlider, "Drummer Touch low cut", 20.0, 500.0, 10.0);
    lowCutSlider.onValueChange = [this, edited] { pad().touchLowCut = (float) lowCutSlider.getValue(); edited(); };

    addLabel (slopeLabel, "dB/oct", 14.0f);
    slope.onChange = [this, edited] (int index) { pad().touchSlope = 6 << index; edited(); };
    addAndMakeVisible (slope);

    //==============================================================================
    for (int i = 0; i < Pad::numLfos; ++i)
    {
        auto* button = lfoButtons.add (new FlatButton ("LFO " + juce::String (i + 1), FlatButton::panelStyle(), bold (15.0f)));
        button->onClick = [this, i] { processor.selectedLfo = i; refresh(); };
        addAndMakeVisible (button);
    }

    addAndMakeVisible (lfoView);
    lfoWave.onChange = [this, edited] (int index) { lfo().wave = index; edited(); };
    addAndMakeVisible (lfoWave);

    syncButton.onClick = [this, edited] { lfo().sync = ! lfo().sync; edited(); };
    addAndMakeVisible (syncButton);

    for (int i = 0; i < Lfo::numRates; ++i)
        rateBox.addItem (Lfo::rateName (i), i + 1);

    rateBox.setTitle ("LFO rate");
    rateBox.onChange = [this, edited] { lfo().rate = rateBox.getSelectedId() - 1; edited(); };
    addAndMakeVisible (rateBox);

    feel.onChange = [this, edited] (int index) { lfo().feel = lfo().feel == index + 1 ? 0 : index + 1; edited(); };
    addAndMakeVisible (feel);

    addSlider (hzSlider, "Free LFO rate in Hz", Lfo::minHz, Lfo::maxHz, 0.01);
    hzSlider.setSkewFactorFromMidPoint (2.0);
    hzSlider.onValueChange = [this, edited] { lfo().hz = (float) hzSlider.getValue(); edited(); };
    addLabel (hzValue, {}, 13.0f);

    addKnob (intensity, Lfo::none);
    intensity.slider.setRange (0.0, 1.0, 0.01);
    intensity.onChange = [this, edited] { lfo().intensity = (float) intensity.slider.getValue(); edited(); };

    addChildComponent (chokeList);      // last, so that it covers the rest
    setSize (width, height);
    startTimerHz (60);
}

void PadPanel::addLabel (juce::Label& label, const juce::String& text, float fontHeight, juce::Justification justification)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (bold (fontHeight));
    label.setJustificationType (justification);
    label.setBorderSize ({});
    label.setInterceptsMouseClicks (false, false);
    label.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (label);
}

void PadPanel::addSlider (juce::Slider& slider, const juce::String& name, double low, double high, double step)
{
    slider.setTitle (name);
    slider.setRange (low, high, step);
    addAndMakeVisible (slider);
}

void PadPanel::addField (juce::TextEditor& field, const juce::String& name)
{
    field.setTitle (name);
    field.setColour (juce::TextEditor::textColourId, Colours::text);     // needed before any text is set
    field.setInputRestrictions (4, "0123456789");
    field.setFont (bold (13.0f));
    field.setJustification (juce::Justification::centred);
    field.onReturnKey = [this] { applyButton.onClick(); };
    addAndMakeVisible (field);
}

void PadPanel::addKnob (KnobCell& knob, Lfo::Target target)
{
    addAndMakeVisible (knob);

    if (target == Lfo::none)
        return;

    modulatedKnobs.emplace_back (&knob, target);

    // An LFO has one target: assigning it here takes it away from where it was. The same button removes it.
    knob.onAssign = [this, target] (int index)
    {
        auto& assigned = pad().lfos[(size_t) index].target;
        assigned = assigned == target ? Lfo::none : target;
        processor.selectedLfo = index;
        onEdit();
    };
}

TimeStretch::Settings PadPanel::readFields() const
{
    // An empty field counts as its starting value.
    const auto read = [] (const juce::TextEditor& field, int fallback, int highest)
    {
        return field.isEmpty() ? fallback : juce::jlimit (1, highest, field.getText().getIntValue());
    };

    return { read (stretchField, 100, 999), read (dTimeField, 1000, 9999), stretchIsPoly };
}

void PadPanel::showFields (const TimeStretch::Settings& settings)
{
    stretchField.setText (juce::String (settings.percent), false);
    dTimeField.setText (juce::String (settings.dTime), false);
    stretchIsPoly = settings.poly;
    stretchMode.setSelected (stretchIsPoly ? 1 : 0);
}

void PadPanel::reset()
{
    chokeList.setVisible (false);
    showFields (processor.kit.getStretch (processor.selectedPad));
}

void PadPanel::refresh()
{
    const auto quietly = juce::dontSendNotification;
    const auto& p = pad();
    const auto sample = processor.kit.getSample (processor.selectedPad);

    title.setText (Kit::padName (processor.selectedPad) + " " + (sample != nullptr ? sample->name : juce::String ("Empty")), quietly);
    playbackMode.setSelected (p.playbackMode);
    noteBox.setSelectedId (p.note + 1, quietly);
    outputBox.setSelectedId (p.output + 1, quietly);
    chokeButton.setButtonText (chokeText (p.chokedBy));

    for (int i = 0; i < Pad::numSends; ++i)
    {
        const auto send = p.sends[(size_t) i].load();
        sendSliders[i]->setValue (send, quietly);
        sendValues[(size_t) i].setText (percentText (send), quietly);
    }

    const auto s950 = processor.kit.usesS950 (processor.selectedPad);
    const auto everywhere = processor.kit.s950OnAllPads.load();
    s950Button.setButtonText (everywhere ? "S950 on all pads" : "S950 on this pad");
    s950Button.setToggleState (s950, quietly);
    s950Button.setEnabled (! everywhere);
    bandwidthSlider.setValue (p.bandwidth, quietly);
    bandwidthValue.setText (juce::String (p.bandwidth / 1000.0f, 1) + " kHz", quietly);
    converterLabel.setText ("12 bit, " + juce::String (Dsp::S950Channel::rateForBandwidth (p.bandwidth) / 1000.0, 1) + " kHz", quietly);

    for (auto* component : std::initializer_list<juce::Component*> { &bandwidthLabel, &bandwidthSlider, &bandwidthValue, &converterLabel,
                                                                    &stretchLabel, &stretchField, &percentLabel, &dTimeLabel, &dTimeField,
                                                                    &autoDButton, &stretchMode, &applyButton })
        setActive (*component, s950);

    pitch.slider.setValue (p.pitch, quietly);
    pitch.setValueText (withSign (p.pitch) + " st");
    fine.slider.setValue (p.fine, quietly);
    fine.setValueText (withSign (p.fine) + " cents");
    volume.slider.setValue (p.volumeDb, quietly);
    volume.setValueText (dbText (p.volumeDb));
    pan.slider.setValue (p.pan, quietly);
    pan.setValueText (panText (p.pan));

    // The S950 has a low-pass without resonance.
    filterType.setSelected (s950 ? 0 : p.filterType.load());
    filterType.setButtonEnabled (1, ! s950);
    filterType.setButtonEnabled (2, ! s950);
    cutoff.slider.setValue (Scale::cutoffToKnob (p.cutoff), quietly);
    cutoff.setValueText (frequencyText (p.cutoff));
    resonance.slider.setValue (s950 ? 0.0f : p.resonance.load(), quietly);
    resonance.setValueText (s950 ? juce::String ("Off") : percentText (p.resonance));
    setActive (resonance, ! s950);

    attack.slider.setValue (Scale::timeToKnob (p.attack, Scale::maxAttack), quietly);
    attack.setValueText (timeText (p.attack));
    decay.slider.setValue (Scale::timeToKnob (p.decay, Scale::maxDecay), quietly);
    decay.setValueText (timeText (p.decay));
    sustain.slider.setValue (p.sustain, quietly);
    sustain.setValueText (percentText (p.sustain));
    release.slider.setValue (Scale::timeToKnob (p.release, Scale::maxRelease), quietly);
    release.setValueText (timeText (p.release));
    envelopeView.setSettings ({ p.attack, p.decay, p.sustain, p.release }, p.touch ? p.touchAttackMs * 0.001f : 0.0f);

    for (auto* component : std::initializer_list<juce::Component*> { &adsrTitle, &envelopeView, &attack, &decay, &sustain, &release })
        setActive (*component, p.playbackMode == Pad::adsrMode);

    for (auto& [knob, target] : modulatedKnobs)
        for (int i = 0; i < Pad::numLfos; ++i)
            knob->setAssigned (i, p.lfos[(size_t) i].target == target);

    const auto preset = std::find_if (velocityPresets.begin(), velocityPresets.end(), [&p] (auto& v)
                                      { return juce::approximatelyEqual (v.x, p.velocityX.load()) && juce::approximatelyEqual (v.y, p.velocityY.load()); });
    velocityView.setPoint (p.velocityX, p.velocityY);
    velocityPreset.setSelected (preset == velocityPresets.end() ? -1 : (int) std::distance (velocityPresets.begin(), preset));
    velocityName.setText (preset == velocityPresets.end() ? "Custom" : preset->name, quietly);
    velocityToFilterButton.setToggleState (p.velocityToFilter, quietly);

    touchButton.setToggleState (p.touch, quietly);
    touchAttackSlider.setValue (p.touchAttackMs, quietly);
    touchAttackValue.setText (withSign (juce::roundToInt (p.touchAttackMs.load())) + " ms", quietly);
    lowCutSlider.setValue (p.touchLowCut, quietly);
    lowCutValue.setText (juce::String (juce::roundToInt (p.touchLowCut.load())) + " Hz", quietly);
    slope.setSelected (p.touchSlope == 6 ? 0 : p.touchSlope == 12 ? 1 : 2);

    for (auto* component : std::initializer_list<juce::Component*> { &touchAttackLabel, &touchAttackSlider, &touchAttackValue,
                                                                    &lowCutLabel, &lowCutSlider, &lowCutValue, &slope, &slopeLabel })
        setActive (*component, p.touch);

    for (int i = 0; i < Pad::numLfos; ++i)
    {
        lfoButtons[i]->setSubtitle (Lfo::targetName (p.lfos[(size_t) i].target));
        lfoButtons[i]->setToggleState (i == processor.selectedLfo, quietly);
    }

    const auto& l = lfo();
    lfoView.setShape (static_cast<Dsp::Wave> (l.wave.load()), l.intensity);
    lfoWave.setSelected (l.wave);
    syncButton.setToggleState (l.sync, quietly);
    rateBox.setSelectedId (l.rate + 1, quietly);
    rateBox.setVisible (l.sync);
    feel.setSelected (l.feel - 1);
    feel.setVisible (l.sync);
    hzSlider.setValue (l.hz, quietly);
    hzSlider.setVisible (! l.sync);
    hzValue.setText (juce::String (l.hz, 2) + " Hz", quietly);
    hzValue.setVisible (! l.sync);
    intensity.slider.setValue (l.intensity, quietly);
    intensity.setValueText (percentText (l.intensity));
}

void PadPanel::showModulation()
{
    auto& engine = processor.engine;
    const auto& p = pad();
    engine.watchPad (processor.selectedPad);

    for (auto& [knob, target] : modulatedKnobs)
    {
        auto assigned = false;
        auto intensities = 0.0f;

        for (const auto& l : p.lfos)
            if (l.target == target)
            {
                assigned = true;
                intensities += l.intensity;
            }

        if (! assigned || ! knob->isEnabled())
        {
            knob->setModulation ({});
            continue;
        }

        // Where the knob would be for a sum of the LFOs, worked out as in the engine.
        const auto positionFor = [&slider = knob->slider, target = target, intensities] (float amount)
        {
            const auto change = target == Lfo::pitch  ? amount * Lfo::pitchDepth
                              : target == Lfo::fine   ? amount * Lfo::fineDepth * 100.0f
                              : target == Lfo::volume ? juce::Decibels::gainToDecibels (Lfo::tremolo (intensities, amount))
                                                      : amount * Lfo::knobDepth;
            return (float) slider.valueToProportionOfLength (juce::jlimit (slider.getMinimum(), slider.getMaximum(), slider.getValue() + change));
        };

        knob->setModulation (KnobCell::Modulation { positionFor (-intensities), positionFor (intensities),
                                                    positionFor (engine.getWatchedModulation (target)) });
    }
}

void PadPanel::paint (juce::Graphics& g)
{
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    g.setColour (Colours::divider);

    for (auto y : { s950Top, soundTop, adsrTop, touchTop, lfoTop })
        g.fillRect (left, y, contentWidth, 1);
}

void PadPanel::resized()
{
    title.setBounds (left, 14, contentWidth - playbackMode.getWidth() - 8, 28);
    playbackMode.setTopLeftPosition (width - left - playbackMode.getWidth(), 14);
    noteLabel.setBounds (left, 50, 34, 28);
    noteBox.setBounds (54, 50, 80, 28);
    outputLabel.setBounds (146, 50, 46, 28);
    outputBox.setBounds (194, 50, 110, 28);
    chokeLabel.setBounds (316, 50, 68, 28);
    chokeButton.setBounds (386, 50, 98, 28);
    chokeList.setBounds (254, 84, 230, 330);

    for (int i = 0; i < Pad::numSends; ++i)
    {
        const auto column = left + i * 160;
        sendLabels[(size_t) i].setBounds (column, 90, 90, 20);
        sendValues[(size_t) i].setBounds (column + 96, 90, 50, 20);
        sendSliders[i]->setBounds (column - 4, 112, 154, 28);
    }

    auto y = s950Top + 11;
    s950Button.setBounds (left, y, 118, 28);
    bandwidthLabel.setBounds (146, y, 66, 28);
    bandwidthSlider.setBounds (210, y, 100, 28);
    bandwidthValue.setBounds (314, y, 58, 28);
    converterLabel.setBounds (374, y, 110, 28);
    y += 38;
    stretchLabel.setBounds (left, y, 48, 28);
    stretchField.setBounds (68, y, 46, 28);
    percentLabel.setBounds (118, y, 14, 28);
    dTimeLabel.setBounds (142, y, 48, 28);
    dTimeField.setBounds (190, y, 52, 28);
    autoDButton.setBounds (252, y, 60, 28);
    stretchMode.setTopLeftPosition (324, y);
    applyButton.setBounds (428, y, 56, 28);

    y = soundTop + 11;
    soundTitle.setBounds (left, y, 100, 28);
    filterTitle.setBounds (333, y, 50, 28);
    filterType.setTopLeftPosition (386, y);
    y += 36;

    int x = left + 1;

    for (auto* knob : { &pitch, &fine, &volume, &pan })
    {
        knob->setTopLeftPosition (x, y);
        x += 75;
    }

    cutoff.setTopLeftPosition (334, y);
    resonance.setTopLeftPosition (409, y);

    y = adsrTop + 11;
    adsrTitle.setBounds (left, y, 60, 19);
    assignHint.setBounds (180, y, 180, 19);
    envelopeView.setBounds (left, y + 27, 342, 72);

    x = left + 4;

    for (auto* knob : { &attack, &decay, &sustain, &release })
    {
        knob->setTopLeftPosition (x, y + 107);
        x += 87;
    }

    velocityTitle.setBounds (374, y, 110, 19);
    velocityView.setBounds (374, y + 27, 110, 110);
    velocityPreset.setTopLeftPosition (374, y + 145);
    velocityName.setBounds (374, y + 181, 110, 16);
    velocityToFilterButton.setBounds (374, y + 205, 110, 28);

    y = touchTop + 11;
    touchButton.setBounds (left, y, 112, 28);
    touchAttackLabel.setBounds (262, y, 44, 28);
    touchAttackSlider.setBounds (306, y, 130, 28);
    touchAttackValue.setBounds (438, y, 46, 28);
    y += 36;
    lowCutLabel.setBounds (left, y, 52, 28);
    lowCutSlider.setBounds (70, y, 130, 28);
    lowCutValue.setBounds (204, y, 52, 28);
    slope.setTopLeftPosition (328, y);
    slopeLabel.setBounds (440, y, 44, 28);

    y = lfoTop + 11;

    for (int i = 0; i < lfoButtons.size(); ++i)
        lfoButtons[i]->setBounds (left + i * 118, y, 112, 44);

    y += 54;
    lfoView.setBounds (left, y + 8, 150, 84);
    lfoWave.setTopLeftPosition (182, y + 18);
    syncButton.setBounds (182, y + 54, 50, 28);
    rateBox.setBounds (236, y + 54, 76, 28);
    feel.setTopLeftPosition (316, y + 54);
    hzSlider.setBounds (234, y + 54, 104, 28);
    hzValue.setBounds (342, y + 54, 56, 28);
    intensity.setTopLeftPosition (410, y);
}

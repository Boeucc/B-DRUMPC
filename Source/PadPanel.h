#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

/** The panel on the right, with all the settings of the selected pad. */
class PadPanel final : public juce::Component,
                       private juce::Timer
{
public:
    static constexpr int width = 502, height = 952;

    explicit PadPanel (BDrumpcProcessor&);

    std::function<void()> onEdit;                               // a setting was changed
    std::function<void (const juce::String&)> onMessage;        // something to tell the user

    /** Shows the current settings of the selected pad. */
    void refresh();

    /** Closes the list and forgets typed values that were not applied. Call it when another pad or kit is shown. */
    void reset();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    Pad& pad() const                { return processor.kit.pads[(size_t) processor.selectedPad]; }
    Lfo& lfo() const                { return pad().lfos[(size_t) processor.selectedLfo]; }

    void timerCallback() override   { showModulation(); }
    void showModulation();
    void addLabel (juce::Label&, const juce::String& text, float fontHeight,
                   juce::Justification = juce::Justification::centredLeft);
    void addSlider (juce::Slider&, const juce::String& title, double low, double high, double step);
    void addField (juce::TextEditor&, const juce::String& title);
    void addKnob (KnobCell&, Lfo::Target);
    TimeStretch::Settings readFields() const;
    void showFields (const TimeStretch::Settings&);

    BDrumpcProcessor& processor;

    ChoiceRow playbackMode;
    juce::Label title, noteLabel, outputLabel, chokeLabel;
    juce::ComboBox noteBox, outputBox;
    FlatButton chokeButton;
    ChokeList chokeList;

    std::array<juce::Label, Pad::numSends> sendLabels, sendValues;
    juce::OwnedArray<juce::Slider> sendSliders;

    FlatButton s950Button;
    juce::Label bandwidthLabel, bandwidthValue, converterLabel, stretchLabel, percentLabel, dTimeLabel;
    juce::Slider bandwidthSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::TextEditor stretchField, dTimeField;
    FlatButton autoDButton, applyButton;
    ChoiceRow stretchMode;
    bool stretchIsPoly = true;

    juce::Label soundTitle, filterTitle;
    KnobCell pitch { "Pitch", true }, fine { "Fine", true }, volume { "Volume", true }, pan { "Pan", false };
    ChoiceRow filterType;
    KnobCell cutoff { "Cutoff", true }, resonance { "Resonance", true };

    juce::Label adsrTitle, assignHint;
    EnvelopeView envelopeView;
    KnobCell attack { "Attack", true }, decay { "Decay", true }, sustain { "Sustain", true }, release { "Release", true };

    juce::Label velocityTitle, velocityName;
    VelocityView velocityView;
    ChoiceRow velocityPreset;
    FlatButton velocityToFilterButton;

    FlatButton touchButton;
    juce::Label touchAttackLabel, touchAttackValue, lowCutLabel, lowCutValue, slopeLabel;
    juce::Slider touchAttackSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Slider lowCutSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    ChoiceRow slope;

    juce::OwnedArray<FlatButton> lfoButtons;
    LfoView lfoView;
    ChoiceRow lfoWave;
    FlatButton syncButton;
    juce::ComboBox rateBox;
    ChoiceRow feel;
    juce::Slider hzSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label hzValue;
    KnobCell intensity { "Intensity", false };

    std::vector<std::pair<KnobCell*, Lfo::Target>> modulatedKnobs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadPanel)
};

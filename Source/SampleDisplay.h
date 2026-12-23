#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

/** The waveform, with everything that can be dragged on it. */
class WaveView final : public juce::Component
{
public:
    static constexpr int width = 658, height = 130;
    static constexpr double maxZoom = 16.0;

    std::function<void (const SampleEdit&)> onDrag;     // a point is being moved
    std::function<void (bool changesTempo)> onDrop;     // a point has been moved
    std::function<void (int cut)> onSelectCut;          // -1 for none

    /** The index of a slice, or -1 when nothing is dragged. dropped is true when the mouse is released. */
    std::function<void (int slice, juce::Point<int> screenPosition, bool dropped)> onDragSlice;

    void setContent (SampleData::Ptr playedSample, const Playback& playback, const SampleEdit& edit, int selectedCut);

    void setColours (const LcdColours& newColours);

    /** position goes from 0, the start of the sample, to 1. */
    void setZoom (double zoom, double position);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    enum class Handle { none, start, end, loopStart, loopEnd, fadeIn, fadeOut, cut };

    struct Grip
    {
        Handle handle = Handle::none;
        juce::Point<float> position;
        int cut = -1;
    };

    // Positions in the sample are always in samples of the original file.
    float toX (double position) const;
    double fromX (float x) const;
    int leftEnd() const         { return edit.reverse ? edit.end : edit.start; }
    int rightEnd() const        { return edit.reverse ? edit.start : edit.end; }
    int direction() const       { return edit.reverse ? -1 : 1; }

    std::vector<Grip> getGrips() const;
    Grip findGrip (juce::Point<float> mouse) const;
    int findSlice (juce::Point<float> mouse) const;

    SampleData::Ptr sample;
    Playback playback;
    SampleEdit edit;
    int selectedCut = -1;
    double zoom = 1.0, position = 0.0;
    LcdColours colours {};

    Grip dragged;
    float grabOffset = 0.0f;
    int draggedSlice = -1;
};

/** The screen above the pads: the sample of the selected pad and the commands that edit it. */
class SampleDisplay final : public juce::Component
{
public:
    static constexpr int width = 682, height = 316;

    explicit SampleDisplay (BDrumpcProcessor&);

    std::function<void()> onEdit;                       // the sample is heard differently
    std::function<void()> onLoad;                       // "Load sample" was pressed
    std::function<void (juce::Component&)> onClear;     // "Clear pad" was pressed: opens a menu at the button
    std::function<void (int firstPad)> onAssigned;      // slices were copied to pads

    /** A slice is being dragged outside the waveform. Returns the pad under the mouse, or -1. */
    std::function<int (juce::Point<int> screenPosition, bool dropped)> onDragOverPads;

    /** Shows the current state of the selected pad. */
    void refresh();

    /** Goes back to the whole waveform and closes the question. Call it when another sample is shown. */
    void reset();

    void showMessage (const juce::String& message);

    /** Asks for a confirmation in place of the last two rows. */
    void ask (const juce::String& text, const juce::String& yes, std::function<void()> onYes);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Question
    {
        juce::String text, yes;
        std::function<void()> onYes;
    };

    SampleEdit getEdit() const                          { return processor.kit.getEdit (processor.selectedPad); }
    void change (const SampleEdit& edit, Kit::Detect detect = Kit::Detect::nothing);
    void setZoom (double newZoom);
    void requestAssign (const std::vector<Kit::SliceTarget>& targets, int numLeftOut);
    void assign (const std::vector<Kit::SliceTarget>& targets);
    juce::String describeAssign (const std::vector<Kit::SliceTarget>& targets, int numLeftOut) const;

    void applyColours();
    void showColours();

    BDrumpcProcessor& processor;
    LcdColours colours { processor.getDisplayColours() };

    juce::Label nameLabel, bpmLabel, channelsLabel;
    FlatButton halveButton, doubleButton, clearButton, loadButton;

    WaveView wave;
    juce::Slider positionSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label volumeLabel, volumeValue;
    juce::Slider volumeSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };

    juce::Label startLabel, endLabel, infoLabel, fromLabel, messageLabel;
    FlatButton assignButton;
    juce::ComboBox fromBox;

    FlatButton loopButton, reverseButton, normalizeButton, fadeInButton, fadeOutButton, sliceButton;
    juce::Label zoomLabel, zoomValue;
    FlatButton zoomOutButton, zoomInButton, colourButton;

    juce::OwnedArray<FlatButton> modeButtons;
    FlatButton deleteButton;
    juce::Label sensitivityLabel, sensitivityValue;
    juce::Slider sensitivitySlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };

    juce::Label questionLabel;
    FlatButton yesButton, cancelButton;

    double zoom = 1.0;
    int selectedCut = -1;
    int draggedSlice = -1;
    std::optional<Question> question;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleDisplay)
};

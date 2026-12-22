#pragma once

#include "PadPanel.h"

/** The whole interface, always laid out at 1280 x 1048. The editor scales it to the window. */
class MainView final : public juce::Component,
                       private juce::Timer
{
public:
    static constexpr int width = 1280, height = 1048;

    explicit MainView (BDrumpcProcessor&);
    ~MainView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Shows the current state of the kit. */
    void refresh();

private:
    void timerCallback() override;
    void selectPad (int pad);
    void edited();
    void chooseSample();
    void showError (const juce::String& message);

    int bank() const                { return processor.selectedPad / Kit::padsPerBank; }

    BDrumpcProcessor& processor;
    int shownRestoreCount = 0;

    juce::Label title, channelLabel, masterLabel, masterValue;
    juce::ComboBox channelBox;
    FlatButton s950Button;
    juce::Slider masterSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };

    juce::Label lcdName, lcdChannels, lcdMessage;
    FlatButton loadButton;

    juce::Label bankLabel;
    juce::OwnedArray<FlatButton> bankButtons;
    juce::OwnedArray<PadButton> padButtons;

    PadPanel panel;

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainView)
};

class BDrumpcEditor final : public juce::AudioProcessorEditor
{
public:
    explicit BDrumpcEditor (BDrumpcProcessor&);
    ~BDrumpcEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    BDrumpcProcessor& bdrumpc;
    BDrumpcLookAndFeel lookAndFeel;
    MainView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BDrumpcEditor)
};

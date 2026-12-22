#pragma once

#include "PadPanel.h"
#include "SampleDisplay.h"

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

    /** Shows the window of the effect in a slot. */
    void openEffect (int slot);

private:
    void timerCallback() override;
    void selectPad (int pad);
    void edited();
    void chooseSample();
    void showPresetMenu();
    void choosePresetToSave();
    void choosePresetToLoad();
    void loadPreset (const juce::File& file);
    void showClearMenu (juce::Component& button);
    void showEffectMenu (int slot);
    void chooseEffect (int slot, const juce::File& file);
    void loadEffect (int slot, const juce::PluginDescription& description);
    void showBank (int bank);
    int dragSlice (juce::Point<int> screenPosition, bool dropped);

    int bank() const                { return processor.shownBank; }

    BDrumpcProcessor& processor;
    int shownRestoreCount = 0;
    int dropPad = -1;                   // the pad under a slice that is being dragged

    juce::Label title, versionLabel, channelLabel, masterLabel, masterValue;
    juce::ComboBox channelBox;
    FlatButton presetButton, s950Button;
    juce::Slider masterSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };

    juce::OwnedArray<juce::Label> effectLabels;
    juce::OwnedArray<FlatButton> effectButtons, effectMenuButtons;
    std::array<std::unique_ptr<juce::DocumentWindow>, EffectRack::numSlots> effectWindows;

    SampleDisplay display;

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

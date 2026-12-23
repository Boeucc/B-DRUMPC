#pragma once

#include "DrumEngine.h"
#include "Widgets.h"

class BDrumpcProcessor final : public juce::AudioProcessor,
                               private juce::Timer
{
public:
    BDrumpcProcessor();
    ~BDrumpcProcessor() override;

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layout) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                                 { return true; }

    const juce::String getName() const override                     { return "B-DRUMPC"; }
    bool acceptsMidi() const override                               { return true; }
    bool producesMidi() const override                              { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}

    void getStateInformation (juce::MemoryBlock& destination) override;
    void setStateInformation (const void* data, int size) override;

    /** Returns an error message for the user, or an empty string. */
    juce::String loadSample (int pad, const juce::File& file);

    /** Brings a pad back to its initial state, without a sample. */
    void initPad (int pad);

    /** Brings the whole plug-in back to its initial state. */
    void init();

    /** Loads an effect into a slot, or empties it. The first returns an error message for the user, or an empty string. */
    juce::String loadEffect (int slot, const juce::PluginDescription& description);
    void removeEffect (int slot);

    /** A preset holds the whole kit, samples and effects included. Both return an error message for the user, or an empty string. */
    juce::String savePreset (const juce::File& file);
    juce::String loadPreset (const juce::File& file);

    /** Returns an error message for the user, or an empty string. */
    juce::String applyStretch (int pad, TimeStretch::Settings settings);

    /** Returns an error message for the user, or an empty string. */
    juce::String assignSlices (int sourcePad, const std::vector<Kit::SliceTarget>& targets);

    /** Tells the host that the project has unsaved changes. Call it after changing the kit. */
    void kitChanged();

    /** Goes up whenever the whole kit is replaced, so that the editor knows when to refresh. */
    int getRestoreCount() const                                     { return restoreCount.load(); }

    /** The colours of the display are the same for all pads. They are saved in the project, not in the presets. */
    LcdColours getDisplayColours() const;
    void setDisplayColours (juce::Colour background, juce::Colour waveform);

    Kit kit;
    EffectRack effects;
    DrumEngine engine { kit, effects };

    // Kept here so that they survive closing and reopening the editor.
    int selectedPad = 0;
    int shownBank = 0;                  // differs from the bank of the selected pad after slices went to another bank
    int firstSlicePad = Kit::padsPerBank;   // where "Assign to pads" starts: B01 at first
    int selectedLfo = 0;
    int editorWidth = 0;

private:
    static BusesProperties makeBuses();
    void timerCallback() override;
    juce::ValueTree makeState() const;
    void restoreState (const juce::ValueTree& state);

    std::atomic<int> restoreCount { 0 };
    std::atomic<juce::uint32> displayBackground { Colours::lcd.getARGB() }, displayWaveform { Colours::lcdText.getARGB() };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BDrumpcProcessor)
};

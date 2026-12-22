#include <juce_audio_processors/juce_audio_processors.h>

/** Turns the left channel down to a level, which is its only setting, and the right one to half of it.
    It adds the tempo of the DAW divided by 1000 while the level is 0, to check that it gets there. */
class TestEffect final : public juce::AudioProcessor
{
public:
    TestEffect()
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                           .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo()))
    {
        addParameter (level);
    }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        auto offset = 0.0f;

        if (level->get() <= 0.0f)
            if (auto* source = getPlayHead())
                if (const auto position = source->getPosition())
                    offset = (float) position->getBpm().orFallback (0.0) / 1000.0f;

        for (int channel = 0; channel < 2; ++channel)
        {
            buffer.applyGain (channel, 0, buffer.getNumSamples(), level->get() * (channel == 0 ? 1.0f : 0.5f));
            juce::FloatVectorOperations::add (buffer.getWritePointer (channel), offset, buffer.getNumSamples());
        }
    }

    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override             { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override                                 { return true; }
    const juce::String getName() const override                     { return "B-DRUMPC Test Effect"; }
    bool acceptsMidi() const override                               { return false; }
    bool producesMidi() const override                              { return false; }
    double getTailLengthSeconds() const override                    { return 7.0; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}

    void getStateInformation (juce::MemoryBlock& destination) override
    {
        juce::MemoryOutputStream (destination, false).writeFloat (*level);
    }

    void setStateInformation (const void* data, int size) override
    {
        *level = juce::MemoryInputStream (data, (size_t) size, false).readFloat();
    }

private:
    juce::AudioParameterFloat* level = new juce::AudioParameterFloat ({ "level", 1 }, "Level", 0.0f, 1.0f, 1.0f);
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestEffect();
}

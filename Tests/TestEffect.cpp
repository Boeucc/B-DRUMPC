#include <juce_audio_processors/juce_audio_processors.h>

/** Turns the left channel down to a level and the right one to half of it, after a delay that it reports as its latency.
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
        addParameter (delay);
    }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        setLatencySamples (*delay);
        auto offset = 0.0f;

        if (level->get() <= 0.0f)
            if (auto* source = getPlayHead())
                if (const auto info = source->getPosition())
                    offset = (float) info->getBpm().orFallback (0.0) / 1000.0f;

        auto end = position;

        for (int channel = 0; channel < 2; ++channel)
        {
            buffer.applyGain (channel, 0, buffer.getNumSamples(), level->get() * (channel == 0 ? 1.0f : 0.5f));
            juce::FloatVectorOperations::add (buffer.getWritePointer (channel), offset, buffer.getNumSamples());
            end = position;

            for (int i = 0; i < buffer.getNumSamples(); ++i, end = (end + 1) % memorySize)
            {
                memory[(size_t) channel][(size_t) end] = buffer.getSample (channel, i);
                buffer.setSample (channel, i, memory[(size_t) channel][(size_t) ((end + memorySize - *delay) % memorySize)]);
            }
        }

        position = end;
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
        juce::MemoryOutputStream stream (destination, false);
        stream.writeFloat (*level);
        stream.writeInt (*delay);
    }

    void setStateInformation (const void* data, int size) override
    {
        juce::MemoryInputStream stream (data, (size_t) size, false);
        *level = stream.readFloat();
        *delay = stream.readInt();
    }

private:
    juce::AudioParameterFloat* level = new juce::AudioParameterFloat ({ "level", 1 }, "Level", 0.0f, 1.0f, 1.0f);
    juce::AudioParameterInt* delay = new juce::AudioParameterInt ({ "delay", 1 }, "Delay", 0, 1000, 0);

    static constexpr int memorySize = 1024;
    std::array<std::array<float, memorySize>, 2> memory {};
    int position = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestEffect();
}

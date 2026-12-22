#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor::BusesProperties BDrumpcProcessor::makeBuses()
{
    BusesProperties buses;

    // Only the main output starts switched on; the host activates the others when they are needed.
    for (int i = 0; i < Outputs::total; ++i)
        buses.addBus (false, Outputs::name (i),
                      Outputs::isStereo (i) ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono(),
                      i == 0);

    return buses;
}

BDrumpcProcessor::BDrumpcProcessor() : AudioProcessor (makeBuses())
{
    startTimer (2000);
}

BDrumpcProcessor::~BDrumpcProcessor()
{
    stopTimer();
}

bool BDrumpcProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    if (! layout.inputBuses.isEmpty() || layout.outputBuses.size() != Outputs::total)
        return false;

    for (int i = 0; i < Outputs::total; ++i)
    {
        const auto& bus = layout.outputBuses.getReference (i);
        const auto expected = Outputs::isStereo (i) ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono();

        if (bus != expected && (i == 0 || ! bus.isDisabled()))
            return false;
    }

    return true;
}

void BDrumpcProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
}

void BDrumpcProcessor::reset()
{
    engine.stopAllPads();
}

void BDrumpcProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    engine.process (*this, buffer, midi);
}

juce::AudioProcessorEditor* BDrumpcProcessor::createEditor()
{
    return new BDrumpcEditor (*this);
}

juce::String BDrumpcProcessor::loadSample (int pad, const juce::File& file)
{
    const auto error = kit.loadSample (pad, file);

    if (error.isEmpty())
    {
        engine.stopPad (pad);
        kitChanged();
    }

    return error;
}

void BDrumpcProcessor::clearPad (int pad)
{
    kit.clearSample (pad);
    engine.stopPad (pad);
    kitChanged();
}

void BDrumpcProcessor::init()
{
    kit.reset();
    engine.stopAllPads();
    selectedPad = 0;
    selectedLfo = 0;
    shownBank = 0;
    firstSlicePad = Kit::padsPerBank;
    ++restoreCount;
    kitChanged();
}

juce::String BDrumpcProcessor::applyStretch (int pad, TimeStretch::Settings settings)
{
    const auto error = kit.applyStretch (pad, settings);

    if (error.isEmpty())
    {
        engine.stopPad (pad);
        kitChanged();
    }

    return error;
}

juce::String BDrumpcProcessor::assignSlices (int sourcePad, const std::vector<Kit::SliceTarget>& targets)
{
    const auto error = kit.assignSlices (sourcePad, targets);

    if (error.isEmpty())
    {
        for (const auto& target : targets)
            engine.stopPad (target.pad);

        kitChanged();
    }

    return error;
}

void BDrumpcProcessor::kitChanged()
{
    updateHostDisplay (ChangeDetails{}.withNonParameterStateChanged (true));
}

void BDrumpcProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    juce::MemoryOutputStream stream (destination, false);
    kit.toValueTree().writeToStream (stream);
}

void BDrumpcProcessor::setStateInformation (const void* data, int size)
{
    const auto state = juce::ValueTree::readFromData (data, static_cast<size_t> (size));

    if (! state.isValid())
        return;

    kit.fromValueTree (state);
    engine.stopAllPads();
    ++restoreCount;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BDrumpcProcessor();
}

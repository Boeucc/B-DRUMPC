#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const juce::Identifier backgroundId ("displayBackground"), waveformId ("displayWaveform");
    // The first bytes of a preset file, to recognise other files.
    const juce::String presetHeader ("B-DRUMPC preset 1\n");
}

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
    effects.onLatencyChanged = [this] { setLatencySamples (effects.getLatency()); };
    effects.onRestored = [this] { ++restoreCount; };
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

void BDrumpcProcessor::timerCallback()
{
    kit.releaseUnusedSamples();

    if (effects.hasChanged())
        kitChanged();
}

void BDrumpcProcessor::prepareToPlay (double sampleRate, int maximumBlockSize)
{
    effects.prepare (sampleRate, maximumBlockSize);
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

double BDrumpcProcessor::getTailLengthSeconds() const     { return kit.getTailSeconds() + effects.getTailSeconds(); }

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

void BDrumpcProcessor::initPad (int pad)
{
    kit.resetPad (pad);
    engine.stopPad (pad);
    kitChanged();
}

void BDrumpcProcessor::init()
{
    kit.reset();
    effects.removeAll();
    engine.stopAllPads();
    selectedPad = 0;
    selectedLfo = 0;
    shownBank = 0;
    firstSlicePad = Kit::padsPerBank;
    setDisplayColours (Colours::lcd, Colours::lcdText);
    ++restoreCount;
    kitChanged();
}

juce::String BDrumpcProcessor::loadEffect (int slot, const juce::PluginDescription& description)
{
    const auto error = effects.load (slot, description);

    if (error.isEmpty())
        kitChanged();

    return error;
}

void BDrumpcProcessor::removeEffect (int slot)
{
    effects.remove (slot);
    kitChanged();
}

juce::ValueTree BDrumpcProcessor::makeState() const
{
    auto state = kit.toValueTree();
    state.appendChild (effects.toValueTree(), nullptr);
    return state;
}

void BDrumpcProcessor::restoreState (const juce::ValueTree& state)
{
    kit.fromValueTree (state);
    effects.fromValueTree (state.getChildWithName ("EFFECTS"));
    engine.stopAllPads();
    ++restoreCount;
}

juce::String BDrumpcProcessor::savePreset (const juce::File& file)
{
    file.getParentDirectory().createDirectory();

    // Written beside the old file first, so that a failure never damages it.
    juce::TemporaryFile temporary (file);

    {
        juce::FileOutputStream stream (temporary.getFile());

        if (! stream.openedOk() || ! stream.writeText (presetHeader, false, false, nullptr))
            return "The preset can't be saved here";

        makeState().writeToStream (stream);
        stream.flush();

        if (stream.getStatus().failed())
            return "The preset can't be saved here";
    }

    return temporary.overwriteTargetFileWithTemporary() ? juce::String() : "The preset can't be saved here";
}

juce::String BDrumpcProcessor::loadPreset (const juce::File& file)
{
    juce::FileInputStream stream (file);

    if (! stream.openedOk())
        return "This preset can't be opened";

    const auto headerLength = (int) presetHeader.getNumBytesAsUTF8();
    juce::MemoryBlock header;
    stream.readIntoMemoryBlock (header, headerLength);

    if (header != juce::MemoryBlock (presetHeader.toRawUTF8(), (size_t) headerLength))
        return "This file is not a B-DRUMPC preset";

    const auto state = juce::ValueTree::readFromStream (stream);

    if (! kit.canRestore (state))
        return "This preset is damaged";

    restoreState (state);
    kitChanged();
    return {};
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

LcdColours BDrumpcProcessor::getDisplayColours() const
{
    return LcdColours::make (juce::Colour (displayBackground), juce::Colour (displayWaveform));
}

void BDrumpcProcessor::setDisplayColours (juce::Colour background, juce::Colour waveform)
{
    displayBackground = background.withAlpha (1.0f).getARGB();
    displayWaveform = waveform.withAlpha (1.0f).getARGB();
}

void BDrumpcProcessor::kitChanged()
{
    updateHostDisplay (ChangeDetails{}.withNonParameterStateChanged (true));
}

void BDrumpcProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    juce::MemoryOutputStream stream (destination, false);
    auto state = makeState();
    state.setProperty (backgroundId, juce::Colour (displayBackground).toString(), nullptr);
    state.setProperty (waveformId, juce::Colour (displayWaveform).toString(), nullptr);
    state.writeToStream (stream);
}

void BDrumpcProcessor::setStateInformation (const void* data, int size)
{
    const auto state = juce::ValueTree::readFromData (data, static_cast<size_t> (size));

    if (! kit.canRestore (state))
        return;

    // Projects saved before version 1.2 have the original colours.
    setDisplayColours (juce::Colour::fromString (state.getProperty (backgroundId, Colours::lcd.toString()).toString()),
                       juce::Colour::fromString (state.getProperty (waveformId, Colours::lcdText.toString()).toString()));
    restoreState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BDrumpcProcessor();
}

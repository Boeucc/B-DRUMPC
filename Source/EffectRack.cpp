#include "EffectRack.h"

namespace
{
    namespace ID
    {
        #define DECLARE_ID(name) const juce::Identifier name (#name);
        DECLARE_ID (EFFECTS)
        DECLARE_ID (EFFECT)
        DECLARE_ID (slot)
        DECLARE_ID (description)
        DECLARE_ID (state)
        #undef DECLARE_ID
    }

    /** Sets the effect to stereo, or to mono if that is all it can do, without side chains if possible. */
    bool setUpBuses (juce::AudioPluginInstance& instance)
    {
        if (instance.getBusCount (true) == 0 || instance.getBusCount (false) == 0)
            return false;

        const auto stereo = juce::AudioChannelSet::stereo(), mono = juce::AudioChannelSet::mono();

        for (const auto& [input, output] : { std::pair { stereo, stereo }, std::pair { mono, stereo }, std::pair { mono, mono } })
            for (const auto mainOnly : { true, false })
            {
                auto layout = instance.getBusesLayout();

                if (mainOnly)
                    for (auto* buses : { &layout.inputBuses, &layout.outputBuses })
                        for (auto& bus : *buses)
                            bus = juce::AudioChannelSet::disabled();

                layout.inputBuses.getReference (0) = input;
                layout.outputBuses.getReference (0) = output;

                if (instance.setBusesLayout (layout))
                    return true;
            }

        return false;
    }

    /** VST3 effects must be prepared and saved on the message thread. If the host uses another one,
        this holds the message thread still. Create it before taking any other lock. */
    struct MessageThreadAccess
    {
        explicit MessageThreadAccess (bool needed)
        {
            if (needed && ! juce::MessageManager::existsAndIsCurrentThread())
                lock.emplace();
        }

        std::optional<juce::MessageManagerLock> lock;
    };
}

EffectRack::~EffectRack()
{
    cancelPendingUpdate();

    for (auto& slot : slots)
        if (slot.instance != nullptr)
            slot.instance->removeListener (this);
}

//==============================================================================
juce::Array<juce::File> EffectRack::findInstalled()
{
    juce::VST3PluginFormat format;
    juce::Array<juce::File> files;

    for (const auto& path : format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false))
        files.addIfNotAlreadyThere (juce::File (path));

    std::sort (files.begin(), files.end(), [] (auto& a, auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    return files;
}

juce::Array<juce::PluginDescription> EffectRack::findEffects (const juce::File& file)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, file.getFullPathName());

    juce::Array<juce::PluginDescription> effects;

    for (const auto* description : found)
        if (! description->isInstrument)
            effects.add (*description);

    return effects;
}

juce::String EffectRack::create (Slot& slot, const juce::PluginDescription& description) const
{
    juce::VST3PluginFormat format;
    juce::String details;
    slot.description = description;
    slot.instance = format.createInstanceFromDescription (description, rate, blockSize, details);

    if (slot.instance == nullptr)
        return description.name + " can't be loaded";

    if (! setUpBuses (*slot.instance))
    {
        slot.instance.reset();
        return description.name + " can't be used: it needs an audio input and output, stereo or mono";
    }

    slot.numInputs = slot.instance->getChannelCountOfBus (true, 0);
    slot.numOutputs = slot.instance->getChannelCountOfBus (false, 0);
    return {};
}

void EffectRack::prepareSlot (Slot& slot) const
{
    slot.instance->prepareToPlay (rate, blockSize);
}

void EffectRack::replace (int index, Slot newSlot)
{
    if (onSlotChanging != nullptr)
        onSlotChanging (index);

    auto& slot = slots[(size_t) index];

    {
        const juce::ScopedLock storage (storageLock);
        const juce::ScopedLock process (processLock);
        std::swap (slot, newSlot);
        numLoaded = (int) std::count_if (slots.begin(), slots.end(), [] (auto& s) { return s.instance != nullptr; });
        reserveBuffers();
    }

    if (slot.instance != nullptr)
        slot.instance->addListener (this);

    // The old effect is destroyed here, after the audio thread has let it go.
    if (newSlot.instance != nullptr)
        newSlot.instance->removeListener (this);

    if (updateLatency() && onLatencyChanged != nullptr)
        onLatencyChanged();
}

juce::String EffectRack::load (int index, const juce::PluginDescription& description)
{
    Slot slot;
    const auto error = create (slot, description);

    if (error.isEmpty())
    {
        prepareSlot (slot);
        replace (index, std::move (slot));
    }

    return error;
}

void EffectRack::remove (int slot)      { replace (slot, {}); }

void EffectRack::removeAll()
{
    for (int i = 0; i < numSlots; ++i)
        remove (i);
}

juce::String EffectRack::getName (int slot) const   { return slots[(size_t) slot].description.name; }
bool EffectRack::isMissing (int slot) const         { return slots[(size_t) slot].missing; }

void EffectRack::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details)
{
    if (details.programChanged || details.nonParameterStateChanged)
        changed = true;

    if (details.latencyChanged)
    {
        latencyIsOld = true;
        triggerAsyncUpdate();
    }
}

//==============================================================================
juce::ValueTree EffectRack::toValueTree() const
{
    const MessageThreadAccess access (numLoaded > 0);
    const juce::ScopedLock lock (storageLock);

    if (pending.isValid())
        return pending.createCopy();

    juce::ValueTree state (ID::EFFECTS);

    for (int i = 0; i < numSlots; ++i)
    {
        const auto& slot = slots[(size_t) i];

        if (slot.instance == nullptr && ! slot.missing)
            continue;

        auto data = slot.savedState;

        if (slot.instance != nullptr)
            slot.instance->getStateInformation (data);

        juce::ValueTree child (ID::EFFECT);
        child.setProperty (ID::slot, i, nullptr);
        child.setProperty (ID::description, slot.description.createXml()->toString (juce::XmlElement::TextFormat().singleLine()), nullptr);
        child.setProperty (ID::state, data, nullptr);
        state.appendChild (child, nullptr);
    }

    return state;
}

void EffectRack::fromValueTree (const juce::ValueTree& state)
{
    // VST3 effects can only be created on the message thread.
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        restore (state);
        return;
    }

    {
        const juce::ScopedLock lock (storageLock);
        pending = state.isValid() ? state.createCopy() : juce::ValueTree (ID::EFFECTS);
    }

    triggerAsyncUpdate();
}

void EffectRack::handleAsyncUpdate()
{
    if (latencyIsOld.exchange (false) && updateLatency() && onLatencyChanged != nullptr)
        onLatencyChanged();

    juce::ValueTree state;

    {
        const juce::ScopedLock lock (storageLock);
        state = pending;
    }

    if (state.isValid())
    {
        restore (state);

        if (onRestored != nullptr)
            onRestored();
    }
}

void EffectRack::restore (const juce::ValueTree& state)
{
    std::array<Slot, numSlots> restored;

    for (const auto& child : state)
    {
        const auto i = static_cast<int> (child.getProperty (ID::slot, -1));
        const auto xml = juce::parseXML (child.getProperty (ID::description).toString());
        juce::PluginDescription description;

        if (! juce::isPositiveAndBelow (i, numSlots) || xml == nullptr || ! description.loadFromXml (*xml))
            continue;

        auto& slot = restored[(size_t) i];
        const auto* data = child.getProperty (ID::state).getBinaryData();

        if (create (slot, description).isEmpty())
        {
            if (data != nullptr && ! data->isEmpty())
                slot.instance->setStateInformation (data->getData(), (int) data->getSize());

            prepareSlot (slot);
        }
        else
        {
            slot.missing = true;

            if (data != nullptr)
                slot.savedState = *data;
        }
    }

    for (int i = 0; i < numSlots; ++i)
        replace (i, std::move (restored[(size_t) i]));

    const juce::ScopedLock lock (storageLock);
    pending = {};
}

//==============================================================================
void EffectRack::prepare (double sampleRate, int maximumBlockSize)
{
    const MessageThreadAccess access (numLoaded > 0);

    {
        const juce::ScopedLock storage (storageLock);
        const juce::ScopedLock process (processLock);
        rate = sampleRate;
        blockSize = juce::jmax (1, maximumBlockSize);

        for (auto& slot : slots)
            if (slot.instance != nullptr)
            {
                slot.instance->releaseResources();
                prepareSlot (slot);
            }

        reserveBuffers();
    }

    if (updateLatency() && onLatencyChanged != nullptr)
        onLatencyChanged();
}

bool EffectRack::updateLatency()
{
    const juce::ScopedLock storage (storageLock);
    std::array<int, numSlots> latencies {};
    auto longest = 0;

    for (size_t i = 0; i < slots.size(); ++i)
        if (slots[i].instance != nullptr)
        {
            latencies[i] = juce::jlimit (0, 1 << 18, slots[i].instance->getLatencySamples());
            longest = juce::jmax (longest, latencies[i]);
        }

    const juce::ScopedLock process (processLock);

    for (size_t i = 0; i < slots.size(); ++i)
        returnDelays[i].setSize (2, longest - latencies[i]);

    dryDelay.setSize (Outputs::numChannels, longest);
    return latency.exchange (longest) != longest;
}

void EffectRack::Delay::setSize (int numChannels, int newLength)
{
    if (length == newLength)
        return;

    length = newLength;
    position = 0;
    memory.setSize (numChannels, length);
    memory.clear();
}

void EffectRack::Delay::process (float* const* channels, int numChannels, int numSamples)
{
    if (length == 0)
        return;

    for (int channel = 0; channel < juce::jmin (numChannels, memory.getNumChannels()); ++channel)
    {
        auto* data = channels[channel];
        auto* stored = memory.getWritePointer (channel);

        for (int i = 0, p = position; i < numSamples; ++i, p = p + 1 < length ? p + 1 : 0)
            std::swap (data[i], stored[p]);
    }

    position = (position + numSamples) % length;
}

void EffectRack::reserveBuffers()
{
    auto numChannels = 2;

    for (const auto& slot : slots)
        if (slot.instance != nullptr)
            numChannels = juce::jmax (numChannels, slot.instance->getTotalNumInputChannels(), slot.instance->getTotalNumOutputChannels());

    for (auto& buffer : sendBuffers)
        buffer.setSize (2, blockSize);

    workBuffer.setSize (numChannels, blockSize);
}

double EffectRack::getTailSeconds() const
{
    // The host may ask from the audio thread, which must not wait.
    if (const juce::ScopedTryLock lock (storageLock); lock.isLocked())
    {
        auto tail = 0.0;

        for (const auto& slot : slots)
            if (slot.instance != nullptr)
                tail = juce::jmax (tail, slot.instance->getTailLengthSeconds());

        lastTail = tail;
    }

    return lastTail + latency / rate;
}

EffectRack::Block::Block (EffectRack& r, int length) : rack (r), numSamples (length), locked (r.processLock.tryEnter())
{
    // While a slot is being changed, this block goes without effects.
    if (! locked)
        return;

    for (size_t i = 0; i < sends.size(); ++i)
        if (rack.slots[i].instance != nullptr)
        {
            auto& buffer = rack.sendBuffers[i];

            // Only a host that breaks its own maximum makes this allocate.
            if (buffer.getNumSamples() < numSamples || buffer.getNumChannels() < 2)
                buffer.setSize (2, numSamples);

            buffer.clear (0, numSamples);
            sends[i] = { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        }
}

EffectRack::Block::~Block()
{
    if (locked)
        rack.processLock.exit();
}

void EffectRack::Block::process (juce::AudioBuffer<float>& output, float* left, float* right, juce::AudioPlayHead* playHead)
{
    if (! locked)
        return;

    rack.dryDelay.process (output.getArrayOfWritePointers(), output.getNumChannels(), numSamples);

    for (size_t i = 0; i < sends.size(); ++i)
    {
        if (sends[i][0] == nullptr)
            continue;

        const auto& slot = rack.slots[i];
        auto& instance = *slot.instance;
        auto& buffer = rack.workBuffer;
        const auto numChannels = juce::jmax (instance.getTotalNumInputChannels(), instance.getTotalNumOutputChannels());
        instance.setPlayHead (playHead);

        for (int start = 0; start < numSamples; start += rack.blockSize)
        {
            const auto length = juce::jmin (rack.blockSize, numSamples - start);
            buffer.setSize (numChannels, length, false, false, true);
            buffer.clear();

            for (int side = 0; side < 2; ++side)
                buffer.addFrom (juce::jmin (side, slot.numInputs - 1), 0, sends[i][(size_t) side] + start, length, slot.numInputs == 1 ? 0.5f : 1.0f);

            rack.noMidi.clear();
            instance.processBlock (buffer, rack.noMidi);

            // The place of the sends is free now: it holds the return, in stereo, while it is delayed.
            std::array<float*, 2> wet { sends[i][0] + start, sends[i][1] + start };

            for (int side = 0; side < 2; ++side)
                juce::FloatVectorOperations::copy (wet[(size_t) side], buffer.getReadPointer (juce::jmin (side, slot.numOutputs - 1)), length);

            rack.returnDelays[i].process (wet.data(), 2, length);

            if (left != nullptr)
                juce::FloatVectorOperations::add (left + start, wet[0], length);

            if (right != nullptr)
                juce::FloatVectorOperations::add (right + start, wet[1], length);
        }

        instance.setPlayHead (nullptr);
    }
}

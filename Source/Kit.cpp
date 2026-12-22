#include "Kit.h"

#include <limits>

namespace
{
    // The host receives all samples in a single block of data, which must stay below 2 GB.
    constexpr size_t maxKitBytes = size_t { 1 } << 30;

    namespace ID
    {
        #define DECLARE_ID(name) const juce::Identifier name (#name);
        DECLARE_ID (KIT)
        DECLARE_ID (PAD)
        DECLARE_ID (midiChannel)
        DECLARE_ID (masterDb)
        DECLARE_ID (index)
        DECLARE_ID (volumeDb)
        DECLARE_ID (pan)
        DECLARE_ID (mute)
        DECLARE_ID (solo)
        DECLARE_ID (note)
        DECLARE_ID (output)
        DECLARE_ID (chokedBy)
        DECLARE_ID (sampleName)
        DECLARE_ID (sampleData)
        #undef DECLARE_ID
    }

    float readFloat (const juce::ValueTree& tree, const juce::Identifier& id, float fallback, float low, float high)
    {
        const auto value = static_cast<float> (tree.getProperty (id, fallback));
        return std::isfinite (value) ? juce::jlimit (low, high, value) : fallback;
    }

    int readInt (const juce::ValueTree& tree, const juce::Identifier& id, int fallback, int low, int high)
    {
        return juce::jlimit (low, high, static_cast<int> (tree.getProperty (id, fallback)));
    }
}

juce::String Outputs::name (int output)
{
    if (isStereo (output))
        return "Stereo " + juce::String (output * 2 + 1) + "-" + juce::String (output * 2 + 2);

    return "Mono " + juce::String (output - numStereo + 1);
}

Kit::Kit()
{
    formats.registerBasicFormats();
    resetSettings();
}

int Kit::defaultNote (int pad)
{
    // General MIDI percussion from A01 = 36 to C14 = 81. C15 takes the one General MIDI note
    // below A01, and the remaining pads continue upwards from 83.
    return pad == 46 ? 35 : 36 + pad;
}

juce::String Kit::padName (int pad)
{
    return juce::String::charToString (static_cast<juce::juce_wchar> ('A' + pad / padsPerBank))
         + juce::String (pad % padsPerBank + 1).paddedLeft ('0', 2);
}

juce::String Kit::noteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3) + " " + juce::String (note);
}

float Kit::dbToGain (float db)
{
    return juce::Decibels::decibelsToGain (db, minDb);
}

void Kit::resetSettings()
{
    midiChannel = 10;
    masterDb = 0.0f;

    for (int i = 0; i < numPads; ++i)
    {
        auto& pad = pads[(size_t) i];
        pad.volumeDb = 0.0f;
        pad.pan = 0.0f;
        pad.mute = false;
        pad.solo = false;
        pad.note = defaultNote (i);
        pad.output = 0;
        pad.chokedBy = 0;
    }
}

SampleData::Ptr Kit::decode (const juce::String& name, juce::MemoryBlock&& data, juce::String& error)
{
    SampleData::Ptr sample = new SampleData();
    sample->name = name;
    sample->fileData = std::move (data);

    std::unique_ptr<juce::AudioFormatReader> reader (
        formats.createReaderFor (std::make_unique<juce::MemoryInputStream> (sample->fileData, false)));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        error = "This file can't be read as audio";
    else if (reader->numChannels > 2)
        error = "Only mono and stereo files can be loaded";
    else if (reader->lengthInSamples > std::numeric_limits<int>::max() / 4)
        error = "This file is too long";

    if (error.isEmpty())
    {
        const auto length = static_cast<int> (reader->lengthInSamples);
        sample->sampleRate = reader->sampleRate;
        sample->audio.setSize (static_cast<int> (reader->numChannels), length);

        if (! reader->read (&sample->audio, 0, length, 0, true, true))
        {
            error = "This file can't be read as audio";
            sample->audio.setSize (0, 0);
        }
    }

    return sample;
}

juce::String Kit::loadSample (int pad, const juce::File& file)
{
    const juce::ScopedLock lock (storageLock);

    size_t usedByOthers = 0;

    for (int i = 0; i < numPads; ++i)
        if (i != pad && samples[(size_t) i] != nullptr)
            usedByOthers += samples[(size_t) i]->fileData.getSize();

    if (static_cast<size_t> (file.getSize()) + usedByOthers > maxKitBytes)
        return "The kit can't hold more than 1 GB of samples";

    juce::MemoryBlock data;

    if (! file.loadFileAsData (data))
        return "This file can't be opened";

    juce::String error;
    auto sample = decode (file.getFileNameWithoutExtension(), std::move (data), error);

    if (error.isEmpty())
        setSample (pad, sample);

    return error;
}

void Kit::setSample (int pad, SampleData::Ptr sample)
{
    if (sample != nullptr)
        storage.add (sample);

    {
        const juce::SpinLock::ScopedLockType lock (sampleLock);
        std::swap (samples[(size_t) pad], sample);
    }

    double longest = 0.0;

    for (auto& s : samples)
        if (s != nullptr)
            longest = juce::jmax (longest, s->lengthInSeconds());

    longestSample = longest;
}

SampleData::Ptr Kit::getSample (int pad) const
{
    const juce::SpinLock::ScopedLockType lock (sampleLock);
    return samples[(size_t) pad];
}

void Kit::releaseUnusedSamples()
{
    const juce::ScopedLock lock (storageLock);

    // A count of 1 means that only this list still refers to the sample, so nobody can pick it up again.
    for (int i = storage.size(); --i >= 0;)
        if (storage.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
            storage.remove (i);
}

juce::ValueTree Kit::toValueTree() const
{
    const juce::ScopedLock lock (storageLock);

    juce::ValueTree state (ID::KIT);
    state.setProperty (ID::midiChannel, midiChannel.load(), nullptr);
    state.setProperty (ID::masterDb, masterDb.load(), nullptr);

    for (int i = 0; i < numPads; ++i)
    {
        const auto& pad = pads[(size_t) i];
        juce::ValueTree child (ID::PAD);
        child.setProperty (ID::index, i, nullptr);
        child.setProperty (ID::volumeDb, pad.volumeDb.load(), nullptr);
        child.setProperty (ID::pan, pad.pan.load(), nullptr);
        child.setProperty (ID::mute, pad.mute.load(), nullptr);
        child.setProperty (ID::solo, pad.solo.load(), nullptr);
        child.setProperty (ID::note, pad.note.load(), nullptr);
        child.setProperty (ID::output, pad.output.load(), nullptr);
        child.setProperty (ID::chokedBy, static_cast<juce::int64> (pad.chokedBy.load()), nullptr);

        if (const auto& sample = samples[(size_t) i])
        {
            child.setProperty (ID::sampleName, sample->name, nullptr);
            child.setProperty (ID::sampleData, sample->fileData, nullptr);
        }

        state.appendChild (child, nullptr);
    }

    return state;
}

void Kit::fromValueTree (const juce::ValueTree& state)
{
    if (! state.hasType (ID::KIT))
        return;

    const juce::ScopedLock lock (storageLock);

    resetSettings();
    midiChannel = readInt (state, ID::midiChannel, 10, 1, 16);
    masterDb = readFloat (state, ID::masterDb, 0.0f, minDb, maxDb);

    std::array<SampleData::Ptr, numPads> loaded;

    for (const auto& child : state)
    {
        const auto i = static_cast<int> (child.getProperty (ID::index, -1));

        if (! child.hasType (ID::PAD) || ! juce::isPositiveAndBelow (i, numPads))
            continue;

        auto& pad = pads[(size_t) i];
        pad.volumeDb = readFloat (child, ID::volumeDb, 0.0f, minDb, maxDb);
        pad.pan = readFloat (child, ID::pan, 0.0f, -1.0f, 1.0f);
        pad.mute = static_cast<bool> (child.getProperty (ID::mute, false));
        pad.solo = static_cast<bool> (child.getProperty (ID::solo, false));
        pad.note = readInt (child, ID::note, defaultNote (i), 0, 127);
        pad.output = readInt (child, ID::output, 0, 0, Outputs::total - 1);
        pad.chokedBy = static_cast<uint64_t> (static_cast<juce::int64> (child.getProperty (ID::chokedBy, 0))) & ~bit (i);

        if (const auto* data = child.getProperty (ID::sampleData).getBinaryData())
        {
            // If the data can't be decoded the pad stays silent, but the data is kept and saved again.
            juce::String error;
            loaded[(size_t) i] = decode (child.getProperty (ID::sampleName).toString(), juce::MemoryBlock (*data), error);
        }
    }

    for (int i = 0; i < numPads; ++i)
        setSample (i, loaded[(size_t) i]);
}

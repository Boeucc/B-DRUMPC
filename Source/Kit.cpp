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
        DECLARE_ID (s950OnAllPads)
        DECLARE_ID (index)
        DECLARE_ID (chokedBy)
        DECLARE_ID (sampleName)
        DECLARE_ID (sampleData)
        DECLARE_ID (stretch)
        DECLARE_ID (dTime)
        DECLARE_ID (stretchPoly)
        #undef DECLARE_ID
    }

    float read (const juce::ValueTree& tree, const juce::Identifier& id, float fallback, float low, float high)
    {
        const auto value = static_cast<float> (tree.getProperty (id, fallback));
        return std::isfinite (value) ? juce::jlimit (low, high, value) : fallback;
    }

    int read (const juce::ValueTree& tree, const juce::Identifier& id, int fallback, int low, int high)
    {
        return juce::jlimit (low, high, static_cast<int> (tree.getProperty (id, fallback)));
    }

    // The three visitors for Pad::visit. The limits are empty for switches.
    struct Reset
    {
        void operator() (const juce::String&, auto& setting, auto fallback, auto...) const { setting = fallback; }
    };

    struct Save
    {
        juce::ValueTree& tree;
        void operator() (const juce::String& name, const auto& setting, auto...) const { tree.setProperty (name, setting.load(), nullptr); }
    };

    struct Restore
    {
        const juce::ValueTree& tree;

        void operator() (const juce::String& name, auto& setting, auto fallback, auto low, auto high) const
        {
            setting = read (tree, name, fallback, low, high);
        }

        void operator() (const juce::String& name, std::atomic<bool>& setting, bool fallback) const
        {
            setting = static_cast<bool> (tree.getProperty (name, fallback));
        }
    };
}

juce::String Outputs::name (int output)
{
    if (isStereo (output))
        return "Stereo " + juce::String (output * 2 + 1) + "-" + juce::String (output * 2 + 2);

    return "Mono " + juce::String (output - numStereo + 1);
}

juce::String Lfo::targetName (int target)
{
    return juce::StringArray { "Unassigned", "Pitch", "Volume", "Cutoff", "Resonance",
                               "Attack", "Decay", "Sustain", "Release", "Fine" }[target];
}

juce::String Lfo::rateName (int rate)
{
    return juce::StringArray { "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars" }[rate];
}

double Lfo::cycleLength (int rate, int feel, double quartersPerBar)
{
    const auto length = rate < 6 ? std::exp2 (rate - 4) : quartersPerBar * std::exp2 (rate - 6);
    return length * (feel == 1 ? 1.5 : feel == 2 ? 2.0 / 3.0 : 1.0);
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
    s950OnAllPads = false;

    for (int i = 0; i < numPads; ++i)
    {
        auto& pad = pads[(size_t) i];
        Pad::visit (pad, defaultNote (i), Reset{});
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
        setSample (pad, sample, {});

    return error;
}

SampleData::Ptr Kit::stretchSample (const SampleData& original, TimeStretch::Settings settings)
{
    if (settings.percent == 100 || original.audio.getNumSamples() == 0
        || TimeStretch::outputLength (original.audio.getNumSamples(), settings.percent) > TimeStretch::maxOutputSamples)
        return nullptr;

    SampleData::Ptr stretched = new SampleData();
    stretched->name = original.name;
    stretched->sampleRate = original.sampleRate;
    stretched->audio = TimeStretch::process (original.audio, settings);
    return stretched;
}

void Kit::setSample (int pad, SampleData::Ptr sample, TimeStretch::Settings stretch)
{
    auto stretched = sample != nullptr ? stretchSample (*sample, stretch) : nullptr;

    for (auto& s : { sample, stretched })
        if (s != nullptr)
            storage.addIfNotAlreadyThere (s);

    const juce::SpinLock::ScopedLockType lock (sampleLock);
    std::swap (samples[(size_t) pad], sample);
    std::swap (stretchedSamples[(size_t) pad], stretched);
    stretches[(size_t) pad] = stretch;
}

SampleData::Ptr Kit::getSample (int pad) const
{
    const juce::SpinLock::ScopedLockType lock (sampleLock);
    return samples[(size_t) pad];
}

SampleData::Ptr Kit::getSampleToPlay (int pad) const
{
    const auto s950 = usesS950 (pad);
    const juce::SpinLock::ScopedLockType lock (sampleLock);
    const auto& stretched = stretchedSamples[(size_t) pad];
    return s950 && stretched != nullptr ? stretched : samples[(size_t) pad];
}

juce::String Kit::applyStretch (int pad, TimeStretch::Settings settings)
{
    const juce::ScopedLock lock (storageLock);
    const auto sample = getSample (pad);

    if (sample == nullptr)
        return "There is no sample to stretch";

    if (TimeStretch::outputLength (sample->audio.getNumSamples(), settings.percent) > TimeStretch::maxOutputSamples)
        return "The stretched sample would be too long";

    setSample (pad, sample, settings);
    return {};
}

TimeStretch::Settings Kit::getStretch (int pad) const
{
    const juce::SpinLock::ScopedLockType lock (sampleLock);
    return stretches[(size_t) pad];
}

double Kit::getTailSeconds() const
{
    double tail = 0.0;

    for (int i = 0; i < numPads; ++i)
    {
        const auto& pad = pads[(size_t) i];

        if (const auto sample = getSampleToPlay (i))
        {
            const auto changesWithLfo = std::any_of (pad.lfos.begin(), pad.lfos.end(), [] (auto& lfo)
                                                     { return lfo.target == Lfo::release || lfo.target == Lfo::pitch
                                                             || lfo.target == Lfo::fine; });
            const auto length = sample->lengthInSeconds() / pitchRatio ((float) pad.pitch + (float) pad.fine / 100.0f);
            tail = juce::jmax (tail, changesWithLfo ? (double) Scale::maxRelease : juce::jmin (length, (double) pad.release));
        }
    }

    return tail;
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
    state.setProperty (ID::s950OnAllPads, s950OnAllPads.load(), nullptr);

    for (int i = 0; i < numPads; ++i)
    {
        const auto& pad = pads[(size_t) i];
        juce::ValueTree child (ID::PAD);
        child.setProperty (ID::index, i, nullptr);
        Pad::visit (pad, defaultNote (i), Save { child });
        child.setProperty (ID::chokedBy, static_cast<juce::int64> (pad.chokedBy.load()), nullptr);

        if (const auto& sample = samples[(size_t) i])
        {
            child.setProperty (ID::sampleName, sample->name, nullptr);
            child.setProperty (ID::sampleData, sample->fileData, nullptr);

            const auto& stretch = stretches[(size_t) i];
            child.setProperty (ID::stretch, stretch.percent, nullptr);
            child.setProperty (ID::dTime, stretch.dTime, nullptr);
            child.setProperty (ID::stretchPoly, stretch.poly, nullptr);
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
    midiChannel = read (state, ID::midiChannel, 10, 1, 16);
    masterDb = read (state, ID::masterDb, 0.0f, minDb, maxDb);
    s950OnAllPads = static_cast<bool> (state.getProperty (ID::s950OnAllPads, false));

    std::array<SampleData::Ptr, numPads> loaded;
    std::array<TimeStretch::Settings, numPads> loadedStretches;

    for (const auto& child : state)
    {
        const auto i = static_cast<int> (child.getProperty (ID::index, -1));

        if (! child.hasType (ID::PAD) || ! juce::isPositiveAndBelow (i, numPads))
            continue;

        auto& pad = pads[(size_t) i];
        Pad::visit (pad, defaultNote (i), Restore { child });
        pad.chokedBy = static_cast<uint64_t> (static_cast<juce::int64> (child.getProperty (ID::chokedBy, 0))) & ~bit (i);

        if (const auto* data = child.getProperty (ID::sampleData).getBinaryData())
        {
            // If the data can't be decoded the pad stays silent, but the data is kept and saved again.
            juce::String error;
            loaded[(size_t) i] = decode (child.getProperty (ID::sampleName).toString(), juce::MemoryBlock (*data), error);
            loadedStretches[(size_t) i] = { read (child, ID::stretch, 100, 1, 999),
                                            read (child, ID::dTime, 1000, 1, 9999),
                                            static_cast<bool> (child.getProperty (ID::stretchPoly, true)) };
        }
    }

    for (int i = 0; i < numPads; ++i)
        setSample (i, loaded[(size_t) i], loadedStretches[(size_t) i]);
}

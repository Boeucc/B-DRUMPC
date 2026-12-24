#include "Kit.h"
#include "SampleAnalysis.h"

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
        DECLARE_ID (EDIT)
        DECLARE_ID (start)
        DECLARE_ID (end)
        DECLARE_ID (loop)
        DECLARE_ID (loopStart)
        DECLARE_ID (loopEnd)
        DECLARE_ID (reverse)
        DECLARE_ID (normalize)
        DECLARE_ID (fadeIn)
        DECLARE_ID (fadeInLength)
        DECLARE_ID (fadeOut)
        DECLARE_ID (fadeOutLength)
        DECLARE_ID (slice)
        DECLARE_ID (sliceMode)
        DECLARE_ID (sensitivity)
        DECLARE_ID (bpm)
        DECLARE_ID (bpmFactor)
        DECLARE_ID (cuts)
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

    /** Calls visitor (id, value) for every number and switch of an edit, for saving and restoring. */
    void visitEdit (auto& edit, auto&& visitor)
    {
        visitor (ID::start, edit.start);
        visitor (ID::end, edit.end);
        visitor (ID::loopStart, edit.loopStart);
        visitor (ID::loopEnd, edit.loopEnd);
        visitor (ID::reverse, edit.reverse);
        visitor (ID::normalize, edit.normalize);
        visitor (ID::fadeIn, edit.fadeIn);
        visitor (ID::fadeInLength, edit.fadeInLength);
        visitor (ID::fadeOut, edit.fadeOut);
        visitor (ID::fadeOutLength, edit.fadeOutLength);
        visitor (ID::slice, edit.slice);
        visitor (ID::sliceMode, edit.sliceMode);
        visitor (ID::sensitivity, edit.sensitivity);
        visitor (ID::bpm, edit.bpm);
        visitor (ID::bpmFactor, edit.bpmFactor);
    }

    juce::ValueTree saveEdit (const SampleEdit& edit)
    {
        juce::ValueTree tree (ID::EDIT);
        visitEdit (edit, [&tree] (const juce::Identifier& id, const auto& value) { tree.setProperty (id, value, nullptr); });

        juce::StringArray cuts;

        for (const auto cut : edit.cuts)
            cuts.add (juce::String (cut));

        tree.setProperty (ID::cuts, cuts.joinIntoString (" "), nullptr);
        return tree;
    }

    SampleEdit restoreEdit (const juce::ValueTree& tree, int length)
    {
        auto edit = SampleEdit::whole (length);

        visitEdit (edit, [&tree] (const juce::Identifier& id, auto& value)
        {
            value = static_cast<std::remove_reference_t<decltype (value)>> (tree.getProperty (id, value));
        });

        for (const auto& cut : juce::StringArray::fromTokens (tree.getProperty (ID::cuts).toString(), false))
            edit.cuts.push_back (cut.getIntValue());

        edit.sanitise();
        return edit;
    }

    Playback makePlayback (const SampleEdit& edit, const SampleData* sample)
    {
        if (sample == nullptr || sample->audio.getNumSamples() == 0)
            return {};

        auto playback = Playback::make (edit, sample->audio.getNumSamples());

        if (edit.normalize)
        {
            const auto extremes = sample->getExtremes (playback.start, playback.start + playback.length);
            const auto peak = juce::jmax (-extremes.getStart(), extremes.getEnd());
            playback.gain = peak > 1.0e-5f ? 1.0f / peak : 1.0f;
        }

        return playback;
    }

    /** A sample made by the plug-in, with a file to save in the project. */
    SampleData::Ptr makeSample (const juce::String& name, juce::AudioBuffer<float>&& audio, double sampleRate)
    {
        SampleData::Ptr sample = new SampleData();
        sample->name = name;
        sample->sampleRate = sampleRate;
        sample->audio = std::move (audio);
        sample->prepareExtremes();

        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (sample->fileData, false);

        // 32-bit files hold the exact values.
        if (auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                              .withSampleRate (sampleRate)
                                                                              .withNumChannels (sample->audio.getNumChannels())
                                                                              .withBitsPerSample (32)))
            if (writer->writeFromAudioSampleBuffer (sample->audio, 0, sample->audio.getNumSamples()))
                return sample;

        return nullptr;
    }
}

juce::Range<float> SampleData::measure (int start, int end) const
{
    juce::Range<float> result;

    for (int channel = 0; channel < audio.getNumChannels() && end > start; ++channel)
    {
        const auto range = audio.findMinMax (channel, start, end - start);
        result = channel == 0 ? range : result.getUnionWith (range);
    }

    return result;
}

void SampleData::prepareExtremes()
{
    blocks.clear();

    for (int start = 0; start + blockLength <= audio.getNumSamples(); start += blockLength)
        blocks.push_back (measure (start, start + blockLength));
}

juce::Range<float> SampleData::getExtremes (int start, int end) const
{
    const auto first = (start + blockLength - 1) / blockLength;
    const auto last = juce::jmin (end / blockLength, (int) blocks.size());

    if (first >= last)
        return measure (start, end);

    auto result = blocks[(size_t) first];

    for (int i = first + 1; i < last; ++i)
        result = result.getUnionWith (blocks[(size_t) i]);

    if (start < first * blockLength)
        result = result.getUnionWith (measure (start, first * blockLength));

    if (last * blockLength < end)
        result = result.getUnionWith (measure (last * blockLength, end));

    return result;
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
        resetSettings (i);
}

void Kit::resetSettings (int pad)
{
    Pad::visit (pads[(size_t) pad], defaultNote (pad), Reset{});
    pads[(size_t) pad].chokedBy = 0;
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

        sample->prepareExtremes();
    }

    return sample;
}

juce::String Kit::loadSample (int pad, const juce::File& file)
{
    const juce::ScopedLock lock (storageLock);

    if (static_cast<size_t> (file.getSize()) + getFileBytes (bit (pad)) > maxKitBytes)
        return "The kit can't hold more than 1 GB of samples";

    juce::MemoryBlock data;

    if (! file.loadFileAsData (data))
        return "This file can't be opened";

    juce::String error;
    auto sample = decode (file.getFileNameWithoutExtension(), std::move (data), error);

    if (error.isEmpty())
    {
        auto edit = SampleEdit::whole (sample->audio.getNumSamples());
        detect (edit, *sample, Detect::tempoAndCuts);
        setSample (pad, sample, {}, edit);
        pads[(size_t) pad].sampleDb = 0.0f;     // like the edit, it belongs to the sample
    }

    return error;
}

size_t Kit::getFileBytes (uint64_t ignoredPads) const
{
    size_t total = 0;

    for (int i = 0; i < numPads; ++i)
        if ((ignoredPads & bit (i)) == 0 && samples[(size_t) i] != nullptr)
            total += samples[(size_t) i]->fileData.getSize();

    return total;
}

void Kit::resetPad (int pad)
{
    const juce::ScopedLock lock (storageLock);
    resetSettings (pad);
    setSample (pad, nullptr, {}, {});
}

void Kit::reset()
{
    // A saved kit without pads restores everything to its starting value.
    fromValueTree (juce::ValueTree (ID::KIT));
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
    stretched->prepareExtremes();
    return stretched;
}

void Kit::setSample (int pad, SampleData::Ptr sample, TimeStretch::Settings stretch, const SampleEdit& edit)
{
    auto stretched = sample != nullptr ? stretchSample (*sample, stretch) : nullptr;

    for (auto& s : { sample, stretched })
        if (s != nullptr)
            storage.addIfNotAlreadyThere (s);

    edits[(size_t) pad] = edit;
    const auto playback = makePlayback (edit, sample.get()), stretchedPlayback = makePlayback (edit, stretched.get());

    const juce::SpinLock::ScopedLockType lock (sampleLock);
    std::swap (samples[(size_t) pad], sample);
    std::swap (stretchedSamples[(size_t) pad], stretched);
    stretches[(size_t) pad] = stretch;
    playbacks[(size_t) pad] = playback;
    stretchedPlaybacks[(size_t) pad] = stretchedPlayback;
}

Kit::Playable Kit::getPlayable (int pad) const
{
    const auto s950 = usesS950 (pad);
    const auto i = (size_t) pad;
    Playable result;

    {
        const juce::SpinLock::ScopedLockType lock (sampleLock);
        const auto useStretched = s950 && stretchedSamples[i] != nullptr;
        result = { useStretched ? stretchedSamples[i] : samples[i], useStretched ? stretchedPlaybacks[i] : playbacks[i] };
    }

    result.playback.loop = pads[i].playbackMode == Pad::loopMode && result.playback.loopEnd > result.playback.loopStart;
    result.playback.alternate = s950;
    return result;
}

SampleEdit Kit::getEdit (int pad) const
{
    const juce::ScopedLock lock (storageLock);
    return edits[(size_t) pad];
}

void Kit::setEdit (int pad, SampleEdit edit, Detect what)
{
    const juce::ScopedLock lock (storageLock);
    const auto i = (size_t) pad;

    if (samples[i] == nullptr)
        return;

    edit.length = samples[i]->audio.getNumSamples();
    detect (edit, *samples[i], what);
    edit.sanitise();

    const auto playback = makePlayback (edit, samples[i].get()), stretchedPlayback = makePlayback (edit, stretchedSamples[i].get());
    edits[i] = std::move (edit);

    const juce::SpinLock::ScopedLockType shortLock (sampleLock);
    playbacks[i] = playback;
    stretchedPlaybacks[i] = stretchedPlayback;
}

void Kit::detect (SampleEdit& edit, const SampleData& sample, Detect what)
{
    if (what == Detect::nothing)
        return;

    const juce::Range<int> part { edit.start, edit.end };
    const auto rate = sample.sampleRate;

    if (what == Detect::tempoAndCuts)
        edit.bpm = SampleAnalysis::findBpm (sample.audio, rate, part);

    edit.cuts.clear();
    const auto isFull = [&edit] { return edit.cuts.size() >= (size_t) SampleEdit::maxSlices - 1; };

    // Without a tempo there is no grid.
    if (edit.sliceMode == SampleEdit::transients || edit.bpm <= 0.0)
    {
        // The first slice starts at the start of the sample, so a hit there needs no cut.
        const auto first = edit.start + juce::roundToInt (rate * 0.02);

        for (const auto& onset : SampleAnalysis::findOnsets (sample.audio, rate, part))
            if (onset.position > first && onset.strength >= 1.0f - (float) edit.sensitivity / 100.0f && ! isFull())
                edit.cuts.push_back (onset.position);

        return;
    }

    const auto divisions = 1 << (edit.sliceMode - SampleEdit::quarter);
    const auto step = 60.0 / (edit.bpm * edit.bpmFactor) * rate / divisions;

    // The grid starts where the sound starts. A last slice of less than a tenth of a step joins the one before it.
    for (int i = 1; i * step < part.getLength() - step * 0.1 && ! isFull(); ++i)
    {
        const auto distance = juce::roundToInt (i * step);
        edit.cuts.push_back (edit.reverse ? edit.end - distance : edit.start + distance);
    }

    std::sort (edit.cuts.begin(), edit.cuts.end());
}

juce::String Kit::assignSlices (int sourcePad, const std::vector<SliceTarget>& targets)
{
    const juce::ScopedLock lock (storageLock);

    const auto edit = edits[(size_t) sourcePad];
    const auto [source, playback] = getPlayable (sourcePad);

    if (source == nullptr || playback.length == 0)
        return "There is no sample to slice";

    // Every slice is copied before the first pad changes, because the loop may be on one of them.
    const auto playedLength = source->audio.getNumSamples();
    std::vector<SampleData::Ptr> slices;
    uint64_t replaced = 0;
    size_t bytes = 0;

    for (const auto& target : targets)
    {
        const auto slice = edit.getSlice (target.slice);
        const auto low = Playback::toPlayed (edit, slice.getStart(), playedLength),
                   high = Playback::toPlayed (edit, slice.getEnd(), playedLength);
        const auto first = edit.reverse ? playback.start + playback.length - high : low - playback.start;

        juce::AudioBuffer<float> audio (source->audio.getNumChannels(), juce::jmax (1, high - low));
        audio.clear();

        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            for (int i = 0; i < high - low; ++i)
                audio.setSample (channel, i, playback.readOnce (source->audio.getReadPointer (channel), first + i));

        auto sample = makeSample (source->name + " s" + juce::String (target.slice + 1).paddedLeft ('0', 2),
                                  std::move (audio), source->sampleRate);

        if (sample == nullptr)
            return "The slices can't be created";

        bytes += sample->fileData.getSize();
        replaced |= bit (target.pad);
        slices.push_back (sample);
    }

    if (bytes + getFileBytes (replaced) > maxKitBytes)
        return "The kit can't hold more than 1 GB of samples";

    // Copies the settings of the source by way of a tree that leaves out what belongs to each pad.
    juce::ValueTree settings (ID::PAD);
    Pad::visit (pads[(size_t) sourcePad], 0, Save { settings });

    for (const auto* name : { "note", "mute", "solo" })
        settings.removeProperty (name, nullptr);

    for (size_t i = 0; i < targets.size(); ++i)
    {
        Pad::visit (pads[(size_t) targets[i].pad], 0, [&settings] (const juce::String& name, auto& setting, auto... defaultAndLimits)
        {
            if (settings.hasProperty (name))
                Restore { settings } (name, setting, defaultAndLimits...);
        });

        // A slice of a loop is played once.
        if (pads[(size_t) targets[i].pad].playbackMode == Pad::loopMode)
            pads[(size_t) targets[i].pad].playbackMode = Pad::adsrMode;

        auto sliceEdit = SampleEdit::whole (slices[i]->audio.getNumSamples());
        detect (sliceEdit, *slices[i], Detect::tempoAndCuts);
        setSample (targets[i].pad, slices[i], {}, sliceEdit);
    }

    return {};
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

    setSample (pad, sample, settings, edits[(size_t) pad]);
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

        if (const auto [sample, playback] = getPlayable (i); sample != nullptr)
        {
            auto lowestPitch = (float) pad.pitch + (float) pad.fine / 100.0f;
            auto release = (double) pad.release;

            for (const auto& lfo : pad.lfos)
            {
                if (lfo.target == Lfo::pitch)
                    lowestPitch -= lfo.intensity * Lfo::pitchDepth;
                else if (lfo.target == Lfo::fine)
                    lowestPitch -= lfo.intensity * Lfo::fineDepth;
                else if (lfo.target == Lfo::release)
                    release = Scale::maxRelease;
            }

            const auto length = playback.length / sample->sampleRate / pitchRatio (lowestPitch);
            tail = juce::jmax (tail, pad.playbackMode == Pad::oneShotMode ? length
                                     : pad.playbackMode == Pad::adsrMode  ? juce::jmin (length, release)
                                                                          : 0.0);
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
            child.appendChild (saveEdit (edits[(size_t) i]), nullptr);
        }

        state.appendChild (child, nullptr);
    }

    return state;
}

bool Kit::canRestore (const juce::ValueTree& state)
{
    return state.hasType (ID::KIT)
        && std::count_if (state.begin(), state.end(), [] (const auto& child) { return child.hasType (ID::PAD); }) == numPads;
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
    std::array<SampleEdit, numPads> loadedEdits;

    for (const auto& child : state)
    {
        const auto i = static_cast<int> (child.getProperty (ID::index, -1));

        if (! child.hasType (ID::PAD) || ! juce::isPositiveAndBelow (i, numPads))
            continue;

        auto& pad = pads[(size_t) i];
        Pad::visit (pad, defaultNote (i), Restore { child });

        // Before the playback modes existed, every pad followed the ADSR.
        if (! child.hasProperty ("playbackMode"))
            pad.playbackMode = Pad::adsrMode;

        pad.chokedBy = static_cast<uint64_t> (static_cast<juce::int64> (child.getProperty (ID::chokedBy, 0))) & ~bit (i);

        if (const auto* data = child.getProperty (ID::sampleData).getBinaryData())
        {
            // If the data can't be decoded the pad stays silent, but the data is kept and saved again.
            juce::String error;
            loaded[(size_t) i] = decode (child.getProperty (ID::sampleName).toString(), juce::MemoryBlock (*data), error);
            loadedStretches[(size_t) i] = { read (child, ID::stretch, 100, 1, 999),
                                            read (child, ID::dTime, 1000, 1, 9999),
                                            static_cast<bool> (child.getProperty (ID::stretchPoly, true)) };

            auto& edit = loadedEdits[(size_t) i];
            const auto length = loaded[(size_t) i]->audio.getNumSamples();

            if (const auto saved = child.getChildWithName (ID::EDIT); saved.isValid())
            {
                edit = restoreEdit (saved, length);

                // The first version with a display saved the loop here.
                if (static_cast<bool> (saved.getProperty (ID::loop, false)))
                    pad.playbackMode = Pad::loopMode;
            }
            else if (length > 0)
            {
                // A project saved before the display existed.
                edit = SampleEdit::whole (length);
                detect (edit, *loaded[(size_t) i], Detect::tempoAndCuts);
            }
        }
    }

    for (int i = 0; i < numPads; ++i)
        setSample (i, loaded[(size_t) i], loadedStretches[(size_t) i], loadedEdits[(size_t) i]);
}

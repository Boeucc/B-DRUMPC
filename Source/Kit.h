#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <atomic>
#include <cstdint>

/** A decoded sample, together with the original file so that it can be saved inside the project. */
struct SampleData final : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<SampleData>;

    juce::String name;
    juce::MemoryBlock fileData;
    juce::AudioBuffer<float> audio;     // empty if the data could not be decoded
    double sampleRate = 44100.0;

    double lengthInSeconds() const { return audio.getNumSamples() / sampleRate; }
};

namespace Outputs
{
    constexpr int numStereo = 8, numMono = 16, total = numStereo + numMono;

    constexpr bool isStereo (int output) { return output < numStereo; }
    juce::String name (int output);
}

struct Pad
{
    std::atomic<float> volumeDb { 0.0f };
    std::atomic<float> pan { 0.0f };            // -1 left, +1 right
    std::atomic<bool> mute { false }, solo { false };
    std::atomic<int> note { 36 };
    std::atomic<int> output { 0 };              // index of the output bus
    std::atomic<uint64_t> chokedBy { 0 };       // one bit for each pad that stops this one
};

/** The 64 pads and the global settings. Settings are atomics that the audio thread reads directly. */
class Kit
{
public:
    static constexpr int numBanks = 4, padsPerBank = 16, numPads = numBanks * padsPerBank;
    static constexpr float minDb = -60.0f, maxDb = 6.0f;    // minDb means silence

    Kit();

    std::array<Pad, numPads> pads;
    std::atomic<int> midiChannel { 10 };
    std::atomic<float> masterDb { 0.0f };

    static int defaultNote (int pad);
    static juce::String padName (int pad);      // "A01"
    static juce::String noteName (int note);    // "C1 36"
    static float dbToGain (float db);
    static uint64_t bit (int pad) { return uint64_t { 1 } << pad; }

    /** Returns an error message for the user, or an empty string. */
    juce::String loadSample (int pad, const juce::File& file);
    SampleData::Ptr getSample (int pad) const;
    double getLongestSampleSeconds() const { return longestSample.load(); }

    juce::ValueTree toValueTree() const;
    void fromValueTree (const juce::ValueTree& state);

    /** Frees replaced samples that are no longer playing. Never call this on the audio thread. */
    void releaseUnusedSamples();

private:
    SampleData::Ptr decode (const juce::String& name, juce::MemoryBlock&& data, juce::String& error);
    void setSample (int pad, SampleData::Ptr sample);
    void resetSettings();

    juce::AudioFormatManager formats;

    // Held while samples are loaded, saved or freed; the audio thread never takes it.
    juce::CriticalSection storageLock;

    // Every living sample is also referenced here, so the audio thread never deletes one.
    juce::ReferenceCountedArray<SampleData> storage;

    // Protects only the copy of these pointers, so it is held for a few nanoseconds.
    mutable juce::SpinLock sampleLock;
    std::array<SampleData::Ptr, numPads> samples;

    std::atomic<double> longestSample { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Kit)
};

#pragma once

#include "Dsp.h"
#include "SampleEdit.h"
#include "TimeStretch.h"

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

    /** Lowest and highest value of all channels between two positions. */
    juce::Range<float> getExtremes (int start, int end) const;

    /** Makes getExtremes fast. Call it once the audio is complete. */
    void prepareExtremes();

private:
    static constexpr int blockLength = 128;
    std::vector<juce::Range<float>> blocks;

    juce::Range<float> measure (int start, int end) const;
};

namespace Outputs
{
    constexpr int numStereo = 8, numMono = 16, total = numStereo + numMono,
                  numChannels = numStereo * 2 + numMono;

    constexpr bool isStereo (int output) { return output < numStereo; }
    juce::String name (int output);
}

/** Converts the settings that are not linear to knob positions from 0 to 1, and back. */
namespace Scale
{
    constexpr float maxAttack = 2.0f, maxDecay = 5.0f, maxRelease = 10.0f;      // seconds
    constexpr float minCutoff = 20.0f, maxCutoff = 20000.0f;

    // Cubic, for fine control of short times.
    inline float timeToKnob (float seconds, float longest)      { return std::cbrt (seconds / longest); }
    inline float knobToTime (float position, float longest)     { return position * position * position * longest; }

    inline float cutoffToKnob (float hz)                        { return std::log (hz / minCutoff) / std::log (maxCutoff / minCutoff); }
    inline float knobToCutoff (float position)                  { return minCutoff * std::pow (maxCutoff / minCutoff, position); }
}

enum class FilterType { lowPass, highPass, bandPass };

struct Lfo
{
    // Saved as a number in the DAW project: new targets go at the end.
    enum Target { none, pitch, volume, cutoff, resonance, attack, decay, sustain, release, fine, numTargets };

    static constexpr int numRates = 9;                      // 1/64 to 4 bars
    static constexpr float minHz = 0.05f, maxHz = 20.0f;
    static constexpr float pitchDepth = 12.0f, fineDepth = 1.0f;    // semitones each way at full intensity
    static constexpr float knobDepth = 0.5f;                        // of the travel of the other commands, each way

    /** The LFOs on the volume only turn the sound down, to silence at full intensity.
        Takes the sum of their intensities and of their values, and returns a gain. */
    static float tremolo (float totalIntensity, float modulation)
    {
        return juce::jlimit (0.0f, 1.0f, 1.0f - 0.5f * (totalIntensity - modulation));
    }

    static juce::String targetName (int target);
    static juce::String rateName (int rate);

    /** Length of a cycle in quarter notes. */
    static double cycleLength (int rate, int feel, double quartersPerBar);

    std::atomic<int> target { none }, wave { 0 }, rate { 4 }, feel { 0 };       // feel: 0 straight, 1 dotted, 2 triplet
    std::atomic<bool> sync { true };
    std::atomic<float> hz { 1.0f }, intensity { 0.5f };
};

/** All the settings of a pad. */
struct Pad
{
    static constexpr int numLfos = 4, numSends = 3;

    /** When the note ends, ADSR fades with the release, while Touch and Loop stop at once. Loop repeats the
        loop while the note is held. One Shot always plays the whole sample. Only ADSR uses the envelope.
        Saved as a number in the DAW project. */
    enum PlaybackMode { adsrMode, touchMode, loopMode, oneShotMode, numPlaybackModes };

    std::atomic<float> volumeDb, pan;                       // pan: -1 left, +1 right
    std::atomic<float> sampleDb;                            // the level of the sample itself, set in the display
    std::atomic<bool> mute, solo;
    std::atomic<int> playbackMode;                          // a PlaybackMode
    std::atomic<int> note, output;                          // output: index of the output bus
    std::atomic<uint64_t> chokedBy { 0 };                   // one bit for each pad that stops this one

    std::atomic<int> pitch;                                 // semitones
    std::atomic<int> fine;                                  // cents
    std::atomic<int> filterType;                            // a FilterType
    std::atomic<float> cutoff, resonance;
    std::atomic<float> attack, decay, sustain, release;     // seconds, and 0 to 1 for the sustain

    std::atomic<float> velocityX, velocityY;                // the point that shapes the curve
    std::atomic<bool> velocityToFilter;

    std::atomic<bool> touch;                                // Drummer Touch
    std::atomic<float> touchAttackMs, touchLowCut;
    std::atomic<int> touchSlope;

    std::atomic<bool> s950;
    std::atomic<float> bandwidth;

    std::array<std::atomic<float>, numSends> sends;         // to the effect slots, 0 to 1

    std::array<Lfo, numLfos> lfos;

    /** Calls visitor (name, setting, default, lowest, highest) for every numeric setting and
        visitor (name, setting, default) for every switch. Resetting, saving and restoring all use this list. */
    template <typename Self, typename Visitor>
    static void visit (Self& pad, int defaultNote, Visitor&& visitor)
    {
        visitor ("volumeDb", pad.volumeDb, 0.0f, -60.0f, 6.0f);
        visitor ("sampleDb", pad.sampleDb, 0.0f, -60.0f, 6.0f);
        visitor ("pan", pad.pan, 0.0f, -1.0f, 1.0f);
        visitor ("mute", pad.mute, false);
        visitor ("solo", pad.solo, false);
        visitor ("note", pad.note, defaultNote, 0, 127);
        visitor ("output", pad.output, 0, 0, Outputs::total - 1);
        visitor ("playbackMode", pad.playbackMode, (int) oneShotMode, 0, numPlaybackModes - 1);
        visitor ("pitch", pad.pitch, 0, -24, 24);
        visitor ("fine", pad.fine, 0, -100, 100);
        visitor ("filterType", pad.filterType, 0, 0, 2);
        visitor ("cutoff", pad.cutoff, Scale::maxCutoff, Scale::minCutoff, Scale::maxCutoff);
        visitor ("resonance", pad.resonance, 0.0f, 0.0f, 1.0f);
        visitor ("attack", pad.attack, 0.0f, 0.0f, Scale::maxAttack);
        visitor ("decay", pad.decay, 0.3f, 0.0f, Scale::maxDecay);
        visitor ("sustain", pad.sustain, 1.0f, 0.0f, 1.0f);
        visitor ("release", pad.release, 5.0f, 0.0f, Scale::maxRelease);
        visitor ("velocityX", pad.velocityX, 0.5f, 0.26f, 0.74f);
        visitor ("velocityY", pad.velocityY, 0.5f, 0.26f, 0.74f);
        visitor ("velocityToFilter", pad.velocityToFilter, false);
        visitor ("touch", pad.touch, false);
        visitor ("touchAttackMs", pad.touchAttackMs, 20.0f, 0.0f, 50.0f);
        visitor ("touchLowCut", pad.touchLowCut, 250.0f, 20.0f, 500.0f);
        visitor ("touchSlope", pad.touchSlope, 12, 6, 24);
        visitor ("s950", pad.s950, false);
        visitor ("bandwidth", pad.bandwidth, 12000.0f, 3000.0f, 19200.0f);

        for (size_t i = 0; i < numSends; ++i)
            visitor ("send" + juce::String (i + 1), pad.sends[i], 0.0f, 0.0f, 1.0f);

        for (size_t i = 0; i < numLfos; ++i)
        {
            auto& lfo = pad.lfos[i];
            const auto name = [i] (const char* setting) { return "lfo" + juce::String (i + 1) + setting; };
            visitor (name ("Target"), lfo.target, 0, 0, Lfo::numTargets - 1);
            visitor (name ("Wave"), lfo.wave, 0, 0, 3);
            visitor (name ("Sync"), lfo.sync, true);
            visitor (name ("Rate"), lfo.rate, 4, 0, Lfo::numRates - 1);
            visitor (name ("Feel"), lfo.feel, 0, 0, 2);
            visitor (name ("Hz"), lfo.hz, 1.0f, Lfo::minHz, Lfo::maxHz);
            visitor (name ("Intensity"), lfo.intensity, 0.5f, 0.0f, 1.0f);
        }
    }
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
    std::atomic<bool> s950OnAllPads { false };

    static int defaultNote (int pad);
    static juce::String padName (int pad);      // "A01"
    static juce::String noteName (int note);    // "C1 36"
    static float dbToGain (float db);
    static float pitchRatio (float semitones)   { return std::exp2 (semitones / 12.0f); }
    static uint64_t bit (int pad) { return uint64_t { 1 } << pad; }

    /** Returns an error message for the user, or an empty string. */
    juce::String loadSample (int pad, const juce::File& file);
    SampleData::Ptr getSample (int pad) const;

    /** Takes the sample off the pad and brings its settings back to their starting values. */
    void resetPad (int pad);

    /** Empties every pad and brings every setting back to its starting value. */
    void reset();

    /** True if the pad plays in S950 mode, because of its own switch or the global one. */
    bool usesS950 (int pad) const   { return s950OnAllPads || pads[(size_t) pad].s950; }

    /** The sample as the pad plays it now: the stretched version, if there is one, in S950 mode. */
    SampleData::Ptr getSampleToPlay (int pad) const;

    /** What a new voice needs: the sample to play and how to read it. Safe on the audio thread. */
    struct Playable
    {
        SampleData::Ptr sample;
        Playback playback;
    };

    Playable getPlayable (int pad) const;

    /** What to find again in the sample after a change in the display. Finding the cuts drops the ones moved by hand. */
    enum class Detect { nothing, cuts, tempoAndCuts };

    SampleEdit getEdit (int pad) const;
    void setEdit (int pad, SampleEdit edit, Detect detect = Detect::nothing);

    struct SliceTarget
    {
        int slice, pad;
    };

    /** Copies slices of a pad to other pads, as new samples that sound as they do now, with the settings of the pad.
        Note, choke, mute and solo of the other pads stay as they are.
        Returns an error message for the user, or an empty string. */
    juce::String assignSlices (int sourcePad, const std::vector<SliceTarget>& targets);

    /** Stretches the original sample of the pad. At 100% the original comes back.
        Returns an error message for the user, or an empty string. */
    juce::String applyStretch (int pad, TimeStretch::Settings settings);
    TimeStretch::Settings getStretch (int pad) const;

    /** How long a sound can last after its note has ended. */
    double getTailSeconds() const;

    juce::ValueTree toValueTree() const;

    /** True if the state is a complete kit. */
    static bool canRestore (const juce::ValueTree& state);
    void fromValueTree (const juce::ValueTree& state);

    /** Frees replaced samples that are no longer playing. Never call this on the audio thread. */
    void releaseUnusedSamples();

private:
    SampleData::Ptr decode (const juce::String& name, juce::MemoryBlock&& data, juce::String& error);
    void setSample (int pad, SampleData::Ptr sample, TimeStretch::Settings stretch, const SampleEdit& edit);
    static void detect (SampleEdit& edit, const SampleData& sample, Detect what);
    size_t getFileBytes (uint64_t ignoredPads) const;
    SampleData::Ptr stretchSample (const SampleData& original, TimeStretch::Settings settings);
    void resetSettings();
    void resetSettings (int pad);

    juce::AudioFormatManager formats;

    // Held while samples are loaded, saved or freed; the audio thread never takes it.
    juce::CriticalSection storageLock;

    // Every living sample is also referenced here, so the audio thread never deletes one.
    juce::ReferenceCountedArray<SampleData> storage;

    // Protects only the copy of the values below, so it is held for a few nanoseconds.
    mutable juce::SpinLock sampleLock;
    std::array<SampleData::Ptr, numPads> samples, stretchedSamples;
    std::array<TimeStretch::Settings, numPads> stretches;
    std::array<Playback, numPads> playbacks, stretchedPlaybacks;

    // Used with the storage lock only.
    std::array<SampleEdit, numPads> edits;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Kit)
};

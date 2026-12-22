#pragma once

#include "Kit.h"

#include <juce_audio_processors/juce_audio_processors.h>

/** Plays the kit: MIDI and mouse hits in, 8 stereo and 16 mono output buses out. */
class DrumEngine
{
public:
    static constexpr int maxVoices = Kit::numPads;      // each pad plays one sound at a time

    explicit DrumEngine (Kit& kitToPlay) : kit (kitToPlay) {}

    void prepare (double sampleRate);
    void process (juce::AudioProcessor& processor, juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi);

    // These can be called from any thread and take effect in the next audio block.
    void triggerPad (int pad)   { pendingHits.fetch_or (Kit::bit (pad)); }
    void stopPad (int pad)      { pendingStops.fetch_or (Kit::bit (pad)); }
    void stopAllPads()          { pendingStops = ~uint64_t { 0 }; }

    int getNumPlayingVoices() const;    // voices that are fading out are not counted

private:
    struct Voice
    {
        SampleData::Ptr sample;         // null when the voice is free
        int pad = 0;
        double position = 0.0, increment = 1.0;
        float gain = 1.0f;
        uint64_t age = 0;
        int fadeRemaining = -1;         // -1 while the voice is not being stopped

        bool isPlaying() const { return sample != nullptr && fadeRemaining < 0; }
    };

    /** Gains of a pad at the start and at the end of the current block. */
    struct PadGains
    {
        float left = 0.0f, right = 0.0f, mono = 0.0f;
    };

    struct BusChannels
    {
        float* left = nullptr;
        float* right = nullptr;
    };

    void updateTargetGains();
    void hitPads (uint64_t padMask, float velocity);
    void startVoice (int pad, float velocity);
    void stopVoices (uint64_t padMask);
    void fadeOut (Voice& voice);
    void render (int start, int numSamples);
    void renderVoice (Voice& voice, int start, int numSamples);

    Kit& kit;
    double outputRate = 44100.0;
    int fadeLength = 1;
    int blockLength = 1;
    uint64_t nextAge = 0;
    bool gainsAreValid = false;
    float currentMaster = 1.0f;

    // The extra voices let the ones that have just been stopped fade out without a click.
    std::array<Voice, maxVoices * 2> voices;
    std::array<PadGains, Kit::numPads> currentGains, targetGains;
    std::array<BusChannels, Outputs::total> buses;

    std::atomic<uint64_t> pendingHits { 0 }, pendingStops { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumEngine)
};

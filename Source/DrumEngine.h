#pragma once

#include "EffectRack.h"

/** Plays the kit: MIDI and mouse hits in, 8 stereo and 16 mono output buses out.
    The effects of the rack come out of the main output. */
class DrumEngine
{
public:
    static constexpr int maxVoices = Kit::numPads;      // each pad plays one sound at a time

    DrumEngine (Kit& kitToPlay, EffectRack& rack) : kit (kitToPlay), effects (rack) {}

    void prepare (double sampleRate);
    void process (juce::AudioProcessor& processor, juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi);

    // These can be called from any thread and take effect in the next audio block.
    void triggerPad (int pad)   { pendingHits.fetch_or (Kit::bit (pad)); }
    void releasePad (int pad)   { pendingReleases.fetch_or (Kit::bit (pad)); }
    void stopPad (int pad)      { pendingStops.fetch_or (Kit::bit (pad)); }
    void stopAllPads()          { pendingStops = ~uint64_t { 0 }; }

    int getNumPlayingVoices() const;    // voices that are fading out are not counted

    /** Chooses the pad whose LFOs can be followed in real time with getWatchedModulation. */
    void watchPad (int pad);

    /** What the LFOs of that pad on a target add up to now, from -1 to 1 at full intensity. */
    float getWatchedModulation (Lfo::Target target) const   { return watchedModulation[(size_t) target]; }

private:
    static constexpr int mouse = -1;    // used as the note of a voice that was started with the mouse

    struct Voice
    {
        SampleData::Ptr sample;         // null when the voice is free
        Playback playback;              // changes in the display are heard from the next hit
        int pad = 0;
        int note = mouse;
        uint64_t age = 0;
        float velocity = 1.0f;          // after the velocity curve
        bool s950 = false;
        int mode = Pad::adsrMode;       // a Pad::PlaybackMode

        double position = 0.0;          // in the sound, outside S950 mode
        Dsp::Envelope envelope;
        float touchAttack = 0.0f;       // seconds that Drummer Touch adds to the attack
        float cutoffKnob = 1.0f;        // smoothed, with all modulations
        float tremolo = 1.0f;           // smoothed gain of the LFOs on the volume
        bool justStarted = true;

        struct Channel
        {
            Dsp::S950Channel s950;
            Dsp::Svf filter;
            Dsp::Butterworth6 s950Filter;
            Dsp::LowCut lowCut;
        };

        std::array<Channel, 2> channels;

        int fadeRemaining = -1, fadeLength = 1;     // fadeRemaining is -1 while the voice is not being stopped

        bool isPlaying() const { return sample != nullptr && fadeRemaining < 0; }
    };

    /** What the LFOs of a pad add up to, for each target, from -1 to 1 at full intensity. */
    using Modulation = std::array<float, Lfo::numTargets>;

    /** Phase of an LFO at the start of the block, in cycles. */
    struct LfoPhase
    {
        double start = 0.0, increment = 0.0;
    };

    /** Gains of a pad at the start and at the end of the current block. */
    struct PadGains
    {
        float left = 0.0f, right = 0.0f, mono = 0.0f;
        std::array<float, Pad::numSends> sends {};      // on top of the others
    };

    struct BusChannels
    {
        float* left = nullptr;
        float* right = nullptr;
    };

    void updateTargetGains();
    void updateLfos (juce::AudioPlayHead* playHead);
    Modulation getModulation (int pad, int position) const;
    void hitPads (uint64_t padMask, float velocity, int note);
    void startVoice (int pad, float velocity, int note);
    void endNote (Voice&);
    void stopVoices (uint64_t padMask);
    void fadeOut (Voice& voice, double seconds = 0.003);
    void render (const EffectRack::Block& sends, int start, int numSamples);
    void renderChunk (Voice& voice, const EffectRack::Block& sends, int start, int numSamples);

    Kit& kit;
    EffectRack& effects;
    double outputRate = 44100.0;
    int blockLength = 1;
    uint64_t nextAge = 0;
    bool gainsAreValid = false;
    float currentMaster = 1.0f;

    // The extra voices let the ones that have just been stopped fade out without a click.
    std::array<Voice, maxVoices * 2> voices;
    std::array<PadGains, Kit::numPads> currentGains, targetGains;
    std::array<std::array<LfoPhase, Pad::numLfos>, Kit::numPads> lfoPhases;
    std::array<BusChannels, Outputs::total> buses;

    std::atomic<int> watchedPad { 0 };
    std::array<std::atomic<float>, Lfo::numTargets> watchedModulation {};
    std::atomic<uint64_t> pendingHits { 0 }, pendingReleases { 0 }, pendingStops { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumEngine)
};

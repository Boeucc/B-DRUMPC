#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

/** Cyclic time stretch in the style of the Akai samplers: it repeats or skips short stretches of sound,
    so the duration changes and the pitch does not. */
namespace TimeStretch
{
    constexpr int maxOutputSamples = 30'000'000;    // about 11 minutes at 44.1 kHz

    struct Settings
    {
        int percent = 100;      // 1 to 999, 100 is the original duration
        int dTime = 1000;       // 1 to 9999, length of each stretch in samples
        bool poly = true;       // mono lines up each join with the waveform, poly keeps a steady cycle

        bool operator== (const Settings&) const = default;
    };

    int outputLength (int inputLength, int percent);
    juce::AudioBuffer<float> process (const juce::AudioBuffer<float>& input, const Settings& settings);

    /** Auto-D: the D-Time between 800 and 1400 at which the sound repeats itself best. */
    int findDTime (const juce::AudioBuffer<float>& input);
}

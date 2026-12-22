#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

/** Finds the hits and the tempo of a loop. Positions are in samples from the start of the audio. */
namespace SampleAnalysis
{
    struct Onset
    {
        int position = 0;
        float strength = 0.0f;      // 0 to 1, the strongest hit is 1
    };

    /** The hits between two positions, in order. */
    std::vector<Onset> findOnsets (const juce::AudioBuffer<float>& audio, double sampleRate, juce::Range<int> part);

    /** The tempo of a loop, or 0 if there is no clear one. It trusts that the loop has been trimmed:
        when the part is close to a whole number of beats, the tempo fits it exactly. */
    double findBpm (const juce::AudioBuffer<float>& audio, double sampleRate, juce::Range<int> part);
}

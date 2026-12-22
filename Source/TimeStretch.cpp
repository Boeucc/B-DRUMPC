#include "TimeStretch.h"

#include <cmath>
#include <vector>

namespace
{
    float mixAt (const juce::AudioBuffer<float>& audio, juce::int64 i)
    {
        if (i < 0 || i >= audio.getNumSamples())
            return 0.0f;

        auto sum = 0.0f;

        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            sum += audio.getSample (channel, (int) i);

        return sum;
    }

    /** How alike two places of the sound are, from -1 to 1. */
    float similarity (const juce::AudioBuffer<float>& audio, juce::int64 a, juce::int64 b, int length, int step)
    {
        auto ab = 0.0f, aa = 1.0e-9f, bb = 1.0e-9f;

        for (int i = 0; i < length; i += step)
        {
            const auto x = mixAt (audio, a + i), y = mixAt (audio, b + i);
            ab += x * y;
            aa += x * x;
            bb += y * y;
        }

        return ab / std::sqrt (aa * bb);
    }
}

int TimeStretch::outputLength (int inputLength, int percent)
{
    const auto length = (static_cast<juce::int64> (inputLength) * percent + 50) / 100;
    return static_cast<int> (juce::jlimit<juce::int64> (1, std::numeric_limits<int>::max(), length));
}

juce::AudioBuffer<float> TimeStretch::process (const juce::AudioBuffer<float>& input, const Settings& settings)
{
    const auto length = outputLength (input.getNumSamples(), settings.percent);
    const auto cycle = settings.dTime;
    const auto fade = cycle / 4;

    juce::AudioBuffer<float> output (input.getNumChannels(), length);
    output.clear();

    juce::int64 previousSource = 0;

    for (juce::int64 start = 0; start < length; start += cycle)
    {
        auto source = start * 100 / settings.percent;

        // Where the previous stretch would have carried on.
        const auto continuation = previousSource + cycle;

        if (! settings.poly && start > 0 && fade >= 8)
        {
            const auto range = cycle / 2;
            const auto step = juce::jmax (1, cycle / 250);
            auto best = source;
            auto bestScore = -2.0f;

            for (auto candidate = juce::jmax<juce::int64> (0, source - range); candidate <= source + range; candidate += step)
                if (const auto score = similarity (input, continuation, candidate, fade, step); score > bestScore)
                {
                    bestScore = score;
                    best = candidate;
                }

            source = best;
        }

        const auto count = static_cast<int> (juce::jmin<juce::int64> (cycle, length - start));

        for (int channel = 0; channel < input.getNumChannels(); ++channel)
        {
            const auto* in = input.getReadPointer (channel);
            auto* out = output.getWritePointer (channel);
            const auto at = [&] (juce::int64 i) { return i >= 0 && i < input.getNumSamples() ? in[i] : 0.0f; };

            for (int i = 0; i < count; ++i)
            {
                auto value = at (source + i);

                if (start > 0 && i < fade)
                {
                    const auto mix = static_cast<float> (i + 1) / static_cast<float> (fade + 1);
                    value = value * mix + at (continuation + i) * (1.0f - mix);
                }

                out[start + i] = value;
            }
        }

        previousSource = source;
    }

    return output;
}

int TimeStretch::findDTime (const juce::AudioBuffer<float>& input)
{
    constexpr int low = 800, high = 1400, window = 4096;
    const auto length = input.getNumSamples();

    if (length < high * 2)
        return Settings{}.dTime;

    // Listen from the loudest point, where the sound is clearest.
    auto loudest = 0;
    auto peak = 0.0f;

    for (int i = 0; i < length - high * 2; ++i)
        if (const auto level = std::abs (mixAt (input, i)); level > peak)
        {
            peak = level;
            loudest = i;
        }

    auto best = Settings{}.dTime;
    auto bestScore = -2.0f;

    for (int lag = low; lag <= high; ++lag)
        if (const auto score = similarity (input, loudest, loudest + lag, juce::jmin (window, length - loudest - lag), 2); score > bestScore)
        {
            bestScore = score;
            best = lag;
        }

    return best;
}

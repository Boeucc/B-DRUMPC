#include "SampleAnalysis.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace
{
    constexpr int numBands = 3;
    constexpr double framesPerSecond = 200.0;

    using Frame = std::array<float, numBands>;

    float mixAt (const juce::AudioBuffer<float>& audio, int position)
    {
        auto sum = 0.0f;

        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            sum += audio.getSample (channel, position);

        return sum;
    }

    int frameLength (double sampleRate)     { return juce::jmax (1, juce::roundToInt (sampleRate / framesPerSecond)); }

    /** Level of the lows, of the mids and of the highs in each frame of 5 ms. */
    std::vector<Frame> measureLevels (const juce::AudioBuffer<float>& audio, double sampleRate, juce::Range<int> part)
    {
        const auto hop = frameLength (sampleRate);
        const auto coefficient = [sampleRate] (double hz)
        {
            return static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * hz / sampleRate));
        };
        const auto lowCoefficient = coefficient (150.0), highCoefficient = coefficient (2500.0);

        std::vector<Frame> levels ((size_t) (part.getLength() / hop));
        auto low = 0.0f, lowAndMid = 0.0f;
        auto position = part.getStart();

        for (auto& level : levels)
        {
            Frame sum {};

            for (int i = 0; i < hop; ++i)
            {
                const auto x = mixAt (audio, position++);
                low += (x - low) * lowCoefficient;
                lowAndMid += (x - lowAndMid) * highCoefficient;
                const auto mid = lowAndMid - low, high = x - lowAndMid;
                sum[0] += low * low;
                sum[1] += mid * mid;
                sum[2] += high * high;
            }

            for (size_t band = 0; band < numBands; ++band)
                level[band] = std::sqrt (sum[band] / (float) hop);
        }

        return levels;
    }

    /** How much the sound gets louder in each frame, from 0 to 1. */
    std::vector<float> measureRises (const std::vector<Frame>& levels)
    {
        std::vector<float> rises (levels.size());

        for (size_t i = 0; i < levels.size(); ++i)
            for (size_t band = 0; band < numBands; ++band)
            {
                // Compared with the loudest of the last 6 frames, so that the ripple of a low note does not count.
                auto before = 0.0f;

                for (size_t back = 1; back <= 6 && back <= i; ++back)
                    before = juce::jmax (before, levels[i - back][band]);

                // A hit makes the sound at least 40% louder.
                if (levels[i][band] > before * 1.4f)
                    rises[i] += levels[i][band] - before;
            }

        const auto highest = rises.empty() ? 0.0f : *std::max_element (rises.begin(), rises.end());

        if (highest > 1.0e-5f)
            for (auto& rise : rises)
                rise = std::sqrt (rise / highest);      // quiet hits, such as hi-hats, count more than their level says
        else
            std::fill (rises.begin(), rises.end(), 0.0f);

        return rises;
    }

    /** The exact place where a hit begins, near the frame where it was found. */
    int findAttack (const juce::AudioBuffer<float>& audio, int position, int hop, juce::Range<int> part)
    {
        const auto from = juce::jmax (part.getStart(), position - hop), to = juce::jmin (part.getEnd(), position + hop * 2);

        auto before = 0.0f, peak = 0.0f;

        for (int i = juce::jmax (part.getStart(), from - hop); i < from; ++i)
            before = juce::jmax (before, std::abs (mixAt (audio, i)));

        for (int i = from; i < to; ++i)
            peak = juce::jmax (peak, std::abs (mixAt (audio, i)));

        if (peak <= before)
            return position;

        const auto threshold = before + (peak - before) * 0.1f;
        auto attack = from;

        while (attack < to - 1 && std::abs (mixAt (audio, attack)) <= threshold)
            ++attack;

        // Back to where the wave crosses zero, so that the cut does not click.
        for (int i = attack; i > juce::jmax (from, attack - hop / 2); --i)
            if (mixAt (audio, i - 1) * mixAt (audio, i) <= 0.0f)
                return i;

        return attack;
    }
}

std::vector<SampleAnalysis::Onset> SampleAnalysis::findOnsets (const juce::AudioBuffer<float>& audio, double sampleRate, juce::Range<int> part)
{
    const auto hop = frameLength (sampleRate);
    const auto rises = measureRises (measureLevels (audio, sampleRate, part));
    const auto numFrames = (int) rises.size();
    constexpr int distance = 6;     // frames, 30 ms: the shortest time between two hits

    std::vector<Onset> onsets;

    for (int i = 0; i < numFrames; ++i)
    {
        const auto rise = rises[(size_t) i];
        auto isHighest = rise > 0.05f;

        for (int j = juce::jmax (0, i - distance); isHighest && j <= juce::jmin (numFrames - 1, i + distance); ++j)
            isHighest = j < i ? rises[(size_t) j] < rise : rises[(size_t) j] <= rise;

        if (isHighest)
            onsets.push_back ({ findAttack (audio, part.getStart() + i * hop, hop, part), rise });
    }

    return onsets;
}

double SampleAnalysis::findBpm (const juce::AudioBuffer<float>& audio, double sampleRate, juce::Range<int> part)
{
    const auto seconds = part.getLength() / sampleRate;

    if (seconds < 1.0 || seconds > 60.0)
        return 0.0;

    const auto rises = measureRises (measureLevels (audio, sampleRate, part));
    const auto numFrames = (int) rises.size();

    if (std::count_if (rises.begin(), rises.end(), [] (float rise) { return rise > 0.2f; }) < 4)
        return 0.0;

    // Each hit is spread over a few frames, because players and frames are not exact.
    std::vector<float> hits ((size_t) numFrames);

    for (int i = 0; i < numFrames; ++i)
        for (int j = juce::jmax (0, i - 2); j <= juce::jmin (numFrames - 1, i + 2); ++j)
            hits[(size_t) i] += rises[(size_t) j] * (1.0f - (float) std::abs (i - j) / 3.0f);

    const auto mean = std::accumulate (hits.begin(), hits.end(), 0.0f) / (float) numFrames;

    for (auto& hit : hits)
        hit -= mean;

    // How well the loop matches itself after a delay. A trimmed loop repeats, so there the delay wraps around its end.
    const auto match = [&] (double delay, bool wraps)
    {
        const auto whole = (int) std::floor (delay);
        const auto numCompared = wraps ? numFrames : numFrames - whole - 1;
        const auto fraction = (float) (delay - whole);
        auto sum = 0.0f, energy = 1.0e-9f;

        for (int i = 0; i < numCompared; ++i)
        {
            const auto a = hits[(size_t) ((i + whole) % numFrames)], b = hits[(size_t) ((i + whole + 1) % numFrames)];
            sum += hits[(size_t) i] * (a + (b - a) * fraction);
            energy += hits[(size_t) i] * hits[(size_t) i];
        }

        return sum / energy;
    };

    auto best = 0.0, bestScore = 0.25;

    const auto consider = [&] (double bpm, bool wraps, double bonus)
    {
        const auto beat = 60.0 / bpm * framesPerSecond;
        const auto octaves = std::log2 (bpm / 115.0);
        const auto score = (match (beat, wraps) + 0.6 * match (beat * 2.0, wraps)
                                + 0.6 * match (beat * 0.5, wraps) + 0.3 * match (beat * 0.25, wraps)) / 2.5
                             * std::exp (-0.5 * octaves * octaves / 0.6) + bonus;

        if (score > bestScore)
        {
            bestScore = score;
            best = bpm;
        }
    };

    // First the tempos at which the part is a whole number of beats; full bars are the most likely.
    for (int beats = 1; beats <= 200; ++beats)
        if (const auto bpm = beats * 60.0 / seconds; bpm >= 60.0 && bpm < 200.0)
            consider (bpm, true, beats % 4 == 0 ? 0.3 : beats % 2 == 0 ? 0.1 : 0.0);

    // Then every other tempo, for a part that is not exactly trimmed.
    for (auto bpm = 60.0; bpm < 200.0; bpm *= 1.003)
        consider (bpm, false, 0.0);

    return best;
}

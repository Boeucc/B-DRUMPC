#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cmath>
#include <cstdint>

/** The building blocks of a voice. None of them allocates memory. */
namespace Dsp
{
    /** Cubic interpolation between y1 and y2. At t = 0 it returns y1 exactly. */
    inline float cubic (float y0, float y1, float y2, float y3, float t)
    {
        const auto a = 0.5f * (3.0f * (y1 - y2) + y3 - y0);
        const auto b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const auto c = 0.5f * (y2 - y0);
        return ((a * t + b) * t + c) * t + y1;
    }

    //==============================================================================
    /** Coefficients of a two-pole state variable filter. */
    struct SvfCoefficients
    {
        float k = 1.0f, a1 = 1.0f, a2 = 0.0f, a3 = 0.0f;

        static SvfCoefficients make (double frequency, double sampleRate, float damping)
        {
            const auto g = static_cast<float> (std::tan (juce::MathConstants<double>::pi
                                                         * juce::jlimit (1.0, sampleRate * 0.49, frequency) / sampleRate));
            SvfCoefficients c;
            c.k = damping;
            c.a1 = 1.0f / (1.0f + g * (g + damping));
            c.a2 = g * c.a1;
            c.a3 = g * c.a2;
            return c;
        }
    };

    struct Svf
    {
        struct Outputs { float low, band, high; };

        Outputs process (float input, const SvfCoefficients& c)
        {
            const auto v3 = input - s2;
            const auto v1 = c.a1 * s1 + c.a2 * v3;
            const auto v2 = s2 + c.a2 * s1 + c.a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return { v2, v1, input - c.k * v1 - v2 };
        }

        /** Keeps the state close to the signal while a low-pass is fully open, so that closing it makes no click. */
        void follow (float input)   { s1 = 0.0f; s2 = input; }

        float s1 = 0.0f, s2 = 0.0f;
    };

    //==============================================================================
    /** Low-pass of the 6th order without resonance (Butterworth), as on the S950. */
    struct Butterworth6
    {
        struct Coefficients
        {
            std::array<SvfCoefficients, 3> stages;

            static Coefficients make (double frequency, double sampleRate)
            {
                return { { SvfCoefficients::make (frequency, sampleRate, 1.9318517f),
                           SvfCoefficients::make (frequency, sampleRate, 1.4142136f),
                           SvfCoefficients::make (frequency, sampleRate, 0.5176381f) } };
            }
        };

        float process (float x, const Coefficients& c)
        {
            for (size_t i = 0; i < stages.size(); ++i)
                x = stages[i].process (x, c.stages[i]).low;

            return x;
        }

        std::array<Svf, 3> stages;
    };

    //==============================================================================
    /** High-pass with a slope of 6, 12 or 24 dB per octave, used by Drummer Touch. */
    struct LowCut
    {
        struct Coefficients
        {
            int slope = 12;
            float onePole = 0.0f;
            std::array<SvfCoefficients, 2> stages;

            static Coefficients make (double frequency, double sampleRate, int slope)
            {
                Coefficients c;
                c.slope = slope;

                if (slope == 6)
                {
                    const auto g = std::tan (juce::MathConstants<double>::pi * frequency / sampleRate);
                    c.onePole = static_cast<float> (g / (1.0 + g));
                }
                else if (slope == 12)
                {
                    c.stages[0] = SvfCoefficients::make (frequency, sampleRate, 1.4142136f);
                }
                else
                {
                    c.stages[0] = SvfCoefficients::make (frequency, sampleRate, 1.8477591f);
                    c.stages[1] = SvfCoefficients::make (frequency, sampleRate, 0.7653669f);
                }

                return c;
            }
        };

        float process (float x, const Coefficients& c)
        {
            if (c.slope == 6)
            {
                const auto v = (x - state) * c.onePole;
                const auto low = v + state;
                state = low + v;
                return x - low;
            }

            x = stages[0].process (x, c.stages[0]).high;
            return c.slope == 12 ? x : stages[1].process (x, c.stages[1]).high;
        }

        float state = 0.0f;
        std::array<Svf, 2> stages;
    };

    //==============================================================================
    /** ADSR with straight segments, as drawn in the interface. Times are in seconds. */
    struct Envelope
    {
        struct Settings { float attack, decay, sustain, release; };

        void start (float attack)
        {
            stage = Stage::attack;
            level = attack > 0.0f ? 0.0f : 1.0f;
        }

        void release()
        {
            if (stage != Stage::release)
            {
                stage = Stage::release;
                releaseLevel = level;
            }
        }

        bool isFinished() const     { return stage == Stage::release && level <= 0.0f; }

        /** Moves on by the given time and returns the new level. */
        float advance (float seconds, const Settings& s)
        {
            // Even at zero, a stage lasts long enough not to click.
            constexpr auto shortest = 0.003f;

            if (stage == Stage::attack)
            {
                level = s.attack > 0.0f ? level + seconds / s.attack : 1.0f;

                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::decay;
                }
            }
            else if (stage == Stage::decay)
            {
                level -= seconds * (1.0f - s.sustain) / juce::jmax (shortest, s.decay);

                if (level <= s.sustain)
                {
                    level = s.sustain;
                    stage = Stage::sustain;
                }
            }
            else if (stage == Stage::sustain)
            {
                // Follows the knob or the LFO without jumps.
                level += juce::jlimit (-seconds / shortest, seconds / shortest, s.sustain - level);
            }
            else
            {
                level = juce::jmax (0.0f, level - seconds * releaseLevel / juce::jmax (shortest, s.release));
            }

            return level;
        }

        enum class Stage { attack, decay, sustain, release };
        Stage stage = Stage::attack;
        float level = 0.0f, releaseLevel = 0.0f;
    };

    //==============================================================================
    /** Velocity curve through a point that can be dragged. x = y = 0.5 is a straight line. */
    inline float velocityCurve (float velocity, float x, float y)
    {
        // A quadratic Bezier curve from (0, 0) to (1, 1) that passes through (x, y) half way.
        const auto cx = 2.0f * x - 0.5f, cy = 2.0f * y - 0.5f;
        const auto a = 1.0f - 2.0f * cx;
        const auto t = std::abs (a) < 1.0e-4f ? velocity
                                              : (std::sqrt (juce::jmax (0.0f, cx * cx + a * velocity)) - cx) / a;
        return juce::jlimit (0.0f, 1.0f, 2.0f * (1.0f - t) * t * cy + t * t);
    }

    //==============================================================================
    enum class Wave { sine, saw, square, sampleAndHold };

    /** Value of an LFO, from -1 to 1. The phase counts whole cycles, so S&H holds one value per cycle. */
    inline float lfo (Wave wave, double phase, uint64_t seed)
    {
        const auto cycle = std::floor (phase);
        const auto t = static_cast<float> (phase - cycle);

        switch (wave)
        {
            case Wave::sine:            return std::sin (t * juce::MathConstants<float>::twoPi);
            case Wave::saw:             return 1.0f - 2.0f * t;
            case Wave::square:          return t < 0.5f ? 1.0f : -1.0f;
            case Wave::sampleAndHold:   break;
        }

        // SplitMix64: a different random number for every cycle and every seed.
        auto z = static_cast<uint64_t> (static_cast<int64_t> (cycle)) * 0x9e3779b97f4a7c15u + seed * 0xd1b54a32d192ed03u;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9u;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebu;
        z ^= z >> 31;
        return static_cast<float> (static_cast<double> (z >> 11) * 0x1.0p-52 - 1.0);
    }

    //==============================================================================
    /** Plays a channel the way a 12-bit sampler does: band limit, low sample rate, 12 bits, and a
        converter that holds each value and changes speed with the pitch. */
    class S950Channel
    {
    public:
        /** The hardware samples at 2.5 times its bandwidth. */
        static constexpr double rateForBandwidth (double bandwidth)    { return bandwidth * 2.5; }

        struct Coefficients
        {
            bool filterInput = true;
            Butterworth6::Coefficients input;
            double sourceStep = 1.0;    // source samples for each converter tick

            static Coefficients make (double bandwidth, double sourceRate)
            {
                Coefficients c;
                c.filterInput = bandwidth < sourceRate * 0.49;
                c.input = Butterworth6::Coefficients::make (bandwidth, sourceRate);
                c.sourceStep = sourceRate / rateForBandwidth (bandwidth);
                return c;
            }
        };

        /** ticks is the number of converter ticks in one output sample. */
        float process (const float* data, int length, const Coefficients& c, double ticks)
        {
            if (! started)
            {
                started = true;
                fraction = 1.0;
                nextTick (data, length, c, 0.0);
            }

            // The average of the held values over the output sample, which tames aliasing.
            double sum = 0.0, remaining = ticks;

            while (phase + remaining >= 1.0)
            {
                sum += held * (1.0 - phase);
                remaining -= 1.0 - phase;
                phase = 0.0;
                nextTick (data, length, c, c.sourceStep);
            }

            sum += held * remaining;
            phase += remaining;
            return static_cast<float> (sum / ticks);
        }

        /** Leaves the input filter a little time to ring out. */
        bool isFinished (int length) const      { return index > length + 64; }

    private:
        void nextTick (const float* data, int length, const Coefficients& c, double step)
        {
            for (fraction += step; fraction >= 1.0; fraction -= 1.0)
            {
                const auto x = index < length ? data[index] : 0.0f;
                ++index;
                history = { history[1], history[2], history[3], c.filterInput ? filter.process (x, c.input) : x };
            }

            const auto x = cubic (history[0], history[1], history[2], history[3], static_cast<float> (fraction));
            held = juce::jlimit (-2048.0f, 2047.0f, std::round (x * 2048.0f)) / 2048.0f;
        }

        bool started = false;
        int index = 0;
        double fraction = 0.0, phase = 0.0;
        float held = 0.0f;
        std::array<float, 4> history {};
        Butterworth6 filter;
    };
}

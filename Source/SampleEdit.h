#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

/** Everything the display changes about the sample of a pad. The sample itself is never modified.
    All positions are in samples of the original file, also while the pad plays reversed or stretched. */
struct SampleEdit
{
    static constexpr int maxSlices = 64;
    static constexpr int minLength = 64;                // of the trimmed sample and of the loop, in samples

    enum SliceMode { transients, quarter, eighth, sixteenth, thirtySecond, numSliceModes };

    int length = 0;                                     // of the whole sample
    int start = 0, end = 0;
    bool reverse = false, normalize = false, fadeIn = false, fadeOut = false;
    int loopStart = 0, loopEnd = 0;                     // used while the pad is in Loop mode
    int fadeInLength = 0, fadeOutLength = 0;            // the fade-in is always where the sound starts

    bool slice = false;
    int sliceMode = transients;
    int sensitivity = 60;                               // percent
    double bpm = 0.0;                                   // as detected, 0 if the sample has no clear tempo
    float bpmFactor = 1.0f;                             // 0.5, 1 or 2: the correction chosen by the user
    std::vector<int> cuts;                              // in ascending order, without the start and the end

    bool operator== (const SampleEdit&) const = default;

    static SampleEdit whole (int length);

    /** The loop follows the start and the end, unless it has been placed inside them. */
    void moveStart (int position);
    void moveEnd (int position);
    void moveLoopStart (int position);
    void moveLoopEnd (int position);

    /** Keeps the cut between its neighbours. */
    void moveCut (int index, int position, int minGap);

    void setFadeIn (bool on);
    void setFadeOut (bool on);

    /** Forces every value into its limits, whatever a saved project contains. */
    void sanitise();

    int getNumSlices() const        { return length > 0 ? (int) cuts.size() + 1 : 0; }

    /** The slices are counted in the order in which they are heard. */
    juce::Range<int> getSlice (int index) const;
};

/** How a voice reads a sample: the mode and the edit of the pad, converted to positions counted from where the sound starts. */
struct Playback
{
    int start = 0, length = 0;          // the trimmed part of the sample
    int loopStart = 0, loopEnd = 0;     // counted in the direction of playing
    int fadeIn = 0, fadeOut = 0;
    bool reverse = false, loop = false;
    bool alternate = false;             // the loop plays forwards and backwards, as on the S950
    float gain = 1.0f;

    /** Without a loop. playedLength differs from the length in the edit when the sample is stretched. */
    static Playback make (const SampleEdit& edit, int playedLength);

    /** Converts a position in the original file to one in the sample that is played. */
    static int toPlayed (const SampleEdit& edit, int position, int playedLength);

    /** True if the sound is over after this many samples. */
    bool isFinished (juce::int64 played) const  { return ! loop && played >= length; }

    /** The sample at a place counted from where the sound started; silence outside. */
    float read (const float* data, juce::int64 played) const
    {
        if (played < 0)
            return 0.0f;

        if (loop && played >= loopEnd)
        {
            const auto size = (juce::int64) loopEnd - loopStart;

            if (alternate)
            {
                const auto turn = (played - loopStart) % (size * 2);
                played = loopStart + (turn < size ? turn : size * 2 - 1 - turn);
            }
            else
            {
                played = loopStart + (played - loopStart) % size;
            }
        }

        return played < length ? readOnce (data, (int) played) : 0.0f;
    }

    /** The same without the loop. The position must be inside the length. */
    float readOnce (const float* data, int position) const
    {
        auto value = data[reverse ? start + length - 1 - position : start + position] * gain;

        if (position < fadeIn)
            value *= (float) position / (float) fadeIn;

        if (const auto left = length - 1 - position; left < fadeOut)
            value *= (float) left / (float) fadeOut;

        return value;
    }
};

#include "SampleEdit.h"

#include <algorithm>

SampleEdit SampleEdit::whole (int length)
{
    SampleEdit edit;
    edit.length = edit.end = edit.loopEnd = length;
    return edit;
}

void SampleEdit::moveStart (int position)
{
    const auto followed = loopStart == start;
    start = juce::jlimit (0, juce::jmax (0, end - minLength), position);
    loopStart = followed ? start : juce::jmax (loopStart, start);
    loopEnd = juce::jlimit (juce::jmin (end, loopStart + minLength), end, loopEnd);
}

void SampleEdit::moveEnd (int position)
{
    const auto followed = loopEnd == end;
    end = juce::jlimit (juce::jmin (length, start + minLength), length, position);
    loopEnd = followed ? end : juce::jmin (loopEnd, end);
    loopStart = juce::jlimit (start, juce::jmax (start, loopEnd - minLength), loopStart);
}

void SampleEdit::moveLoopStart (int position)
{
    loopStart = juce::jlimit (start, juce::jmax (start, loopEnd - minLength), position);
}

void SampleEdit::moveLoopEnd (int position)
{
    loopEnd = juce::jlimit (juce::jmin (end, loopStart + minLength), end, position);
}

void SampleEdit::moveCut (int index, int position, int minGap)
{
    if (! juce::isPositiveAndBelow (index, (int) cuts.size()))
        return;

    const auto i = (size_t) index;
    const auto low = (i > 0 ? cuts[i - 1] : start) + minGap;
    const auto high = (i + 1 < cuts.size() ? cuts[i + 1] : end) - minGap;

    if (low <= high)
        cuts[i] = juce::jlimit (low, high, position);
}

void SampleEdit::setFadeIn (bool on)
{
    fadeIn = on;

    if (on && fadeInLength == 0)
        fadeInLength = (end - start) / 10;
}

void SampleEdit::setFadeOut (bool on)
{
    fadeOut = on;

    if (on && fadeOutLength == 0)
        fadeOutLength = (end - start) / 10;
}

void SampleEdit::sanitise()
{
    length = juce::jmax (0, length);
    const auto shortest = juce::jmin (length, minLength);

    start = juce::jlimit (0, length - shortest, start);
    end = juce::jlimit (start + shortest, length, end);
    loopStart = juce::jlimit (start, end - shortest, loopStart);
    loopEnd = juce::jlimit (loopStart + shortest, end, loopEnd);
    fadeInLength = juce::jlimit (0, length, fadeInLength);
    fadeOutLength = juce::jlimit (0, length, fadeOutLength);

    sliceMode = juce::jlimit (0, numSliceModes - 1, sliceMode);
    sensitivity = juce::jlimit (0, 100, sensitivity);
    bpm = std::isfinite (bpm) ? juce::jlimit (0.0, 1000.0, bpm) : 0.0;
    bpmFactor = bpmFactor < 0.75f ? 0.5f : bpmFactor > 1.5f ? 2.0f : 1.0f;

    std::sort (cuts.begin(), cuts.end());
    cuts.erase (std::unique (cuts.begin(), cuts.end()), cuts.end());
    std::erase_if (cuts, [this] (int cut) { return cut <= start || cut >= end; });

    if (cuts.size() >= (size_t) maxSlices)
        cuts.resize ((size_t) maxSlices - 1);
}

juce::Range<int> SampleEdit::getSlice (int index) const
{
    const auto numCuts = (int) cuts.size();
    const auto i = reverse ? numCuts - index : index;
    return { i > 0 ? cuts[(size_t) i - 1] : start, i < numCuts ? cuts[(size_t) i] : end };
}

int Playback::toPlayed (const SampleEdit& edit, int position, int playedLength)
{
    return playedLength == edit.length || edit.length == 0
               ? position
               : juce::roundToInt ((double) position * playedLength / edit.length);
}

Playback Playback::make (const SampleEdit& edit, int playedLength)
{
    const auto convert = [&] (int position) { return toPlayed (edit, position, playedLength); };
    const auto start = convert (edit.start), end = convert (edit.end);
    const auto loopStart = convert (edit.loopStart), loopEnd = convert (edit.loopEnd);

    Playback p;
    p.start = start;
    p.length = end - start;
    p.reverse = edit.reverse;
    p.loop = edit.loop && loopEnd > loopStart;
    p.loopStart = edit.reverse ? end - loopEnd : loopStart - start;
    p.loopEnd = p.loopStart + loopEnd - loopStart;
    p.fadeIn = edit.fadeIn ? juce::jmin (convert (edit.fadeInLength), p.length) : 0;
    p.fadeOut = edit.fadeOut ? juce::jmin (convert (edit.fadeOutLength), p.length) : 0;
    return p;
}

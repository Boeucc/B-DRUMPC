#include "DrumEngine.h"

void DrumEngine::prepare (double sampleRate)
{
    outputRate = sampleRate;
    fadeLength = juce::jmax (1, juce::roundToInt (sampleRate * 0.003));
    gainsAreValid = false;
    pendingHits = 0;
    pendingStops = 0;

    for (auto& voice : voices)
        voice.sample = nullptr;
}

int DrumEngine::getNumPlayingVoices() const
{
    return static_cast<int> (std::count_if (voices.begin(), voices.end(), [] (auto& v) { return v.isPlaying(); }));
}

void DrumEngine::process (juce::AudioProcessor& processor, juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi)
{
    buffer.clear();
    const auto numSamples = buffer.getNumSamples();

    if (numSamples == 0)
        return;

    for (int i = 0; i < Outputs::total; ++i)
    {
        // Buses that are switched off in the host have no channels.
        auto bus = processor.getBusBuffer (buffer, false, i);
        const auto channels = bus.getNumChannels();
        buses[(size_t) i] = { channels > 0 ? bus.getWritePointer (0) : nullptr,
                              channels > 1 ? bus.getWritePointer (1) : nullptr };
    }

    blockLength = numSamples;
    updateTargetGains();

    if (const auto stops = pendingStops.exchange (0))
        stopVoices (stops);

    if (const auto hits = pendingHits.exchange (0))
        hitPads (hits, 1.0f);

    const auto channel = kit.midiChannel.load();
    int rendered = 0;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (! message.isForChannel (channel) || ! (message.isNoteOn() || message.isAllSoundOff()))
            continue;

        const auto position = juce::jlimit (rendered, numSamples, metadata.samplePosition);
        render (rendered, position - rendered);
        rendered = position;

        if (message.isAllSoundOff())
        {
            stopVoices (~uint64_t { 0 });
            continue;
        }

        uint64_t hits = 0;

        for (int i = 0; i < Kit::numPads; ++i)
            if (kit.pads[(size_t) i].note == message.getNoteNumber())
                hits |= Kit::bit (i);

        hitPads (hits, message.getFloatVelocity());
    }

    render (rendered, numSamples - rendered);
    currentGains = targetGains;

    // The master acts on the main output only.
    const auto master = Kit::dbToGain (kit.masterDb);

    if (! gainsAreValid)
        currentMaster = master;

    for (auto* channelData : { buses[0].left, buses[0].right })
        if (channelData != nullptr)
            for (int i = 0; i < numSamples; ++i)
                channelData[i] *= currentMaster + (master - currentMaster) * static_cast<float> (i + 1) / static_cast<float> (numSamples);

    currentMaster = master;
    gainsAreValid = true;
}

void DrumEngine::updateTargetGains()
{
    const auto anySolo = std::any_of (kit.pads.begin(), kit.pads.end(), [] (auto& pad) { return pad.solo.load(); });

    for (size_t i = 0; i < kit.pads.size(); ++i)
    {
        const auto& pad = kit.pads[i];
        const auto silent = pad.mute || (anySolo && ! pad.solo);
        const auto gain = silent ? 0.0f : Kit::dbToGain (pad.volumeDb);
        const auto pan = pad.pan.load();

        // The pan is a balance: in the centre the sample plays unchanged.
        targetGains[i] = { gain * juce::jmin (1.0f, 1.0f - pan), gain * juce::jmin (1.0f, 1.0f + pan), gain };
    }

    if (! gainsAreValid)
        currentGains = targetGains;
}

void DrumEngine::hitPads (uint64_t padMask, float velocity)
{
    if (padMask == 0)
        return;

    // Pads hit at the same moment must not stop each other, so all stops come first.
    uint64_t choked = 0;

    for (int i = 0; i < Kit::numPads; ++i)
        if ((kit.pads[(size_t) i].chokedBy & padMask) != 0)
            choked |= Kit::bit (i);

    stopVoices (choked);

    for (int i = 0; i < Kit::numPads; ++i)
        if ((padMask & Kit::bit (i)) != 0)
            startVoice (i, velocity);
}

void DrumEngine::startVoice (int pad, float velocity)
{
    auto sample = kit.getSample (pad);

    if (sample == nullptr || sample->audio.getNumSamples() == 0)
        return;

    const auto older = [] (const Voice* a, const Voice& b) { return a == nullptr || b.age < a->age; };

    if (getNumPlayingVoices() >= maxVoices)
    {
        Voice* oldest = nullptr;

        for (auto& voice : voices)
            if (voice.isPlaying() && older (oldest, voice))
                oldest = &voice;

        fadeOut (*oldest);
    }

    Voice* target = nullptr;

    for (auto& voice : voices)
        if (voice.sample == nullptr)
        {
            target = &voice;
            break;
        }

    if (target == nullptr)
        for (auto& voice : voices)
            if (! voice.isPlaying() && older (target, voice))
                target = &voice;

    target->increment = sample->sampleRate / outputRate;
    target->sample = std::move (sample);
    target->pad = pad;
    target->position = 0.0;
    target->gain = velocity;
    target->age = nextAge++;
    target->fadeRemaining = -1;
}

void DrumEngine::stopVoices (uint64_t padMask)
{
    for (auto& voice : voices)
        if (voice.isPlaying() && (padMask & Kit::bit (voice.pad)) != 0)
            fadeOut (voice);
}

void DrumEngine::fadeOut (Voice& voice)
{
    voice.fadeRemaining = fadeLength;
}

void DrumEngine::render (int start, int numSamples)
{
    if (numSamples <= 0)
        return;

    for (auto& voice : voices)
        if (voice.sample != nullptr)
            renderVoice (voice, start, numSamples);
}

void DrumEngine::renderVoice (Voice& voice, int start, int numSamples)
{
    const auto& audio = voice.sample->audio;
    const auto length = audio.getNumSamples();
    const auto* sourceLeft = audio.getReadPointer (0);
    const auto* sourceRight = audio.getNumChannels() > 1 ? audio.getReadPointer (1) : nullptr;

    const auto output = kit.pads[(size_t) voice.pad].output.load();
    const auto stereo = Outputs::isStereo (output);
    const auto& bus = buses[(size_t) output];

    const auto& from = currentGains[(size_t) voice.pad];
    const auto& to = targetGains[(size_t) voice.pad];

    // Cubic interpolation. When the position is a whole number it returns the sample itself.
    const auto read = [length] (const float* data, int index, float t)
    {
        const auto at = [&] (int i) { return juce::isPositiveAndBelow (i, length) ? data[i] : 0.0f; };
        const auto y0 = at (index - 1), y1 = at (index), y2 = at (index + 1), y3 = at (index + 2);
        const auto a = 0.5f * (3.0f * (y1 - y2) + y3 - y0);
        const auto b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const auto c = 0.5f * (y2 - y0);
        return ((a * t + b) * t + c) * t + y1;
    };

    for (int i = start; i < start + numSamples; ++i)
    {
        const auto index = static_cast<int> (voice.position);

        if (index >= length || voice.fadeRemaining == 0)
        {
            voice.sample = nullptr;
            return;
        }

        const auto t = static_cast<float> (voice.position - index);
        const auto left = read (sourceLeft, index, t);
        const auto right = sourceRight != nullptr ? read (sourceRight, index, t) : left;

        auto gain = voice.gain;

        if (voice.fadeRemaining > 0)
            gain *= static_cast<float> (voice.fadeRemaining--) / static_cast<float> (fadeLength);

        const auto progress = static_cast<float> (i + 1) / static_cast<float> (blockLength);
        const auto ramp = [progress] (float a, float b) { return a + (b - a) * progress; };

        if (stereo)
        {
            if (bus.left != nullptr)
                bus.left[i] += left * gain * ramp (from.left, to.left);

            if (bus.right != nullptr)
                bus.right[i] += right * gain * ramp (from.right, to.right);
        }
        else if (bus.left != nullptr)
        {
            // Half of each side, so that a sample keeps the same level on a mono output.
            bus.left[i] += 0.5f * (left + right) * gain * ramp (from.mono, to.mono);
        }

        voice.position += voice.increment;
    }
}

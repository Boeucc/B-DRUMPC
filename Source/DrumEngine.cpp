#include "DrumEngine.h"

namespace
{
    // The envelope, the LFOs and the filters are updated once for each chunk of this many samples.
    constexpr int chunkLength = 16;

    float modulateTime (float seconds, float longest, float modulation)
    {
        if (juce::exactlyEqual (modulation, 0.0f))
            return seconds;

        return Scale::knobToTime (juce::jlimit (0.0f, 1.0f, Scale::timeToKnob (seconds, longest) + modulation * Lfo::knobDepth), longest);
    }
}

void DrumEngine::prepare (double sampleRate)
{
    outputRate = sampleRate;
    gainsAreValid = false;
    pendingHits = 0;
    pendingReleases = 0;
    pendingStops = 0;

    for (auto& voice : voices)
        voice.sample = nullptr;
}

void DrumEngine::watchPad (int pad)
{
    if (watchedPad.exchange (pad) != pad)
        for (auto& value : watchedModulation)
            value = 0.0f;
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
    updateLfos (processor.getPlayHead());

    if (const auto stops = pendingStops.exchange (0))
        stopVoices (stops);

    if (const auto hits = pendingHits.exchange (0))
        hitPads (hits, 1.0f, mouse);

    if (const auto releases = pendingReleases.exchange (0))
        for (auto& voice : voices)
            if (voice.isPlaying() && voice.note == mouse && (releases & Kit::bit (voice.pad)) != 0)
                endNote (voice);

    EffectRack::Block effectBlock (effects, numSamples);
    const auto channel = kit.midiChannel.load();
    int rendered = 0;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (! message.isForChannel (channel) || ! (message.isNoteOnOrOff() || message.isAllNotesOff() || message.isAllSoundOff()))
            continue;

        const auto position = juce::jlimit (rendered, numSamples, metadata.samplePosition);
        render (effectBlock, rendered, position - rendered);
        rendered = position;

        if (message.isAllSoundOff())
        {
            stopVoices (~uint64_t { 0 });
            continue;
        }

        if (! message.isNoteOn())
        {
            for (auto& voice : voices)
                if (voice.isPlaying() && voice.note != mouse
                    && (message.isAllNotesOff() || voice.note == message.getNoteNumber()))
                    endNote (voice);

            continue;
        }

        uint64_t hits = 0;

        for (int i = 0; i < Kit::numPads; ++i)
            if (kit.pads[(size_t) i].note == message.getNoteNumber())
                hits |= Kit::bit (i);

        hitPads (hits, message.getFloatVelocity(), message.getNoteNumber());
    }

    render (effectBlock, rendered, numSamples - rendered);
    effectBlock.process (buffer, buses[0].left, buses[0].right, processor.getPlayHead());
    currentGains = targetGains;

    const auto watched = getModulation (watchedPad, numSamples);

    for (size_t i = 0; i < watched.size(); ++i)
        watchedModulation[i] = watched[i];

    for (auto& phases : lfoPhases)
        for (auto& phase : phases)
            phase.start += phase.increment * numSamples;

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
        const auto gain = silent ? 0.0f : Kit::dbToGain (pad.volumeDb) * Kit::dbToGain (pad.sampleDb);
        const auto pan = pad.pan.load();

        // The pan is a balance: in the centre the sample plays unchanged.
        targetGains[i] = { gain * juce::jmin (1.0f, 1.0f - pan), gain * juce::jmin (1.0f, 1.0f + pan), gain, {} };

        for (size_t j = 0; j < pad.sends.size(); ++j)
            targetGains[i].sends[j] = pad.sends[j];
    }

    if (! gainsAreValid)
        currentGains = targetGains;
}

void DrumEngine::updateLfos (juce::AudioPlayHead* playHead)
{
    auto bpm = 120.0, quartersPerBar = 4.0;
    juce::Optional<double> quarters;

    if (playHead != nullptr)
        if (const auto position = playHead->getPosition())
        {
            if (const auto tempo = position->getBpm(); tempo.hasValue() && *tempo > 0.0)
                bpm = *tempo;

            if (const auto signature = position->getTimeSignature(); signature.hasValue() && signature->denominator > 0 && signature->numerator > 0)
                quartersPerBar = 4.0 * signature->numerator / signature->denominator;

            if (position->getIsPlaying())
                quarters = position->getPpqPosition();
        }

    for (size_t i = 0; i < lfoPhases.size(); ++i)
        for (size_t j = 0; j < lfoPhases[i].size(); ++j)
        {
            const auto& lfo = kit.pads[i].lfos[j];
            auto& phase = lfoPhases[i][j];

            // The LFOs never restart with a hit. While the DAW plays, the synced ones are locked to its position.
            if (lfo.sync)
            {
                const auto cycle = Lfo::cycleLength (lfo.rate, lfo.feel, quartersPerBar);
                phase.increment = bpm / 60.0 / outputRate / cycle;

                if (quarters.hasValue())
                    phase.start = *quarters / cycle;
            }
            else
            {
                phase.increment = lfo.hz / outputRate;
            }
        }
}

DrumEngine::Modulation DrumEngine::getModulation (int pad, int position) const
{
    Modulation sum {};

    for (size_t i = 0; i < Pad::numLfos; ++i)
    {
        const auto& lfo = kit.pads[(size_t) pad].lfos[i];

        if (const auto target = lfo.target.load(); target != Lfo::none)
        {
            const auto& phase = lfoPhases[(size_t) pad][i];
            const auto value = Dsp::lfo (static_cast<Dsp::Wave> (lfo.wave.load()), phase.start + phase.increment * position,
                                         (uint64_t) pad * Pad::numLfos + i + 1);
            sum[(size_t) target] += value * lfo.intensity;
        }
    }

    return sum;
}

void DrumEngine::hitPads (uint64_t padMask, float velocity, int note)
{
    if (padMask == 0)
        return;

    // A pad that is still playing starts again from the beginning. Pads hit at the same moment
    // must not stop each other, so all stops come first.
    uint64_t stopped = padMask;

    for (int i = 0; i < Kit::numPads; ++i)
        if ((kit.pads[(size_t) i].chokedBy & padMask) != 0)
            stopped |= Kit::bit (i);

    stopVoices (stopped);

    for (int i = 0; i < Kit::numPads; ++i)
        if ((padMask & Kit::bit (i)) != 0)
            startVoice (i, velocity, note);
}

void DrumEngine::startVoice (int pad, float velocity, int note)
{
    auto [sample, playback] = kit.getPlayable (pad);

    if (sample == nullptr || playback.length == 0)
        return;

    Voice* target = nullptr;

    for (auto& voice : voices)
        if (voice.sample == nullptr)
        {
            target = &voice;
            break;
        }

    // With no free voice left, cut the one that has been fading out for longest.
    if (target == nullptr)
        for (auto& voice : voices)
            if (! voice.isPlaying() && (target == nullptr || voice.age < target->age))
                target = &voice;

    const auto& settings = kit.pads[(size_t) pad];

    *target = {};
    target->sample = std::move (sample);
    target->playback = playback;
    target->pad = pad;
    target->note = note;
    target->age = nextAge++;
    target->velocity = Dsp::velocityCurve (velocity, settings.velocityX, settings.velocityY);
    target->s950 = kit.usesS950 (pad);
    target->mode = settings.playbackMode;

    if (settings.touch)
        target->touchAttack = settings.touchAttackMs * 0.001f * (1.0f - target->velocity);
}

void DrumEngine::endNote (Voice& voice)
{
    if (voice.mode == Pad::adsrMode)
        voice.envelope.release();
    else if (voice.mode != Pad::oneShotMode)
        fadeOut (voice);
}

void DrumEngine::stopVoices (uint64_t padMask)
{
    for (auto& voice : voices)
        if (voice.isPlaying() && (padMask & Kit::bit (voice.pad)) != 0)
            fadeOut (voice);
}

void DrumEngine::fadeOut (Voice& voice, double seconds)
{
    voice.fadeLength = juce::jmax (1, juce::roundToInt (outputRate * seconds));
    voice.fadeRemaining = voice.fadeLength;
}

void DrumEngine::render (const EffectRack::Block& sends, int start, int numSamples)
{
    if (numSamples <= 0)
        return;

    for (auto& voice : voices)
        for (int done = 0; done < numSamples && voice.sample != nullptr; done += chunkLength)
            renderChunk (voice, sends, start + done, juce::jmin (chunkLength, numSamples - done));
}

void DrumEngine::renderChunk (Voice& voice, const EffectRack::Block& sends, int start, int numSamples)
{
    const auto& pad = kit.pads[(size_t) voice.pad];
    const auto& audio = voice.sample->audio;
    const auto& playback = voice.playback;
    const auto numChannels = audio.getNumChannels();
    const auto sourceRate = voice.sample->sampleRate;
    const auto modulation = getModulation (voice.pad, start);
    const auto seconds = static_cast<float> (numSamples / outputRate);

    // Envelope. Outside the ADSR mode only the longer attack of Drummer Touch is left.
    const auto adsr = voice.mode != Pad::adsrMode ? Dsp::Envelope::Settings { voice.touchAttack, 0.0f, 1.0f, 0.0f } : Dsp::Envelope::Settings {
        modulateTime (pad.attack, Scale::maxAttack, modulation[Lfo::attack]) + voice.touchAttack,
        modulateTime (pad.decay, Scale::maxDecay, modulation[Lfo::decay]),
        juce::jlimit (0.0f, 1.0f, pad.sustain + modulation[Lfo::sustain] * Lfo::knobDepth),
        modulateTime (pad.release, Scale::maxRelease, modulation[Lfo::release])
    };

    if (voice.justStarted)
        voice.envelope.start (adsr.attack);

    const auto levelBefore = voice.envelope.level;
    const auto levelAfter = voice.envelope.advance (seconds, adsr);

    // Volume. The LFO only turns the sound down, to silence at full intensity.
    const auto smoothing = voice.justStarted ? 1.0f : 1.0f - std::exp (-seconds / 0.002f);
    auto tremoloDepth = 0.0f;

    for (const auto& lfo : pad.lfos)
        if (lfo.target == Lfo::volume)
            tremoloDepth += lfo.intensity;

    const auto tremoloTarget = Lfo::tremolo (tremoloDepth, modulation[Lfo::volume]);
    const auto tremoloBefore = voice.justStarted ? tremoloTarget : voice.tremolo;
    voice.tremolo = tremoloBefore + (tremoloTarget - tremoloBefore) * smoothing;

    const auto gainBefore = voice.velocity * levelBefore * tremoloBefore;
    const auto gainAfter = voice.velocity * levelAfter * voice.tremolo;

    // Filter.
    auto cutoffTarget = Scale::cutoffToKnob (pad.cutoff) + modulation[Lfo::cutoff] * Lfo::knobDepth;

    if (pad.velocityToFilter)
        cutoffTarget -= (1.0f - voice.velocity) * Lfo::knobDepth;

    cutoffTarget = juce::jlimit (0.0f, 1.0f, cutoffTarget);
    voice.cutoffKnob += (cutoffTarget - voice.cutoffKnob) * smoothing;

    if (std::abs (cutoffTarget - voice.cutoffKnob) < 1.0e-4f)
        voice.cutoffKnob = cutoffTarget;

    const auto cutoff = Scale::knobToCutoff (voice.cutoffKnob);
    const auto resonance = juce::jlimit (0.0f, 1.0f, pad.resonance + modulation[Lfo::resonance] * Lfo::knobDepth);
    const auto type = static_cast<FilterType> (pad.filterType.load());
    const auto filterIsOpen = type == FilterType::lowPass && resonance <= 0.0f && voice.cutoffKnob >= 1.0f;

    Dsp::SvfCoefficients filter;
    Dsp::Butterworth6::Coefficients s950Filter;
    Dsp::S950Channel::Coefficients converter;

    if (voice.s950)
    {
        s950Filter = Dsp::Butterworth6::Coefficients::make (cutoff, outputRate);
        converter = Dsp::S950Channel::Coefficients::make (pad.bandwidth, sourceRate);
    }
    else if (! filterIsOpen)
    {
        filter = Dsp::SvfCoefficients::make (cutoff, outputRate, juce::jmap (resonance, 1.4142136f, 0.1f));
    }

    // Drummer Touch: the lighter the hit, the more lows are cut. The hardest hit plays the full sample.
    const auto cutsLows = pad.touch && voice.velocity < 0.999f;
    Dsp::LowCut::Coefficients lowCut;

    if (cutsLows)
        lowCut = Dsp::LowCut::Coefficients::make (20.0f * std::pow (pad.touchLowCut / 20.0f, 1.0f - voice.velocity),
                                                  outputRate, pad.touchSlope);

    // Pitch.
    const auto ratio = Kit::pitchRatio ((float) pad.pitch + (float) pad.fine / 100.0f
                                         + modulation[Lfo::pitch] * Lfo::pitchDepth + modulation[Lfo::fine] * Lfo::fineDepth);
    const auto increment = ratio * sourceRate / outputRate;
    const auto ticks = ratio * Dsp::S950Channel::rateForBandwidth (pad.bandwidth) / outputRate;

    // Output.
    const auto output = pad.output.load();
    const auto stereo = Outputs::isStereo (output);
    const auto& bus = buses[(size_t) output];
    const auto& from = currentGains[(size_t) voice.pad];
    const auto& to = targetGains[(size_t) voice.pad];

    // Sends. They follow the volume, and the pan too unless the output is mono.
    struct Send
    {
        float *left, *right;
        float leftFrom, leftTo, rightFrom, rightTo;
    };

    std::array<Send, Pad::numSends> activeSends;
    size_t numActiveSends = 0;

    for (size_t i = 0; i < activeSends.size(); ++i)
        if (auto* left = sends.getSend ((int) i, 0); left != nullptr && (from.sends[i] > 0.0f || to.sends[i] > 0.0f))
            activeSends[numActiveSends++] = { left + start, sends.getSend ((int) i, 1) + start,
                                              from.sends[i] * (stereo ? from.left : from.mono), to.sends[i] * (stereo ? to.left : to.mono),
                                              from.sends[i] * (stereo ? from.right : from.mono), to.sends[i] * (stereo ? to.right : to.mono) };

    voice.justStarted = false;

    for (int i = 0; i < numSamples; ++i)
    {
        // The filters may still be ringing when the sample ends, so they get a short fade.
        // The input filter of the S950 mode gets a little more time.
        if (voice.fadeRemaining < 0
            && playback.isFinished (voice.s950 ? voice.channels[0].s950.getPosition() - 65 : (juce::int64) voice.position))
            fadeOut (voice, filterIsOpen && ! cutsLows && ! voice.s950 ? 0.0 : 0.05);

        if (voice.fadeRemaining == 0)
        {
            voice.sample = nullptr;
            return;
        }

        std::array<float, 2> sides {};

        for (int side = 0; side < numChannels; ++side)
        {
            const auto* data = audio.getReadPointer (side);
            const auto read = [&playback, data] (juce::int64 n) { return playback.read (data, n); };
            auto& channel = voice.channels[(size_t) side];
            float x;

            if (voice.s950)
            {
                x = channel.s950Filter.process (channel.s950.process (read, converter, ticks), s950Filter);
            }
            else
            {
                const auto index = static_cast<juce::int64> (voice.position);
                x = playback.isFinished (index) ? 0.0f
                                                : Dsp::cubic (read (index - 1), read (index), read (index + 1), read (index + 2),
                                                              static_cast<float> (voice.position - (double) index));

                if (filterIsOpen)
                {
                    channel.filter.follow (x);
                }
                else
                {
                    const auto y = channel.filter.process (x, filter);
                    x = type == FilterType::lowPass ? y.low : type == FilterType::highPass ? y.high : y.band * filter.k;
                }
            }

            sides[(size_t) side] = cutsLows ? channel.lowCut.process (x, lowCut) : x;
        }

        voice.position += increment;

        const auto left = sides[0];
        const auto right = numChannels > 1 ? sides[1] : left;

        auto gain = gainBefore + (gainAfter - gainBefore) * static_cast<float> (i + 1) / static_cast<float> (numSamples);

        if (voice.fadeRemaining > 0)
            gain *= static_cast<float> (voice.fadeRemaining--) / static_cast<float> (voice.fadeLength);

        const auto progress = static_cast<float> (start + i + 1) / static_cast<float> (blockLength);
        const auto ramp = [progress] (float a, float b) { return a + (b - a) * progress; };

        if (stereo)
        {
            if (bus.left != nullptr)
                bus.left[start + i] += left * gain * ramp (from.left, to.left);

            if (bus.right != nullptr)
                bus.right[start + i] += right * gain * ramp (from.right, to.right);
        }
        else if (bus.left != nullptr)
        {
            // Half of each side, so that a sample keeps the same level on a mono output.
            bus.left[start + i] += 0.5f * (left + right) * gain * ramp (from.mono, to.mono);
        }

        for (size_t j = 0; j < numActiveSends; ++j)
        {
            const auto& send = activeSends[j];
            send.left[i] += left * gain * ramp (send.leftFrom, send.leftTo);
            send.right[i] += right * gain * ramp (send.rightFrom, send.rightTo);
        }
    }

    if (voice.envelope.isFinished())
        voice.sample = nullptr;
}

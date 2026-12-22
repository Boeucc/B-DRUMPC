#include "PluginEditor.h"

#include <iostream>

/** Checks the whole plug-in from the outside: MIDI and files in, audio and saved state out. */
class PluginTests final : public juce::UnitTest
{
public:
    PluginTests() : UnitTest ("B-DRUMPC") {}

    static constexpr int blockSize = 512;
    static constexpr double rate = 48000.0;

    struct Rig
    {
        Rig()
        {
            for (int i = 0; i < Outputs::total; ++i)
                enabled = plugin.getBus (false, i)->enable (true) && enabled;

            plugin.setRateAndBufferSizeDetails (rate, blockSize);
            plugin.prepareToPlay (rate, blockSize);
        }

        void process (std::initializer_list<std::pair<juce::MidiMessage, int>> events = {})
        {
            juce::MidiBuffer midi;

            for (auto& [message, position] : events)
                midi.addEvent (message, position);

            buffer.setSize (plugin.getTotalNumOutputChannels(), blockSize);
            plugin.processBlock (buffer, midi);
        }

        float peak (int output, int channel = 0)
        {
            return plugin.getBusBuffer (buffer, false, output).getMagnitude (channel, 0, blockSize);
        }

        float total()   { return buffer.getMagnitude (0, blockSize); }

        BDrumpcProcessor plugin;
        juce::AudioBuffer<float> buffer;
        bool enabled = true;
    };

    static juce::MidiMessage hit (int note, float velocity = 1.0f, int channel = 10)
    {
        return juce::MidiMessage::noteOn (channel, note, velocity);
    }

    static juce::MidiMessage noteOff (int note)     { return juce::MidiMessage::noteOff (10, note); }

    juce::File makeSine (const juce::String& fileName, double frequency, float level, int length)
    {
        juce::AudioBuffer<float> audio (1, length);

        for (int i = 0; i < length; ++i)
            audio.setSample (0, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate));

        return writeWav (fileName, audio, rate);
    }

    /** Plays pad A01 and returns the left channel of the main output. */
    static std::vector<float> play (Rig& rig, int numBlocks, float velocity = 1.0f)
    {
        std::vector<float> result;

        for (int i = 0; i < numBlocks; ++i)
        {
            if (i == 0)
                rig.process ({ { hit (36, velocity), 0 } });
            else
                rig.process();

            const auto* data = rig.buffer.getReadPointer (0);
            result.insert (result.end(), data, data + blockSize);
        }

        return result;
    }

    static float rms (const std::vector<float>& x, size_t start, size_t count)
    {
        auto sum = 0.0;

        for (auto i = start; i < start + count; ++i)
            sum += x[i] * x[i];

        return (float) std::sqrt (sum / (double) count);
    }

    static double frequencyOf (const std::vector<float>& x, size_t start, size_t count)
    {
        int crossings = 0;

        for (auto i = start + 1; i < start + count; ++i)
            crossings += x[i - 1] < 0.0f && x[i] >= 0.0f;

        return crossings * rate / (double) count;
    }

    /** A constant level makes every gain easy to check. */
    juce::File makeWav (const juce::String& fileName, std::initializer_list<float> levels, int length, double sampleRate = rate)
    {
        juce::AudioBuffer<float> audio ((int) levels.size(), length);
        int channel = 0;

        for (auto level : levels)
            juce::FloatVectorOperations::fill (audio.getWritePointer (channel++), level, length);

        return writeWav (fileName, audio, sampleRate);
    }

    juce::File writeWav (const juce::String& fileName, const juce::AudioBuffer<float>& audio, double sampleRate)
    {
        const auto file = folder.getFile().getChildFile (fileName + ".wav");
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                          .withSampleRate (sampleRate)
                                                                          .withNumChannels (audio.getNumChannels())
                                                                          .withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        return file;
    }

    struct TemporaryFolder
    {
        TemporaryFolder()       { file.createDirectory(); }
        ~TemporaryFolder()      { file.deleteRecursively(); }
        juce::File getFile() const { return file; }
        juce::File file = juce::File::createTempFile ("bdrumpc");
    };

    TemporaryFolder folder;

    void near (float actual, float expected) { expectWithinAbsoluteError (actual, expected, 0.002f); }

    void runTest() override
    {
        const auto mono = makeWav ("Mono", { 0.5f }, 48000);
        const auto stereo = makeWav ("Stereo", { 0.4f, 0.2f }, 48000);

        beginTest ("Buses");
        {
            BDrumpcProcessor plugin;
            expectEquals (plugin.getBusCount (false), 24);
            expectEquals (plugin.getTotalNumOutputChannels(), 2);
            expect (Rig().enabled);
            expectEquals (Rig().plugin.getTotalNumOutputChannels(), 32);
        }

        beginTest ("Note map");
        {
            expectEquals (Kit::noteName (36), juce::String ("C1 36"));
            expectEquals (Kit::defaultNote (0), 36);
            expectEquals (Kit::defaultNote (45), 81);
            expectEquals (Kit::defaultNote (46), 35);
            expectEquals (Kit::defaultNote (47), 83);
            expectEquals (Kit::defaultNote (63), 99);
            expectEquals (Kit::padName (45), juce::String ("C14"));
        }

        beginTest ("MIDI note, channel, timing and velocity");
        {
            Rig rig;
            expect (rig.plugin.loadSample (0, mono).isEmpty());
            rig.process ({ { hit (36, 1.0f, 1), 0 }, { hit (37), 0 } });
            near (rig.total(), 0.0f);
            rig.process ({ { hit (36, 0.5f), 100 } });
            near (rig.buffer.getSample (0, 99), 0.0f);
            near (rig.buffer.getSample (0, 100), 0.5f * hit (36, 0.5f).getFloatVelocity());
            rig.plugin.kit.midiChannel = 1;
            rig.plugin.engine.stopAllPads();
            rig.process();
            rig.process ({ { hit (36), 0 } });
            near (rig.total(), 0.0f);
            rig.process ({ { hit (36, 1.0f, 1), 0 } });
            near (rig.peak (0), 0.5f);
        }

        beginTest ("While the note is held the sample plays to its end, then the voice is freed");
        {
            Rig rig;
            rig.plugin.loadSample (0, makeWav ("Short", { 0.5f }, 1000));
            rig.process ({ { hit (36), 0 } });
            rig.process();
            near (rig.buffer.getSample (0, 1000 - blockSize - 1), 0.5f);
            near (rig.buffer.getSample (0, 1000 - blockSize), 0.0f);
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 0);
        }

        beginTest ("ADSR");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            auto& pad = rig.plugin.kit.pads[0];
            pad.attack = 0.01f;     // 480 samples
            pad.decay = 0.02f;      // 960 samples
            pad.sustain = 0.5f;
            pad.release = 0.02f;
            const auto x = play (rig, 5);
            near (x[0], 0.0f);
            expectWithinAbsoluteError (x[240], 0.25f, 0.01f);
            expectWithinAbsoluteError (x[480], 0.5f, 0.01f);
            expectWithinAbsoluteError (x[960], 0.375f, 0.01f);
            near (x[1600], 0.25f);
            near (x[2500], 0.25f);

            rig.process ({ { noteOff (36), 0 } });
            expectWithinAbsoluteError (rig.buffer.getSample (0, 480), 0.125f, 0.01f);
            rig.process();
            near (rig.buffer.getSample (0, 480), 0.0f);
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 0);
        }

        beginTest ("With the release at zero the sound stops at once, from MIDI and from the mouse");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.kit.pads[0].release = 0.0f;
            rig.process ({ { hit (36), 0 }, { noteOff (37), 50 }, { noteOff (36), 100 } });
            near (rig.buffer.getSample (0, 99), 0.5f);
            near (rig.buffer.getSample (0, 300), 0.0f);

            rig.plugin.engine.triggerPad (0);
            rig.process ({ { noteOff (36), 0 } });
            near (rig.buffer.getSample (0, 500), 0.5f);
            rig.plugin.engine.releasePad (0);
            rig.process();
            near (rig.buffer.getSample (0, 200), 0.0f);
        }

        beginTest ("Without any setting the sample plays bit for bit");
        {
            Rig rig;
            rig.plugin.loadSample (0, makeSine ("Exact", 1234.0, 0.7f, 2000));
            const auto x = play (rig, 3);
            const auto sample = rig.plugin.kit.getSample (0);
            auto difference = 0.0f;

            for (int i = 0; i < 1536; ++i)
                difference = juce::jmax (difference, std::abs (x[(size_t) i] - sample->audio.getSample (0, i)));

            expectEquals (difference, 0.0f);
        }

        const auto low = makeSine ("Low", 100.0, 0.5f, 48000), high = makeSine ("High", 5000.0, 0.5f, 48000);
        const auto middle = makeSine ("Middle", 1000.0, 0.5f, 48000);

        beginTest ("Pitch and fine");
        {
            const auto measure = [&] (int semitones, int cents, bool s950)
            {
                Rig rig;
                rig.plugin.loadSample (0, middle);
                rig.plugin.kit.pads[0].pitch = semitones;
                rig.plugin.kit.pads[0].fine = cents;
                rig.plugin.kit.pads[0].s950 = s950;
                return frequencyOf (play (rig, 40), 480, 19200);
            };

            for (const auto s950 : { false, true })
            {
                expectWithinAbsoluteError (measure (0, 0, s950), 1000.0, 4.0);
                expectWithinAbsoluteError (measure (12, 0, s950), 2000.0, 4.0);
                expectWithinAbsoluteError (measure (-12, 0, s950), 500.0, 4.0);
                expectWithinAbsoluteError (measure (0, 100, s950), 1059.5, 4.0);
            }
        }

        beginTest ("Filter");
        {
            const auto level = [&] (const juce::File& file, FilterType type, float cutoff, float resonance, bool s950 = false)
            {
                Rig rig;
                rig.plugin.loadSample (0, file);
                auto& pad = rig.plugin.kit.pads[0];
                pad.filterType = (int) type;
                pad.cutoff = cutoff;
                pad.resonance = resonance;
                pad.s950 = s950;
                return juce::Decibels::gainToDecibels (rms (play (rig, 40), 4800, 9600) / 0.35355f);
            };

            using enum FilterType;
            expectWithinAbsoluteError (level (low, lowPass, 1000.0f, 0.0f), 0.0f, 0.2f);
            expectWithinAbsoluteError (level (middle, lowPass, 1000.0f, 0.0f), -3.0f, 0.2f);
            expectLessThan (level (high, lowPass, 1000.0f, 0.0f), -26.0f);
            expectGreaterThan (level (middle, lowPass, 1000.0f, 1.0f), 15.0f);
            expectLessThan (level (low, highPass, 1000.0f, 0.0f), -38.0f);
            expectWithinAbsoluteError (level (high, highPass, 1000.0f, 0.0f), 0.0f, 0.2f);
            expectWithinAbsoluteError (level (middle, bandPass, 1000.0f, 0.5f), 0.0f, 0.2f);
            expectLessThan (level (low, bandPass, 1000.0f, 0.5f), -15.0f);

            // On the S950 the type and the resonance do nothing, and the slope is 36 dB per octave.
            expectWithinAbsoluteError (level (middle, highPass, 1000.0f, 1.0f, true), -3.0f, 0.3f);
            expectWithinAbsoluteError (level (middle, lowPass, 500.0f, 0.0f, true), -36.0f, 1.0f);
        }

        beginTest ("Velocity curve");
        {
            for (auto v : { 0.0f, 0.3f, 1.0f })
                expectWithinAbsoluteError (Dsp::velocityCurve (v, 0.5f, 0.5f), v, 0.001f);

            for (auto [x, y] : { std::pair { 0.32f, 0.68f }, { 0.68f, 0.32f }, { 0.26f, 0.74f }, { 0.74f, 0.26f }, { 0.3f, 0.3f } })
            {
                expectWithinAbsoluteError (Dsp::velocityCurve (x, x, y), y, 0.001f);
                expectWithinAbsoluteError (Dsp::velocityCurve (0.0f, x, y), 0.0f, 0.001f);
                expectWithinAbsoluteError (Dsp::velocityCurve (1.0f, x, y), 1.0f, 0.001f);
            }

            Rig rig;
            rig.plugin.loadSample (0, high);
            auto& pad = rig.plugin.kit.pads[0];
            pad.velocityX = 0.32f;
            pad.velocityY = 0.68f;
            const auto velocity = hit (36, 0.32f).getFloatVelocity();
            const auto expected = 0.35355f * Dsp::velocityCurve (velocity, 0.32f, 0.68f);
            expectWithinAbsoluteError (rms (play (rig, 20, 0.32f), 960, 4800), expected, 0.002f);

            // On the filter only if it is switched on, and never at full velocity.
            pad.cutoff = 10000.0f;
            const auto soft = rms (play (rig, 20, 0.1f), 960, 4800), hard = rms (play (rig, 20), 960, 4800);
            pad.velocityToFilter = true;
            expectLessThan (rms (play (rig, 20, 0.1f), 960, 4800), soft * 0.5f);
            expectWithinAbsoluteError (rms (play (rig, 20), 960, 4800), hard, 0.002f);
        }

        beginTest ("Drummer Touch");
        {
            for (auto slope : { 6, 12, 24 })
            {
                Rig rig;
                rig.plugin.loadSample (0, low);
                auto& pad = rig.plugin.kit.pads[0];
                pad.touchLowCut = 500.0f;
                pad.touchSlope = slope;
                pad.touchAttackMs = 50.0f;
                const auto velocity = hit (36, 0.02f).getFloatVelocity();
                const auto before = rms (play (rig, 40, 0.02f), 4800, 9600);
                pad.touch = true;
                const auto x = play (rig, 40, 0.02f);
                const auto cut = 20.0 * std::pow (25.0, 1.0 - velocity);
                const auto order = slope / 6;
                const auto expected = -10.0 * std::log10 (1.0 + std::pow (cut / 100.0, 2.0 * order));
                expectWithinAbsoluteError ((double) juce::Decibels::gainToDecibels (rms (x, 4800, 9600) / before), expected, 0.5);

                // The hardest hit plays the full sample.
                const auto full = play (rig, 4);
                expectWithinAbsoluteError (full[120], 0.5f, 0.001f);
            }

            Rig rig;
            rig.plugin.loadSample (0, high);
            rig.plugin.kit.pads[0].touch = true;
            rig.plugin.kit.pads[0].touchLowCut = 20.0f;
            rig.plugin.kit.pads[0].touchAttackMs = 50.0f;
            const auto x = play (rig, 5, 0.5f);
            expectLessThan (rms (x, 0, 240), rms (x, 1440, 240) * 0.3f);
        }

        beginTest ("LFO shapes");
        {
            using enum Dsp::Wave;
            near (Dsp::lfo (sine, 3.25, 1), 1.0f);
            near (Dsp::lfo (saw, 0.0, 1), 1.0f);
            near (Dsp::lfo (saw, 0.75, 1), -0.5f);
            near (Dsp::lfo (square, -0.25, 1), -1.0f);
            near (Dsp::lfo (square, 0.25, 1), 1.0f);
            expectEquals (Dsp::lfo (sampleAndHold, 4.1, 1), Dsp::lfo (sampleAndHold, 4.9, 1));
            auto sum = 0.0f, lowest = 1.0f, highest = -1.0f;

            for (int i = -500; i < 500; ++i)
            {
                const auto v = Dsp::lfo (sampleAndHold, i, 7);
                sum += v;
                lowest = juce::jmin (lowest, v);
                highest = juce::jmax (highest, v);
            }

            expect (std::abs (sum) < 80.0f && lowest < -0.95f && lowest >= -1.0f && highest > 0.95f && highest <= 1.0f);
            expectEquals (Lfo::cycleLength (0, 0, 4.0), 0.0625);
            expectEquals (Lfo::cycleLength (4, 1, 4.0), 1.5);
            expectWithinAbsoluteError (Lfo::cycleLength (3, 2, 4.0), 1.0 / 3.0, 1.0e-9);
            expectEquals (Lfo::cycleLength (6, 0, 3.0), 3.0);
            expectEquals (Lfo::cycleLength (8, 0, 4.0), 16.0);
        }

        beginTest ("LFO in sync with the DAW and free");
        {
            struct PlayHead final : public juce::AudioPlayHead
            {
                juce::Optional<PositionInfo> getPosition() const override
                {
                    PositionInfo info;
                    info.setBpm (150.0);
                    info.setPpqPosition (quarters);
                    info.setIsPlaying (true);
                    return info;
                }

                double quarters = 0.0;
            } playHead;

            Rig rig;
            rig.plugin.setPlayHead (&playHead);
            rig.plugin.loadSample (0, mono);
            auto& lfo = rig.plugin.kit.pads[0].lfos[2];
            lfo.target = Lfo::volume;
            lfo.wave = (int) Dsp::Wave::square;
            lfo.rate = 2;           // 1/16 at 150 BPM lasts 4800 samples
            lfo.intensity = 1.0f;
            playHead.quarters = 0.125;
            near (play (rig, 1)[400], 0.0f);
            playHead.quarters = 100.0;
            near (play (rig, 1)[400], 0.5f);

            lfo.sync = false;
            lfo.hz = 20.0f;         // 2400 samples
            lfo.intensity = 0.5f;
            const auto x = play (rig, 20);
            near (*std::max_element (x.begin() + 480, x.end()), 0.5f);
            near (*std::min_element (x.begin() + 480, x.end()), 0.25f);
            int falls = 0;

            for (size_t i = 481; i < 480 + 9600; ++i)
                falls += x[i - 1] >= 0.375f && x[i] < 0.375f;

            expectEquals (falls, 4);
        }

        beginTest ("Every LFO target changes the sound, and two LFOs add up");
        {
            for (int target = Lfo::pitch; target < Lfo::numTargets; ++target)
            {
                const auto render = [&] (float intensity)
                {
                    Rig rig;
                    rig.plugin.loadSample (0, middle);
                    auto& pad = rig.plugin.kit.pads[0];
                    pad.cutoff = 1500.0f;
                    pad.resonance = 0.3f;
                    pad.attack = 0.01f;
                    pad.decay = 0.05f;
                    pad.sustain = 0.5f;
                    pad.lfos[0].target = target;
                    pad.lfos[0].intensity = intensity;
                    pad.lfos[0].sync = false;
                    pad.lfos[0].hz = 5.0f;
                    auto x = play (rig, 10);
                    rig.process ({ { noteOff (36), 0 } });

                    for (int i = 0; i < 10; ++i)
                    {
                        rig.process();
                        x.insert (x.end(), rig.buffer.getReadPointer (0), rig.buffer.getReadPointer (0) + blockSize);
                    }

                    return x;
                };

                const auto still = render (0.0f), moving = render (0.8f);
                auto difference = 0.0f, peak = 0.0f;

                for (size_t i = 0; i < still.size(); ++i)
                {
                    difference = juce::jmax (difference, std::abs (still[i] - moving[i]));
                    peak = juce::jmax (peak, std::abs (moving[i]));
                }

                expect (difference > 0.01f, Lfo::targetName (target));
                expect (std::isfinite (peak) && peak < 2.0f, Lfo::targetName (target));
            }

            Rig rig;
            rig.plugin.loadSample (0, middle);

            for (auto& lfo : rig.plugin.kit.pads[0].lfos)
            {
                lfo.target = Lfo::pitch;
                lfo.wave = (int) Dsp::Wave::square;
                lfo.sync = false;
                lfo.hz = 0.05f;
                lfo.intensity = 0.25f;
            }

            expectWithinAbsoluteError (frequencyOf (play (rig, 40), 480, 9600), 2000.0, 6.0);
        }

        beginTest ("An LFO on Fine moves the pitch by 100 cents each way, and is saved");
        {
            // The two halves of a slow square wave.
            for (const auto s950 : { false, true })
            {
                Rig rig;
                rig.plugin.loadSample (0, middle);
                auto& pad = rig.plugin.kit.pads[0];
                pad.s950 = s950;
                pad.lfos[0].target = Lfo::fine;
                pad.lfos[0].wave = (int) Dsp::Wave::square;
                pad.lfos[0].sync = false;
                pad.lfos[0].hz = 2.0f;
                pad.lfos[0].intensity = 1.0f;
                const auto x = play (rig, 60);
                expectWithinAbsoluteError (frequencyOf (x, 480, 9600), 1059.5, 5.0);
                expectWithinAbsoluteError (frequencyOf (x, 12480, 9600), 943.9, 5.0);

                juce::MemoryBlock state;
                rig.plugin.getStateInformation (state);
                BDrumpcProcessor restored;
                restored.setStateInformation (state.getData(), (int) state.getSize());
                expectEquals (restored.kit.pads[0].lfos[0].target.load(), (int) Lfo::fine);
            }
        }

        beginTest ("S950 mode: 12 bits, bandwidth, and the switch for all pads");
        {
            Rig rig;
            rig.plugin.loadSample (0, makeWav ("Between", { 100.4f / 2048.0f }, 4800));
            rig.plugin.kit.s950OnAllPads = true;
            expect (rig.plugin.kit.usesS950 (0) && rig.plugin.kit.usesS950 (63));
            expectWithinAbsoluteError (play (rig, 4)[1500], 100.0f / 2048.0f, 1.0e-5f);

            rig.plugin.loadSample (0, high);
            auto& pad = rig.plugin.kit.pads[0];
            pad.bandwidth = 19200.0f;
            expectWithinAbsoluteError (rms (play (rig, 20), 960, 4800), 0.35355f, 0.02f);
            pad.bandwidth = 3000.0f;
            expectLessThan (rms (play (rig, 20), 960, 4800), 0.05f);
            rig.plugin.kit.s950OnAllPads = false;
            expectWithinAbsoluteError (rms (play (rig, 20), 960, 4800), 0.35355f, 0.002f);
        }

        beginTest ("Time stretch changes the duration and keeps the pitch");
        {
            Rig rig;
            auto& kit = rig.plugin.kit;
            rig.plugin.loadSample (0, middle);
            kit.pads[0].s950 = true;

            for (const auto poly : { false, true })
                for (const auto percent : { 50, 200, 999 })
                {
                    expect (rig.plugin.applyStretch (0, { percent, 960, poly }).isEmpty());
                    const auto sample = kit.getSampleToPlay (0);
                    expectEquals (sample->audio.getNumSamples(), 480 * percent);
                    expectWithinAbsoluteError (frequencyOf (play (rig, 40), 480, 19200), 1000.0, 5.0);
                }

            // Outside S950 mode, and back at 100%, the original plays.
            kit.pads[0].s950 = false;
            expect (kit.getSampleToPlay (0) == kit.getSample (0));
            kit.pads[0].s950 = true;
            expect (kit.getSampleToPlay (0) != kit.getSample (0));
            rig.plugin.applyStretch (0, {});
            expect (kit.getSampleToPlay (0) == kit.getSample (0));

            // Extreme values, and a period that Auto-D can find: 1100 samples.
            for (const auto dTime : { 1, 3, 40, 9999 })
                for (const auto percent : { 1, 37, 300 })
                    expect (std::isfinite (TimeStretch::process (kit.getSample (0)->audio, { percent, dTime, false }).getMagnitude (0, 1)));

            rig.plugin.loadSample (1, makeSine ("Period", rate / 1100.0, 0.5f, 20000));
            expectWithinAbsoluteError (TimeStretch::findDTime (kit.getSample (1)->audio), 1100, 5);
            expect (rig.plugin.applyStretch (5, { 200, 1000, true }).isNotEmpty());

            // A new sample starts without stretch.
            rig.plugin.applyStretch (0, { 200, 1000, true });
            rig.plugin.loadSample (0, mono);
            expect (kit.getStretch (0) == TimeStretch::Settings{});
        }

        beginTest ("The project keeps every setting and the stretch");
        {
            BDrumpcProcessor first, second;
            juce::Random random (1);
            const auto scramble = [&random] (const juce::String&, auto& setting, auto, auto... limits)
            {
                if constexpr (sizeof... (limits) == 0)
                {
                    setting = random.nextBool();
                }
                else
                {
                    const auto [lowest, highest] = std::pair { limits... };
                    setting = static_cast<decltype (setting.load())> (juce::jmap (random.nextDouble(), (double) lowest, (double) highest));
                }
            };

            for (auto& pad : first.kit.pads)
                Pad::visit (pad, 0, scramble);

            first.kit.s950OnAllPads = true;
            first.loadSample (3, mono);
            first.applyStretch (3, { 150, 700, false });

            juce::MemoryBlock state;
            first.getStateInformation (state);
            second.setStateInformation (state.getData(), (int) state.getSize());

            for (int i = 0; i < Kit::numPads; ++i)
            {
                std::vector<double> a, b;
                const auto collect = [] (std::vector<double>& list)
                {
                    return [&list] (const juce::String&, const auto& setting, auto, auto...) { list.push_back ((double) setting.load()); };
                };
                Pad::visit (first.kit.pads[(size_t) i], 0, collect (a));
                Pad::visit (second.kit.pads[(size_t) i], 0, collect (b));
                expect (a == b);
                expectEquals ((int) a.size(), 24 + 4 * 7);
            }

            expect (second.kit.s950OnAllPads);
            expect (second.kit.getStretch (3) == TimeStretch::Settings { 150, 700, false });
            expectEquals (second.kit.getSampleToPlay (3)->audio.getNumSamples(), 72000);
        }

        beginTest ("Mouse hit");
        {
            Rig rig;
            rig.plugin.loadSample (20, stereo);
            rig.plugin.engine.triggerPad (20);
            rig.process();
            near (rig.peak (0, 0), 0.4f);
            near (rig.peak (0, 1), 0.2f);
        }

        beginTest ("Other sample rates keep their duration");
        {
            Rig rig;
            rig.plugin.loadSample (0, makeWav ("Half rate", { 0.5f }, 500, rate / 2));
            rig.process ({ { hit (36), 0 } });
            rig.process();
            near (rig.buffer.getSample (0, 980 - blockSize), 0.5f);
            near (rig.buffer.getSample (0, 1001 - blockSize), 0.0f);
        }

        beginTest ("Every output, and only the chosen one");
        {
            for (int output = 0; output < Outputs::total; ++output)
            {
                Rig rig;
                rig.plugin.loadSample (0, stereo);
                rig.plugin.kit.pads[0].output = output;
                rig.plugin.kit.pads[0].pan = Outputs::isStereo (output) ? 0.0f : -1.0f;
                rig.process ({ { hit (36), 0 } });

                for (int other = 0; other < Outputs::total; ++other)
                    if (other != output)
                        near (rig.peak (other), 0.0f);

                if (Outputs::isStereo (output))
                {
                    near (rig.peak (output, 0), 0.4f);
                    near (rig.peak (output, 1), 0.2f);
                }
                else
                {
                    near (rig.peak (output), 0.3f);
                }
            }
        }

        beginTest ("A pad on an output that the host has switched off is silent and safe");
        {
            BDrumpcProcessor plugin;
            plugin.prepareToPlay (rate, blockSize);
            plugin.loadSample (0, mono);
            plugin.kit.pads[0].output = 12;
            juce::AudioBuffer<float> buffer (2, blockSize);
            juce::MidiBuffer midi;
            midi.addEvent (hit (36), 0);
            plugin.processBlock (buffer, midi);
            near (buffer.getMagnitude (0, blockSize), 0.0f);
        }

        beginTest ("Volume, pan and master");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.loadSample (1, mono);
            rig.plugin.kit.pads[1].output = 9;
            rig.plugin.kit.pads[0].volumeDb = -6.0f;
            rig.plugin.kit.pads[0].pan = 0.5f;
            rig.plugin.kit.masterDb = 6.0f;
            rig.process ({ { hit (36), 0 }, { hit (37), 0 } });
            near (rig.peak (0, 0), 0.25f);
            near (rig.peak (0, 1), 0.5f);
            near (rig.peak (9), 0.5f);
            rig.plugin.kit.masterDb = Kit::minDb;
            rig.process();
            rig.process();
            near (rig.peak (0, 1), 0.0f);
            near (rig.peak (9), 0.5f);
        }

        beginTest ("Mute and solo");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.loadSample (1, mono);
            rig.plugin.kit.pads[1].output = 1;
            rig.process ({ { hit (36), 0 }, { hit (37), 0 } });

            const auto check = [&] (bool mute0, bool solo0, bool solo1, float level0, float level1)
            {
                rig.plugin.kit.pads[0].mute = mute0;
                rig.plugin.kit.pads[0].solo = solo0;
                rig.plugin.kit.pads[1].solo = solo1;
                rig.process();
                rig.process();
                near (rig.peak (0), level0);
                near (rig.peak (1), level1);
            };

            check (false, false, false, 0.5f, 0.5f);
            check (true, false, false, 0.0f, 0.5f);
            check (false, true, false, 0.5f, 0.0f);
            check (false, true, true, 0.5f, 0.5f);
            check (true, true, false, 0.0f, 0.0f);
        }

        beginTest ("Choke works one way only");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.loadSample (1, mono);
            rig.plugin.kit.pads[1].output = 1;
            rig.plugin.kit.pads[0].chokedBy = Kit::bit (1) | Kit::bit (5);
            rig.process ({ { hit (37), 0 }, { hit (36), 10 } });
            rig.process();
            near (rig.peak (0), 0.5f);
            near (rig.peak (1), 0.5f);
            rig.process ({ { hit (37), 0 } });
            rig.process();
            near (rig.peak (0), 0.0f);
            near (rig.peak (1), 0.5f);
        }

        beginTest ("Two pads on the same note play together, even if one chokes the other");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.loadSample (1, mono);
            rig.plugin.kit.pads[1].note = 36;
            rig.plugin.kit.pads[1].output = 1;
            rig.plugin.kit.pads[0].chokedBy = Kit::bit (1);
            rig.process ({ { hit (36), 0 } });
            rig.process();
            near (rig.peak (0), 0.5f);
            near (rig.peak (1), 0.5f);
        }

        beginTest ("Hitting a pad again restarts it, from MIDI and from the mouse");
        {
            for (const auto mouse : { false, true })
            {
                Rig rig;
                rig.plugin.loadSample (0, makeWav ("Restart", { 0.5f }, 1000));
                rig.process ({ { hit (36), 0 } });

                if (mouse)
                {
                    rig.plugin.engine.triggerPad (0);
                    rig.process();
                }
                else
                {
                    rig.process ({ { hit (36), 0 } });
                }

                // The first sound has faded out, so the level is that of a single one.
                near (rig.buffer.getSample (0, 200), 0.5f);
                expectEquals (rig.plugin.engine.getNumPlayingVoices(), 1);

                // The first sound would have ended at 1000, the second one lasts until 512 + 1000.
                rig.process();
                near (rig.buffer.getSample (0, 480), 0.5f);
                near (rig.buffer.getSample (0, 490), 0.0f);
            }
        }

        beginTest ("A MIDI part that loops in the DAW never overlaps a long sample with itself");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);    // one second, longer than the part

            for (int pass = 0; pass < 20; ++pass)
            {
                rig.process ({ { hit (36), 0 } });
                near (rig.buffer.getSample (0, 200), 0.5f);

                for (int i = 0; i < 10; ++i)
                {
                    rig.process ({ { noteOff (36), 0 } });
                    expectLessOrEqual (rig.peak (0), 0.5f);
                    expectEquals (rig.plugin.engine.getNumPlayingVoices(), 1);
                }
            }
        }

        beginTest ("All 64 pads play together, and fast hits never pile up");
        {
            Rig rig;

            for (int i = 0; i < Kit::numPads; ++i)
            {
                rig.plugin.loadSample (i, mono);
                rig.plugin.engine.triggerPad (i);
            }

            rig.process();
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 64);

            juce::MidiBuffer midi;

            for (int i = 0; i < 300; ++i)
                midi.addEvent (hit (36), i);

            rig.buffer.clear();
            rig.plugin.processBlock (rig.buffer, midi);
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 64);
        }

        beginTest ("Files that can't be used leave the pad as it was");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            const auto text = folder.getFile().getChildFile ("text.wav");
            text.replaceWithText ("not audio");
            expect (rig.plugin.loadSample (0, text).isNotEmpty());
            expect (rig.plugin.loadSample (0, makeWav ("Three", { 0.1f, 0.1f, 0.1f }, 100)).isNotEmpty());
            expect (rig.plugin.loadSample (0, folder.getFile().getChildFile ("missing.wav")).isNotEmpty());
            expectEquals (rig.plugin.kit.getSample (0)->name, juce::String ("Mono"));
        }

        beginTest ("The project keeps the kit, even if the sample files are gone");
        {
            juce::MemoryBlock state;
            const auto file = makeWav ("Snare Tight", { 0.4f, 0.2f }, 4800);

            {
                Rig rig;
                auto& kit = rig.plugin.kit;
                rig.plugin.loadSample (63, file);
                kit.midiChannel = 3;
                kit.masterDb = -3.5f;
                kit.pads[63].volumeDb = -6.0f;
                kit.pads[63].pan = -0.5f;
                kit.pads[63].note = 40;
                kit.pads[63].output = 23;
                kit.pads[63].chokedBy = Kit::bit (0) | Kit::bit (62);
                kit.pads[63].solo = true;
                kit.pads[5].mute = true;
                rig.plugin.getStateInformation (state);
            }

            file.deleteFile();
            Rig rig;
            rig.plugin.loadSample (7, mono);
            rig.plugin.setStateInformation (state.getData(), (int) state.getSize());
            auto& kit = rig.plugin.kit;
            expectEquals (kit.midiChannel.load(), 3);
            expectEquals (kit.masterDb.load(), -3.5f);
            expectEquals (kit.pads[63].volumeDb.load(), -6.0f);
            expectEquals (kit.pads[63].pan.load(), -0.5f);
            expectEquals (kit.pads[63].output.load(), 23);
            expect (kit.pads[63].chokedBy == (Kit::bit (0) | Kit::bit (62)));
            expect (kit.pads[63].solo && kit.pads[5].mute && ! kit.pads[4].mute);
            expect (kit.getSample (7) == nullptr);
            expectEquals (kit.getSample (63)->name, juce::String ("Snare Tight"));
            rig.process ({ { hit (40, 1.0f, 3), 0 } });
            near (rig.peak (23), 0.3f * Kit::dbToGain (-6.0f));

            juce::MemoryBlock again;
            rig.plugin.getStateInformation (again);
            expect (again == state);

            const char garbage[] = "garbage";
            rig.plugin.setStateInformation (garbage, sizeof (garbage));
            expect (kit.getSample (63) != nullptr);
        }

        beginTest ("Editor");
        {
            BDrumpcProcessor plugin;
            plugin.loadSample (0, mono);
            plugin.loadSample (2, stereo);
            plugin.kit.pads[2].output = 8;
            plugin.kit.pads[1].mute = true;
            plugin.kit.pads[2].chokedBy = Kit::bit (0) | Kit::bit (17);
            plugin.kit.pads[2].s950 = true;
            plugin.kit.pads[2].touch = true;
            plugin.kit.pads[2].attack = 0.02f;
            plugin.kit.pads[2].sustain = 0.6f;
            plugin.kit.pads[2].lfos[0].target = Lfo::pitch;
            plugin.kit.pads[2].lfos[1].target = Lfo::cutoff;
            plugin.kit.pads[2].lfos[2].target = Lfo::fine;
            plugin.selectedPad = 2;
            std::unique_ptr<juce::AudioProcessorEditor> editor (plugin.createEditor());
            expect (editor != nullptr);
            editor->setSize (1280, 1048);

            // Set BDRUMPC_SCREENSHOT to a PNG path to look at the interface.
            const auto path = juce::SystemStats::getEnvironmentVariable ("BDRUMPC_SCREENSHOT", {});

            if (path.isNotEmpty())
            {
                const juce::File target (path);
                target.deleteFile();
                juce::FileOutputStream stream (target);
                juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), stream);
            }
        }
    }
};

int main()
{
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginTests tests;
    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTests ({ &tests });

    int failures = 0;

    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "All tests passed" : "Some tests failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

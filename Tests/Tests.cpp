#include "ColourPanel.h"
#include "PluginEditor.h"

#include <functional>
#include <iostream>
#include <thread>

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

    /** Two bars of kick, snare and hi-hat in 4/4. Bar 2 is a little quieter than bar 1. */
    juce::File makeBreak (const juce::String& fileName, double bpm)
    {
        const auto step = 60.0 / bpm / 4.0 * rate;
        juce::AudioBuffer<float> audio (1, juce::roundToInt (step * 32.0));
        audio.clear();
        juce::Random random (7);

        for (int i = 0; i < 32; ++i)
        {
            const auto start = juce::roundToInt (i * step);
            const auto bar = i < 16 ? 1.0f : 0.9f;
            const auto isKick = i % 16 == 0 || i % 16 == 7 || i % 16 == 10, isSnare = i % 8 == 4, isHat = i % 2 == 0;

            for (int j = 0; j < 9600 && start + j < audio.getNumSamples(); ++j)
            {
                const auto t = (float) j / (float) rate;
                const auto noise = random.nextFloat() * 2.0f - 1.0f;
                auto x = 0.0f;

                if (isKick)
                    x += 0.7f * std::sin (juce::MathConstants<float>::twoPi * 55.0f * t) * std::exp (-t * 16.0f);

                if (isSnare)
                    x += 0.5f * noise * std::exp (-t * 25.0f);

                if (isHat)
                    x += 0.03f * noise * std::exp (-t * 70.0f);

                audio.addSample (0, start + j, x * bar);
            }
        }

        return writeWav (fileName, audio, rate);
    }

    /** Changes the edit of pad A01. */
    static void edit (Rig& rig, const std::function<void (SampleEdit&)>& change, Kit::Detect detect = Kit::Detect::nothing)
    {
        auto e = rig.plugin.kit.getEdit (0);
        change (e);
        rig.plugin.kit.setEdit (0, e, detect);
    }

    template <typename Type>
    static Type* findChild (juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
            if (auto* found = dynamic_cast<Type*> (child) != nullptr ? dynamic_cast<Type*> (child) : findChild<Type> (*child))
                return found;

        return nullptr;
    }

    static juce::Button* findButton (juce::Component& parent, const juce::String& text)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == text && button->isVisible())
                return button;

            if (auto* button = findButton (*child, text))
                return button;
        }

        return nullptr;
    }

    /** Presses the mouse at a point of the waveform, moves it to a point of any component and releases it. */
    static void drag (WaveView& wave, juce::Point<float> from, const juce::Component& target, juce::Point<float> to)
    {
        const auto end = wave.getLocalPoint (&target, to);
        const auto event = [&] (juce::Point<float> p, bool moved)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier,
                                     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &wave, &wave, {}, from, {}, 1, moved);
        };
        wave.mouseDown (event (from, false));
        wave.mouseDrag (event (end, true));
        wave.mouseUp (event (end, true));
    }

    void testDisplay()
    {
        const auto mono = makeWav ("Mono", { 0.5f }, 48000);

        // The value of each sample is its position divided by 10000.
        juce::AudioBuffer<float> ramp (1, 5000);

        for (int i = 0; i < ramp.getNumSamples(); ++i)
            ramp.setSample (0, i, (float) i / 10000.0f);

        const auto rampFile = writeWav ("Ramp", ramp, rate);
        const auto breakFile = makeBreak ("Break", 96.0);
        const auto expectAt = [this] (const std::vector<float>& x, size_t i, float expected) { expectWithinAbsoluteError (x[i], expected, 2.0e-5f); };

        beginTest ("Start, end and reverse");
        {
            Rig rig;
            rig.plugin.loadSample (0, rampFile);
            edit (rig, [] (auto& e) { e.moveStart (1000); e.moveEnd (3000); });
            auto x = play (rig, 5);
            expectAt (x, 0, 0.1f);
            expectAt (x, 1999, 0.2999f);
            expectAt (x, 2000, 0.0f);

            edit (rig, [] (auto& e) { e.reverse = true; });
            x = play (rig, 5);
            expectAt (x, 0, 0.2999f);
            expectAt (x, 1999, 0.1f);
            expectAt (x, 2000, 0.0f);
            expect (rig.plugin.getTailLengthSeconds() < 0.05);
        }

        beginTest ("Normalize and fades");
        {
            Rig rig;
            rig.plugin.loadSample (0, rampFile);
            edit (rig, [] (auto& e) { e.moveStart (1001); e.moveEnd (2001); e.normalize = true; });
            expectAt (play (rig, 3), 999, 1.0f);

            rig.plugin.loadSample (0, mono);
            edit (rig, [] (auto& e) { e.moveEnd (2000); e.setFadeIn (true); e.setFadeOut (true); });
            expectEquals (rig.plugin.kit.getEdit (0).fadeInLength, 200);

            for (const auto reverse : { false, true })
            {
                edit (rig, [reverse] (auto& e) { e.reverse = reverse; });
                const auto x = play (rig, 5);
                expectAt (x, 0, 0.0f);
                expectAt (x, 100, 0.25f);
                expectAt (x, 1000, 0.5f);
                expectAt (x, 1899, 0.25f);
                expectAt (x, 1999, 0.0f);
            }
        }

        beginTest ("The loop repeats while the note is held, and alternates in S950 mode");
        {
            Rig rig;
            rig.plugin.loadSample (0, rampFile);
            edit (rig, [] (auto& e) { e.moveStart (500); e.moveLoopStart (1000); e.moveLoopEnd (2000); });
            rig.plugin.kit.pads[0].playbackMode = Pad::loopMode;
            auto x = play (rig, 200);
            expectAt (x, 1499, 0.1999f);
            expectAt (x, 1500, 0.1f);
            expectAt (x, 100500, 0.1f);

            // The note ends, and so does the loop: the release belongs to the ADSR mode.
            rig.plugin.kit.pads[0].release = 1.0f;
            expectWithinAbsoluteError (rig.plugin.getTailLengthSeconds(), 0.0, 1.0e-6);
            rig.process ({ { noteOff (36), 0 } });
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 0);

            // Forwards and backwards: the value goes up and down without jumps.
            rig.plugin.kit.pads[0].s950 = true;
            rig.plugin.kit.pads[0].bandwidth = 19200.0f;
            x = play (rig, 60);
            auto highest = 0.0f, lowest = 1.0f, jump = 0.0f;

            for (size_t i = 2500; i < x.size(); ++i)
            {
                highest = juce::jmax (highest, x[i]);
                lowest = juce::jmin (lowest, x[i]);
                jump = juce::jmax (jump, std::abs (x[i] - x[i - 1]));
            }

            expectWithinAbsoluteError (highest, 0.2f, 0.003f);
            expectWithinAbsoluteError (lowest, 0.1f, 0.003f);
            expectLessThan (jump, 0.002f);

            // In reverse the loop is the same part of the sample.
            rig.plugin.kit.pads[0].s950 = false;
            edit (rig, [] (auto& e) { e.reverse = true; });
            x = play (rig, 20);
            expectAt (x, 3999, 0.1f);
            expectAt (x, 4000, 0.1999f);
        }

        beginTest ("Playback modes");
        {
            const auto shortFile = makeWav ("Tenth", { 0.5f }, 4800);     // 0.1 seconds
            const auto run = [] (Rig& rig, int blocks) { for (int i = 0; i < blocks; ++i) rig.process(); };
            const auto playing = [] (Rig& rig) { return rig.plugin.engine.getNumPlayingVoices(); };

            for (const auto withMouse : { false, true })
                for (int mode = 0; mode < Pad::numPlaybackModes; ++mode)
                {
                    Rig rig;
                    auto& pad = rig.plugin.kit.pads[0];
                    rig.plugin.loadSample (0, shortFile);
                    expectEquals (pad.playbackMode.load(), (int) Pad::oneShotMode);
                    pad.playbackMode = mode;
                    pad.release = 1.0f;

                    const auto press = [&]
                    {
                        if (withMouse)
                        {
                            rig.plugin.engine.triggerPad (0);
                            rig.process();
                        }
                        else
                        {
                            rig.process ({ { hit (36), 0 } });
                        }
                    };
                    const auto letGo = [&]
                    {
                        if (withMouse)
                        {
                            rig.plugin.engine.releasePad (0);
                            rig.process();
                        }
                        else
                        {
                            rig.process ({ { noteOff (36), 0 } });
                        }
                    };

                    // Held for longer than the sample: only Loop goes on.
                    press();
                    run (rig, 30);
                    expectEquals (playing (rig), mode == Pad::loopMode ? 1 : 0);
                    letGo();
                    run (rig, 120);
                    expectEquals (playing (rig), 0);

                    // Let go at once: Touch and Loop stop in 3 ms, One Shot stays at full level to the end.
                    press();
                    letGo();
                    const auto last = rig.buffer.getSample (0, rig.buffer.getNumSamples() - 1);

                    if (mode == Pad::touchMode || mode == Pad::loopMode)
                        near (last, 0.0f);
                    else if (mode == Pad::oneShotMode)
                        near (last, 0.5f);
                    else
                        expect (last > 0.4f && last < 0.5f);

                    run (rig, 5);

                    if (mode == Pad::oneShotMode)
                        near (rig.buffer.getSample (0, 0), 0.5f);

                    run (rig, 6);
                    expectEquals (playing (rig), 0);

                    // Only the ADSR mode follows the envelope and its LFOs.
                    pad.attack = 1.0f;
                    pad.sustain = 0.0f;
                    pad.lfos[0].target = Lfo::sustain;
                    pad.lfos[0].intensity = 1.0f;
                    press();
                    run (rig, 2);
                    const auto level = rig.buffer.getSample (0, 0);

                    if (mode == Pad::adsrMode)
                        expectLessThan (level, 0.1f);
                    else
                        near (level, 0.5f);
                }

            // A one shot is still stopped by All Sound Off, and by hitting it again.
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.kit.pads[0].playbackMode = Pad::oneShotMode;
            rig.process ({ { hit (36), 0 } });
            rig.process ({ { hit (36), 0 } });
            expectEquals (playing (rig), 1);
            rig.process ({ { juce::MidiMessage::allSoundOff (10), 0 } });
            expectEquals (playing (rig), 0);
        }

        beginTest ("Points stay inside their limits");
        {
            auto e = SampleEdit::whole (1000);
            e.moveStart (200);
            expectEquals (e.loopStart, 200);
            e.moveEnd (100);
            expectEquals (e.end, 200 + SampleEdit::minLength);
            expectEquals (e.loopEnd, e.end);
            e.moveEnd (5000);
            expectEquals (e.end, 1000);
            e.moveLoopStart (400);
            e.moveLoopEnd (600);
            e.moveStart (300);
            expect (e.loopStart == 400 && e.loopEnd == 600);
            e.moveStart (590);
            expect (e.loopStart == 590 && e.loopEnd == 590 + SampleEdit::minLength);

            juce::Random random (3);

            for (int i = 0; i < 2000; ++i)
            {
                SampleEdit wild;
                wild.length = random.nextInt (200);

                for (auto* value : { &wild.start, &wild.end, &wild.loopStart, &wild.loopEnd, &wild.fadeInLength, &wild.fadeOutLength })
                    *value = random.nextInt ({ -300, 300 });

                wild.fadeIn = wild.fadeOut = true;
                wild.reverse = random.nextBool();
                wild.cuts = { random.nextInt (200), -5, random.nextInt (200) };
                wild.sanitise();

                for (const auto playedLength : { wild.length, wild.length * 3, wild.length / 50 })
                {
                    auto p = Playback::make (wild, playedLength);
                    p.alternate = random.nextBool();
                    std::vector<float> data ((size_t) playedLength + 1, 0.5f);

                    for (int n = -3; n < 500; ++n)
                        if (const auto value = p.read (data.data(), n); ! std::isfinite (value) || std::abs (value) > 0.5f)
                            expect (false, "Bad value");

                    expect (p.start >= 0 && p.length >= 0 && p.start + p.length <= playedLength);
                }

                auto total = 0;

                for (int s = 0; s < wild.getNumSlices(); ++s)
                    total += wild.getSlice (s).getLength();

                expectEquals (total, wild.end - wild.start);
            }
        }

        beginTest ("BPM and slices");
        {
            for (const auto bpm : { 80.0, 96.0, 120.0 })
            {
                Rig rig;
                rig.plugin.loadSample (0, makeBreak ("Tempo " + juce::String (bpm), bpm));
                expectWithinAbsoluteError (rig.plugin.kit.getEdit (0).bpm, bpm, 0.05);
            }

            Rig rig;
            auto& kit = rig.plugin.kit;
            rig.plugin.loadSample (0, mono);
            expectEquals (kit.getEdit (0).bpm, 0.0);
            expectEquals (kit.getEdit (0).getNumSlices(), 1);
            rig.plugin.loadSample (0, breakFile);
            const auto step = kit.getEdit (0).length / 32.0;

            for (const auto& [mode, factor, expected] : std::initializer_list<std::tuple<int, float, int>> { { 1, 1.0f, 8 }, { 2, 1.0f, 16 }, { 3, 1.0f, 32 }, { 4, 1.0f, 64 },
                { 1, 2.0f, 16 }, { 3, 0.5f, 16 }, { 4, 2.0f, 64 } })
            {
                edit (rig, [m = mode, f = factor] (auto& e) { e.slice = true; e.sliceMode = m; e.bpmFactor = f; }, Kit::Detect::cuts);
                expectEquals (kit.getEdit (0).getNumSlices(), expected);
            }

            edit (rig, [] (auto& e) { e.sliceMode = SampleEdit::sixteenth; e.bpmFactor = 1.0f; }, Kit::Detect::cuts);
            expectWithinAbsoluteError ((double) kit.getEdit (0).cuts[4], step * 5.0, 2.0);

            // Hits are on steps 0, 2, 4, 6, 7, 8, 10, 12 and 14 of each bar. Hi-hats need a higher sensitivity.
            const auto countHits = [&] (int sensitivity)
            {
                edit (rig, [sensitivity] (auto& e) { e.sliceMode = SampleEdit::transients; e.sensitivity = sensitivity; }, Kit::Detect::cuts);

                for (const auto cut : kit.getEdit (0).cuts)
                    expectWithinAbsoluteError (std::remainder (cut, step), 0.0, rate * 0.003);

                return kit.getEdit (0).getNumSlices();
            };
            expectEquals (countHits (100), 18);
            expectEquals (countHits (60), 10);
            expect (countHits (0) <= 2);

            // The tempo follows the trimmed part: half of the loop is one bar.
            countHits (60);
            edit (rig, [] (auto& e) { e.moveEnd (e.length / 2); }, Kit::Detect::tempoAndCuts);
            expectWithinAbsoluteError (kit.getEdit (0).bpm, 96.0, 0.05);
            expectEquals (kit.getEdit (0).getNumSlices(), 5);

            // A cut stays between its neighbours.
            edit (rig, [] (auto& e) { e.moveCut (1, 0, 240); });
            auto e = kit.getEdit (0);
            expectEquals (e.cuts[1], e.cuts[0] + 240);
        }

        beginTest ("The project keeps the edit");
        {
            Rig rig;
            rig.plugin.loadSample (0, breakFile);
            edit (rig, [] (auto& e)
            {
                e.moveStart (100);
                e.moveEnd (200000);
                e.moveLoopStart (5000);
                e.moveLoopEnd (90000);
                e.reverse = e.normalize = e.slice = true;
                e.setFadeIn (true);
                e.setFadeOut (true);
                e.fadeOutLength = 777;
                e.bpmFactor = 2.0f;
                e.sensitivity = 85;
            }, Kit::Detect::tempoAndCuts);
            rig.plugin.kit.pads[0].playbackMode = Pad::loopMode;
            edit (rig, [] (auto& e) { e.cuts[0] += 1234; e.cuts.pop_back(); });

            juce::MemoryBlock state;
            rig.plugin.getStateInformation (state);
            Rig second;
            second.plugin.setStateInformation (state.getData(), (int) state.getSize());
            expect (second.plugin.kit.getEdit (0) == rig.plugin.kit.getEdit (0));
            expect (play (rig, 50) == play (second, 50));

            // A project saved by an earlier version has no edits.
            auto tree = rig.plugin.kit.toValueTree();
            tree.getChild (0).removeAllChildren (nullptr);
            second.plugin.kit.fromValueTree (tree);
            const auto e = second.plugin.kit.getEdit (0);
            expect (e.start == 0 && e.end == e.length && e.length > 0);
            expectWithinAbsoluteError (e.bpm, 96.0, 0.05);

            // The first version with a display saved the loop with the edit.
            tree = rig.plugin.kit.toValueTree();
            tree.getChild (0).removeProperty ("playbackMode", nullptr);
            second.plugin.kit.fromValueTree (tree);
            expectEquals (second.plugin.kit.pads[0].playbackMode.load(), (int) Pad::adsrMode);
            tree.getChild (0).getChildWithName ("EDIT").setProperty ("loop", true, nullptr);
            second.plugin.kit.fromValueTree (tree);
            expectEquals (second.plugin.kit.pads[0].playbackMode.load(), (int) Pad::loopMode);
        }

        beginTest ("Slices on pads sound like the loop, with its settings");
        {
            for (int variant = 0; variant < 3; ++variant)
            {
                Rig rig;
                auto& kit = rig.plugin.kit;
                rig.plugin.loadSample (0, breakFile);
                kit.pads[0].s950 = variant == 2;
                edit (rig, [variant] (auto& e)
                {
                    e.moveStart (96);
                    e.slice = true;
                    e.reverse = variant == 1;
                    e.normalize = true;
                    e.setFadeOut (true);
                }, Kit::Detect::cuts);

                if (variant == 2)
                    expect (rig.plugin.applyStretch (0, { 150, 1000, true }).isEmpty());

                kit.pads[0].cutoff = 5000.0f;
                kit.pads[0].output = 3;
                kit.pads[0].lfos[2].target = Lfo::fine;
                kit.pads[20].note = 99;
                kit.pads[20].solo = true;
                kit.pads[20].chokedBy = 1;

                const auto numSlices = kit.getEdit (0).getNumSlices();
                expect (numSlices > 5);
                std::vector<Kit::SliceTarget> targets;

                for (int i = 0; i < numSlices; ++i)
                    targets.push_back ({ i, 20 + i });

                expect (rig.plugin.assignSlices (0, targets).isEmpty());

                // Put together again, the slices are the loop, sample by sample.
                const auto [sample, playback] = kit.getPlayable (0);
                auto position = 0;
                auto difference = 0.0f;

                for (int i = 0; i < numSlices; ++i)
                {
                    const auto slice = kit.getSample (20 + i);

                    for (int j = 0; j < slice->audio.getNumSamples(); ++j)
                        difference = juce::jmax (difference, std::abs (slice->audio.getSample (0, j) - playback.readOnce (sample->audio.getReadPointer (0), position++)));
                }

                expectEquals (position, playback.length);
                expectEquals (difference, 0.0f);
                expectEquals (kit.getSample (20)->name, juce::String ("Break s01"));
                expect (juce::exactlyEqual (kit.pads[25].cutoff.load(), 5000.0f) && kit.pads[25].output == 3 && kit.pads[25].lfos[2].target == Lfo::fine);
                expect (kit.pads[25].s950 == (variant == 2));
                expect (kit.pads[20].note == 99 && kit.pads[20].solo && kit.pads[20].chokedBy == 1 && kit.pads[21].note == Kit::defaultNote (21));
                expect (! kit.getEdit (20).reverse && ! kit.getEdit (20).normalize);

                // The new samples are saved like any other.
                juce::MemoryBlock state;
                rig.plugin.getStateInformation (state);
                Rig second;
                second.plugin.setStateInformation (state.getData(), (int) state.getSize());
                const auto before = kit.getSample (22), after = second.plugin.kit.getSample (22);
                expectEquals (after->audio.getNumSamples(), before->audio.getNumSamples());
                expectEquals (after->audio.getSample (0, 500), before->audio.getSample (0, 500));
            }

            // The loop may be on one of the pads that receive the slices.
            Rig rig;
            rig.plugin.loadSample (1, breakFile);
            const auto length = rig.plugin.kit.getSample (1)->audio.getNumSamples();
            const auto cut = rig.plugin.kit.getEdit (1).cuts[0];
            expect (rig.plugin.assignSlices (1, { { 0, 1 }, { 1, 2 } }).isEmpty());
            expectEquals (rig.plugin.kit.getSample (1)->audio.getNumSamples(), cut);
            expectLessThan (rig.plugin.kit.getSample (2)->audio.getNumSamples(), length);
            expect (rig.plugin.assignSlices (9, { { 0, 1 } }).isNotEmpty());
        }

        beginTest ("Initializing a pad and the whole plug-in");
        {
            Rig rig;
            auto& kit = rig.plugin.kit;
            rig.plugin.loadSample (0, breakFile);
            rig.plugin.loadSample (1, mono);
            kit.pads[0].s950 = true;
            rig.plugin.applyStretch (0, { 150, 1000, true });
            kit.pads[0].playbackMode = Pad::loopMode;
            rig.process ({ { hit (36), 0 }, { hit (37), 0 } });
            kit.pads[0].pitch = 5;
            kit.pads[0].note = 40;
            kit.pads[0].chokedBy = 2;
            kit.pads[0].lfos[1].target = Lfo::pitch;
            kit.pads[1].pitch = 3;
            rig.plugin.initPad (0);
            rig.process();
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 1);
            expect (kit.getSample (0) == nullptr && kit.getSampleToPlay (0) == nullptr && kit.getSample (1) != nullptr);
            expect (kit.getEdit (0) == SampleEdit{} && kit.getStretch (0) == TimeStretch::Settings{});

            BDrumpcProcessor fresh;
            expect (kit.toValueTree().getChild (0).isEquivalentTo (fresh.kit.toValueTree().getChild (0)));
            expectEquals (kit.pads[1].pitch.load(), 3);

            // A new sample keeps the settings of the pad, except the volume in the display.
            kit.pads[1].sampleDb = -20.0f;
            rig.plugin.loadSample (1, breakFile);
            expectEquals (kit.pads[1].pitch.load(), 3);
            expectEquals (kit.pads[1].sampleDb.load(), 0.0f);

            // After Init the plug-in saves the same state as a new one.
            kit.masterDb = -10.0f;
            kit.midiChannel = 3;
            kit.s950OnAllPads = true;
            kit.pads[5].pitch = 7;
            kit.pads[6].chokedBy = 1;
            kit.pads[7].note = 1;
            rig.plugin.selectedPad = 20;
            rig.plugin.init();
            rig.process();
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 0);
            expect (kit.toValueTree().isEquivalentTo (fresh.kit.toValueTree()));
            expectEquals (rig.plugin.selectedPad, 0);
        }

        beginTest ("Presets");
        {
            Rig rig, second;
            rig.plugin.loadSample (0, breakFile);
            rig.plugin.loadSample (40, mono);
            rig.plugin.kit.pads[0].pitch = -3;
            rig.plugin.kit.masterDb = -6.0f;
            edit (rig, [] (auto& e) { e.reverse = true; });

            const auto file = folder.getFile().getChildFile ("New folder/My kit 1.2.bdrumpc");
            expect (rig.plugin.savePreset (file).isEmpty());
            expect (rig.plugin.savePreset (file).isEmpty());
            expectEquals (file.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles), 1);
            second.plugin.loadSample (5, mono);
            expect (second.plugin.loadPreset (file).isEmpty());
            expect (second.plugin.kit.toValueTree().isEquivalentTo (rig.plugin.kit.toValueTree()));
            expect (second.plugin.kit.getSample (5) == nullptr);
            expect (play (second, 20) == play (rig, 20));

            // Any other file leaves the kit as it was.
            const auto before = second.plugin.kit.toValueTree();
            const auto broken = folder.getFile().getChildFile ("Broken.bdrumpc");
            juce::MemoryBlock data;
            file.loadFileAsData (data);
            broken.replaceWithData (data.getData(), 40);
            expect (second.plugin.loadPreset (broken).isNotEmpty());
            expect (second.plugin.loadPreset (mono).isNotEmpty());
            expect (second.plugin.loadPreset (folder.getFile().getChildFile ("Missing.bdrumpc")).isNotEmpty());
            expect (second.plugin.savePreset (mono.getChildFile ("Impossible.bdrumpc")).isNotEmpty());
            expect (second.plugin.kit.toValueTree().isEquivalentTo (before));
        }

        beginTest ("Colors of the display");
        {
            const juce::Colour orange (0xffff8000), navy (0xff102040);
            expect (ColourPalette::parse (" #ff8000\n") == orange && ColourPalette::parse ("FF8000") == orange);

            for (const auto* wrong : { "", "#", "#fff", "#ff80000", "#gg8000", "-f8000" })
                expect (! ColourPalette::parse (wrong).has_value(), wrong);

            BDrumpcProcessor plugin, second;
            std::unique_ptr<juce::AudioProcessorEditor> editor (plugin.createEditor());
            editor->setSize (1280, 1048);
            const auto original = plugin.getDisplayColours();
            const auto press = [&] (juce::Component& parent, const juce::String& text)
            {
                auto* button = findButton (parent, text);
                expect (button != nullptr, text);

                if (button != nullptr)
                    button->onClick();
            };

            press (*editor, "Color");
            auto* colourPanel = findChild<ColourPanel> (*editor);
            expect (colourPanel != nullptr);
            auto& background = *dynamic_cast<ColourPalette*> (colourPanel->getChildComponent (0));
            auto& waveform = *dynamic_cast<ColourPalette*> (colourPanel->getChildComponent (1));

            // A click on a palette changes its own colour only.
            press (background, "#000000");
            expect (plugin.getDisplayColours().background == juce::Colours::black && plugin.getDisplayColours().waveform == original.waveform);
            press (waveform, "#FFC928");
            expect (plugin.getDisplayColours().background == juce::Colours::black && plugin.getDisplayColours().waveform == juce::Colour (0xffffc928));
            expect (findChild<juce::TextEditor> (waveform)->getText() == "#FFC928");

            // A code pasted into the field is used at once, and half a code is not. No messages are dispatched here,
            // because the box closes by itself when the application is not in front, as when the tests run on a server.
            auto& field = *findChild<juce::TextEditor> (background);
            field.setText ("#10204", false);
            field.onTextChange();
            expect (plugin.getDisplayColours().background == juce::Colours::black);
            field.setText ("102040", false);
            field.onTextChange();
            expect (plugin.getDisplayColours().background == navy);
            field.onReturnKey();
            expectEquals (field.getText(), juce::String ("#102040"));

            juce::SystemClipboard::copyTextToClipboard ("#ff8000");
            press (waveform, "Paste");
            expect (plugin.getDisplayColours().waveform == orange);
            press (background, "Copy");
            expectEquals (juce::SystemClipboard::getTextFromClipboard(), juce::String ("#102040"));
            juce::SystemClipboard::copyTextToClipboard ("something else");
            press (background, "Paste");
            expect (plugin.getDisplayColours().background == navy);
            plugin.loadSample (0, breakFile);
            findChild<SampleDisplay> (*editor)->refresh();
            saveScreenshot (*editor, "colors");

            // Other pads show the same colours. The project keeps them, and a preset leaves them as they are.
            const auto chosen = plugin.getDisplayColours();
            plugin.selectedPad = 7;
            expect (plugin.getDisplayColours() == chosen);
            juce::MemoryBlock state;
            plugin.getStateInformation (state);
            second.setStateInformation (state.getData(), (int) state.getSize());
            expect (second.getDisplayColours() == chosen);
            const auto file = folder.getFile().getChildFile ("Colors.bdrumpc");
            expect (BDrumpcProcessor().savePreset (file).isEmpty() && second.loadPreset (file).isEmpty());
            expect (second.getDisplayColours() == chosen);

            // Init, and projects of earlier versions, have the original ones.
            second.init();
            expect (second.getDisplayColours() == original);
            auto old = juce::ValueTree::readFromData (state.getData(), state.getSize());
            old.removeProperty ("displayBackground", nullptr);
            old.removeProperty ("displayWaveform", nullptr);
            juce::MemoryOutputStream stream;
            old.writeToStream (stream);
            plugin.setStateInformation (stream.getData(), (int) stream.getDataSize());
            expect (plugin.getDisplayColours() == original);

            // The box may close before the editor does, or after it.
            wait (400);
            findButton (*editor, "Color")->onClick();
            editor.reset();
            wait (400);
        }

        beginTest ("Mouse on the display");
        {
            BDrumpcProcessor plugin;
            plugin.loadSample (0, breakFile);
            plugin.loadSample (18, mono);
            std::unique_ptr<juce::AudioProcessorEditor> editor (plugin.createEditor());
            editor->setSize (1280, 1048);
            auto& wave = *findChild<WaveView> (*editor);
            const auto total = plugin.kit.getEdit (0).length;
            const auto click = [&] (const char* text)
            {
                auto* button = findButton (*editor, text);
                expect (button != nullptr && button->isEnabled(), text);

                if (button != nullptr)
                    button->onClick();
            };
            const auto x = [total] (double position) { return (float) (20.0 + position / total * 618.0); };

            drag (wave, { x (0), 6.0f }, wave, { x (total / 4), 6.0f });
            expectWithinAbsoluteError (plugin.kit.getEdit (0).start, total / 4, 2);
            drag (wave, { x (total), 60.0f }, wave, { x (total * 3 / 4), 6.0f });
            expectWithinAbsoluteError (plugin.kit.getEdit (0).end, total * 3 / 4, 2);
            expectWithinAbsoluteError (plugin.kit.getEdit (0).bpm, 96.0, 0.2);

            // In reverse the waveform is mirrored, and the start is still on the left.
            click ("Reverse");
            drag (wave, { x (total / 4), 6.0f }, wave, { x (0), 6.0f });
            expectEquals (plugin.kit.getEdit (0).end, total);
            click ("Reverse");
            drag (wave, { x (total / 4), 6.0f }, wave, { x (0), 6.0f });

            // At the same place the loop is taken in the middle and the start at the top.
            click ("Loop");
            drag (wave, { x (0), 65.0f }, wave, { x (total / 2), 65.0f });
            expectWithinAbsoluteError (plugin.kit.getEdit (0).loopStart, total / 2, 2);
            expectEquals (plugin.kit.getEdit (0).start, 0);

            // The ADSR section works only in ADSR mode.
            auto& envelope = *findChild<EnvelopeView> (*editor);
            expect (! envelope.isEnabled());
            click ("Loop");
            expect (envelope.isEnabled());
            click ("Loop");

            click ("Fade in");
            drag (wave, { x (total / 10), 5.0f }, wave, { x (total / 5), 5.0f });
            expectWithinAbsoluteError (plugin.kit.getEdit (0).fadeInLength, total / 5, 3);

            click ("Slice");
            click ("1/4");
            expectEquals (plugin.kit.getEdit (0).getNumSlices(), 8);
            const auto cut = plugin.kit.getEdit (0).cuts[2];
            drag (wave, { x (cut), 125.0f }, wave, { x (cut + 4000), 125.0f });
            expectWithinAbsoluteError (plugin.kit.getEdit (0).cuts[2], cut + 4000, 250);
            click ("Delete");
            expectEquals (plugin.kit.getEdit (0).getNumSlices(), 7);

            // A slice goes to an empty pad at once, and to a full one only after a question.
            const auto padOf = [&] (int index) -> juce::Component&
            {
                auto* view = findChild<MainView> (*editor);
                auto count = 0;

                for (auto* child : view->getChildren())
                    if (dynamic_cast<PadButton*> (child) != nullptr && count++ == index)
                        return *child;

                jassertfalse;
                return *view;
            };
            const juce::Point<float> inWave { x (total / 16), 65.0f }, inPad { 40.0f, 40.0f };
            drag (wave, inWave, padOf (5), inPad);
            expect (plugin.kit.getSample (5) != nullptr && plugin.selectedPad == 0);
            expectEquals (plugin.kit.getSample (5)->name, juce::String ("Break s01"));

            click ("B");
            expectEquals (plugin.selectedPad, 16);
            click ("A");
            plugin.loadSample (5, mono);
            drag (wave, inWave, padOf (5), inPad);
            expectEquals (plugin.kit.getSample (5)->name, juce::String ("Mono"));
            saveScreenshot (*editor, "question");
            click ("Cancel");
            expectEquals (plugin.kit.getSample (5)->name, juce::String ("Mono"));

            // From B01, over the full pad B03.
            click ("Assign to pads");
            expectEquals (plugin.kit.getSample (18)->name, juce::String ("Mono"));
            click ("Replace");
            expectEquals (plugin.kit.getSample (18)->name, juce::String ("Break s03"));
            expect (plugin.kit.getSample (22) != nullptr && plugin.kit.getSample (23) == nullptr);
            expect (plugin.shownBank == 1 && plugin.selectedPad == 0);
            saveScreenshot (*editor, "slices");

            plugin.firstSlicePad = 60;
            click ("Assign to pads");
            click ("Assign");
            expect (plugin.kit.getSample (63) != nullptr);

            // A question waits for the answer, and another pad closes it.
            auto& display = *findChild<SampleDisplay> (*editor);
            auto answers = 0;
            display.ask ("Question?", "Yes", [&answers] { ++answers; });
            click ("Yes");
            display.ask ("Question?", "Yes", [&answers] { ++answers; });
            click ("Cancel");
            display.ask ("Question?", "Yes", [&answers] { ++answers; });
            click ("B");
            click ("A");
            expect (findButton (*editor, "Yes") == nullptr);
            expectEquals (answers, 1);

            // Outside the pads nothing happens.
            drag (wave, inWave, wave, { 300.0f, 65.0f });
            click ("+");
            click ("+");
            plugin.kit.pads[0].sampleDb = -9.0f;
            display.refresh();
            saveScreenshot (*editor, "zoom");
        }
    }

    /** The paths of the two plug-ins come from CMake, through ctest. */
    void testEffects()
    {
        const juce::File effectFile (juce::SystemStats::getEnvironmentVariable ("BDRUMPC_TEST_EFFECT", {}));
        const juce::File ownFile (juce::SystemStats::getEnvironmentVariable ("BDRUMPC_VST3", {}));

        beginTest ("Effects in the slots");
        expect (effectFile.exists() && ownFile.exists(), "Run the tests with ctest");

        const auto mono = makeWav ("Effect mono", { 0.5f }, 480000);
        const auto stereo = makeWav ("Effect stereo", { 0.4f, 0.2f }, 480000);

        expect (EffectRack::findEffects (ownFile).isEmpty());                       // an instrument
        expect (EffectRack::findEffects (folder.getFile()).isEmpty());
        const auto found = EffectRack::findEffects (effectFile);
        expectEquals (found.size(), 1);

        if (found.isEmpty())
            return;

        const auto description = found.getReference (0);
        const auto setLevel = [] (Rig& rig, int slot, float level)
        {
            rig.plugin.effects.getInstance (slot)->getParameters()[0]->setValueNotifyingHost (level);
        };
        const auto run = [] (Rig& rig, int blocks) { for (int i = 0; i < blocks; ++i) rig.process(); };

        // The main output, once it is steady, with the dry sound of a pad that is held.
        {
            Rig rig;
            auto& pad = rig.plugin.kit.pads[0];
            rig.plugin.loadSample (0, mono);
            const auto tail = rig.plugin.getTailLengthSeconds();
            pad.sends[1] = 0.5f;
            rig.process ({ { hit (36), 0 } });
            run (rig, 2);
            near (rig.peak (0, 0), 0.5f);

            expect (rig.plugin.loadEffect (1, description).isEmpty());
            expectEquals (rig.plugin.effects.getName (1), juce::String ("B-DRUMPC Test Effect"));
            expectWithinAbsoluteError (rig.plugin.getTailLengthSeconds(), tail + 7.0, 0.001);
            run (rig, 3);
            near (rig.peak (0, 0), 0.5f + 0.25f);
            near (rig.peak (0, 1), 0.5f + 0.125f);

            // Two effects add up, and the master acts on them.
            expect (rig.plugin.loadEffect (0, description).isEmpty());
            pad.sends[0] = 1.0f;
            setLevel (rig, 0, 0.5f);
            run (rig, 3);
            near (rig.peak (0, 0), 0.5f + 0.25f + 0.25f);
            rig.plugin.kit.masterDb = -6.0f;
            run (rig, 3);
            near (rig.peak (0, 0), Kit::dbToGain (-6.0f));
            rig.plugin.kit.masterDb = 0.0f;

            // The sends follow the volume and the mute.
            pad.volumeDb = -6.0f;
            run (rig, 3);
            near (rig.peak (0, 0), Kit::dbToGain (-6.0f));
            pad.mute = true;
            run (rig, 3);
            near (rig.total(), 0.0f);
            pad.mute = false;
            pad.volumeDb = 0.0f;

            rig.plugin.removeEffect (0);
            rig.plugin.removeEffect (1);
            expect (rig.plugin.effects.getName (1).isEmpty());
            run (rig, 3);
            near (rig.peak (0, 0), 0.5f);
        }

        // A pad on another output: only the effect comes out of 1-2, with the pan unless the output is mono.
        for (const auto output : { 3, 10 })
        {
            Rig rig;
            auto& pad = rig.plugin.kit.pads[0];
            rig.plugin.loadSample (0, stereo);
            expect (rig.plugin.loadEffect (2, description).isEmpty());
            pad.output = output;
            pad.pan = -0.5f;
            pad.sends[2] = 1.0f;
            rig.process ({ { hit (36), 0 } });
            run (rig, 3);
            near (rig.peak (output), output == 3 ? 0.4f : 0.3f);
            near (rig.peak (0, 0), 0.4f);
            near (rig.peak (0, 1), output == 3 ? 0.05f : 0.1f);
        }

        beginTest ("The effects follow the tempo of the DAW");
        {
            struct PlayHead final : public juce::AudioPlayHead
            {
                juce::Optional<PositionInfo> getPosition() const override
                {
                    PositionInfo info;
                    info.setBpm (150.0);
                    info.setTimeInSamples (0);
                    return info;
                }
            } playHead;

            Rig rig;
            rig.plugin.setPlayHead (&playHead);
            expect (rig.plugin.loadEffect (0, description).isEmpty());
            setLevel (rig, 0, 0.0f);
            run (rig, 3);
            near (rig.peak (0, 0), 0.15f);
        }

        beginTest ("The latency of the effects is compensated");
        {
            Rig rig;
            auto& effects = rig.plugin.effects;
            rig.plugin.loadSample (0, makeWav ("Effect click", { 0.25f }, 10));
            rig.plugin.loadSample (1, makeWav ("Effect click 2", { 0.25f }, 10));
            rig.plugin.kit.pads[1].note = 36;
            rig.plugin.kit.pads[1].output = 3;
            rig.plugin.kit.pads[0].sends[0] = 1.0f;
            rig.plugin.kit.pads[0].sends[1] = 1.0f;

            // Where the click comes out of an output, and how high it is. Everything must be in one place.
            const auto expectClick = [&] (int position, float mainLevel)
            {
                std::vector<float> main, other;

                for (int block = 0; block < 6; ++block)
                {
                    if (block == 0)
                        rig.process ({ { hit (36), 100 } });
                    else
                        rig.process();

                    for (int i = 0; i < blockSize; ++i)
                    {
                        main.push_back (rig.plugin.getBusBuffer (rig.buffer, false, 0).getSample (0, i));
                        other.push_back (rig.plugin.getBusBuffer (rig.buffer, false, 3).getSample (0, i));
                    }
                }

                for (int i = 0; i < (int) main.size(); ++i)
                {
                    const auto inside = i >= position && i < position + 10;

                    if (std::abs (main[(size_t) i] - (inside ? mainLevel : 0.0f)) > 0.001f
                        || std::abs (other[(size_t) i] - (inside ? 0.25f : 0.0f)) > 0.001f)
                    {
                        expect (false, "At " + juce::String (i) + ": " + juce::String (main[(size_t) i]) + ", " + juce::String (other[(size_t) i]));
                        return;
                    }
                }

                expect (true);
            };
            const auto setDelay = [&] (int slot, int samples)
            {
                effects.getInstance (slot)->getParameters()[1]->setValueNotifyingHost ((float) samples / 1000.0f);

                for (int i = 0; i < 5; ++i)
                {
                    rig.process();
                    wait (50);
                }
            };

            expectClick (100, 0.25f);
            expect (rig.plugin.loadEffect (0, description).isEmpty());
            expect (rig.plugin.loadEffect (1, description).isEmpty());
            run (rig, 3);
            expectEquals (rig.plugin.getLatencySamples(), 0);
            expectClick (100, 0.75f);

            setDelay (0, 700);
            expectEquals (rig.plugin.getLatencySamples(), 700);
            expectClick (800, 0.75f);
            setDelay (1, 130);
            expectEquals (rig.plugin.getLatencySamples(), 700);
            expectClick (800, 0.75f);

            juce::MemoryBlock state;
            rig.plugin.getStateInformation (state);
            rig.plugin.removeEffect (0);
            expectEquals (rig.plugin.getLatencySamples(), 130);
            expectClick (230, 0.5f);
            rig.plugin.init();
            expectEquals (rig.plugin.getLatencySamples(), 0);

            rig.plugin.setStateInformation (state.getData(), (int) state.getSize());
            run (rig, 3);
            wait (100);
            run (rig, 3);
            expectEquals (rig.plugin.getLatencySamples(), 700);
            expectClick (800, 0.75f);
        }

        beginTest ("Projects and presets keep the effects");
        {
            Rig first, second;
            first.plugin.loadSample (0, mono);
            first.plugin.kit.pads[0].sends[1] = 1.0f;
            expect (first.plugin.loadEffect (1, description).isEmpty());
            setLevel (first, 1, 0.5f);
            run (first, 2);

            juce::MemoryBlock state;
            first.plugin.getStateInformation (state);
            second.plugin.setStateInformation (state.getData(), (int) state.getSize());

            const auto check = [&] (Rig& rig)
            {
                rig.process ({ { hit (36), 0 } });
                run (rig, 3);
                near (rig.peak (0, 0), 0.75f);
            };
            check (second);

            // Another sample rate and block size.
            second.plugin.prepareToPlay (rate, blockSize / 4);
            check (second);

            const auto preset = folder.getFile().getChildFile ("Effects.bdrumpc");
            expect (first.plugin.savePreset (preset).isEmpty());
            second.plugin.init();
            expect (second.plugin.effects.getInstance (1) == nullptr);
            expect (second.plugin.loadPreset (preset).isEmpty());
            check (second);

            // On a thread that is not the message thread the effects come a moment later, and nothing is lost meanwhile.
            Rig third;
            juce::MemoryBlock early;
            std::thread ([&]
            {
                third.plugin.setStateInformation (state.getData(), (int) state.getSize());
                third.plugin.getStateInformation (early);
            }).join();
            const auto restores = third.plugin.getRestoreCount();
            expect (early == state);
            expect (third.plugin.effects.getInstance (1) == nullptr);
            wait (200);
            expect (third.plugin.effects.getInstance (1) != nullptr);
            expectEquals (third.plugin.getRestoreCount(), restores + 1);
            check (third);
        }

        beginTest ("An effect that is not installed is kept in the project");
        {
            auto elsewhere = description;
            elsewhere.fileOrIdentifier = folder.getFile().getChildFile ("Gone.vst3").getFullPathName();
            Rig rig;
            expect (rig.plugin.loadEffect (0, elsewhere).isNotEmpty());
            expect (rig.plugin.effects.getName (0).isEmpty());

            expect (rig.plugin.loadEffect (0, description).isEmpty());
            juce::MemoryBlock state, again;
            rig.plugin.getStateInformation (state);
            auto tree = juce::ValueTree::readFromData (state.getData(), state.getSize());
            auto saved = tree.getChildWithName ("EFFECTS").getChild (0);
            saved.setProperty ("description", elsewhere.createXml()->toString (juce::XmlElement::TextFormat().singleLine()), nullptr);
            state.reset();

            {
                juce::MemoryOutputStream stream (state, false);
                tree.writeToStream (stream);
            }

            rig.plugin.setStateInformation (state.getData(), (int) state.getSize());
            expect (rig.plugin.effects.isMissing (0) && rig.plugin.effects.getInstance (0) == nullptr);
            expectEquals (rig.plugin.effects.getName (0), juce::String ("B-DRUMPC Test Effect"));
            rig.process();
            rig.plugin.getStateInformation (again);
            expect (again == state);

            rig.plugin.removeEffect (0);
            expect (! rig.plugin.effects.isMissing (0));
        }

        beginTest ("Changing the effects while the sound plays");
        {
            Rig rig;
            rig.plugin.loadSample (0, mono);
            rig.plugin.kit.pads[0].sends[0] = 1.0f;
            std::atomic<bool> stop { false };
            std::thread audio ([&]
            {
                while (! stop)
                    rig.process ({ { hit (36), 0 } });
            });

            for (int i = 0; i < 10; ++i)
            {
                expect (rig.plugin.loadEffect (i % 2, description).isEmpty());
                juce::MemoryBlock state;
                rig.plugin.getStateInformation (state);
                rig.plugin.removeEffect ((i + 1) % 2);
            }

            stop = true;
            audio.join();
        }
    }

    static void wait (int milliseconds)     { juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds); }

    /** Sends a click through the window, as the operating system does. */
    static void click (juce::Component& target)
    {
        const auto send = [safe = juce::Component::SafePointer<juce::Component> (&target)] (int buttons)
        {
            if (safe == nullptr || safe->getPeer() == nullptr)
                return;

            auto* peer = safe->getPeer();
            const auto position = peer->globalToLocal (safe->localPointToGlobal (safe->getLocalBounds().toFloat().getCentre()));
            juce::ModifierKeys::currentModifiers = juce::ModifierKeys (buttons);
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, position, juce::ModifierKeys (buttons),
                                    juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis());
        };

        send (0);
        wait (100);
        send (juce::ModifierKeys::leftButtonModifier);
        wait (50);
        send (0);
        wait (400);
    }

    static juce::Component* findMenuItem (const juce::String& text)
    {
        const std::function<juce::Component* (juce::Component&)> search = [&] (juce::Component& parent) -> juce::Component*
        {
            for (auto* child : parent.getChildren())
            {
                if (auto* handler = child->getAccessibilityHandler(); handler != nullptr && handler->getRole() == juce::AccessibilityRole::menuItem
                                                                          && handler->getTitle() == text)
                    return child;

                if (auto* found = search (*child))
                    return found;
            }

            return nullptr;
        };

        auto& desktop = juce::Desktop::getInstance();

        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* found = search (*desktop.getComponent (i)))
                return found;

        return nullptr;
    }

    /** Set BDRUMPC_SCREENSHOT to a PNG path to look at the interface. */
    static void saveScreenshot (juce::Component& editor, const juce::String& name)
    {
        const auto path = juce::SystemStats::getEnvironmentVariable ("BDRUMPC_SCREENSHOT", {});

        if (path.isEmpty())
            return;

        const auto target = juce::File (path).getSiblingFile (juce::File (path).getFileNameWithoutExtension() + "-" + name + ".png");
        target.deleteFile();
        juce::FileOutputStream stream (target);
        juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), stream);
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
            pad.playbackMode = Pad::adsrMode;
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
            rig.plugin.kit.pads[0].playbackMode = Pad::adsrMode;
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

            // The interface follows the LFOs of one pad: these blocks end in the low and in the high half of the square.
            playHead.quarters = 0.125;
            rig.process();
            near (rig.plugin.engine.getWatchedModulation (Lfo::volume), -1.0f);
            playHead.quarters = 100.0;
            rig.process();
            near (rig.plugin.engine.getWatchedModulation (Lfo::volume), 1.0f);
            rig.plugin.engine.watchPad (1);
            rig.process();
            near (rig.plugin.engine.getWatchedModulation (Lfo::volume), 0.0f);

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
                    pad.playbackMode = Pad::adsrMode;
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
                expectEquals ((int) a.size(), 26 + 3 + 4 * 7);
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

            // The volume of the sample adds to the volume of the pad, also while it plays, and is saved.
            rig.plugin.kit.pads[1].volumeDb = -6.0f;
            rig.plugin.kit.pads[1].sampleDb = -6.0f;
            rig.process();
            rig.process();
            near (rig.peak (9), 0.5f * Kit::dbToGain (-12.0f));
            juce::MemoryBlock state;
            rig.plugin.getStateInformation (state);
            BDrumpcProcessor second;
            second.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (second.kit.pads[1].sampleDb.load(), -6.0f);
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

        testDisplay();
        testEffects();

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
            plugin.kit.pads[2].lfos[3].target = Lfo::volume;
            plugin.kit.pads[2].sends[0] = 0.35f;
            plugin.selectedPad = 2;
            std::unique_ptr<juce::AudioProcessorEditor> editor (plugin.createEditor());
            expect (editor != nullptr);
            editor->setSize (1280, 1048);

            // The arcs of the LFOs: the panel reads the engine 60 times a second.
            juce::AudioBuffer<float> audio (plugin.getTotalNumOutputChannels(), blockSize);
            juce::MidiBuffer noMidi;
            plugin.prepareToPlay (rate, blockSize);

            for (int i = 0; i < 12; ++i)
            {
                plugin.processBlock (audio, noMidi);
                juce::Timer::callPendingTimersSynchronously();
                juce::Thread::sleep (20);
            }

            saveScreenshot (*editor, "pad");

            // The window of an effect closes before the effect goes away, and with the editor.
            const auto effects = EffectRack::findEffects (juce::File (juce::SystemStats::getEnvironmentVariable ("BDRUMPC_TEST_EFFECT", {})));

            if (effects.isEmpty())
                return;

            auto* view = dynamic_cast<MainView*> (editor->getChildComponent (0));
            expect (view != nullptr);
            const auto numWindows = [] { return juce::TopLevelWindow::getNumTopLevelWindows(); };
            const auto waitForWindows = [&] (int number)
            {
                for (int i = 0; i < 30 && numWindows() != number; ++i)
                    wait (100);
            };
            expect (plugin.loadEffect (0, effects.getReference (0)).isEmpty());
            expect (plugin.loadEffect (1, effects.getReference (0)).isEmpty());
            view->refresh();
            saveScreenshot (*editor, "effects");
            view->openEffect (0);
            view->openEffect (1);
            expectEquals (numWindows(), 2);
            expect (juce::TopLevelWindow::getTopLevelWindow (0)->getWidth() > 100);
            wait (300);
            plugin.removeEffect (0);
            expectEquals (numWindows(), 1);
            dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (0))->closeButtonPressed();
            waitForWindows (0);
            expectEquals (numWindows(), 0);

            // The whole way with the mouse: a click on the slot opens the effect, also from its menu.
            view->refresh();
            editor->addToDesktop (0);
            editor->setVisible (true);

            // A real click brings the application to the front, and menus close when it is not there.
           #if JUCE_MAC
            juce::Process::setDockIconVisible (true);
           #endif
            juce::Process::makeForegroundProcess();
            wait (1000);
            auto* slotButton = findButton (*editor, "B-DRUMPC Test Effect");
            expect (slotButton != nullptr);

            for (int i = 0; i < 3; ++i)
            {
                // The second time the window is already open; before the third it is closed.
                if (i == 2)
                {
                    dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (0))->closeButtonPressed();
                    waitForWindows (0);
                    expectEquals (numWindows(), 0);
                }

                click (*slotButton);
                waitForWindows (1);
                expectEquals (numWindows(), 1);
            }

            // A window that something else has hidden comes back.
            juce::TopLevelWindow::getTopLevelWindow (0)->setVisible (false);
            click (*slotButton);
            expect (numWindows() == 1 && juce::TopLevelWindow::getTopLevelWindow (0)->isShowing());

            // The preset menu works in the DAW, so it shows whether menus can open where the tests run.
            click (*findButton (*editor, "Preset"));
            expect (findMenuItem ("Init") != nullptr,
                    "No menu opens here. In front: " + juce::String ((int) juce::Process::isForegroundProcess()));
            juce::PopupMenu::dismissAllActiveMenus();
            wait (200);

            auto* menuButton = findButton (*editor, "...");
            expect (menuButton != nullptr);
            click (*menuButton);
            auto* item = findMenuItem ("Remove");
            expect (item != nullptr);

            if (item != nullptr)
                click (*item);

            waitForWindows (0);
            expectEquals (numWindows(), 0);
            expect (plugin.effects.getInstance (1) == nullptr);
            expect (plugin.loadEffect (1, effects.getReference (0)).isEmpty());
            view->openEffect (1);

            editor.reset();
            expectEquals (numWindows(), 0);
            expect (plugin.effects.getInstance (1) != nullptr);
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

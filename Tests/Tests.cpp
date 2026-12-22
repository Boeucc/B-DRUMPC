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

    /** A constant level makes every gain easy to check. */
    juce::File makeWav (const juce::String& fileName, std::initializer_list<float> levels, int length, double sampleRate = rate)
    {
        const auto file = folder.getFile().getChildFile (fileName + ".wav");
        juce::AudioBuffer<float> audio ((int) levels.size(), length);
        int channel = 0;

        for (auto level : levels)
            juce::FloatVectorOperations::fill (audio.getWritePointer (channel++), level, length);

        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                          .withSampleRate (sampleRate)
                                                                          .withNumChannels ((int) levels.size())
                                                                          .withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, length);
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

        beginTest ("The sample plays to its end after the note is released, then the voice is freed");
        {
            Rig rig;
            rig.plugin.loadSample (0, makeWav ("Short", { 0.5f }, 1000));
            rig.process ({ { hit (36), 0 }, { juce::MidiMessage::noteOff (10, 36), 10 } });
            rig.process();
            near (rig.buffer.getSample (0, 1000 - blockSize - 1), 0.5f);
            near (rig.buffer.getSample (0, 1000 - blockSize), 0.0f);
            expectEquals (rig.plugin.engine.getNumPlayingVoices(), 0);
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
                    rig.process ({ { juce::MidiMessage::noteOff (10, 36), 0 } });
                    near (rig.peak (0), 0.5f);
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

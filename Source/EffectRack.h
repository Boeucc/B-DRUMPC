#pragma once

#include "Kit.h"

#include <juce_audio_processors/juce_audio_processors.h>

/** The 3 slots, shared by the whole kit, that each host an external VST3 effect.
    Unless noted, call everything on the message thread. */
class EffectRack final : private juce::AudioProcessorListener,
                         private juce::AsyncUpdater
{
public:
    static constexpr int numSlots = Pad::numSends;

    EffectRack() = default;
    ~EffectRack() override;

    /** The VST3 files installed in the standard folders. They are not opened. */
    static juce::Array<juce::File> findInstalled();

    /** The effects inside a VST3 file. Instruments are left out. */
    static juce::Array<juce::PluginDescription> findEffects (const juce::File& file);

    /** Returns an error message for the user, or an empty string. After an error the slot stays as it was. */
    juce::String load (int slot, const juce::PluginDescription& description);

    void remove (int slot);
    void removeAll();

    /** The name of the effect, or an empty string if the slot is free. */
    juce::String getName (int slot) const;

    /** True if the saved effect could not be loaded. It is kept and saved again. */
    bool isMissing (int slot) const;

    /** Null if the slot is free or its effect is missing. */
    juce::AudioPluginInstance* getInstance (int slot) const     { return slots[(size_t) slot].instance.get(); }

    /** Called just before the effect in a slot goes away, to close its window. */
    std::function<void (int slot)> onSlotChanging;

    /** Called when effects that were restored from another thread are ready. */
    std::function<void()> onRestored;

    /** True once after the user has changed something in an effect. */
    bool hasChanged()                   { return changed.exchange (false); }

    // These can be called on any thread.
    juce::ValueTree toValueTree() const;
    void fromValueTree (const juce::ValueTree& state);

    void prepare (double sampleRate, int maximumBlockSize);
    double getTailSeconds() const;

    /** The latency of the slowest effect, in samples. Everything else is delayed to stay in time with it. */
    int getLatency() const              { return latency; }

    /** Called on the message thread, or from prepare, when the latency has changed. */
    std::function<void()> onLatencyChanged;

    /** Gives the audio thread access to the sends for one block. The sends are silent at first. */
    class Block
    {
    public:
        Block (EffectRack& rack, int numSamples);
        ~Block();

        /** The place where the pads add their signal, or null if the slot has no effect. Channel: 0 or 1. */
        float* getSend (int slot, int channel) const    { return sends[(size_t) slot][(size_t) channel]; }

        /** Runs the effects and adds what comes out to the left and right channels, which belong to the output.
            Delays every channel of the output, and the faster effects, by what the slowest effect needs. */
        void process (juce::AudioBuffer<float>& output, float* left, float* right, juce::AudioPlayHead* playHead);

    private:
        EffectRack& rack;
        const int numSamples;
        const bool locked;
        std::array<std::array<float*, 2>, numSlots> sends {};
    };

private:
    struct Slot
    {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        juce::PluginDescription description;
        bool missing = false;
        juce::MemoryBlock savedState;           // of a missing effect
        int numInputs = 0, numOutputs = 0;      // channels of the main buses, 1 or 2
    };

    struct Delay
    {
        juce::AudioBuffer<float> memory;
        int length = 0, position = 0;

        /** Keeps the sound that is inside if nothing changes. */
        void setSize (int numChannels, int newLength);
        void process (float* const* channels, int numChannels, int numSamples);
    };

    juce::String create (Slot& slot, const juce::PluginDescription& description) const;
    void prepareSlot (Slot& slot) const;
    void replace (int index, Slot newSlot);
    void reserveBuffers();
    bool updateLatency();
    void restore (const juce::ValueTree& state);

    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override      { changed = true; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override;
    void handleAsyncUpdate() override;

    std::array<Slot, numSlots> slots;
    double rate = 44100.0;
    int blockSize = 512;

    // Audio buffers, used only while processLock is held.
    std::array<juce::AudioBuffer<float>, numSlots> sendBuffers;
    juce::AudioBuffer<float> workBuffer;
    std::array<Delay, numSlots> returnDelays;
    Delay dryDelay;
    juce::MidiBuffer noMidi;

    juce::CriticalSection processLock;          // the audio thread only tries to take it
    juce::CriticalSection storageLock;          // between the threads that change, save and restore the slots
    juce::ValueTree pending;                    // to be restored on the message thread
    std::atomic<int> numLoaded { 0 };
    mutable std::atomic<double> lastTail { 0.0 };
    std::atomic<int> latency { 0 };
    std::atomic<bool> latencyIsOld { false };
    std::atomic<bool> changed { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectRack)
};

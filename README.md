# B-DRUMPC

Drum sampler in the style of the Akai MPC, as a VST3 plug-in for Intel Macs (macOS 13.5 or later).

## What works now (steps 1 to 3 of 5)

- 16 pads in 4 banks: 64 sounds, mono or stereo, that can all play at once
- Hitting a pad that is still playing starts its sample again from the beginning
- Pads play from the mouse and from MIDI, on one channel (10 at first), with an editable note for each pad
- Volume, pan, mute, solo, output and "Choked by" for each pad
- 8 stereo and 16 mono outputs; the master volume acts on Stereo 1-2 only
- The kit is saved inside the DAW project, samples and effects included
- Presets with the whole kit, samples and effects included, and Init, which brings the plug-in back to its initial state
- A pad can be initialized, or get a new sample and keep its settings
- Pitch and fine pitch; low-pass, high-pass or band-pass filter with cutoff and resonance; ADSR
- 4 playback modes for each pad: ADSR (the release starts when the note ends), Touch (stops when the note ends), Loop (repeats while the note is held, then stops), One Shot (always plays to the end), which is the initial one; the ADSR section works only in ADSR mode
- 4 LFOs for each pad, in sync with the DAW or free, each assigned to one command; around the knob an arc shows how far they move it, and the knob turns with them in real time
- Velocity curve, on the volume and optionally on the filter; Drummer Touch
- S950 mode, on single pads or on all of them, with time stretch
- 3 slots that host external VST3 effects, with 3 sends for each pad; the effects come out of the main output; their latency is compensated
- Display of the sample: waveform with zoom, start and end, loop (forward, or alternating in S950 mode), reverse, normalize, fade in and out, and a volume for the sample alone, separate from the volume of the pad
- Colors of the display, background and waveform, each from its own palette or as a hex code to copy and paste; saved in the DAW project
- BPM of a trimmed loop, slices on the hits or on a grid from 1/4 to 1/32, cuts that can be moved and deleted, slices copied to other pads

## Build

GitHub Actions builds and checks the plug-in on every push. The result is the `B-DRUMPC-<version>-mac-intel` artifact, with the plug-in and `Aggiornamenti.txt`, the list of changes in Italian.

To build it on a Mac:

```sh
cmake -S . -B build -G Xcode
cmake --build build --config Release
ctest --test-dir build -C Release
```

## Source

- `Source/Kit`: pads, settings, samples, saving and restoring
- `Source/DrumEngine`: voices, modulation, mixing and outputs
- `Source/Dsp`: filters, envelope, velocity curve, LFO shapes and the S950 converter
- `Source/EffectRack`: the effect slots: loading, saving and running the external effects
- `Source/SampleEdit`: start, end, loop, fades and cuts of a sample, and how a voice reads it
- `Source/SampleAnalysis`: finds the hits and the tempo
- `Source/TimeStretch`: the cyclic time stretch of the S950 mode
- `Source/PluginProcessor`: the plug-in as the DAW sees it
- `Source/PluginEditor`, `Source/SampleDisplay`, `Source/PadPanel`, `Source/Widgets`: the interface
- `Tests`: automatic tests

The plug-in uses [JUCE](https://github.com/juce-framework/JUCE), which has its own licence terms.

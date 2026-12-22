# B-DRUMPC

Drum sampler in the style of the Akai MPC, as a VST3 plug-in for Intel Macs (macOS 13.5 or later).

## What works now (steps 1 and 2 of 5)

- 16 pads in 4 banks: 64 sounds, mono or stereo, that can all play at once
- Hitting a pad that is still playing starts its sample again from the beginning
- Pads play from the mouse and from MIDI, on one channel (10 at first), with an editable note for each pad
- Volume, pan, mute, solo, output and "Choked by" for each pad
- 8 stereo and 16 mono outputs; the master volume acts on Stereo 1-2 only
- The kit is saved inside the DAW project, samples included
- Pitch and fine pitch; low-pass, high-pass or band-pass filter with cutoff and resonance; ADSR that follows the note
- 4 LFOs for each pad, in sync with the DAW or free, each assigned to one command
- Velocity curve, on the volume and optionally on the filter; Drummer Touch
- S950 mode, on single pads or on all of them, with time stretch

## Build

GitHub Actions builds and checks the plug-in on every push. The result is the `B-DRUMPC-mac-intel` artifact.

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
- `Source/TimeStretch`: the cyclic time stretch of the S950 mode
- `Source/PluginProcessor`: the plug-in as the DAW sees it
- `Source/PluginEditor`, `Source/PadPanel`, `Source/Widgets`: the interface
- `Tests`: automatic tests

The plug-in uses [JUCE](https://github.com/juce-framework/JUCE), which has its own licence terms.

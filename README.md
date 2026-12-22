# B-DRUMPC

Drum sampler in the style of the Akai MPC, as a VST3 plug-in for Intel Macs (macOS 13.5 or later).

## What works now (step 1 of 5)

- 16 pads in 4 banks: 64 sounds, mono or stereo, that can all play at once
- Hitting a pad that is still playing starts its sample again from the beginning
- Pads play from the mouse and from MIDI, on one channel (10 at first), with an editable note for each pad
- Volume, pan, mute, solo, output and "Choked by" for each pad
- 8 stereo and 16 mono outputs; the master volume acts on Stereo 1-2 only
- The kit is saved inside the DAW project, samples included

A sample always plays to its end: the ADSR that follows the note comes with step 2.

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
- `Source/DrumEngine`: voices, mixing and outputs
- `Source/PluginProcessor`: the plug-in as the DAW sees it
- `Source/PluginEditor`, `Source/Widgets`: the interface
- `Tests`: automatic tests

The plug-in uses [JUCE](https://github.com/juce-framework/JUCE), which has its own licence terms.

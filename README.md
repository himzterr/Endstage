# Endstage

A lightweight, one-screen mastering plugin (VST3 and Audio Unit) for Ableton Live and other DAWs.

The aim: put it on your master, press Analyse, adjust a few big knobs, and export a streaming-ready track, without the CPU load and latency of a large mastering suite.

> **Status: early development.** Endstage currently works as a loudness maximiser and meter. EQ, compression, warmth, width and Analyse are planned, not finished.

## Roadmap

- [x] **1. Skeleton:** plugin project, saved settings, automation, tests
- [x] **2. Loudness:** true-peak limiter, soft clipper, LUFS and true-peak meters
- [ ] **3. Tone:** EQ, glue compressor, tape and tube warmth, stereo width
- [ ] **4. Workflow:** Analyse, streaming targets, genre templates, final interface
- [ ] **5. Proof:** validation, DAW testing and comparisons with other mastering plugins

## What works now

- **Input** and **Loudness** gain
- **Soft Clip:** rounds off short peaks before the limiter, 4x oversampled
- **Limiter:** stereo-linked, look-ahead, true-peak, with automatic release
- **Ceiling:** the highest true peak allowed out
- **Meters:** integrated, short-term and momentary LUFS (ITU-R BS.1770), maximum true peak, and limiting

## Efficiency

The goal is under 2% of one Apple M1 Pro core at 48 kHz, and under 10 ms of latency. Measured so far on an M1 Pro, sound engine only: about 0.6% and 3.5 ms. Run `build/endstage_benchmark` to measure your own machine.

## Build (macOS)

You need Xcode, CMake 3.25 or later, and Ninja. JUCE 9 is downloaded automatically.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

The build copies the plugins to `~/Library/Audio/Plug-Ins`. Add `-DENDSTAGE_INSTALL_AFTER_BUILD=OFF` to the first command to prevent that.

In Live, turn on **Settings > Plug-Ins > Use VST3 Plug-In System Folders**, then rescan.

## Layout

- `dsp/`: the sound engine, plain C++ with no JUCE dependency
- `plugin/`: the JUCE plugin and its interface
- `tests/`: automated tests
- `tools/`: CPU benchmark and an offline renderer

## Licence

[GNU AGPLv3](LICENSE). Endstage uses [JUCE](https://juce.com), which is available under the AGPLv3 or a commercial licence.

VST is a registered trademark of Steinberg Media Technologies GmbH.

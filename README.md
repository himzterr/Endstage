# Endstage

A lightweight, one-screen mastering plugin (VST3 and Audio Unit) for Ableton Live and other DAWs.

The aim: put it on your master, press Analyse, adjust a few big knobs, and export a streaming-ready track, without the CPU load and latency of a large mastering suite.

![The Endstage window](docs/endstage.png)

> **Status: early development.** Everything planned for version 1 is built, but it has not yet been proven in real sessions. The genre templates are starting points that still need tuning by ear.

## Roadmap

- [x] **1. Skeleton:** plugin project, saved settings, automation, tests
- [x] **2. Loudness:** true-peak limiter, soft clipper, LUFS and true-peak meters
- [x] **3. Tone:** EQ, glue compressor, tape and tube warmth, stereo width
- [x] **4. Workflow:** Analyse, streaming targets, genre templates, final interface
- [ ] **5. Proof:** validation, DAW testing and comparisons with other mastering plugins

## How to use it

1. Put Endstage last on your master.
2. Choose a **genre** and a **target** (Streaming, Apple Music, Loud or Custom).
3. Press **Analyse** and play the loudest part for 10 seconds. Endstage sets a gentle EQ (3 dB at most) and the loudness.
4. Adjust anything you like, or press **Undo**.
5. Turn on **Match volume** and use **Bypass** to compare fairly. Exports ignore Match volume.
6. Play the whole song to read its final loudness.

Analyse is plain measurement, not AI, and nothing leaves your computer. The tonal targets start from published measurements of number-one singles ([Pestana et al., 2013](https://joshreiss.github.io/documents/2013/Pestana%20Ma%20Reiss%20-%20AES135.pdf)).

## The sections

In the order the audio passes through:

- **Input** gain
- **EQ:** Low Cut, Tone (dark to bright), Low, Mid with adjustable frequency, and High
- **Glue:** gentle stereo compressor that mostly ignores deep bass, with a Mix control
- **Warmth:** Tape (third harmonic, fuller lows, softer highs) or Tube (mostly second harmonic, slightly brighter)
- **Width:** stereo width, plus Mono Bass to keep the lows centred
- **Loudness:** gain into the clipper and limiter
- **Soft Clip:** rounds off short peaks before the limiter, 4x oversampled
- **Limiter:** stereo-linked, look-ahead, true-peak, with automatic release
- **Ceiling:** the highest true peak allowed out
- **Meters:** integrated, short-term and momentary LUFS (ITU-R BS.1770), maximum true peak, and how much Glue and the limiter are reducing
- **Landscape:** the front ridge is your master's spectrum, and the dotted line is the typical tone of the chosen genre. The ridges behind it are the sound two, four, six and eight seconds ago. Drag the three points on the ridge to change Low, Mid and High.
- **Sun:** the integrated loudness. It sits on the line marked Target when the two match, above it when louder and below it when quieter.
- **Presets:** saved in `~/Library/Application Support/Endstage/Presets`

EQ, Glue, Warmth and Width each have an on/off switch. At neutral settings, audio below the ceiling passes through bit for bit.

## Efficiency

The goal is under 2% of one Apple M1 Pro core at 48 kHz, and under 10 ms of latency. Measured so far on an M1 Pro, sound engine only, with everything on: about 1.1% and 4.1 ms. The open window costs extra while music plays, and nothing once closed; the current landscape design has not been measured on that machine yet. Run `build/endstage_benchmark` to measure your own machine.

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

[GNU AGPLv3](LICENSE). Endstage uses [JUCE](https://juce.com), which is available under the AGPLv3 or a commercial licence. The interface is set in [Instrument Sans](https://github.com/Instrument/instrument-sans), under the [SIL Open Font License](plugin/fonts/OFL.txt).

VST is a registered trademark of Steinberg Media Technologies GmbH.

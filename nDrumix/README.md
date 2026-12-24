# nDrumix

32-pad multi-output drum sampler instrument from the **nBundle Audio** suite (VST3 / AU / CLAP). All 32 pads are visible at once with built-in synthesized factory drums, drag-and-drop audio import, per-pad AHDSR amplitude envelopes, choke groups, sample browser with live audition, and 32 stereo output buses.

![nDrumix](docs/Plugin.png)

## Features

- **32 Visible Pads (`MIDI 36–67` / `C1–G3`)**:
  - Ships with 32 synthesized factory drum sounds ready out of the box.
  - 4-voice polyphony per pad (up to 128 simultaneous voices) with velocity sensitivity.
  - **4-point Hermite cubic interpolation**, gentle pitch-up anti-aliasing LPF, sample-rate-scaled click-free voice & choke fades, and smoothed per-pad Gain & Pan.
  - **Lock-free atomic kit & preview swapping**: loading or replacing samples never locks the audio thread, silences output, or drops MIDI hits.
- **Per-Pad Controls**:
  - **Gain** (`-60` to `+12 dB`), **Pan** (`-100%` to `+100%`), **Tune** (`-24` to `+24 st`), **Tail** (`0%` to `100%`), **Start / End** waveform trim handles, **Reverse**, **Mute**, **Solo**, **Choke Groups** (`Off`, `Group 1–8`), and **Output** (`Out 01–32`).
  - Right-click any knob for direct numeric entry; double-click to reset to default.
- **Per-Pad AHDSR Amplitude Envelope (`Amp Env` & `Gate`)**:
  - Interactive square-root time-axis curve editor with draggable **A**, **H**, **D / S**, and **R** nodes (`0–5000 ms`, Sustain `0–100%`) plus live playhead indicator.
  - **One Shot** mode plays through the sample regardless of note-off; **Gate** mode triggers Release immediately on MIDI note-off or pad mouse release.
- **Integrated Sample Browser**:
  - Click **Folder...** to browse local folders of `.wav`, `.aif`, `.aiff`, and `.flac` files (mono or stereo, `8–192 kHz`, up to `12 s`).
  - Click any file to preview through **Out 1** with waveform display and persistent **Vol** control (preview is automatically muted during offline DAW bounce and never pollutes kit state).
  - Double-click, press **Enter**, or drag any file onto any pad to load it; navigate up via the `..` row.
- **32 Stereo Multi-Output Routing**:
  - All pads default to **Out 1**; click **Split 1-32** to route Pad `01–32` to `Out 01–32` (any inactive DAW bus automatically falls back to **Out 1**).
- **Portable Kits (`.ndkit`) & Flagship UI**:
  - **Save kit** / **Open kit** embeds imported sample audio into portable `.ndkit` files (backward-compatible with `NDK1` and `NDK2` kit states).
  - Flagship **Obsidian & Champagne Gold** `nbundle::LookAndFeel`, live stereo **Output Peak Meter** (with peak hold and click-to-reset clip indicator), tooltips, and persistent **UI Scaling (`75% / 85% / 100% / 115%`)** for comfortable use on 13" laptops.

## Building & Testing

```bash
cmake -S nDrumix -B nDrumix/build -DCMAKE_BUILD_TYPE=Release
cmake --build nDrumix/build -j4
./nDrumix/build/nDrumixAnalysis_artefacts/Release/nDrumixAnalysis
```

Pass `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/juce-src` for offline builds. Built plug-ins are written to `nDrumix/build/nDrumix_artefacts/Release/`.

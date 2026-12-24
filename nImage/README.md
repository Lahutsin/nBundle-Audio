# nImage — 3-Band Mastering Stereo Imager

Flagship 3-band phase-coherent mastering stereo imager, correlation guard, and mono-compatibility workbench from the **nBundle Audio** suite (`VST3` / `AU` / optional `CLAP`).

![nImage UI](./docs/Plugin.png)

## Overview

**nImage** splits stereo audio across a phase-coherent 3-band Linkwitz-Riley 4th-order crossover (`TptSvf64`) so you can anchor sub-bass cleanly in mono, tighten transient focus per band, add comb-free stereo dimension to mono sources, and protect phase correlation automatically — all with zero reported latency and flat magnitude summation (`maxErrDb = 0.0237 dB`).

## Key Features

- **Phase-Coherent 3-Band LR4 Crossover (`TptSvf64`)**:
  - Continuously sweepable `Xover Low` (`60–500 Hz`) and `Xover High` (`1.0–8.0 kHz`) crossovers with flat unity sum (`maxErrDb = 0.0237 dB`) and draggable crossover handles directly inside the OLED display.
  - Independent per-band **Width** (`0–200%`), **Balance** (`-100% .. +100%`), and click-free **SOLO** (`LOW`, `MID`, `HIGH`).
- **Mono Maker (`20–250 Hz`)**:
  - Click-free `TptSvf64` LR4 low-frequency side collapse (`> 25 dB` sub-band side suppression) to lock kick and sub-bass cleanly to the center without shifting upper-band tonality.
- **Dual-Mode `Stereoize` (`Classic` / `Clean AP`)**:
  - **`CLASSIC`**: Micro-Haas + all-pass pseudo-stereo synthesizer for wide dimension on mono synths, guitars, and vocals while keeping the Mid channel transparent (`midErrDb < 0.05 dB`).
  - **`CLEAN`**: Comb-free 4-stage `TptSvf64` all-pass decorrelation network that widens mono sources with zero Haas comb-filtering when summed back to mono.
- **Per-Band `Dynamic Width` (Transient-Safe Narrowing)**:
  - Independent fast/slow envelope detectors on each band narrow stereo width specifically during sharp transients and open back up on sustain — keeping kick and snare attacks centered without collapsing high-band pads or cymbals.
- **Exact Quadratic `E[MS]` `Correlation Guard`**:
  - Selectable phase-safety floor (`OFF`, `0.0`, `+0.2`, `+0.4`) per band using an exact closed-form quadratic `E[MS]` solver with hysteresis to rein in excessive out-of-phase Side energy smoothly and prevent mono-collapse surprises.
- **K-Weighted RMS `Auto-Gain` & Pro Monitoring**:
  - Real-time K-weighted RMS loudness matching keeps perceived level consistent even at `200%` width (`< 0.35 dB` error).
  - Six click-free audition modes (**`STEREO`**, **`MONO`**, **`SIDE`**, **`LEFT`**, **`RIGHT`**, **`SWAP`**) plus dedicated **`MONO CHECK`** and `Output` trim (`±12 dB`).
- **14 Factory Presets**: Organized across `Mastering`, `Mix Bus & Vocals`, `Mono-to-Stereo`, and `Electronic & Club`.

## DSP Architecture & Real-Time Safety

- **Zero Audio-Thread Locks or Allocations**: All crossover stages, smoothers, ring buffers, and atomic telemetry snapshots are pre-allocated in `prepare()`.
- **First-Block Smoother Snap**: Parameter smoothers snap cleanly on the first block after `prepare()` / `reset()`, eliminating artificial startup fade-in on offline bounces and DAW renders.
- **Buffer-Size-Independent History**: Per-band stereo width history advances on a fixed `15 ms` sample-time stride regardless of DAW block size.
- **Output Safety & Formats**: Protected by `nbundle::dsp::OutputSafetyGuard` against non-finite values; optional CLAP build is guarded in `CMakeLists.txt` when `Common/clap-juce-extensions` is present.

## UI & Workflow (Flagship v2)

- Tactile **Obsidian & Champagne Gold** `nbundle::LookAndFeel` with `TooltipWindow` hover hints and persistent UI scaling (`75% / 100% / 125% / 150%`).
- **`ImageOledDisplay`**: Real-time Lissajous Goniometer, interactive crossover strip, per-band correlation & width history traces, and active Correlation Guard reduction indicators.
- IEC **`MeterBridge` v2**, A/B compare, `UndoManager` (safe teardown lifecycle order), `SafePointer`-guarded async UI callbacks, and in-overlay **`PresetBrowser`** with inline user preset rename.

## Build & Verify

```bash
cmake -S nImage -B nImage/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build nImage/build --config Release -j 6

# Run 12-gate offline DSP verification & CPU benchmark
./nImage/build/nImageAnalysis_artefacts/Release/nImageAnalysis

# Regenerate 2x Retina UI screenshot
./nImage/build/nImageAnalysis_artefacts/Release/nImageAnalysis --screenshot nImage/docs/Plugin.png

# macOS Audio Unit validation
auval -v aufx nIm1 NBUD
```

### Latest Verified Results (`nImageAnalysis`)

- **All 12 / 12 DSP gates PASS**:
  - `LR4 Flat Sum`: `maxErrDb = 0.0237 dB` (`< 0.05 dB`)
  - `Mono Maker`, `Stereoize` (`Classic` & `Clean AP`), `Per-Band Width`, `Mono Check`, `Dynamic Width`, `Per-Band DynWidth Independence`, `Monitor Audition Modes`, `Correlation Guard (+0.2)`, `K-Weighted RMS Auto-Gain`, and `CPU Headroom`
  - **Measured CPU (`10 s @ 48 kHz`)**: `0.39%`

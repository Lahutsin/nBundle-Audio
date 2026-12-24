# nAlign — Sub-Sample Time & Phase Aligner

Precision sub-sample time delay, polarity, continuous all-pass phase rotation, and off-thread FFT cross-correlation auto-aligner from the **nBundle Audio** suite (`VST3` / `AU` / optional `CLAP`).

![nAlign UI](./docs/Plugin.png)

## Overview

**nAlign** aligns stereo microphone pairs (`STEREO L/R`) or multi-mic tracks via external sidechain (`EXT SIDECHAIN`) with sub-sample precision, continuous notch-free all-pass phase rotation, low-band phase alignment, and one-click `AUTO ALIGN` / `AUTO PHASE` / `AUTO TRACK` — supporting both zero-latency workflows and negative-delay time advance via host PDC.

## Key Features

- **Dual Routing Modes & Bus Safety**:
  - **`STEREO L/R`**: Uses Left as reference and aligns Right in time, polarity, and phase.
  - **`EXT SIDECHAIN`**: Aligns the main track against an external sidechain reference bus (supports Mono, Stereo, and **Mono-in -> Stereo-out** bus layouts cleanly).
- **`ZERO LAT` & `PDC ±20ms` Negative-Delay Advance**:
  - **`ZERO LAT`**: 0 samples of reported latency for tracking and live monitoring.
  - **`PDC ±20ms`**: Reports a fixed `20 ms` host PDC (`960 smp @ 48 kHz`) so late tracks can be **advanced ahead in time** down to `-20.00 ms` with sample-accurate Catmull-Rom cubic fractional delay (`±20.00 ms` coarse + `±50.00 samples` fine).
- **Off-Thread SR-Scaled FFT `GCC-PHAT` & `BROADBAND` Detector**:
  - Runs on a dedicated background `nAlignAnalysisWorker` thread with sample-rate-scaled FFT windows up to **192 kHz**, zero audio-thread blocking, and `Focus HPF` (`20–500 Hz`) / `Focus LPF` (`200–20 kHz`) band-limiting.
  - 1-click **`AUTO ALIGN`** applies detected delay and `180°` polarity instantly; **`AUTO TRACK`** continuously slews delay for moving mics or drifting sources.
- **Notch-Free Continuous `TptSvf64` All-Pass Phase & `AUTO PHASE`**:
  - Continuous `Phase Rotation` (`0°–360°`, center `40–2000 Hz`) built on `TptSvf64` all-pass stages with unity magnitude and zero sweep notches (`cancel = 0.0000`).
  - Independent **`Low Phase`** (`-180°..+180°` below `60–400 Hz` LR crossover) for locking sub-bass/kick phase without disturbing upper harmonics.
  - Mutex-protected 1-click **`AUTO PHASE`** sweeps `(invert, phaseDeg)` on the captured reference/target buffer to maximize post-alignment correlation.
- **Click-Free Control & Monitoring**:
  - Smoothed `Polarity 180°` and `Power` bypass, `Mix` (`0–100%`), `Trim` (`±12 dB`), and 4 audition modes: **`TARGET`**, **`SUM (R+T)`**, **`REF`**, and **`DIFF`**.
- **12 Factory Presets**: Organized across `Utility`, `Drums`, `Bass`, `Stereo`, `Guitars`, `Ambience`, `Low End`, and `Vocals`.

## DSP Architecture & Real-Time Safety

- **Zero Audio-Thread Locks or Allocations**: Catmull-Rom delay lines, `TptSvf64` all-pass filters, and capture FIFOs are pre-allocated; cross-correlation FFTs run off-thread on `nAlignAnalysisWorker`.
- **Safe Parameter Handoff**: `AUTO TRACK` updates transfer lock-free to the message thread; `AUTO PHASE` reads captured analysis buffers under a dedicated mutex without touching the audio thread.
- **Output Safety & Formats**: Protected by `nbundle::dsp::OutputSafetyGuard` and `AsyncLatencyReporter`; optional CLAP build is guarded in `CMakeLists.txt` when `Common/clap-juce-extensions` is present.

## UI & Workflow (Flagship v2)

- Tactile **Obsidian & Champagne Gold** `nbundle::LookAndFeel` with `TooltipWindow` hover hints and persistent UI scaling (`75% / 100% / 125% / 150%`).
- **`AlignOledDisplay`**: Displays the `-20..+20 ms` cross-correlation curve, Before/After correlation meters, Lissajous phase scope, and aligned Ref vs Target transient waveform overlay.
- IEC **`MeterBridge` v2**, A/B compare, `UndoManager` (safe teardown lifecycle order), `SafePointer`-guarded async UI callbacks, and in-overlay **`PresetBrowser`** with inline user preset rename.

## Build & Verify

```bash
cmake -S nAlign -B nAlign/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build nAlign/build --config Release -j 6

# Run 9-gate offline DSP verification & CPU benchmark
./nAlign/build/nAlignAnalysis_artefacts/Release/nAlignAnalysis

# Regenerate 2x Retina UI screenshot
./nAlign/build/nAlignAnalysis_artefacts/Release/nAlignAnalysis --screenshot nAlign/docs/Plugin.png

# macOS Audio Unit validation
auval -v aufx nAl1 NBUD
```

### Latest Verified Results (`nAlignAnalysis`)

- **All 9 / 9 DSP gates PASS**:
  - `Sub-Sample Delay (252.5 smpl)`, `Polarity Invert`, `All-Pass 180° @ 250 Hz` (`cancel = 0.0000`), `Cross-Correlation 5.0 ms Detector`, `CPU Headroom`, `Multi-Band Low Phase`, `AUTO TRACK Slew`, `PDC ±20ms Negative Delay`, and `AUTO PHASE + DIFF Monitor`
  - **Measured CPU (`48 kHz`)**: `0.11%`

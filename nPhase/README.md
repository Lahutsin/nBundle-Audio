# nPhase — Plugin Rack & Transparent Phase Linearizer

![nPhase Plugin Rack & Phase Linearizer](docs/Plugin.png)

**nPhase** is a multi-plugin AU / VST3 effect rack and transparent unity-magnitude phase linearizer from **nBundle Audio** (`VST3` / `AU` / optional `CLAP`). Load any serial chain of third-party effects inside `nPhase`, measure the exact phase distortion introduced by the entire chain, and transparently realign its phase without altering EQ tonal balance or introducing audible pre-ringing.

## Features

- **Unlimited Serial AU & VST3 Plugin Rack**:
  - Hosts any combination of third-party Audio Unit (AUv2 / AUv3) and VST3 audio effects in series via `aliveFlag`-guarded non-blocking async instantiation (`addPluginAsync`).
  - Per-slot **`ON / OFF`** LED bypass toggles (with automatic filter/delay tail reset on re-enable and automatic recalibration), **`BYP ALL / ALL ON`**, slot reorder (`^ / v`), delete (`X`), and latency readouts.
  - Native hosted plugin editors open **beside `nPhase`** (`alwaysOnTop`, smart right/left screen placement with vertical cascade) — never buried behind the host window.
  - Multi-bus / sidechain-safe 16-channel scratch routing and arbitrary DAW block-size chunking; full session recall (`PluginDescription` + Base64 plugin states + **`<PHASE_CALIBRATION>`** persistence so calibrated/locked FIRs survive project reloads without re-sweeping); built-in searchable `PluginCatalog` with disk caching, cached catalog count in `paint()`, and `DeadMansPedal` crash protection.
- **Dual Measurement Engines (Farina Log-Sweep + Live Welch Auto-Learn)**:
  - **`CALIBRATE`**: Runs a muted ~0.5 s logarithmic sine sweep (`-18 dBFS`) through the entire hosted chain. Farina deconvolution mathematically separates linear phase dispersion from harmonic distortion (saturators, tape, tube models) and detects `180°` polarity inversions as well as unreported plugin latency (`FIX PDC`).
  - **`AUTO LEARN`**: Continuously estimates the dual-channel transfer function $H_1(\omega)$ and coherence $\gamma^2(\omega)$ on live music, automatically gating low-coherence nonlinear/reverberant regions.
  - **`LOCK`** & **`DRIFT`**: Freeze the correction FIR for deterministic offline rendering; parameter edits inside any hosted plugin automatically flag `DRIFT` (`RE-CAL *`).
- **Transparent Unity-Magnitude All-Pass FIR Linearizer**:
  - Synthesizes a strictly flat-magnitude all-pass FIR (`1024 / 2048 / 4096 / 8192` taps) on a 2× oversampled FFT grid by weighting **group delay** rather than raw unwrapped phase — preserving the chain's exact EQ curve (`±0.08–0.34 dB`).
  - **Psychoacoustic `GUARD` (Pre-Ring Guard)**: Soft-limits negative (anti-causal) group delay in the frequency domain below the auditory pre-masking threshold, keeping transients punchy and free of pre-ringing.
  - **Deterministic Lock-Free `FastPartitionedConvolver`**: Exact fixed PDC latency (`firSize / 2`) across all DAW buffer sizes with seamless click-free crossfading on IR updates, epoch-based kernel reclamation on the worker thread (zero RT deletes even when the editor is closed, and zero RT `wakeEvent.signal()` calls).
  - **Click-Free Stereo & Monitoring Modes**: Smoothed `channelMode` (`LINKED`, `DUAL L/R`, `M/S` with independent Mid & Side calibration sweeps) and smoothed PDC-matched `monMode` (`FIXED`, `RAW`, `DRY`, `SUM`, `DELTA`) audition modes, plus `MIX` (comb-free parallel chains) and `TRIM`.
- **Enlarged 274 px Calibration OLED, Flagship v2 UI & 12 Factory Presets**:
  - Switchable **`PHASE`**, **`GROUP DLY`**, and **`IMPULSE`** (Before vs After) curves with coherence shading, `LOW LIM` / `HIGH LIM` markers, and in-OLED calibration progress bar.
  - Tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, in-overlay `PresetBrowser` with inline rename, `SafePointer`-guarded async UI, safe `UndoManager` lifecycle order, zero UTF-8 mojibake, and guarded optional CLAP CMake.
  - 12 factory presets (`Transparent Studio`, `Mastering Precision`, `Mastering Ultra M/S`, `Drum Bus Zero Pre-Ring`, `Sub & Kick Tight`, `Vocal Chain Clean`, `Analog EQ Linearize`, `Saturator Safe Fix`, `Parallel Bus 50%`, `Dual L/R Unlink Fix`, `Fast Low-Latency`, `Measure Only`).

## Build & Install (macOS)

```bash
cmake -S nPhase -B nPhase/build -DCMAKE_BUILD_TYPE=Release
cmake --build nPhase/build --config Release -j 6

# Run offline DSP & real macOS AudioUnit verification suite (11 / 11 PASS)
./nPhase/build/nPhaseAnalysis_artefacts/Release/nPhaseAnalysis

# Install AU & VST3 bundles
cp -R nPhase/build/nPhase_artefacts/Release/AU/nPhase.component ~/Library/Audio/Plug-Ins/Components/
cp -R nPhase/build/nPhase_artefacts/Release/VST3/nPhase.vst3 ~/Library/Audio/Plug-Ins/VST3/
auval -v aufx nPh1 NBUD
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for the full DSP verification report and host QA checklist.

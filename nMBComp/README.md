# nMBComp — Flagship 4-Band Mastering & Creative Multiband Compressor / OTT

Flagship phase-coherent 4-band mastering compressor, upward expander/compressor, and authentic OTT dynamics processor from the **nBundle Audio** suite (VST3 / AU / CLAP).

![nMBComp UI](./docs/Plugin.png)

## Features

- **Dual-Topology Phase-Coherent 4-Band Crossover (`LOW | LMF | HMF | HIGH`)**:
  - **Minimum-Phase LR4 (`MIN PH`, 0-latency)**: Balanced binary-tree 24 dB/oct Linkwitz-Riley crossover built from `nbundle::dsp::TptSvf64` cascaded Butterworth stages with exact 2nd-order SVF allpass phase alignment (`B0 + B1 + B2 + B3 == AP2(f1) * AP2(f2) * AP2(f3) * X`). Sums flat to **`0.00025 dB`** across `40 Hz - 16 kHz` with zero comb filtering and modulation-safe automation.
  - **Linear-Phase FIR (`LIN PH`, 1025-tap Type-I Kaiser-sinc, `512 smp` exact PDC)**: Complementary folded-symmetry 4-band FIR (`B0 = L1`, `B1 = L2 - L1`, `B2 = L3 - L2`, `B3 = x[n-512] - L3`) delivering bit-exact unity reconstruction (`0.00021 dB` flatness, exact 512-sample impulse delay reported via `AsyncLatencyReporter`).
  - **3 Draggable Crossover Points**: `xover1` (`40-500 Hz`, default `140 Hz`), `xover2` (`250-3500 Hz`, default `1000 Hz`), and `xover3` (`1500-14000 Hz`, default `5500 Hz`).
- **Independent 4-Band Dynamics + Authentic OTT Engine**:
  - **Downward Compression**: Per-band `Threshold` (`-60..0 dB`), `Ratio` (`1:1..20:1`), C1 quadratic soft `Knee` (`0..18 dB`), and maximum `Range` (`0..36 dB`).
  - **Upward Compression & `OTT DEPTH` Macro (`0..100%`)**: Per-band `Up Thresh` (`-60..-6 dB`) & `Up Amount` (`0..100%`) with a smooth noise-floor gate (`-72..-58 dBFS` so silence stays completely silent), plus a global `OTT` macro that blends all 4 bands into authentic dual downward + upward punch.
  - **Per-Band Channel Mode & Routing**: Independent `ST / MID / SIDE` per band, `Attack` (`0.1..150 ms`), `Release` (`10..1500 ms`), global program-dependent dual-stage `AUTO REL`, static `Makeup` (`-12..+18 dB`), click-free crossfaded `BYPASS`, and `SOLO`.
- **Mastering Global Controls**:
  - **Lookahead (`0..10 ms`)**: PDC-compensated via `AsyncLatencyReporter` with zero-drift $O(1)$ 2-pass raised-cosine gain smoothing.
  - **Stereo Link (`0..100%`)**: Continuous blend between dual-mono and linked peak/RMS detection.
  - **External Sidechain (`EXT SC`)**: Optional stereo sidechain bus split cleanly through the matching 4-band crossover.
  - **Parallel `Mix` (`0..100%`) & `DELTA` Audition**: Phase-matched (allpass-compensated in `MIN` mode, delay-aligned in `LIN` mode) for zero comb-filtering and **`< -162 dB`** neutral `DELTA` null.
  - **BS.1770-4 K-Weighted `AUTO` Gain**: Automatic 1:1 perceived loudness match using `nbundle::dsp::KWeightFilter`.
  - **`IN GAIN` / `OUT GAIN` (`-18..+18 dB`)**, smooth click-free **`Power`** bypass, and **`OutputSafetyGuard`** protection.
- **Flagship `1080 x 620` Interactive OLED UI & Workflow**:
  - **Interactive `MultibandOledDisplay`**: Live 2048-pt FFT Pre/Post spectrum analyzer, 4 color-coded bands (`kCoral`, `kGold`, `kSky`, `kEmerald`), animated per-band GR / Upward-boost bars, glowing composite response curve, click-to-select bands, and draggable crossover (`X1/X2/X3`), threshold, and makeup handles with proper DAW automation gestures (`beginChangeGesture()` / `endChangeGesture()`).
  - **Band Strip Selector (`LOW | LMF | HMF | HIGH`)**: Per-band `S` (Solo), `B` (Bypass), `ST/MID/SIDE`, and live bidirectional GR/boost meter & readout.
  - **16 Curated Factory Presets** across `Mastering`, `Mix Bus`, `OTT & Creative`, `Drums & Bass`, `Vocals`, `Instruments`, and `Utility`, with overlay **`PresetBrowser`**, A/B compare, `UndoManager` Undo/Redo, **`MeterBridge` v2**, `TooltipWindow`, and persistent UI scaling (`75% / 100% / 125% / 150%`).

## Architecture

- `Source/Parameters.h` — Versioned APVTS parameter layout (`juce::ParameterID(id, 1)`) for 15 global + 48 per-band parameters.
- `Source/PresetLibrary.h` — 16 curated factory presets including Mastering Glue, Transparent Control, OTT Punch 50%, OTT Aggressive 100%, M/S Wide Master, and Init Clean.
- `Source/NMBCompProcessor.h/.cpp` — Allocation-free real-time DSP engine using `CachedParam`, `LinkwitzRiley4Band`, `DryPhaseMatcher`, `LinearPhase4Band`, `LookaheadGainSmoother`, `KWeightFilter`, oversized block chunking, and lock-free spectrum/metering snapshots.
- `Source/PluginProcessor.h/.cpp` — JUCE `AudioProcessor` supporting Mono, Stereo, Mono-in -> Stereo-out, optional stereo Sidechain bus, `AsyncLatencyReporter`, and `OutputSafetyGuard`.
- `Source/PluginEditor.h/.cpp` — Flagship `1080 x 620` Obsidian & Champagne Gold editor with `MultibandOledDisplay`, `BandStripWidget`, `nbundle::MeterBridge`, `nbundle::PresetBrowser`, and `TooltipWindow`.
- `Analysis/AnalysisMain.cpp` — 10-gate offline DSP verification suite and 2x Retina UI screenshot renderer.

## Building & Verification

```bash
cmake -S nMBComp -B nMBComp/build -DCMAKE_BUILD_TYPE=Release
cmake --build nMBComp/build --config Release --target nMBComp_AU nMBComp_VST3 nMBCompAnalysis -j 8
```

`NMBCOMP_COPY_PLUGIN_AFTER_BUILD` is `OFF` by default; pass `-DNMBCOMP_COPY_PLUGIN_AFTER_BUILD=ON` to install built plug-ins to system folders.

### Offline Verification (`nMBCompAnalysis`)

```bash
./nMBComp/build/nMBCompAnalysis_artefacts/Release/nMBCompAnalysis
./nMBComp/build/nMBCompAnalysis_artefacts/Release/nMBCompAnalysis --screenshot nMBComp/docs/Plugin.png
```

Latest verified results: **10/10 PASS** (`LR4 maxErr = 0.00025 dB`, `LIN-Phase maxErr = 0.00021 dB @ 512 smp PDC`, `DELTA null = -162.6 dB / -163.6 dB`, `MIN CPU = 0.84%`, `LIN CPU = 3.31%`). See [docs/validation-and-qa.md](./docs/validation-and-qa.md) for the full test matrix.

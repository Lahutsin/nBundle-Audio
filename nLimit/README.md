# nLimit — Mastering True Peak ISP Limiter

**nLimit** is a studio-grade mastering brickwall & True Peak (ISP) limiter (VST3 / AU / CLAP) built in C++17 / JUCE for the **nBundle Audio** suite. Engineered with linear-phase oversampling (`1x / 2x / 4x / 8x` with `maxBlockSize` chunking), exact symmetric ITU-R BS.1770-4 4x FIR True Peak ISP detection, monotonic lookahead peak limiting, 5 distinct limiting algorithms, BS.1770-4 K-weighted LUFS metering, SR-adaptive noise-shaped TPDF dithering, and an Obsidian & Champagne Gold interface with a real-time scrolling OLED waveform & gain-reduction display.

![nLimit plugin UI](docs/Plugin.png)

## Highlights

- **5 Mastering Limiting Algorithms** (with distinct envelope dynamics & release characteristics):
  - **`TRANSPARENT`** — Ultra-clean mastering brickwall limiting with minimal harmonic coloration
  - **`PUNCH`** — Transient-preserving attack shaping for drums, pop, and dynamic mixes
  - **`MODERN`** — Balanced commercial loudness with subtle high-density soft-clipping glue
  - **`AGGRESSIVE`** — High-loudness club/EDM/rock maximization with tight release recovery
  - **`SAFE`** — Gentle, artifact-free peak protection for acoustic, classical, and broadcast masters
- **True Peak (ISP) & Linear-Phase Oversampling**:
  - Selectable `1x / 2x / 4x / 8x` linear-phase FIR oversampling with `maxBlockSize` chunking and `CachedParam` zero-lookup RT audio
  - Exact symmetric ITU-R BS.1770-4 `TruePeak4xFir` 5-sample aligned inter-sample peak (ISP) detector & catch (`-1.045 dBTP` at `-1.0 dBTP` ceiling)
  - Smooth, click-free bypass and monotonic-deque lookahead (`0.5..10.0 ms`), `ATTACK` (`0.1..50 ms`), `RELEASE` (`10..1000 ms`) + dual-stage `AUTO REL`, independent `RELEASE LINK` & `TRANSIENT LINK` (`0..100%`), `PUNCH` (`0..100%`), `INPUT GAIN` (`0..+24 dB`), and `CEILING` (`-6.0..0.0 dBFS`, default `-1.0 dBTP`)
- **Output Conditioning, Target Loudness & Monitoring**:
  - TPDF dithering (`OFF`, `16-BIT`, `24-BIT`) with sample-rate-adaptive noise shaping (`FLAT`, `MILD`, `AGGRESSIVE`)
  - Streaming/broadcast **`LUFS TARGET`** reference markers (`OFF`, `-14`, `-16`, `-9`, `-23 LUFS`)
  - Exact BS.1770-4 `KWeightFilter` 1:1 loudness-matched **`UNITY`** audition, latency-aligned **`DELTA`** audition, Mono-in → Stereo-out bus handling, **`A/B`** compare, lifecycle-safe **`UNDO / REDO`**, and **`75% – 150%`** UI scaling
- **Broadcast & Mastering Metering & v2 Workflow**:
  - Exact ITU-R BS.1770-4 `KWeightFilter` LUFS (`Momentary`, `Short-Term`, `Integrated` with linear-power gating histogram, fixed mono LUFS weighting, and lock-free atomic `resetMeters`), Dynamic Range (`DR`), stereo `True Peak` L/R, Gain Reduction (`GR`), scrolling OLED waveform + GR history, and `LimiterMeterBridge`
  - Shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI, and overlay `PresetBrowser` with inline rename
- **16 Embedded Factory Presets**:
  - Across 4 categories (`01 Mastering`, `02 Streaming`, `03 Loud & Punchy`, `04 Bus Protection`) with overlay `PresetBrowser` and user preset `.nlimitpreset` / `.xml` support.

## Project Layout

- `JUCE/` — CMake project (`nLimit` VST3/AU + guarded optional CLAP + `nLimitAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NLimitProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`), embedded presets (`PresetLibrary.h`)
- `JUCE/Analysis/` — Offline DSP verification & 2x Retina UI screenshot harness (`AnalysisMain.cpp`)

## Build

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

`NLIMIT_COPY_PLUGIN_AFTER_BUILD` is `OFF` by default. Pass `-DNLIMIT_COPY_PLUGIN_AFTER_BUILD=ON` to copy built VST3/AU plug-ins into standard system folders.

## Offline DSP Analysis & Screenshot

Run the verification suite:

```bash
./JUCE/build/nLimitAnalysis_artefacts/Release/nLimitAnalysis
```

Latest verified results: **11/11 PASS** (`TruePeak4xFir` ISP catch `-1.045 dBTP`, **`1.56%`** CPU).

Render a 2x Retina UI screenshot to `docs/Plugin.png`:

```bash
./JUCE/build/nLimitAnalysis_artefacts/Release/nLimitAnalysis --screenshot docs/Plugin.png
```

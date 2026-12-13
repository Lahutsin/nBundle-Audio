# nLimit — Mastering True Peak ISP Limiter

**nLimit** is a studio-grade mastering brickwall & True Peak (ISP) limiter (VST3 / AU) built in C++17 / JUCE for the **nBundle Audio** suite. Engineered with linear-phase oversampling (`1x / 2x / 4x / 8x`), monotonic lookahead peak detection, 5 distinct limiting algorithms, ITU-R BS.1770-4 K-weighted LUFS metering, TPDF dithering, and an Obsidian & Champagne Gold interface with a real-time scrolling OLED waveform & gain-reduction display.

![nLimit plugin UI](docs/Plugin.png)

## Highlights

- **5 Mastering Limiting Algorithms**:
  - **`TRANSPARENT`** — Ultra-clean mastering brickwall limiting with minimal harmonic coloration
  - **`PUNCH`** — Transient-preserving attack shaping for drums, pop, and dynamic mixes
  - **`MODERN`** — Balanced commercial loudness with subtle high-density soft-clipping glue
  - **`AGGRESSIVE`** — High-loudness club/EDM/rock maximization with tight release recovery
  - **`SAFE`** — Gentle, artifact-free peak protection for acoustic, classical, and broadcast masters
- **True Peak (ISP) & Linear-Phase Oversampling**:
  - Selectable `1x / 2x / 4x / 8x` linear-phase FIR oversampling + 4-point Catmull-Rom inter-sample peak (ISP) detection (`TRUE PEAK` toggle)
  - Monotonic-deque lookahead (`0.5..10.0 ms`), `ATTACK` (`0.1..50 ms`), `RELEASE` (`10..1000 ms`) + dual-stage `AUTO REL`, `CH LINK` (`0..100%`), `PUNCH` (`0..100%`), `INPUT GAIN` (`0..+24 dB`), and `CEILING` (`-6.0..0.0 dBFS`, default `-1.0 dBTP`)
- **Output Conditioning & Monitoring**:
  - TPDF dithering (`OFF`, `16-BIT`, `24-BIT`)
  - K-weighted 1:1 loudness-matched **`UNITY`** audition, latency-aligned **`DELTA`** audition, **`A/B`** compare, **`UNDO / REDO`**, and **`75% – 150%`** UI scaling
- **Broadcast & Mastering Metering**:
  - ITU-R BS.1770-4 LUFS (`Momentary`, `Short-Term`, `Integrated` + `RST`), Dynamic Range (`DR`), stereo `True Peak` L/R, Gain Reduction (`GR`), scrolling OLED waveform + GR history, and LED `MeterBridge`
- **16 Embedded Factory Presets**:
  - Across 4 categories (`01 Mastering`, `02 Streaming`, `03 Loud & Punchy`, `04 Bus Protection`) with overlay `PresetBrowser` and user preset `.nlimitpreset` / `.xml` support.

## Project Layout

- `JUCE/` — CMake project (`nLimit` VST3/AU + `nLimitAnalysis` offline DSP harness)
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

Render a 2x Retina UI screenshot to `docs/Plugin.png`:

```bash
./JUCE/build/nLimitAnalysis_artefacts/Release/nLimitAnalysis --screenshot docs/Plugin.png
```

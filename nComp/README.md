# nComp — Mastering Dual-Channel Compressor

**nComp** is a flagship mastering and bus dynamics processor (VST3 / AU / CLAP) built in C++17 / JUCE, combining 7 distinct circuit topologies, selectable 1x–8x oversampling with ADAA, and a precision Obsidian & Champagne Gold interface with a live OLED analyzer.

![nComp plugin UI](docs/Plugin.png)

## Highlights

- **7 Circuit Topologies**:
  - `STD` — Clean Mastering Feed-Forward
  - `VCA` — Punchy Bus Glue (FF + subtle FB blend)
  - `FET` — Fast Feedback JFET (down to ~20 µs attack, All-Buttons high-ratio inflection)
  - `OPT` — T4B Optical Cell (Feed-Back + illumination memory hysteresis)
  - `MU` — Progressive Vari-Mu (Feed-Back with remote-cutoff grid-bias curve & dual-capacitor recovery)
  - `TUB` — Warm Triode/Pentode Hybrid Stage
  - `TRN | DUAL-STAGE` — Invisible 20 dB Leveler (Dual-Stage Slow RMS Leveler + Fast Lookahead Peak Catcher, 2nd-order S-curve envelope smoothing, ITU-R BS.1770 K-weighted perceptual detector, dynamic LF hold, 0% saturation)
- **Dedicated 9-Tube & Dual-Iron Stage (`Tube Stage`)**:
  - Modes: `OFF`, `COLOR` (couples with all 7 dynamics topologies & enables remote-cutoff Vari-Mu in `MU`), and `LINE` (pure 9-tube & transformer line amplifier with click-free zero-latency-shift dynamics bypass)
  - Voicings & Open-Loop Feedback: `VINTAGE / STOCK / MODERN` voicings + **`NFB`** toggle (`+5 dB` level-compensated open-loop slam, dynamic 9-tube B+ rail sag, and undamped transformer contour)
  - Deep Circuit Controls: GR-independent `Headroom` (`-12..+12 dB`), `H2 / H3` harmonic balance, independent `Input Iron` (115 Hz flux core) & `Output Iron` (73 Hz flux core), **`Tran`** (`-100..+100%` remote-cutoff grid curvature & transient snap shaper), and a Pultec MEQ-A inspired passive LC audio-path **`MEQ Tone`** (`-6..+6 dB`) & **`MEQ Freq`** (`200 Hz..8 kHz`) feeding the output transformer, with a live `H2..H7` harmonic + MEQ contour OLED preview
- **Precision Controls**:
  - Dual-channel `L/R` & `M/S` operation (with click-free crossfade and Mono→Mono, Mono→Stereo, and Stereo→Stereo bus support)
  - Extended ranges: `Threshold` (-48..0 dB), `Ratio` (1.1:1..20:1), `Attack` (0.05..300 ms), `Release` (5..4000 ms), `Knee` (0..24 dB), `Range` (0..36 dB / MAX), `Drive` (0..100%), `Mix` (0..100% with phase-aligned oversampled parallel dry path), `Lookahead` (0..5 ms raised-cosine Hann FIR lookahead + adaptive LF hold)
  - Sidechain EQ: 12 dB/oct SVF `SC HPF` (`20..300 Hz`), `SC LPF` (`1..20 kHz`), Tilt (`-6..+6 dB`), Mid/Presence Focus Bell (`-6..+6 dB`, sweepable `200 Hz..10 kHz`), external sidechain + latency-aligned `SC AUD` audition
  - Mastering utilities: `DELTA` audition, `-0.3 dBFS` ADAA `CLIP` ceiling with sample-accurate SoftClip Auto-Gain, K-weighted `AUTO` gain, `1x / 2x / 4x / 8x` oversampling (zero RT allocations with `maxBlockSize` chunking & `CachedParam` zero-lookup audio), `A/B` compare, `UNDO / REDO` (lifecycle-safe `UndoManager`), and `75% – 200%` UI scaling
- **Live OLED Analyzer, Backlit Metering & v2 Workflow**:
  - Recessed OLED display toggling between real-time **Transfer Curve** (with live operating point) and **Scrolling GR / Input History**
  - Dual backlit analog VU meters (`GR / IN / OUT` with crisp VU captions) flanked by stereo `IN` and `OUT` LED peak bargraphs
  - Rebased onto shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI callbacks, managed `PresetScanThread`, and in-overlay `PresetBrowser` with inline rename
- **48 Embedded Curated Studio Presets**:
  - Organized into 8 role-based categories (`01 Mastering`, `02 Mix Bus`, `03 Drums`, `04 Vocals`, `05 Bass`, `06 Instruments`, `07 Sidechain & Creative`, `08 Tube`), built directly into the plugin binary with full User Preset save/load and inline rename support.

## Project Layout

- `JUCE/` — CMake project (`nComp` VST3/AU + guarded optional CLAP + `nCompAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NCompProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`)
- `Presets/` — Archival `.ncompreset` copies of the 48 curated presets
- `scripts/generate_presets.rb` — Preset library generator
- `docs/validation-and-qa.md` — Engineering verification gates & host QA matrix

## Requirements

- CMake 3.22 or newer
- C++17 compiler (Xcode / Clang on macOS, MSVC 2022 on Windows, GCC/Clang on Linux)
- Git (when `NCOMP_FETCH_JUCE=ON`)

## Build & Install

### macOS (VST3 + AU)

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build -j8
```

`NCOMP_COPY_PLUGIN_AFTER_BUILD` is `ON` by default, so JUCE automatically installs:
- `~/Library/Audio/Plug-Ins/VST3/nComp.vst3`
- `~/Library/Audio/Plug-Ins/Components/nComp.component`

Pass `-DNCOMP_COPY_PLUGIN_AFTER_BUILD=OFF` to build without copying into system folders.

### Windows (VST3)

```powershell
cmake -S JUCE -B JUCE/build -G "Visual Studio 17 2022" -A x64
cmake --build JUCE/build --config Release --parallel
```

### Linux (VST3)

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build -j8
```

## Offline Analysis Harness

Build and run `nCompAnalysis` to verify aliasing, THD/THD+N, IMD, release recovery, stereo stability, K-weighted Auto-Gain, CPU headroom, all 7 topologies, and the 20 dB GR transparency stress test:

```bash
cmake --build JUCE/build --target nCompAnalysis -j8
./JUCE/build/nCompAnalysis_artefacts/Release/nCompAnalysis --output JUCE/build/ncomp-analysis-report.md
```

Latest verified `nCompAnalysis` results: Alias-fold **`-88.8 dBr`** (native 16.3 kHz tube fold **`-93.4 dBr`**), THD **`0.01%`**, Auto-Gain **`0.00 dB`**, MEQ-A detector GR drift **`0.00 dB`**, **`79.2x`** realtime headroom.

To regenerate the 2x Retina UI screenshot (`2360 x 1064`):

```bash
./JUCE/build/nCompAnalysis_artefacts/Release/nCompAnalysis --screenshot docs/Plugin.png
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for acceptance gates and host QA procedures.

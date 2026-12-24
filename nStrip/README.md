# nStrip — Vintage British Console Channel Strip

**nStrip** is a flagship analog-modeled console channel strip (VST3 / AU / CLAP) built in C++17 / JUCE for the **nBundle Audio** suite. Built around a 1-to-1 late-1970s nickel-laminated input transformer and discrete Class-AB/A preamp stage with ADAA anti-aliasing, it expands the classic console workflow with reorderable routing, a feedback-VCA compressor with parallel mix, a hysteresis gate/expander with ducking and warmed lookahead, a 64-bit cramping-free 4-band console Dynamic EQ, and an Obsidian & Champagne Gold interface with a 3-mode OLED analyzer.

![nStrip plugin UI](docs/Plugin.png)

## Highlights

- **Flagship 1-to-1 Preamp Stage (`PREAMP | NICKEL XFMR`) + 5 Console Voicings**:
  - **`VINT-76` (Default)** — 1976 nickel-laminated input transformer + asymmetric discrete transistor stage with frequency-dependent LF magnetic core flux saturation ($B \propto V/f$), ultrasonic winding roll-off, ADAA1 anti-aliasing, and precision 64-bit DC blocking (`< -168 dBFS` residual)
  - **`WIDE-90`** — 1990s wideband DC-coupled transformerless stage with extended ultra-flat bandwidth and continuous **Variable Harmonic Morph (`H2 / H3`)** from pure even warmth (`-100%`) to pure odd grit (`+100%`)
  - **`CLASS-A`** — Single-ended Class-A transistor stage + heavy iron-core transformer (rich 2nd-harmonic girth + deep LF iron flux bloom)
  - **`USA-OP`** — American discrete Class-AB op-amp + steel output transformer (punchy forward mids & crisp transient snap)
  - **`CLEAN`** — Linear transparent mastering studio preamp
  - **`MIC / LINE` Mode**, **`PRE GAIN`** (`-20..+60 dB`), **`DRIVE`** (`0..100%`), **`H2 / H3`** harmonic morph (`-100..+100%`), **4-Way Input Impedance** (`300 R / 1.2 k / 5.0 k / 10 k`), level-compensated **`TRIM`**, **`-20 dB PAD`**, **`INV`** polarity invert, and live 24-segment saturation meter
- **Input Filters (`HPF / LPF`)**:
  - 64-bit Butterworth `HPF` (`16..350 Hz`, default classic `18 dB/oct`) and `LPF` (`3..30 kHz`, default `12 dB/oct`), each selectable across `6 / 12 / 18 / 24 dB/oct`
  - Switchable **`FLT SC`** routing to send filters to the Dynamics Sidechain
- **Console Dynamics — Compressor & Gate/Expander**:
  - **Compressor**: 4 topologies (`FB-VCA` classic feedback-VCA punch, `FF-BUS` feed-forward bus glue, `DIODE` vintage Class-A diode-bridge glue with harmonic saturation, `OPT-SM` smooth optical-style leveling), switchable **`PEAK / RMS`** detector, 3-way LF-weighted **`SC: FLT / MED / LOW`** punch-protecting sidechain tilt, `THRESH`, `RATIO` (`1.2:1..20:1`), `ATTACK` (`0.1..100 ms` + `FAST` `0.35 ms`), `RELEASE` (`40..4000 ms` + `AUTO` dual-stage), `KNEE`, `MAKEUP`, internal `SC HPF`, and built-in parallel `MIX` (`0..100%`)
  - **Gate / Expander**: `GATE` or smooth `EXP` downward expander (`2:1 / 4:1` ratio), `DUCK` (inverse gate), adjustable chatter-free `HYSTERESIS` (`0..12 dB`), warmed `LOOKAHEAD` (`0..5 ms`), `THRESH`, `RANGE` (`0..40 dB`), `ATTACK`, `HOLD` (`0..500 ms`), and `RELEASE`
- **4-Band 64-Bit Console Dynamic Equalizer + Passive `AIR` Shelf**:
  - Analog-matched Vicanek cramping-free biquads (`0.000 dB` peak accuracy) with 5 voicings: `VINT-76` (musical resonant-shoulder shelves), `WIDE-90` (ultra-wideband modern smoothness), `CLASS-A` (broad warm inductor curves), `USA-PQ` (authentic gain-dependent proportional-Q), and `CLEAN`
  - **`TptSvf64` Per-Band Bipolar Dynamic EQ** (`Dyn Thresh` `-48..0 dB`, `Dyn Range` `-12..+12 dB`) and per-band stereo placement (`ST / M / S`) across all 4 bands
  - `LF` (`30..450 Hz`, Shelf/Bell), `LMF` (`200 Hz..2.5 kHz`, Q `0.4..4.0`), `HMF` (`600 Hz..7 kHz`, Q `0.4..4.0`), `HF` (`1.5..22 kHz`, Shelf/Bell), global **`SCALE`** (`0..200%`), and Vicanek analog-matched 18 kHz passive **`AIR`** shelf (`0..+12 dB`, verified `3.000 dB` accuracy)
- **Flexible Routing & Master Bus**:
  - **`EQ PRE`** (reorder EQ before or after Dynamics), **`FLT SC`**, **`EQ SC`**, **`EXT SC`** (external sidechain bus), **`SC LISTEN`**, **`M/S`** matrix + **`WIDTH`** (`0..200%`), **`ANALOG`** (subtle `-62 dB` console crosstalk & L/R tolerance), Mono-in → Stereo-out bus support, and click-free 8 ms bypass crossfades
  - Output **`BUS`** drive (ADAA1), **`MIX`** (`0..100%`), K-weighted **`AUTO`** gain, `-0.3 dBFS` ADAA1 **`CLIP`**, latency-aligned **`DELTA`** audition (`-147.7 dB` null), **`1x / 2x / 4x / 8x`** linear-phase oversampling with `CachedParam` zero-lookup RT audio, **`A/B`** compare, lifecycle-safe **`UNDO / REDO`**, and **`75% – 150%`** UI scaling
- **3-Mode Interactive OLED Display, Console Meter Bridge & v2 Workflow**:
  - Toggle between **`EQ / RTA`** (`eqScale`-accurate draggable band nodes with DAW automation change gestures + 2048-pt FFT spectrum), **`PREAMP`** (live nonlinear transfer curve + saturation readout), and **`DYN`** (scrolling Comp GR & Gate GR history)
  - Rebased onto shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI callbacks, and in-overlay `PresetBrowser` with inline rename
- **70 Embedded Curated Studio Presets**:
  - Organized across 8 categories (`01 Preamp Color`, `02 Vocals`, `03 Drums & Percussion`, `04 Bass`, `05 Guitars`, `06 Keys & Synths`, `07 Mix Bus`, `08 Mastering & Utility`) with archival `.nstrippreset` files and full `LOAD / SAVE` / inline rename support.

## Project Layout

- `JUCE/` — CMake project (`nStrip` VST3/AU + guarded optional CLAP + `nStripAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NStripProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`), embedded presets (`PresetLibrary.h`)
- `Presets/` — Archival `.nstrippreset` copies of the 70 curated studio presets
- `scripts/generate_presets.rb` — Preset library & C++ header generator

## Build & Install

```bash
cd /Volumes/DATA/Coding/nBundle-Audio/nStrip
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build -j8
```

`NSTRIP_COPY_PLUGIN_AFTER_BUILD` is `ON` by default, installing:
- `~/Library/Audio/Plug-Ins/VST3/nStrip.vst3`
- `~/Library/Audio/Plug-Ins/Components/nStrip.component`

Pass `-DNSTRIP_COPY_PLUGIN_AFTER_BUILD=OFF` to build without copying into system folders.

## Offline DSP Analysis Harness

Run `nStripAnalysis` to verify preamp harmonics, LF nickel-core flux bloom, DC rejection, auto-trim compensation, filter/EQ accuracy, compressor & gate behavior, latency-aligned `DELTA` nulling, and CPU headroom:

```bash
./JUCE/build/nStripAnalysis_artefacts/Release/nStripAnalysis
```

Latest verified results: **20/20 PASS** (`18 kHz Air` shelf `3.000 dB`, warmed Gate Lookahead `DELTA -147.7 dB`, **`3.71%`** CPU).

Render an updated 2x Retina UI screenshot to `docs/Plugin.png`:

```bash
./JUCE/build/nStripAnalysis_artefacts/Release/nStripAnalysis --screenshot docs/Plugin.png
```

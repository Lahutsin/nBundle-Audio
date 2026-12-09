# nEQ — Mastering Dynamic EQ

**nEQ** is a flagship mastering and bus dynamic equalizer (VST3 / AU) built in C++17 / JUCE, combining 64-bit analog-matched cramping-free filters, per-band bipolar Dynamic EQ, 6 circuit topologies with ADAA saturation, 3 selectable phase modes (`MIN / NAT / LIN`), and an Obsidian & Champagne Gold interface with an interactive OLED curve & live RTA analyzer.

![nEQ plugin UI](docs/Plugin.png)

## Highlights

- **6 Circuit Topologies**:
  - `CLEAN` — Mastering Precision (symmetric Vicanek analog-matched curves, 0% saturation)
  - `BRI-E` — British E-Series Console (resonant shelf shoulder, balanced console sheen)
  - `BRI-G` — British G-Series Black (assertive proportional-Q, tight console punch)
  - `USA` — American Proportional-Q (gain-dependent Q narrowing + 2520/transformer punch)
  - `CL-A` — Class-A Inductor Warmth (smooth inductor mids + LF-weighted transformer bloom)
  - `AIR` — Passive Tube / Air Band (wide silky top-end air shelf + triode harmonic polish)
- **3 True Phase Modes**:
  - `MIN` — Zero-latency analog-matched minimum phase (0 samples latency at 1x, zero Nyquist cramping)
  - `NAT` — Oversampled Natural Phase (≥2x oversampling for textbook analog magnitude & phase)
  - `LIN` — True Linear Phase (FFT overlap-add convolution, 1025–4097 taps scaled by sample rate, smooth click-free kernel crossfade + zero-latency dynamic delta)
- **Per-Band Bipolar Dynamic EQ (`LF / LMF / HMF / HF`)**:
  - Dedicated band-tuned sidechain detectors with frequency-adaptive musical ballistics and 6 dB soft knee
  - `Thresh` (`-48..0 dB`) and bipolar `Range` (`-12..+12 dB`) for both dynamic attenuation (de-essing, de-mudding) and dynamic upward expansion (punch, transient lift)
  - Stereo-linked detection in `L/R LINK` mode to preserve stereo imaging
- **Full Mastering Feature Set**:
  - Dedicated `HPF` (`10..350 Hz`) and `LPF` (`4..30 kHz`) with `6 / 12 / 18 / 24 dB/oct` Butterworth slopes
  - Dual-channel `L/R` & `M/S` operation, `LINK` enforced at DSP level, `Stereo Width` (`0..200%`), explicit `Drive` (`0..100%`) with ADAA + DC blocker
  - `1x / 2x / 4x / 8x` oversampling, K-weighted ITU-R BS.1770 linked `AUTO` gain, latency-aligned `DELTA` audition, per-band `SOLO`, `-0.3 dBFS` ADAA `CLIP` ceiling, `A/B` compare, `UNDO / REDO`, and `75% – 150%` UI scaling
- **Interactive OLED EQ Curve & Live RTA**:
  - Real-time Pre/Post 2048-point FFT spectrum, static & live moving Dynamic EQ curves, draggable band nodes (wheel = Q, Alt+wheel = Dynamic Range, double-click = reset, right-click = enable)
- **40 Embedded Curated Studio Presets**:
  - Organized into 7 categories (`01 Mastering`, `02 Mix Bus`, `03 Vocals`, `04 Drums`, `05 Bass`, `06 Guitars & Keys`, `07 Dynamic & M-S`), embedded directly into the binary with archival `.neqpreset` files and User Preset `LOAD / SAVE`.

## Project Layout

- `JUCE/` — CMake project (`nEQ` VST3/AU + `nEQAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NEQProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`), embedded presets (`PresetLibrary.h`)
- `Presets/` — Archival `.neqpreset` copies of the 40 curated studio presets
- `scripts/generate_presets.rb` — Preset library & C++ header generator
- `docs/validation-and-qa.md` — Engineering verification gates & host QA matrix

## Build & Install

```bash
cd /Volumes/DATA/Coding/nBundle-Audio/nEQ
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build -j8
```

Regenerate the 40 presets and embedded header:

```bash
ruby scripts/generate_presets.rb
```

## Offline DSP Analysis Harness

Run `nEQAnalysis` to verify 30 Hz / 1 kHz / 16 kHz frequency accuracy across `MIN / NAT / LIN`, bipolar Dynamic EQ cut/expand, DC-offset rejection across all 6 topologies, latency-aligned `DELTA` nulling, stereo-linked Auto-Gain image stability, and CPU headroom:

```bash
./JUCE/build/nEQAnalysis_artefacts/Release/nEQAnalysis
```

Render an updated 2x UI screenshot to `docs/Plugin.png`:

```bash
./JUCE/build/nEQAnalysis_artefacts/Release/nEQAnalysis --screenshot docs/Plugin.png
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for acceptance gates and host QA procedures.

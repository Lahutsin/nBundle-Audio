# nSat — Multiband Saturator / Tape & Tube

![nSat UI](docs/Plugin.png)

**nSat** is a studio-grade, oversampled, aliasing-free multiband saturator and analog character processor from **nBundle Audio**, built with JUCE in the signature **Obsidian & Champagne Gold** design language.

## Features

- **7 Analog & Digital Saturation Models** (ADAA1 anti-aliased):
  - `TAPE 15` — Warm 15 IPS magnetic tape with subtle high-frequency self-erasure
  - `TAPE 30` — Clean, high-headroom 30 IPS mastering tape
  - `TRIODE` — Asymmetric Class-A triode tube rich in 2nd-order even harmonics
  - `PENTODE` — Aggressive pushed pentode tube with dense odd-order crunch
  - `XFMR` — Iron-core transformer saturation with low-frequency flux emphasis
  - `SOFT CLIP` — Smooth ADAA1 soft clipper for punchy loudness
  - `HARD CLIP` — Precision ADAA1 hard clipper for aggressive drum/transient crunch
- **Phase-Coherent 3-Band Linkwitz-Riley (LR4) Crossover**:
  - Adjustable `Low Xover` (60–600 Hz) and `High Xover` (1.2–8 kHz), plus `3-BAND` / Fullband toggle
  - Per-band `Drive` (0–100%), `Level` (-12 to +12 dB), `Solo`, and `Bypass`
- **Analog Character Engine**:
  - `Bias` (-100% to +100% even/odd harmonic asymmetry with DC blocking)
  - `Wow/Flutter` (0–100% dual-LFO tape pitch/modulation drift)
  - `Tone` (-6 to +6 dB analog tilt EQ)
  - `M/S Balance` (-100% Mid only .. Stereo .. +100% Side focus)
- **Mastering Workflow**:
  - Linear-phase `1x / 2x / 4x` oversampling with latency-aligned dry path
  - `Auto-Gain` (1:1 ITU-R BS.1770-4 K-weighted loudness matching)
  - `Delta` audition (`wet - dry` harmonic monitor), `Mix`, and `Output`
  - 14 factory presets across 5 categories, overlay Preset Browser, A/B compare, Undo/Redo, and 75%–150% UI scaling.

## Build (macOS VST3 & AU)

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

## Offline DSP Verification & Screenshot

```bash
./JUCE/build/nSatAnalysis_artefacts/Release/nSatAnalysis
./JUCE/build/nSatAnalysis_artefacts/Release/nSatAnalysis --screenshot docs/Plugin.png
```

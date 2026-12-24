# nSat — Multiband Saturator / Tape & Tube

![nSat UI](docs/Plugin.png)

**nSat** is a studio-grade, oversampled, aliasing-free multiband saturator and analog character processor from **nBundle Audio** (VST3 / AU / CLAP), built with C++17 / JUCE in the signature **Obsidian & Champagne Gold** design language.

## Features

- **7 Analog & Digital Saturation Models** (ADAA1 anti-aliased with `ThiranHalfSampleDelay` phase alignment on `TAPE`, `XFMR`, and `TRIODE`):
  - `TAPE 15` — Warm 15 IPS magnetic tape with subtle high-frequency self-erasure
  - `TAPE 30` — Clean, high-headroom 30 IPS mastering tape
  - `TRIODE` — Asymmetric Class-A triode tube rich in 2nd-order even harmonics
  - `PENTODE` — Aggressive pushed pentode tube with dense odd-order crunch (matched to an accurate live `PENTODE` OLED transfer curve)
  - `XFMR` — Iron-core transformer saturation with low-frequency flux emphasis
  - `SOFT CLIP` — Smooth ADAA1 soft clipper for punchy loudness
  - `HARD CLIP` — Precision ADAA1 hard clipper for aggressive drum/transient crunch
- **Phase-Coherent 3-Band Linkwitz-Riley (LR4) Crossover**:
  - Adjustable `Low Xover` (60–600 Hz) and `High Xover` (1.2–8 kHz), plus `3-BAND` / Fullband toggle
  - Per-band `Drive` (0–100%), `Level` (-12 to +12 dB), per-band `Model` override (`GLOBAL` or any of the 7 saturation models), `Solo`, and `Bypass`
  - 4-channel oversampled dry allpass matching the wet `LinkwitzRiley3Band` phase response (`DELTA` null **`-130.8 dB`**)
- **Analog Character Engine**:
  - `Bias` (-100% to +100% even/odd harmonic asymmetry with DC blocking), `Sag` (0–100% power-supply compression), and `Dynamic Drive` (-100% to +100% envelope-driven saturation)
  - `Wow/Flutter` (0–100% dual-LFO tape pitch/modulation drift)
  - `Pre HPF` (20–300 Hz), `Post LPF` (3–20 kHz), and `Tone` (-6 to +6 dB analog tilt EQ)
  - `M/S Balance` (-100% Mid only .. Stereo .. +100% Side focus) with click-free M/S crossfade
- **Mastering Workflow & Flagship v2 UI**:
  - Linear-phase `1x / 2x / 4x` oversampling with `maxBlockSize` chunking, `CachedParam` zero-lookup RT audio, latency-aligned dry path, and Mono-in → Stereo-out bus handling
  - `Auto-Gain` (1:1 ITU-R BS.1770-4 K-weighted loudness matching), `Delta` audition (`wet - dry` harmonic monitor), `Mix`, and `Output`
  - Shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, IEC **`MeterBridge` v2** (peak-hold & clip pill), `SafePointer` async UI, lifecycle-safe `UndoManager`, 14 factory presets across 5 categories, overlay `PresetBrowser` with inline rename, A/B compare, and 75%–150% UI scaling.

## Build (VST3 / AU / Optional CLAP)

Builds VST3, AU (macOS), guarded optional CLAP (when `Common/clap-juce-extensions` is present), and `nSatAnalysis`:

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

## Offline DSP Verification & Screenshot

```bash
./JUCE/build/nSatAnalysis_artefacts/Release/nSatAnalysis
./JUCE/build/nSatAnalysis_artefacts/Release/nSatAnalysis --screenshot docs/Plugin.png
```

Latest verified results: **10/10 PASS** (4-channel oversampled dry allpass `DELTA -130.8 dB`).

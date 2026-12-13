# nDeEss — Studio De-Esser & 6-Band Resonance Suppressor

**nDeEss** is a transparent, zero-lisp studio de-esser and dynamic resonance suppressor built with JUCE as part of the **nBundle Audio** suite.

![nDeEss UI](docs/Plugin.png)

## Features

- **5 Studio Processing Modes**:
  - **VOCAL**: Focused dynamic peaking bell filter for surgical, natural vocal sibilance control without dulling air.
  - **RESONANCE**: 6-band dynamic resonance suppressor distributed logarithmically across the focus region, with spectral-contrast weighting and variable notch sharpness to tame harsh vocal/synth/cymbal peaks.
  - **WIDEBAND**: Classic broadband analog-style de-esser with focused sidechain detection and zero phase shift.
  - **SPLIT**: Phase-coherent 4th-order Linkwitz-Riley (LR4) split-band HF de-esser leaving low/mid body completely untouched.
  - **MASTER**: Gentle soft-knee dynamic high-shelf for mix bus and mastering air polish.
- **Relative / Auto Threshold**: Compares sibilant band energy against broadband RMS so quiet verses and loud choruses de-ess evenly.
- **Lookahead (0–5 ms)**: Latency-compensated lookahead for click-free, zero-overshoot transient sibilance taming.
- **Listen / Delta**: Audition the exact removed sibilance and resonant frequencies.
- **Real-Time OLED Spectrum & Attenuation Display**: 2048-point Pre/Post FFT spectrum, focus band highlight, 6-band resonance markers, and live dynamic attenuation curve.
- **14 Factory Presets** across `Vocals`, `Harshness & Synths`, `Drums & Overheads`, and `Mastering`, with overlay `PresetBrowser`, A/B compare, Undo/Redo, and 75%–150% UI scaling.

## Build

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

Formats: **VST3** and **AU** (`com.nbundleaudio.ndeess`).

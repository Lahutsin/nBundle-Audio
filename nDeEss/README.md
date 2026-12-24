# nDeEss — Studio De-Esser & Spectral / 6-Band Resonance Suppressor

**nDeEss** is a transparent, zero-lisp studio de-esser and dynamic resonance suppressor built with JUCE (`VST3` / `AU` / optional `CLAP`) as part of the **nBundle Audio** suite.

![nDeEss UI](docs/Plugin.png)

## Features

- **6 Studio Processing Modes** (with click-free **15 ms mode crossfade**):
  - **VOCAL**: Focused dynamic peaking bell filter for surgical, natural vocal sibilance control without dulling air.
  - **RESONANCE**: 6-band dynamic resonance suppressor distributed logarithmically across the focus region, with spectral-contrast weighting and variable notch sharpness to tame harsh vocal/synth/cymbal peaks.
  - **WIDEBAND**: Classic broadband analog-style de-esser with focused sidechain detection and zero phase shift.
  - **SPLIT**: Phase-coherent 4th-order Linkwitz-Riley (LR4) split-band HF de-esser with zero comb notch (`Mix50 Err 0.00 dB`, `DELTA -89.99 dB`), leaving low/mid body completely untouched.
  - **MASTER**: Gentle soft-knee dynamic high-shelf for mix bus and mastering air polish.
  - **SPECTRAL**: 512-tap Tukey IR-windowed spectral de-esser with zero circular pre-echo (`COLA err 0.03 dB`) for ultra-transparent surgical harshness suppression.
- **Channel & Sidechain Flexibility**: `STEREO`, `MID`, `SIDE`, and `DUAL-MONO` channel modes, `SC Listen`, **External Sidechain** (`EXT SC`), and 3-band detection sensitivity tilt (`Low-Mid` 1.5 kHz, `Presence` 5 kHz, `Air` 11 kHz).
- **Relative / Auto Threshold**: Compares sibilant band energy against broadband RMS so quiet verses and loud choruses de-ess evenly.
- **Lookahead (0–5 ms)**: Latency-compensated lookahead for click-free, zero-overshoot transient sibilance taming.
- **Listen / Delta**: Audition the exact removed sibilance and resonant frequencies.
- **Interactive Real-Time OLED Spectrum & Attenuation Display**: 2048-point Pre/Post FFT spectrum, focus band highlight, 6-band resonance markers, live dynamic attenuation curve, and direct OLED drag gestures (drag horizontally for Focus Frequency, vertically for Threshold, or drag LOW/PRES/AIR sensitivity nodes in Resonance/Spectral modes with proper host automation gestures).
- **v2 Engine & Studio Workflow**:
  - JUCE 8 AU `ParameterID(v1)` compatibility, `CachedParam` zero-lookup RT audio, and native **Mono-in → Stereo-out** bus handling.
  - Tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, **16 Factory Presets** with in-overlay `PresetBrowser` (including inline rename), `SafePointer` async dialogs, A/B compare, order-fixed `UndoManager` Undo/Redo, and 75%–150% UI scaling.

## Build & Verification

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

Formats: **VST3**, **AU** (`com.nbundleaudio.ndeess`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

Run the offline DSP verification suite and render a 2× Retina UI screenshot:

```bash
./JUCE/build/nDeEssAnalysis_artefacts/Release/nDeEssAnalysis
./JUCE/build/nDeEssAnalysis_artefacts/Release/nDeEssAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nDeEssAnalysis`)**: **12/12 PASS**.

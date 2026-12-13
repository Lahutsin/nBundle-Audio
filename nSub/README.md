# nSub — Sub-Bass Generator & Psychoacoustic Enhancer

![nSub UI](docs/Plugin.png)

**nSub** is a studio-grade, phase-coherent sub-bass generator and psychoacoustic low-end enhancer from **nBundle Audio**, crafted in JUCE with the signature **Obsidian & Champagne Gold** design language.

## Features

- **Sub-Octave Generator (30–100 Hz)**:
  - Band-limited low-frequency extractor (`Crossover Freq` 35–140 Hz) feeds a hysteresis-stabilized zero-crossing flip-flop sub-octave divider, envelope follower, and 4th-order Butterworth lowpass smoothing filter (`Sub LP` 35–110 Hz, `Sub Level` 0–100%) for pure, click-free sub-octave weight.
- **Psychoacoustic Upper Harmonics (MaxxBass / RBass style)**:
  - Generates controlled 2nd, 3rd, and 4th harmonics from the low-end band (`Harmonics` 0–100%, `Odd / Even` morph from -100% Warm Even H2 to +100% Punchy Odd H3/H4).
  - Strictly band-limited above the crossover frequency and below `Ceiling` (120–450 Hz) so bass translates clearly on laptops, phones, and small monitors.
- **Low-End Control**:
  - `Punch / Tightness` (0–100% low-end transient shaping + tightened sub decay envelope).
  - `Sub Mono` toggle forces everything below `Crossover Freq` to pure mono via a phase-aligned 4th-order Linkwitz-Riley (LR4) split.
  - `Sub-Sonic HPF` (18–45 Hz, 24 dB/oct Butterworth rumble filter with dedicated `HPF 24dB` toggle).
- **Live OLED Low-End Spectrum Visualizer**:
  - Zoomed 20 Hz – 400 Hz 8192-point FFT spectrum (Pre in muted slate vs Post in warm coral/champagne gold) with crossover vertical marker, HPF cut region, and real-time `SUB OCT` & `HARMONICS` activity meters.
- **Mastering Workflow**:
  - `Solo Low` (audition generated sub + harmonics), `Delta` (`wet - dry`), 1:1 ITU-R BS.1770-4 K-weighted `Auto-Gain`, `Mix`, `Output`, 14 factory presets across 5 categories, overlay Preset Browser, A/B compare, Undo/Redo, and 75%–150% UI scaling.

## Build (macOS VST3 & AU)

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

## Offline DSP Verification & Screenshot

```bash
./JUCE/build/nSubAnalysis_artefacts/Release/nSubAnalysis
./JUCE/build/nSubAnalysis_artefacts/Release/nSubAnalysis --screenshot docs/Plugin.png
```

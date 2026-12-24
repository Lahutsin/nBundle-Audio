# nSub — Sub-Bass Generator & Psychoacoustic Enhancer

![nSub UI](docs/Plugin.png)

**nSub** is a studio-grade, phase-coherent sub-bass generator and psychoacoustic low-end enhancer from **nBundle Audio** (VST3 / AU / CLAP), crafted in C++17 / JUCE with the signature **Obsidian & Champagne Gold** design language.

## Features

- **3 Sub-Bass Synthesis Engines (`DIVIDER` / `PLL SYNTH` / `RESONATOR`)**:
  - Band-limited low-frequency extractor (`Crossover Freq` 35–140 Hz) with **anti-aliased YIN pre-filter**, selectable **`DIVIDER`** (hysteresis-stabilized sub-octave divider), genuine 2nd-harmonic phase-locked **`PLL SYNTH`**, and tuned **`RESONATOR`** modes, smoothed through a 4th-order Butterworth lowpass (`Sub LP` 35–110 Hz, `Sub Level` 0–100%).
  - **`Sub Phase` (`0–360°`) & Quadrature `AUTO PHASE`**: Frequency-doubled quadrature phase alignment for sub-octave modes (`corr +0.827`; Resonator `+0.968`) eliminates sub/fundamental cancellation automatically.
- **ADAA1 Psychoacoustic Upper Harmonics (MaxxBass / RBass style)**:
  - Anti-aliased **ADAA1** harmonic generator produces controlled 2nd, 3rd, and 4th harmonics from the low-end band (`Harmonics` 0–100%, `Odd / Even` morph from -100% Warm Even H2 to +100% Punchy Odd H3/H4, plus `Harmonic Tilt` -100% to +100%).
  - Strictly band-limited above the crossover frequency and below `Harmonic Ceiling` (120–450 Hz) so bass translates clearly on laptops, phones, and small monitors.
- **Low-End Sculpting & Real-Time Efficiency**:
  - `Punch / Tightness` (0–100% transient shaping), `Sub Tight` (0–100% sub decay tightening), `Sub Limiter` (-12..0 dB), and `Orig Bass` (-12..0 dB) balance control.
  - `Sub Mono` toggle forces everything below `Crossover Freq` to pure mono via a phase-aligned 4th-order Linkwitz-Riley (LR4) split; `Sub-Sonic HPF` (18–45 Hz, 24 dB/oct Butterworth rumble filter with dedicated `HPF 24dB` toggle).
  - Zero per-sample `exp()`, `CachedParam` zero-lookup RT audio, and Mono-in → Stereo-out bus handling.
- **Live OLED Low-End Spectrum Visualizer & Flagship v2 UI**:
  - Zoomed 20 Hz – 400 Hz 8192-point FFT spectrum (Pre in muted slate vs Post in warm coral/champagne gold) with crossover vertical marker, HPF cut region, real-time `SUB OCT` & `HARMONICS` activity meters, and IEC **`MeterBridge` v2** (peak-hold & clip pill).
  - Shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI, lifecycle-safe `UndoManager`, `Solo Low`, `Delta` (`wet - dry`), 1:1 ITU-R BS.1770-4 K-weighted `Auto-Gain`, `Mix`, `Output`, **16 factory presets**, overlay `PresetBrowser` with inline rename, A/B compare, and 75%–150% UI scaling.

## Build (VST3 / AU / Optional CLAP)

Builds VST3, AU (macOS), guarded optional CLAP (when `Common/clap-juce-extensions` is present), and `nSubAnalysis`:

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

## Offline DSP Verification & Screenshot

```bash
./JUCE/build/nSubAnalysis_artefacts/Release/nSubAnalysis
./JUCE/build/nSubAnalysis_artefacts/Release/nSubAnalysis --screenshot docs/Plugin.png
```

Latest verified results: **14/14 PASS** (quadrature `AUTO PHASE` `corr +0.827` / Resonator `+0.968`, **`1.61%`** CPU).

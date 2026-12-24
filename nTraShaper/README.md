# nTraShaper — Multiband Transient Shaper

**nTraShaper** is a studio-grade single-band and 3-band transient shaper (VST3 / AU / CLAP) built with C++17 / JUCE as part of the **nBundle Audio** suite.

![nTraShaper UI](docs/Plugin.png)

## Features
- **Single & 3-Band `TptSvf64` Linkwitz-Riley 4th-Order Crossover**: Phase-coherent `TptSvf64`-based `LinkwitzRiley3Band` splitting (`Low Xover` 60–600 Hz, `High Xover` 1.2–8 kHz) with click-free mode crossfading and `STEREO`, `M-S`, and `DUAL` channel modes (plus Mono-in → Stereo-out bus handling).
- **Dual-Envelope Differential Transient Detector**: Per-band fast/medium/slow envelope tracking with `Attack` (-100% to +100%), `Sustain` (-100% to +100%), `Gain` (-12 to +12 dB), `Shape` (`TIGHT / NORM / LOOSE`), `Solo`, `Mute`, independent global `Speed` & `Sustain Speed`, dynamic spectral `Attack Tilt` & `Sustain Tilt` (`-6..+6 dB`), and external sidechain (`EXT SC`) with `SC HPF` (20–1000 Hz) & `SC LPF` (1–20 kHz).
- **Oversampled Output Stage & Click-Free Lookahead**:
  - Click-free slewed `Lookahead`, 2x oversampled ADAA1 `Soft Clip` (adjustable `Clip Ceiling` `-12..0 dBFS`) with exact PDC & dry alignment (`DELTA -139.99 dB`), ITU-R BS.1770-4 K-weighted 1:1 `Auto-Gain`, `Mix` (0–100%), `Output` trim (-12 to +12 dB), and `CachedParam` zero-lookup RT audio.
- **Atomic SPSC OLED Display & Flagship v2 Workflow**:
  - Lock-free atomic SPSC scope driving the real-time input vs. shaped output scrolling waveform with live Attack & Sustain gain-curve overlay and IEC **`MeterBridge` v2** (peak-hold & clip pill).
  - Shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI, lifecycle-safe `UndoManager`, **14 Factory Presets** across `Drums & Snare`, `Kick & Bass`, `Drum Bus`, `Guitars & Plucks`, and `Mix & Room` in the overlay `PresetBrowser` (with inline rename), A/B compare, and UI scaling (75%–150%).

## Build & Verification

Builds VST3, AU (macOS), guarded optional CLAP (when `Common/clap-juce-extensions` is present), and `nTraShaperAnalysis`:

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
./JUCE/build/nTraShaperAnalysis_artefacts/Release/nTraShaperAnalysis
```

Latest verified results: **14/14 PASS** (2x OS Soft-Clip `DELTA -139.99 dB`).

# nTraShaper — Multiband Transient Shaper

**nTraShaper** is a studio-grade single-band and 3-band transient shaper built with JUCE as part of the **nBundle Audio** suite.

![nTraShaper UI](docs/Plugin.png)

## Features
- **Single & 3-Band Linkwitz-Riley 4th-Order Crossover**: Phase-coherent 3-band splitting (`Low Xover` 60–600 Hz, `High Xover` 1.2–8 kHz) with click-free mode crossfading.
- **Dual-Envelope Differential Transient Detector**: Stereo-linked fast/medium/slow envelope tracking per band with `Attack` (-100% to +100%), `Sustain` (-100% to +100%), `Gain` (-12 to +12 dB), `Solo`, `Mute`, and global `Speed / Punch` control.
- **Output Stage**: Transparent ADAA1 `Soft Clip` (-0.3 dBFS ceiling), ITU-R BS.1770-4 K-weighted 1:1 `Auto-Gain`, `Delta` audition, `Mix` (0–100%), and `Output` trim (-12 to +12 dB).
- **OLED Scrolling Waveform Display**: Real-time input vs. shaped output waveform comparison with live Attack & Sustain gain curve overlay and stereo `IN / GR / OUT` LED metering.
- **14 Factory Presets** across `Drums & Snare`, `Kick & Bass`, `Drum Bus`, `Guitars & Plucks`, and `Mix & Room`, plus full A/B compare, Undo/Redo, and UI scaling (75%–150%).

## Build
```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

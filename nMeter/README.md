# nMeter — Studio Analyzer & Reference Player

![nMeter Studio Analyzer](docs/Plugin.png)

**nMeter** is a studio-grade audio analyzer, ITU-R BS.1770-4 loudness meter, real-time FFT spectrum analyzer with Tonal Balance target curves, stereo Goniometer/Phase Correlation scope, and loudness-matched Reference Track A/B player from **nBundle Audio**.

## Features

- **ITU-R BS.1770-4 Loudness & Dynamics**:
  - Momentary (400 ms), Short-Term (3.0 s), and two-stage gated Integrated LUFS with `RESET`.
  - 4× Catmull-Rom cubic interpolated True Peak (dBTP), RMS L/R, and PLR / Dynamic Range readout.
  - Configurable Target LUFS (`-24` to `-6 LUFS`) with color-coded target compliance feedback.
- **Real-Time FFT Spectrum Analyzer & Tonal Balance**:
  - 2048-point Hann-windowed FFT with selectable slope (`0`, `3.0`, `4.5 dB/oct`), speed (`Fast`, `Medium`, `Slow`), and Peak Hold.
  - Shaded Tonal Balance target corridors (`MODERN`, `MASTER`, `CLUB`, `WARM`, `OFF`) across Low, Low-Mid, High-Mid, and High bands.
  - Sapphire-blue Reference Track spectrum overlay alongside live mix in champagne gold.
- **Stereo Goniometer & Phase Correlation**:
  - Real-time 45°-rotated Lissajous vectorscope with M/S/L/R crosshairs.
  - Color-coded Phase Correlation meter (`-1 .. +1`), Stereo Width, and L/R Balance telemetry.
- **Reference Track Player & Monitor Check**:
  - Load WAV, AIFF, FLAC, or MP3 reference tracks (automatically resampled to host sample rate and swapped wait-free to the audio thread).
  - Click-free `REF A/B` crossfade, `PLAY/PAUSE`, `LOOP`, `Ref Gain` trim (`-18 .. +18 dB`), and automatic `MATCH` (matches Reference Integrated LUFS to Live Short-Term LUFS).
  - Phase-coherent LR4 `Audition Band` monitoring (`FULL`, `LOW`, `MID`, `HIGH`, `MONO`, `SIDE`).
- **12 Factory Presets**: Organized across `Streaming Targets`, `Mastering`, `Club & Bass`, and `Broadcast`.

## Build

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

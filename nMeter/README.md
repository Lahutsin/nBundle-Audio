# nMeter — Studio Analyzer & Reference Player

![nMeter Studio Analyzer](docs/Plugin.png)

**nMeter** is a studio-grade audio analyzer, ITU-R BS.1770-4 loudness meter, real-time FFT spectrum analyzer with Tonal Balance target curves, stereo Goniometer/Phase Correlation scope, and loudness-matched Reference Track A/B player from **nBundle Audio** (`VST3` / `AU` / optional `CLAP`).

## Features

- **ITU-R BS.1770-4 / EBU R128 Loudness & True Peak**:
  - Exact bilinear **`KWeightFilter`** driving Momentary (400 ms), exact 3.0 s EBU Tech 3341 Short-Term, and two-stage gated Integrated LUFS (`std::ceil` relative gate) with `RESET`, plus EBU R128 **LRA** (Loudness Range) and 30-second **Loudness History** view (`SPECTRUM` / `HISTORY`).
  - Exact symmetric 48-tap ITU-R BS.1770-4 **`TruePeak4xFir`** (4× polyphase FIR true-peak detector) with configurable ceiling (`-1.0 / -2.0 / -0.3 dBTP`), True Peak over counter, RMS L/R, and PLR / Dynamic Range readout.
  - Configurable Target LUFS (`-24` to `-6 LUFS`) with color-coded target compliance feedback.
- **Real-Time 4096-Point FFT Spectrum Analyzer & Tonal Balance**:
  - 4096-point Hann-windowed FFT with selectable slope (`0`, `3.0`, `4.5 dB/oct`), speed (`Fast`, `Medium`, `Slow`), Peak Hold, and optional **M/S Spectrum Overlay**.
  - Shaded Tonal Balance target corridors (`MODERN`, `MASTER`, `CLUB`, `WARM`, `OFF`) across Low, Low-Mid, High-Mid, and High bands.
  - Sapphire-blue Reference Track spectrum overlay alongside live mix in champagne gold.
- **Stereo Goniometer & Phase Correlation**:
  - Real-time 45°-rotated Lissajous vectorscope with M/S/L/R crosshairs.
  - Color-coded Phase Correlation meter (`-1 .. +1`), Stereo Width, and L/R Balance telemetry.
- **Reference Track Player & Monitor Check**:
  - Background `ThreadPool` decode for WAV, AIFF, FLAC, and MP3 reference tracks with automatic background resampling on host sample-rate change, `+16`-sample padded Lagrange resampler (zero over-read), clean EOF silence (zero DC hold), and wait-free atomic swap to the audio thread.
  - Click-free `REF A/B` crossfade (fully isolated so auditioning references never pollutes Live Mix Integrated LUFS or Max True Peak), `PLAY/PAUSE`, `LOOP` with draggable **Loop A/B** markers, `DAW SYNC`, `Ref Gain` trim (`-18 .. +18 dB`), and automatic `MATCH`.
  - DAW session persistence for the loaded reference file path and **Loop A/B** markers.
  - Click-free smoothed phase-coherent LR4 `Audition Band` monitoring (`FULL`, `LOW`, `MID`, `HIGH`, `MONO`, `SIDE`) and smoothed `Power` bypass, backed by `OutputSafetyGuard` with `safetyGuard.reset()`.
- **Flagship v2 UI & 12 Factory Presets**:
  - Tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, in-overlay `PresetBrowser` with inline rename, `SafePointer`-guarded async UI, safe `UndoManager` lifecycle order, zero UTF-8 mojibake, and guarded optional CLAP CMake.
  - 12 factory presets organized across `Streaming Targets`, `Mastering`, `Club & Bass`, and `Broadcast`.

## Build & Verify

```bash
cmake -S nMeter/JUCE -B nMeter/JUCE/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build nMeter/JUCE/build --config Release -j 6

# Run 4-test offline DSP verification suite (4 / 4 PASS)
./nMeter/JUCE/build/nMeterAnalysis_artefacts/Release/nMeterAnalysis

# macOS Audio Unit validation
auval -v aufx nMt1 NMTR
```

### Latest Verified Results (`nMeterAnalysis`)
- **4 / 4 PASS**: 1 kHz `-14 dBFS` LUFS & correlation accuracy, out-of-phase correlation (`-1.0`), `REF A/B` Live Mix loudness/True Peak isolation, and EBU R128 LRA / True Peak ceiling over counter / 4096-pt M/S FFT / History / Loop A-B seek.

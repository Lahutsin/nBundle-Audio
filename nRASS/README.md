# nRASS — Real-Time Acoustic & Spectral Suite

![nRASS Stereo Mix Frequency Analyzer](docs/Mix_Spectrum.png)

**nRASS** (**Real-Time Acoustic & Spectral Suite**) is an ultra-low-CPU **Stereo Mix Frequency Analyzer (`MIX SPECTRUM`)**, dual-channel **Transfer Function (`TRANSFER FN`)** analyzer, fractional-octave **RTA + Waterfall Spectrograph**, **Live Impulse Response (`ETC` / `RT60`)**, and **IEC 61672 SPL/LEQ** suite from **nBundle Audio** (`VST3` / `AU` / optional `CLAP`).

---

## Visual Tour & 5 Measurement Views

### 1. Stereo Mix Frequency Response Analyzer (`MIX SPECTRUM`)
Drop `nRASS` directly on any track or Master Bus — no sidechain or dual-mono routing needed. Analyzes full **`STEREO MIX (L+R)`**, **`MID`**, **`SIDE`**, and **`PEAK MAX`** across `20 Hz – 20 kHz` using the 7-stage multirate `MR-FFT` engine (`0.73 Hz` sub-bass resolution + `21 ms` fast transients), complete with **6 acoustic mix zones** (`SUB`, `BASS`, `LOW-MID`, `MID`, `PRESENCE`, `AIR`), a **Tonal Balance Target corridor**, automatic **top-3 resonance peak callouts**, `T1–T4` reference mix overlays, and a **Per-Frequency Stereo Phase Correlation** ribbon (`-1 .. +1`):

![Stereo Mix Frequency Analyzer](docs/Mix_Spectrum.png)

### 2. Dual-Channel Transfer Function — System & Chain EQ (`TRANSFER FN`)
Live 7-stage multirate **`MR-FFT`** $H_1(f) = \overline{G_{xy}} / \overline{G_{xx}}$ Magnitude (Champagne Gold), Coherence $\gamma^2(f)$ (`0–100%` Coral top trace), wrap-safe Phase (`-180°..+180°` Sky), and stored `T1` Before-EQ reference overlay:

![Transfer Function System Tuning](docs/Plugin.png)

### 3. Sub/Top Crossover Alignment, Inter-Instance `LINK BUS` & Interactive Cursor
Pre/Post DAW chain or PA Sub (`T1`) + Top (`T2`) crossover alignment over lock-free **`LINK RX <- BUS A`** (zero sidechain routing), showing phase dispersion, Coherence Blanking, and the interactive crosshair readout (`Hz + Musical Note | dB | Phase | COH %`):

![Crossover Alignment & Interactive Cursor](docs/TransferFn_Cursor.png)

### 4. Fractional-Octave RTA + Scrolling Waterfall Spectrograph (`RTA + SPECTRO`)
AES17 sine-calibrated and pink-noise-flat `1/24`-octave RTA (`MEAS`, `REF OVERLAY`, `Peak Hold`) paired with a real-time scrolling color **Spectrograph** waterfall highlighting moving formants and narrow stage feedback rings:

![RTA and Waterfall Spectrograph](docs/RTA_Spectrograph.png)

### 5. Live Impulse Response, Logarithmic ETC & Schroeder RT60 (`LIVE IR / ETC`)
Welch-averaged Wiener deconvolution (`-50..+200 ms`, up to `~68 m` acoustic distance) showing linear $h(t)$, logarithmic **ETC (`0..-60 dB`)** early reflections, **Schroeder Backward Integration** decay curve, and live **`Δt` / Distance / `EDT` / `RT60` / Polarity** telemetry:

![Live Impulse Response, ETC & Schroeder RT60](docs/LiveIR_ETC.png)

### 6. Concert SPL & 1m / 15m Sliding LEQ Compliance Logger (`SPL + LEQ`)
Exact bilinear IEC 61672-1 **A-Weighting**, **C-Weighting**, and **Z-Weighting** (`FAST dBA`, `FAST dBC`, `LAeq 1m`, `LAeq 15m`, `LCeq`, `Peak dBC`) with acoustic `SPL CAL` offset (`70–140 dB SPL @ 0 dBFS`), configurable **SPL Alarm Threshold & Exposure Tracker**, and one-click **CSV Compliance Export** (`exportSplLogCsv()`):

![SPL and LEQ Compliance Mode](docs/SPL_LEQ.png)

### 7. Unified Overlay Preset Browser (`FACTORY` & `USER` XML Presets)
12 factory presets across `Mix Analyzer`, `System Tuning`, `Plugin Chain`, `Spectrum`, `Acoustics`, `Compliance`, and `Calibration`, plus favourites, search, and inline user preset rename/delete:

![nRASS Overlay Preset Browser](docs/PresetBrowser.png)

---

## Key Features

- **7/8-Stage Multirate Multi-Resolution Dual-FFT Engine (`MR-FFT`, `< 0.75%` Total CPU)**:
  - Off-thread octave-decimated multirate filterbank (`1024-pt` Hann FFTs across 7 stages at `44.1/48 kHz` and 8 stages at `88.2–192 kHz`), delivering **`0.73 Hz` low-frequency resolution** down to `20 Hz` simultaneously with **`21.3 ms` fast high-frequency tracking** up to `20 kHz`.
  - Native **481-point `1/48`-octave logarithmic grid** (`20 Hz – 20.48 kHz`) with $O(N)$ fractional-octave banding/smoothing (`1/48`, `1/24`, `1/12`, `1/6`, `1/3` oct).
  - Real-time audio thread performs **zero FFTs, zero locks, and zero allocations** (`0` samples latency, bit-transparent passthrough when Signal Generator is `OFF`).
- **Stereo Mix M/S + 4 Dual-Channel Routing Modes**:
  - **`MIX SPECTRUM`** automatically analyzes Stereo `Mid/Side` and total `L+R` mix energy + per-band stereo correlation on any track or master bus.
  - **`L/R SPLIT`**, **`EXT SC`**, **`LINK TX`**, and **`LINK RX` (`BUS A–D`)** handle dual-channel Transfer Function and Live IR measurements across hardware loops, sidechains, or multi-instance plugin chains.
- **Multi-Mic Spatial Averaging & Target Curves (Smaart-Class System Alignment)**:
  - **Spatial Averaging (`computeSpatialAverage` / `captureSpatialAverageTrace`)**: Combines multiple stored microphone captures (`T1–T4`) in **Power / Magnitude** or **Complex Vector** averaging modes.
  - **Acoustic Target Curves (`buildTargetCurve`)**: Reference overlays for `Flat`, `Harman`, and `Live PA Tilt` (`+3.9 dB` LF / `-3.2 dB` HF).
- **Built-in Signal Generator**:
  - `OFF`, Paul Kellet `PINK`, `WHITE`, `SINE` (`20 Hz – 20 kHz`), and periodic exponential `SWEEP` with `GEN->REF` internal reference feed, protected by `OutputSafetyGuard`.

## Build & Verify

```bash
cmake -S nRASS -B nRASS/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nPhase/build/_deps/juce-src
cmake --build nRASS/build --config Release -j 2

# Run 11-gate offline DSP & CPU benchmark verification suite
./nRASS/build/nRASSAnalysis_artefacts/Release/nRASSAnalysis

# Regenerate all 7 2x Retina documentation screenshots
./nRASS/build/nRASSAnalysis_artefacts/Release/nRASSAnalysis --gallery nRASS/docs

# macOS Audio Unit validation
auval -v aufx nRs1 NBUD
```

### Verified Results (`nRASSAnalysis`)

- **All 11 / 11 DSP & CPU gates PASS** (`Passthrough & Generator`, `Multi-Resolution Transfer Function`, `Coherence Estimator`, `Delay Finder & Alignment`, `Fractional-Octave RTA`, `SPL IEC 61672 & Live IR RT60`, `Inter-Instance LINK TX -> RX`, `Full Engine CPU Benchmark: 0.137% of 1 core @ 48 kHz`, `Stereo Mix Spectrum Analyzer`, `Multi-Mic Spatial Averaging (Power & Complex)`, and `1m/15m LAeq SPL Logger + Alarm Exposure + CSV Export + Target Curves`).

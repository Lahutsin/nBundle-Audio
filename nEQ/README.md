# nEQ — Mastering Dynamic EQ

**nEQ** is a flagship mastering and bus dynamic equalizer (VST3 / AU / CLAP) built in C++17 / JUCE, combining 64-bit analog-matched cramping-free filters, per-band bipolar Dynamic EQ, 6 circuit topologies with ADAA1 saturation, 3 selectable phase modes (`MIN / NAT / LIN` with background worker-thread Linear-Phase FFT), and an Obsidian & Champagne Gold interface with an interactive OLED curve & live RTA analyzer.

![nEQ plugin UI](docs/Plugin.png)

## Highlights

- **6 Circuit Topologies**:
  - `CLEAN` — Mastering Precision (symmetric Vicanek analog-matched curves, 0% saturation)
  - `BRI-E` — British E-Series Console (resonant shelf shoulder, ADAA1 console sheen with `ThiranHalfSampleDelay` phase alignment)
  - `BRI-G` — British G-Series Black (assertive proportional-Q, tight console punch)
  - `USA` — American Proportional-Q (gain-dependent Q narrowing + 2520/transformer punch)
  - `CL-A` — Class-A Inductor Warmth (smooth inductor mids + LF-weighted transformer bloom)
  - `AIR` — Passive Tube / Air Band (wide silky top-end air shelf + ADAA1 triode harmonic polish)
- **3 True Phase Modes**:
  - `MIN` — Zero-latency analog-matched minimum phase (0 samples latency at 1x, zero Nyquist cramping)
  - `NAT` — Oversampled Natural Phase (≥2x oversampling for textbook analog magnitude & phase)
  - `LIN` — True Linear Phase with selectable resolution (`LOW / MED / HIGH`: 2048 / 4096 / 8192-pt FFT, 1025–4097 taps). Kernel synthesis runs on a dedicated **background worker thread** with lock-free **triple-buffer swap** (parameter-sweep max audio block `0.15 ms`) and steady-state OLA crossfade + zero-latency dynamic delta
- **Per-Band Bipolar Dynamic EQ (`LF / LMF / HMF / HF`)**:
  - Dedicated band-tuned sidechain detectors with frequency-adaptive musical ballistics, 6 dB soft knee, and optional external sidechain (`EXT SC`)
  - `Thresh` (`-48..0 dB`) and bipolar `Range` (`-12..+12 dB`) for both dynamic attenuation (de-essing, de-mudding) and dynamic upward expansion (punch, transient lift)
  - Per-band `ST / M / S` placement (including dual-mono per-band M/S routing) and stereo-linked detection in `L/R LINK` mode
- **Pro-Q 4 Class Spectral Dynamics, 20-Band Precision Bank & Cross-Instance Hub**:
  - **WOLA STFT Spectral Dynamics Engine** (`spectralDynDepth`, `spectralDynThresh`, `spectralDynLowHz`, `spectralDynHighHz`): 1024-pt 75%-overlap Hann WOLA per-bin resonance suppressor (`0 smp` latency & `0%` CPU when off, `768 smp` auto-PDC when active).
  - **20-Band Expandable Precision EQ Bank**: 4 classic dynamic bands + 16 extra `TptSvf64` precision bands (`Bell`, `LowShelf`, `HighShelf`, `Notch`, `BandPass`, `AllPass`, `Tilt`) with independent per-band `ST / M / S` routing.
  - **Lock-Free Cross-Instance `InstanceHub`**: Shared 64-track instance list publishing 32-band live spectra with automatic inter-track **Collision Detection** (`getActiveInstances()`, `computeCollisions()`).
- **Full Mastering Feature Set & RT-Safe Engine**:
  - Zero-allocation `CachedParam` audio path (eliminating 74 per-block `juce::String` allocations) and Mono-in → Stereo-out bus handling
  - Dedicated `HPF` (`10..350 Hz`) and `LPF` (`4..30 kHz`) with `6 / 12 / 18 / 24 dB/oct` Butterworth slopes
  - Dual-channel `L/R` & `M/S` operation, `LINK` enforced at DSP level, `Stereo Width` (`0..200%`), explicit `Drive` (`0..100%`) with ADAA1 + `ThiranHalfSampleDelay` + DC blocker
  - `1x / 2x / 4x / 8x` oversampling, latency-aligned BS.1770-4 K-weighted `AUTO` gain, latency-aligned `DELTA` audition (`-180 dB` `MIN` / `-143 dB` `LIN`), latency-aligned Linear-Phase per-band `SOLO`, `-0.3 dBFS` ADAA1 `CLIP` ceiling, `A/B` compare, lifecycle-safe `UNDO / REDO`, and `75% – 150%` UI scaling
- **Interactive OLED EQ Curve, Live RTA & v2 Workflow**:
  - Real-time Pre/Post 2048-point FFT spectrum, static & live moving Dynamic EQ curves, draggable band nodes with DAW automation change gestures (wheel = Q, Alt+wheel = Dynamic Range, double-click = reset, right-click = enable)
  - Rebased onto shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI, and in-overlay `PresetBrowser` with inline rename
- **40 Embedded Curated Studio Presets**:
  - Organized into 7 categories (`01 Mastering`, `02 Mix Bus`, `03 Vocals`, `04 Drums`, `05 Bass`, `06 Guitars & Keys`, `07 Dynamic & M-S`), embedded directly into the binary with archival `.neqpreset` files and User Preset `LOAD / SAVE` / inline rename.

## Project Layout

- `JUCE/` — CMake project (`nEQ` VST3/AU + guarded optional CLAP + `nEQAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NEQProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`), embedded presets (`PresetLibrary.h`)
- `Presets/` — Archival `.neqpreset` copies of the 40 curated studio presets
- `scripts/generate_presets.rb` — Preset library & C++ header generator
- `docs/validation-and-qa.md` — Engineering verification gates & host QA matrix

## Build & Install

```bash
cd /Volumes/DATA/Coding/nBundle-Audio/nEQ
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build -j8
```

Regenerate the 40 presets and embedded header:

```bash
ruby scripts/generate_presets.rb
```

## Offline DSP Analysis Harness

Run `nEQAnalysis` to verify 30 Hz / 1 kHz / 16 kHz frequency accuracy across `MIN / NAT / LIN`, bipolar Dynamic EQ cut/expand, DC-offset rejection across all 6 topologies, latency-aligned `DELTA` nulling, stereo-linked Auto-Gain image stability, and CPU headroom:

```bash
./JUCE/build/nEQAnalysis_artefacts/Release/nEQAnalysis
```

Latest verified results: **13/13 PASS** (0 failures, `DELTA` `-180 dB` `MIN` / `-143 dB` `LIN`, `SpecCut3k = -8.68 dB`, `ExtraBand12 = -12.00 dB`, `HubInst = 3`, `MaxColl = 0.98`, CPU `1.31%` MIN / `0.58%` LIN).

Render an updated 2x UI screenshot to `docs/Plugin.png`:

```bash
./JUCE/build/nEQAnalysis_artefacts/Release/nEQAnalysis --screenshot docs/Plugin.png
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for acceptance gates and host QA procedures.

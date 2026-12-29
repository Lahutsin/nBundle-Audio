# nConv — True-Stereo & Dual-IR Convolution Reverb / Cabinet Engine

**nConv** is a studio-grade True-Stereo convolution reverb and cabinet impulse-response engine (`VST3` / `AU` / optional `CLAP`) built in C++17 / JUCE for the **nBundle Audio** suite. Featuring 4-channel True Stereo convolution, Dual IR A+B morphing with custom WAV/AIFF/FLAC drag-and-drop, K-weighted LUFS Auto-Norm, anti-aliased IR time-stretching, a 64-bit 5-stage Tail EQ, and coherent tail modulation, nConv handles acoustic spaces, vintage plates, guitar/bass cabinets, and reverse sound design effortlessly.

![Plugin UI](./docs/Plugin.png)

## Key Features

- **8 Built-In Studio IRs (True Stereo Spaces) + Dual Custom IR A+B**:
  - Built-in library: 4-channel True Stereo `Studio Room`, `Concert Hall`, `EMT Plate`, plus `Spring Tank`, `4x12 V30 Cab`, `1x12 Tweed Cab`, `Bass 8x10 Cab`, and `Reverse Swell`.
  - **Dual IR Blending (`IR Blend` `0–100%`)**: Morph between any two built-in or custom loaded IRs (Slots A & B), with custom IRs preserved cleanly across A/B switches and folder prev/next stepping.
  - **4-Channel True Stereo & Paired L/R Auto-Detection**: Automatically engages full 4-channel True Stereo matrix convolution (`L → LL/LR`, `R → RL/RR`) for built-in True Stereo spaces, 4-channel WAV IRs, and paired `*_L.wav` / `*_R.wav` impulse files (`loadTrueStereoIrPair`).
- **IR Envelope, 3-Band Decay & ER/Late Shaping**:
  - **Pre-Delay** (`0–250 ms` or host tempo-synced `1/64`–`1/4`), **IR Start** (`0–50%`), **IR Length / Trim** (`10–100%`), **IR Attack** (`0–200 ms`), **IR Stretch** (`0.50x–2.00x`), **Decay** (`10–100%`), and **Reverse IR**.
  - **3-Band LR4 Frequency-Dependent Decay** (`decayLow`, `decayHigh`, `10–200%`) plus **ER / Late Split & Independent Gains** (`erSplitMs` `15–120 ms`, `erGainDb` `-24..+12 dB`, `lateGainDb` `-24..+12 dB`).
  - **Auto Norm**: ±24 dB K-weighted LUFS loudness normalization baked directly into the IR (`0.00 dB` level jump when auditing IRs).
- **64-Bit Tail EQ, Modulation & Dynamics**:
  - **5-Stage 64-Bit Tail EQ**: `HPF` (`20–800 Hz`), `Low Shelf` (`±12 dB` @ 220 Hz), `Mid Bell` (`±12 dB` @ 1.2 kHz), `High Shelf` (`±12 dB` @ 4.5 kHz), and `LPF` (`1–20 kHz`).
  - **Tail Mod** (`0–100%`), **Width** (`0–200%`), built-in **Ducking** (`0–100%`) with **External Sidechain** (`EXT SC`), **Mix** (`0–100%`), **Mix Lock**, **Kill Dry**, and **Output** (`-12..+12 dB`).
- **14 Factory Presets**:
  - Organized across `Acoustic Spaces`, `Plates & Springs`, `Cabinets`, and `Creative & Reverse`.

## DSP Architecture

- **Off-Thread `IrWorkerThread` Synchronization**: All IR generation, file decoding, resampling, stretching, and LUFS normalization execute on a dedicated background worker safely synchronized with `prepare()` — zero audio-thread stalls or allocations.
- **Non-Uniform Partitioned Convolution & PDC**: Dual `juce::dsp::Convolution` engines (512-sample base partition) with automatic host latency reporting via `AsyncLatencyReporter`.
- **16-Tap Blackman-Sinc Anti-Aliased Resampling & Stretch**: Preserves high-frequency clarity without aliasing when sample-rate converting or time-stretching IRs (`0.50x–2.00x`).
- **Glitch-Free Pre-Delay & Coherent Series Tail Mod**: Smooth interpolated stereo pre-delay and series pitch-drift tail modulation with zero comb-filtering artifacts.
- **Real-Time & Bus Safety**: `CachedParam` zero-lookup RT parameter reads and native **Mono-in → Stereo-out** bus handling.

## UI & Workflow

- **Obsidian & Champagne Gold `nbundle::LookAndFeel`**: Tactile hardware-inspired controls, `TooltipWindow` hover hints, and IEC **MeterBridge v2**.
- **Interactive OLED IR Waveform & Tail EQ Display**: Drag-and-drop custom IR files directly onto the OLED, drag Start/End trim handles and EQ curves with proper host automation gestures, and monitor live True Stereo / Custom IR status.
- **Studio Workflow**: Searchable in-overlay **PresetBrowser** with inline preset rename, `SafePointer`-guarded async file dialogs, **A/B compare**, order-fixed `UndoManager` **Undo/Redo**, and **75%–150%** UI scaling.

## Build & Verification

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.nconv`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build build --config Release -j 4
```

Run the offline DSP verification suite and render a 2× Retina UI screenshot:

```bash
./build/nConvAnalysis_artefacts/Release/nConvAnalysis
./build/nConvAnalysis_artefacts/Release/nConvAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nConvAnalysis`)**: **16/16 PASS**, **`2.24%` CPU** (True Stereo 4-ch spaces, 3-band LR4 decay, paired `*_L`/`*_R` WAV auto-loader).

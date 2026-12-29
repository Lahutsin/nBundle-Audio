# nAmp — Studio Guitar & Bass Tube Amp Simulator + Dual Cabinet IR Mixer

**nAmp** is a flagship studio guitar and bass amplifier simulator, overdrive pedal, and dual cabinet IR mixer (`VST3` / `AU` / optional `CLAP`) built in C++17 / JUCE for the **nBundle Audio** suite. Running **4× oversampled** (`2x / 4x HQ` selectable with exact integer host PDC), nAmp pairs a precision high-gain noise gate and Tube Screamer overdrive with 5 distinct multi-stage tube amp topologies, virtual power-amp tube saturation and supply sag, and a zero-latency dual minimum-phase studio cabinet IR engine with custom WAV loading and stereo room ambience.

![Plugin UI](./docs/Plugin.png)

## Key Features

- **Native `.nam` (Neural Amp Modeler) Engine + Pre/Post Pedalboard + Chromatic Tuner**:
  - **Zero-Dependency Native `.nam` Loader (`NamEngine.h`)**: Loads standard **Neural Amp Modeler (`.nam`)** JSON captures supporting both **LSTM** and **WaveNet** dilated causal Conv1D architectures (`loadNamFile`, `loadNamJsonString`, wait-free audio-thread swap), routing cleanly through the interactive Tone Stack, 4096-tap Dual Cab IR, and Post-FX Pedalboard.
  - **Pre/Post Pedalboard (APVTS)**: Pre-FX **Studio Compressor** (`compOn`, `compAmt`), **Tube Screamer Overdrive**, Post-FX **Stereo Analog Chorus** (`chorusOn`, `chorusMix`), and Post-FX **Stereo Tape Ping-Pong Delay** (`delayOn`, `delayMs`, `delayFb`, `delayMix`).
  - **Built-In Chromatic Guitar Tuner (`getTunerReading()`)**: High-precision YIN/CMNDF autocorrelation DI tuner (`A2 = 110.000 Hz`, `0.004 ct` accuracy).
- **Pre-FX Input Stage (Noise Gate + Tube Screamer Overdrive)**:
  - **Precision Guitar Noise Gate** (`-80..-20 dB`, 1 ms attack / 15 ms hold / 45 ms release, 4 dB hysteresis) voiced specifically for tight high-gain palm mutes (`44.15 dB` hiss suppression, `0.00 dB` pick transient loss).
  - **Tube Screamer Overdrive Pedal** (`OD ON`, `Drive`, `Tone`, `Level`): classic 720 Hz bass-tightening HPF (`16.6 dB` sub tightening) + asymmetric soft diode clipping (`AdaaTanh`) + 850 Hz mid-hump tone shaper.
- **5 Distinct Multi-Stage Tube Amp Topologies**:
  - `Tweed Clean` — American Blackface/Tweed sparkling 2-stage 12AX7 + lush clean headroom (`5.8%` THD).
  - `Brit Crunch` — Marshall Plexi/JCM800 3-stage harmonic grind + cathode-follower compression (`28.5%` THD).
  - `Modern High-Gain` — 5150/Rectifier 4-stage cascaded triode saturation with inter-stage tight RC coupling & 39k cold-clipper asymmetry (`38.3%` THD, fizz-free metal chug).
  - `Boutique Vox` — Class-A EL84 top-boost chime with rich 2nd-harmonic sparkle (`17.1%` THD, `6.0%` H2).
  - `Bass SVT` — Ampeg SVT-inspired 6550 tube stack with full 60 Hz fundamental preservation (`+1.0 dB` @ 60 Hz) and Ultra-Lo/Hi character.
  - **Full Amp Controls**: `Gain`, `Bass`, `Mid`, `Treble`, `Presence`, `Depth` (NFB speaker resonance), `Master` (drives virtual **Power Amp Tube Saturation + Power Supply Sag**), and `Bright` cap switch.
- **4096-Tap Hybrid FFT Dual Cabinet IR Mixer + Stereo Room Mic**:
  - **6 Procedurally Synthesized Minimum-Phase Studio Cabinet IRs** + full **4096-tap zero-latency Hybrid Direct + FFT Convolver** for long custom room/cab WAV IRs with **Stereo Spread**.
  - **Custom WAV/AIFF/FLAC User IR Loader** for both **Cab A** and **Cab B** (drag-and-drop onto OLED or `LOAD A`/`LOAD B`, persisted cleanly in DAW session & preset XML).
  - **Dual Cab Blend (`0–100%`)**, per-cab `HPF` (`40–300 Hz`), per-cab `LPF` (`3–16 kHz`), `Mic Air`, `Cab B Phase Invert (180 deg)`, `Cab On/Off` bypass (for pairing with external IRs / `nConv`), and **Stereo Studio Room Mic** (`0–100%`).
- **16 Curated Factory Presets**:
  - Clean: `American Sparkle Clean`, `Jazz Warm Neck`, `Edge of Breakup`, `Shoegaze Room Clean`, `Boutique AC Chime`, `Funky Clean Comp`.
  - Crunch: `Brit Plexi Crunch`, `Classic Rock Rhythm`, `80s Lead Sustain`, `Blues Driver Grit`.
  - High-Gain: `Modern Metal Tight`, `Djent Boosted Gate`.
  - Bass: `SVT Rock Bass`, `Modern P-Bass Grind`, `Sub Vintage 1x15 Bass`.
  - Utility: `DI Raw (Cab Off)`.

## DSP Architecture

- **2× / 4× HQ Oversampling & Exact Integer PDC**: `juce::dsp::Oversampling` half-band equiripple FIR with `useIntegerLatency = true` (`38` samples at 4× HQ), `AsyncLatencyReporter` lock-free PDC reporting, and click-free PDC-matched Power Bypass (`0.00000 dB` magnitude error).
- **ADAA1 Anti-Aliased Tube & Diode Nonlinearities**: First-order antiderivative anti-aliasing (`AdaaTanh` for Overdrive diodes + cached-antiderivative `FastAdaaTriode` for 4-stage cascaded triodes & power tubes) + inter-stage DC blockers (`-65.6 dBFS` DC floor, `-140.0 dBFS` aliasing floor at 4× HQ).
- **Zero-Latency Direct FIR Cabinet Engine**: 4-way unrolled SIMD-friendly doubled-history direct convolver with click-free 12 ms crossfade on IR swap and real-cepstrum minimum-phase acoustic IR synthesis.
- **Mono-in → Stereo-out & Real-Time Safety**: Native `Mono → Stereo` guitar/bass DI routing into the stereo studio room mic, safe chunking of oversized host blocks (`2048 > 512`), `CachedParam` zero-lookup RT parameter reads, and `OutputSafetyGuard` speaker protection.

## UI & Workflow

- **1120 × 620 Obsidian & Champagne Gold `nbundle::LookAndFeel`**: Unified 46 px header (`nAmp`, Power, Preset Browser, A/B compare, Undo/Redo, `2x/4x HQ`, `CAB ON/OFF`, `75%–150%` UI scaling), `TooltipWindow`, and **MeterBridge v2**.
- **Interactive Amp & Cabinet OLED**: Displays combined Tone Stack + Dual Cab IR frequency response curve (`drawGlowingPath`), live post-amp output FFT spectrum, Gate Open/Shut LED, OD Active badge, Cab A/B blend readout, Power Tube Sag meter, drag-and-drop custom WAV loading, and draggable `CAB HPF` / `CAB LPF` handles with proper host automation gestures.

## Build & Verification

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.namp`, Manufacturer `NBUD`, Code `nAp1`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S /Volumes/DATA/Coding/nBundle-Audio/nAmp \
      -B /Volumes/DATA/Coding/nBundle-Audio/nAmp/build \
      -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nPhase/build/_deps/juce-src
cmake --build /Volumes/DATA/Coding/nBundle-Audio/nAmp/build --config Release --target nAmp_AU nAmp_VST3 nAmpAnalysis -j 6
```

Run the 12-gate offline DSP verification suite and render a 2× Retina UI screenshot:

```bash
./build/nAmpAnalysis_artefacts/Release/nAmpAnalysis
./build/nAmpAnalysis_artefacts/Release/nAmpAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nAmpAnalysis`)**: **12 / 12 PASS**, **`2.93%` RT CPU** (4× HQ full rig + `.nam` LSTM/WaveNet + 4096-tap Hybrid FFT Cab IR + Pedalboard + Chromatic Tuner).

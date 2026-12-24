# nGate — Precision Dynamic Gate, Expander & Ducker

Flagship zero-chatter dynamic gate, downward/upward expander, and sidechain ducker from the **nBundle Audio** suite (VST3 / AU / CLAP).

![nGate UI](./docs/Plugin.png)

## Features

- **4 Dynamics Modes**:
  - **`GATE`**: Surgical noise gate with independent `Threshold` (`-80..0 dB`), `Hysteresis` (`0..18 dB`), `Range` (`-80..+18 dB`), `Attack` (`0.05..100 ms`), `Hold` (`0..1000 ms`), and `Release` (`5..2000 ms`).
  - **`EXPANDER`**: Smooth variable-ratio (`1.2:1..10:1`) and soft-knee (`0..18 dB`) downward expander for natural vocal and drum room control.
  - **`UPWARD EXP`**: Upward expansion for transient lift, acoustic room bloom, and subtle detail enhancement.
  - **`DUCK GATE`**: Inverse gating for rhythmic sidechain pumping and voiceover ducking.
- **Dual Detection & Phase-Matched Split-Band Gating**:
  - **`LEVEL` / `TRANSIENT` Trigger Modes**: Standard level detection or differential fast/slow transient trigger for ghost-note snares and dense drum bleed rejection.
  - **Notch-Free `Split-Band Gate` (`150..4000 Hz`)**: Phase-matched 2-band `TptSvf64` 4th-order Linkwitz-Riley (`LR4`) crossover paired with a phase-matched dry allpass (`xoverErr = 0.0125 dB`), keeping drum body intact while clamping high-frequency cymbal bleed.
  - **Stereo Modes**: `LINKED`, `DUAL-MONO`, and `M-S` (Mid/Side) with per-channel envelope states.
  - **Dynamic Close (`Dyn Close`)**: Audio-rate trapezoidal TPT 1-pole lowpass filter that progressively darkens closing tails for natural bleed fade-outs.
- **Sidechain, Lookahead & MIDI**:
  - **Modulated `TptSvf64` Sidechain Filters**: `SC HPF` (`20..2000 Hz`) and `SC LPF` (`500..20000 Hz`) with switchable `12 / 24 dB/oct` Butterworth slopes, external sidechain (`EXT SC`), and latency-aligned **`SC LISTEN`** audition.
  - **4-Point Cubic Lookahead (`0..10 ms`)**: Catmull-Rom / 3-point Lagrange fractional-delay lookahead with async PDC reporting and latency-aligned **`DELTA`** audition, `Mix` (`0..100%`), and `Output` (`-12..+12 dB`).
  - **Bidirectional MIDI (`MIDI IN` / `MIDI OUT`)**: Trigger the gate from incoming MIDI notes or emit configurable note-on/off triggers (`0..127`) from gate openings without pass-through duplication.
- **Interactive OLED Display & Flagship v2 Workflow**:
  - Real-time scrolling **`GateOledDisplay`** showing input/output peaks, key level, gain-reduction curve, and draggable `Threshold` & `Hysteresis` handles with proper DAW automation gestures.
  - Shared **Obsidian & Champagne Gold** `nbundle::LookAndFeel` rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, IEC **`MeterBridge` v2** (peak-hold & clip pill), A/B compare, `UndoManager` lifecycle-safe Undo/Redo, `SafePointer` async UI, and persistent UI scaling (`75% / 100% / 125% / 150%`).
  - **16 Factory Presets** across 4 categories (`Drums & Percussion`, `Vocals & Voice`, `Guitars & Bass`, `Sidechain & Creative`) with full overlay **`PresetBrowser`** (inline rename, user save/load, and `importPreset`).

## DSP & Architecture

- `Source/Parameters.h` — Versioned APVTS parameter layout (`juce::ParameterID(id, 1)`).
- `Source/NGateProcessor.h/.cpp` — Allocation-free real-time DSP engine using `CachedParam` zero-lookup parameter reads, `TptSvf64` modulated sidechain and split-band crossover filters, 4-point cubic lookahead delay lines, and lock-free atomic history/metering snapshots.
- `Source/PluginProcessor.h/.cpp` — JUCE `AudioProcessor` supporting Mono, Stereo, Mono-in -> Stereo-out, external sidechain, bidirectional MIDI, `AsyncLatencyReporter`, and `OutputSafetyGuard`.
- `Source/PluginEditor.h/.cpp` — Flagship editor with `GateOledDisplay`, `nbundle::MeterBridge`, `nbundle::PresetBrowser`, and `TooltipWindow`.
- `CMakeLists.txt` — Builds VST3, AU (macOS), optional CLAP (guarded when `Common/clap-juce-extensions` is present), and the `nGateAnalysis` verification suite.
- `Analysis/AnalysisMain.cpp` — 16-gate offline DSP verification harness and 2x Retina UI screenshot renderer.

## Building & Verification

```bash
cmake -S nGate -B nGate/build -DCMAKE_BUILD_TYPE=Release
cmake --build nGate/build --config Release -j 4
```

`NGATE_COPY_PLUGIN_AFTER_BUILD` is `OFF` by default; pass `-DNGATE_COPY_PLUGIN_AFTER_BUILD=ON` to install built plug-ins into standard system folders.

### Offline Verification (`nGateAnalysis`)

```bash
./nGate/build/nGateAnalysis_artefacts/Release/nGateAnalysis
./nGate/build/nGateAnalysis_artefacts/Release/nGateAnalysis --screenshot nGate/docs/Plugin.png
```

Latest verified results: **16/16 PASS** (`Split-Band Gate` crossover error `0.0125 dB`, `0.29%` CPU).

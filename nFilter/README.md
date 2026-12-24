# nFilter

Flagship modulated dual-core creative filter plug-in from the **nBundle Audio** suite (VST3 / AU / CLAP).

![nFilter](docs/Plugin.png)

## Features

- **7 Filter Modes** (2x polyphase half-band IIR oversampled core):
  - **LP 24dB**: Nonlinear 4-pole Zero-Delay Feedback (ZDF) transistor ladder with bass compensation and smooth self-oscillation at 100% resonance.
  - **LP 12dB**, **HP 24dB** (staggered-Q 4-pole), **BP 12dB**, **NOTCH**: Energy-conserving nonlinear Cytomic TPT state-variable filter stages.
  - **COMB**: 4-point Hermite cubic fractional-delay comb resonator with sample-rate-scaled feedback damping and dual formant resonators.
  - **FORMANT**: Dedicated 3-band parallel ZDF SVF vocal tract vowel filter morphing smoothly across **A -> E -> I -> O -> U**.
- **Dual Filter Routing**: Run Filter A in **SINGLE**, **SERIAL** (`A -> B`), or **PARALLEL** (`A || B`) topologies with independent Filter B mode selection and **B Morph** (`-36` to `+36 st` offset).
- **Antialiased ADAA1 Saturation**: First-order antiderivative antialiased `tanh` drive selectable as **PRE**, **POST**, or **BOTH**.
- **Comprehensive Modulation Matrix**:
  - **LFO**: 5 waveforms (`Sine`, `Tri`, `Saw`, `Square`, `S&H`), free rate or host-PPQ-locked tempo sync, bipolar depth, and stereo phase offset (`0°–180°`).
  - **Envelope Follower & MIDI ADSR**: Bipolar depth, variable attack/release, internal or external sidechain detection, plus optional MIDI-triggered ADSR envelope.
  - **Polymetric 8-Step Sequencer**: 2–8 steps, tempo sync or free rate, smooth glide, and interactive click-and-drag step bars with DAW automation gestures.
  - **Transient Trigger Reset**: Rising-edge audio/sidechain transient detector with hysteresis and holdoff that resets LFO and step phase on hits.
  - **MIDI Control (`aumf` Music Effect)**: Sample-accurate key-tracking (`KEY TRK`), velocity-to-cutoff (`VEL`), LFO/step retrigger (`MIDI`), and MIDI ADSR (`MIDI ENV`).
- **Interactive OLED Display & Studio Workflow**:
  - Real-time frequency response plot with interactive **XY Filter Pad** (cutoff/resonance drag with DAW automation gestures), dual-filter curve overlay, and live 8-step sequencer bars.
  - Shared flagship **Obsidian & Champagne Gold** UI, **MeterBridge**, A/B compare, Undo/Redo, Mix Lock, 16 factory presets + user preset browser, and persistent UI scaling (`75% / 100% / 125% / 150%`).

## Architecture

- `JUCE/Source/Parameters.h` — Versioned APVTS parameter layout (`juce::ParameterID(id, 1)`).
- `JUCE/Source/NFilterProcessor.h/.cpp` — Real-time-safe, allocation-free 2x oversampled filter & modulation DSP engine with cached atomic parameter reads and oversized-block chunking.
- `JUCE/Source/PluginProcessor.h/.cpp` — JUCE `AudioProcessor` wrapper supporting Mono, Stereo, Mono-in -> Stereo-out, external sidechain, MIDI input, async PDC reporting, and `OutputSafetyGuard`.
- `JUCE/Source/PluginEditor.h/.cpp` — Flagship UI editor with `FilterOledDisplay`, `nbundle::MeterBridge`, `nbundle::PresetBrowser`, and `TooltipWindow`.
- `JUCE/Analysis/AnalysisMain.cpp` — Offline 14-gate DSP verification suite and 2x UI screenshot renderer.

## Building

```bash
cmake -S nFilter/JUCE -B nFilter/JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build nFilter/JUCE/build -j4
./nFilter/JUCE/build/nFilterAnalysis_artefacts/Release/nFilterAnalysis
```

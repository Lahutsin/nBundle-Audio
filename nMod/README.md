# nMod — Multi-Modulator (BBD Chorus / Dimension / Flanger / Phaser / Tremolo-AutoPan)

**nMod** is a studio-grade analog-modeled multi-modulation audio plugin by **nBundle Audio** (`VST3` / `AU` / optional `CLAP`), crafted in the unified *Obsidian & Champagne Gold* design language.

![nMod UI](docs/Plugin.png)

## Features

- **5 Analog-Modeled Modulation Engines**:
  - **CHORUS** — Juno-style 2/4/6/8-voice BBD chorus with authentic **pre/post-delay NE570 BBD compander topology**, warm HF rolloff, and subtle ADAA1 saturation.
  - **DIMENSION** — Classic cross-coupled stereo dimension widener with ultra-clean mono compatibility.
  - **FLANGER** — Classic jet & **Through-Zero Flanger (`TZF`)** built on an **exact causal 1-sample-corrected `FracDelayLine`** with true polarity-inverted null (`-23.4 dB` null), bipolar (`-95%..+95%`) feedback, and ADAA feedback limiting.
  - **PHASER** — 4/6/8/12-stage optical allpass phaser with warm resonance and click-free **`Barberpole Phaser` (`OFF` / `UP` / `DOWN`)** phase-wrap reset.
  - **TREMOLO** — Optical, tube-bias, & **Harmonic Tremolo** / stereo Auto-Pan with 0°–180° stereo phase spread.
- **Dynamic Modulation & Shaping**:
  - Selectable **LFO Shape** (`SINE`, `TRI`, `DRIFT`), **Manual / Center Freq** sweep, **Envelope Follower** (`ENV FOLLOW`, `ENV DUCK` invert, and **External Sidechain** `EXT SC`), plus free-running (`0.05..12 Hz`) or host-synced tempo divisions (`1/32` to `1/1`, including triplet & dotted).
- **Sub-Bass Mono Protection (`HPF`)** — High-pass crossover (`20..600 Hz`) keeps sub-bass clean, punchy, and centered in mono even at 100% wet mix.
- **Analog Warmth** — Authentic pre/post-delay NE570 BBD companding and dark HF rolloff paired with first-order Antiderivative Antialiased (`ADAA1`) tanh saturation.
- **Live OLED LFO & Phase Visualizer** — Real-time dual L/R LFO modulation curves, L/R Phase Lissajous scope, Analog Tone / Sub-HPF response graph, and **actual-SR OLED readout**.
- **v2 Engine & Studio Workflow**:
  - `CachedParam` zero-lookup RT audio and native **Mono-in → Stereo-out** bus handling.
  - Tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, **17 Studio Factory Presets** across *Chorus & Dimension*, *Flanger & Jet*, *Phaser & Swirl*, *Tremolo & Auto-Pan*, and *Synth & Guitars* with searchable in-overlay `PresetBrowser` (including inline rename), `SafePointer` async dialogs, A/B compare, order-fixed `UndoManager` Undo/Redo, and 75%–150% UI scaling.

## Building

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.nmod`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

### Offline Verification & UI Screenshot

```bash
./JUCE/build/nModAnalysis_artefacts/Release/nModAnalysis
./JUCE/build/nModAnalysis_artefacts/Release/nModAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nModAnalysis`)**: **14/14 PASS**.

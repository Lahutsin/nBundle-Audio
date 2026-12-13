# nMod — Multi-Modulator (BBD Chorus / Dimension / Flanger / Phaser / Tremolo-AutoPan)

**nMod** is a studio-grade analog-modeled multi-modulation audio plugin by **nBundle Audio** (VST3 / AU), crafted in the unified *Obsidian & Champagne Gold* design language.

![nMod UI](docs/Plugin.png)

## Features

- **5 Analog-Modeled Modulation Engines**:
  - **CHORUS** — Juno-style 2/4/6/8-voice BBD chorus with warm HF rolloff and subtle ADAA1 saturation.
  - **DIMENSION** — Classic cross-coupled stereo dimension widener with ultra-clean mono compatibility.
  - **FLANGER** — Through-zero / classic jet flanger with bipolar (`-95%..+95%`) feedback and ADAA feedback limiting.
  - **PHASER** — 4/6/8/12-stage optical allpass phaser with warm resonance.
  - **TREMOLO** — Optical & tube-bias tremolo / stereo Auto-Pan with selectable LFO wave shapes (`SIN`, `BIAS`, `TRI`, `CHOP`) and 0°–180° stereo phase spread.
- **Sub-Bass Mono Protection (`HPF`)** — High-pass crossover (`20..600 Hz`) keeps sub-bass clean, punchy, and centered in mono even at 100% wet mix.
- **Analog Warmth** — BBD dark high-frequency rolloff paired with first-order Antiderivative Antialiased (`ADAA1`) tanh saturation.
- **Tempo Sync** — Free-running LFO (`0.05..12 Hz`) or host-synced divisions (`1/32` to `1/1`, including triplet & dotted).
- **Live OLED LFO & Phase Visualizer** — Real-time dual L/R LFO modulation curves, L/R Phase Lissajous scope, and Analog Tone / Sub-HPF response graph.
- **15 Studio Factory Presets** across *Chorus & Dimension*, *Flanger & Jet*, *Phaser & Swirl*, *Tremolo & Auto-Pan*, and *Synth & Guitars*, with searchable overlay preset browser, A/B compare, Undo/Redo, and 75%–150% UI scaling.

## Building

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

### Offline Verification & UI Screenshot

```bash
./JUCE/build/nModAnalysis_artefacts/Release/nModAnalysis
./JUCE/build/nModAnalysis_artefacts/Release/nModAnalysis --screenshot docs/Plugin.png
```

# nClip — Mastering Clipper

![nClip UI](docs/Plugin.png)

**nClip** is an oversampled, aliasing-free mastering and bus clipper by **nBundle Audio** (VST3 / AU), crafted in the signature Obsidian & Champagne Gold aesthetic.

## Key Features

- **5 Studio-Grade Clipping Modes**:
  - **HARD**: Surgical brickwall clipper with variable C1 soft-knee transition.
  - **SOFT**: Smooth hyperbolic saturation with knee-shaped linear headroom.
  - **TUBE**: Asymmetric warm triode saturation (ADAA1 `tanh` + 5 Hz DC blocker) with safety ceiling catch.
  - **CUBIC**: Classic C1 cubic polynomial soft clipper (`u - (4/27)u³`) for punchy 3rd-harmonic density.
  - **MULTIBAND**: Phase-coherent 3-band 4th-order Linkwitz-Riley (`LR4`) crossover with independent **Low / Mid / High Drive** and adjustable **Low Xover** (60–500 Hz) & **High Xover** (1.5–8 kHz) — push drums and masters to massive loudness without low-end mud.
- **Linear-Phase Oversampling**: `1x`, `2x`, `4x`, `8x` half-band equiripple FIR oversampling with automatic latency compensation.
- **Latency-Aligned Delta Monitor**: Audition **only the clipped transient peaks** with phase-accurate dry/wet alignment.
- **K-Weighted 1:1 Auto-Gain**: ITU-R BS.1770-4 perceptual loudness matching so you can evaluate clipping tone without volume bias.
- **Live Scrolling OLED Waveform & Clipping Display**: Real-time pre-clip vs post-clip scrolling waveform, highlighted coral/amber clipped transients, symmetric Champagne Gold ceiling lines, live Clip/Max dB readouts, and stereo LED MeterBridge.
- **14 Factory Presets** across *Mastering*, *Drum Bus*, *Kick & Snare*, *Mix Bus*, and *Creative* categories, plus A/B compare, Undo/Redo, and scalable UI (75%–150%).

## Build Instructions

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build JUCE/build --config Release -j 4
```

### Offline Verification & Screenshot

```bash
./JUCE/build/nClipAnalysis_artefacts/Release/nClipAnalysis
./JUCE/build/nClipAnalysis_artefacts/Release/nClipAnalysis --screenshot docs/Plugin.png
```

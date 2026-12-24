# nClip — Mastering Clipper

![nClip UI](docs/Plugin.png)

**nClip** is an oversampled, aliasing-free mastering and bus clipper by **nBundle Audio** (VST3 / AU / CLAP), crafted in the signature Obsidian & Champagne Gold aesthetic.

## Key Features

- **5 Studio-Grade Clipping Modes**:
  - **HARD**: Surgical brickwall clipper with variable C1 soft-knee transition.
  - **SOFT**: Smooth hyperbolic saturation with knee-shaped linear headroom.
  - **TUBE**: Asymmetric warm triode saturation (ADAA1 `tanh` + 5 Hz DC blocker) with safety ceiling catch.
  - **CUBIC**: Classic C1 cubic polynomial soft clipper (`u - (4/27)u³`) for punchy 3rd-harmonic density.
  - **MULTIBAND**: Phase-coherent 3-band 4th-order Linkwitz-Riley (`LR4`) crossover with selectable **Multiband Curve** (`HARD / SOFT / TUBE / CUBIC`), independent **Low / Mid / High Drive**, per-band **Solo** & **Bypass**, adjustable **Low Xover** (60–500 Hz) & **High Xover** (1.5–8 kHz), and **ADAA1 multiband sum clipping** — push drums and masters to massive loudness without low-end mud.
- **Linear-Phase Oversampling & True Peak Protection**:
  - `1x`, `2x`, `4x`, `8x` half-band equiripple FIR oversampling with `maxBlockSize` chunking, `CachedParam` zero-lookup RT audio, and automatic latency compensation.
  - **`ThiranHalfSampleDelay`** allpass phase alignment (flat HF response instead of 11 kHz LPF droop) paired with 5-sample aligned ITU-R BS.1770-4 **`TruePeak4xFir`** strict ceiling catch (`Strict Ceiling`), `Gain Link`, and `L/R | M/S | LINKED` stereo modes plus Mono-in → Stereo-out bus handling.
- **Latency-Aligned Delta Monitor**: Audition **only the clipped transient peaks** with phase-accurate dry/wet alignment (`4x` OS `DELTA` `-74.80 dB`).
- **K-Weighted 1:1 Auto-Gain**: ITU-R BS.1770-4 perceptual loudness matching so you can evaluate clipping tone without volume bias.
- **Live Scrolling OLED Waveform & v2 Workflow**:
  - Real-time pre-clip vs post-clip scrolling waveform, highlighted coral/amber clipped transients, symmetric Champagne Gold ceiling lines, live Clip/Max dB readouts with click-to-reset peak hold, and IEC **`MeterBridge` v2** (peak-hold & clip pill).
  - Shared `nbundle::LookAndFeel` tactile rotary knobs (right-click numeric entry & tabular monospace readouts), `TooltipWindow`, `SafePointer` async UI, lifecycle-safe `UndoManager`, in-overlay `PresetBrowser` with inline rename, **14 Factory Presets** across *Mastering*, *Drum Bus*, *Kick & Snare*, *Mix Bus*, and *Creative* categories, A/B compare, and scalable UI (75%–150%).

## Build Instructions

Builds VST3, AU (macOS), guarded optional CLAP (when `Common/clap-juce-extensions` is present), and `nClipAnalysis`:

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --config Release -j 4
```

### Offline Verification & Screenshot

```bash
./JUCE/build/nClipAnalysis_artefacts/Release/nClipAnalysis
./JUCE/build/nClipAnalysis_artefacts/Release/nClipAnalysis --screenshot docs/Plugin.png
```

Latest verified results: **8/8 PASS** (`4x` OS `DELTA` `-74.80 dB`, **`2.83%`** CPU).

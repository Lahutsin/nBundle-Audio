# nVerb — Algorithmic & Hybrid Studio Reverb

**nVerb** is a studio-grade algorithmic reverb (VST3 / AU) built in C++17 / JUCE for the **nBundle Audio** suite. Engineered around an 8-channel orthonormal Hadamard Feedback Delay Network (FDN) with prime-length modulated delay lines, a 4-stage stereo input allpass diffuser network, a 6-tap stereo Early Reflections stage, per-line HF/LF damping, an octave-up granular Shimmer feedback path, built-in self-ducking, and a 64-bit 4-control Tail EQ, all wrapped in the signature Obsidian & Champagne Gold interface.

![nVerb plugin UI](docs/Plugin.png)

## Highlights

- **5 Reverb Algorithms**:
  - **`PLATE`** — Dense, fast-onset metallic silk ideal for lead vocals and snare drums
  - **`HALL`** — Lush, spacious concert geometry with natural early reflections and smooth late bloom
  - **`ROOM`** — Tight, intimate studio ambience with enhanced early reflections presence
  - **`CHAMBER`** — Warm, mid-sized acoustic stone/wood chamber
  - **`SHIMMER`** — Expansive ambient cavern with a dual-head Hann granular **+12 semitone** octave-up feedback loop
- **Studio-Grade Zero-Metallic DSP Architecture**:
  - **Stereo Pre-Delay** (`0..250 ms`) with **`SYNC`** toggle for host tempo-synced divisions (`1/32` to `1/4`)
  - **6-Tap Stereo Early Reflections** with cross-reflection imaging and mode-tailored spacing
  - **4-Stage Stereo Input Allpass Diffusers** with continuous `DIFFUSION` (`0..100%`)
  - **8-Channel Orthonormal Hadamard FDN** with mutually prime Catmull-Rom cubic-interpolated modulated delay lines (`DECAY` `0.2..20.0 s`, `SIZE` `20..150%`, `MOD RATE` `0.1..5.0 Hz`, `MOD DEPTH` `0..100%`)
  - **Per-Line HF/LF Damping** (`DAMPING` `1..20 kHz`) and click-free **`FREEZE`** infinite sustain mode
- **Built-In Self-Ducking (`MOD & DUCKING`)**:
  - Internal dry-signal envelope follower cleanly ducks the wet tail during active phrases (`DUCK` `0..100%`, `DUCK REL` `20..500 ms`) with a live amber ducking meter and OLED GR trace
- **64-Bit Tail EQ (`TAIL EQ`)**:
  - `HPF` (`20..800 Hz`), `LPF` (`1..20 kHz`), `LOW SHELF` (`-12..+12 dB` @ 250 Hz), and `HIGH SHELF` (`-12..+12 dB` @ 4 kHz), all plotted live on the OLED response curve
- **Output & Workflow**:
  - Mid/Side `WIDTH` (`0..200%`), equal-power `MIX` (`0..100%`), `KILL DRY` send mode, `A/B` compare, `UNDO / REDO`, `75% – 150%` UI scaling, and **16 Curated Factory Presets** across `Vocals`, `Drums & Rooms`, `Halls & Plates`, and `Ambient & Shimmer` with the unified overlay `PresetBrowser`.

## Build & Verify

```bash
cmake -S /Volumes/DATA/Coding/nBundle-Audio/nVerb/JUCE \
      -B /Volumes/DATA/Coding/nBundle-Audio/nVerb/JUCE/build \
      -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src

cmake --build /Volumes/DATA/Coding/nBundle-Audio/nVerb/JUCE/build --config Release -j 4
```

Run the offline DSP verification suite and render a 2x Retina UI screenshot:

```bash
/Volumes/DATA/Coding/nBundle-Audio/nVerb/JUCE/build/nVerbAnalysis_artefacts/Release/nVerbAnalysis
/Volumes/DATA/Coding/nBundle-Audio/nVerb/JUCE/build/nVerbAnalysis_artefacts/Release/nVerbAnalysis \
    --screenshot /Volumes/DATA/Coding/nBundle-Audio/nVerb/docs/Plugin.png
```

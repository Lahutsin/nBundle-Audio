# nVerb — Algorithmic & Hybrid Studio Reverb

**nVerb** is a studio-grade algorithmic reverb (`VST3` / `AU` / optional `CLAP`) built in C++17 / JUCE for the **nBundle Audio** suite. Engineered around an 8-channel orthonormal Hadamard Feedback Delay Network (FDN) with coprime modulated delay lines and modulated loop allpasses, a 4-stage stereo input allpass diffuser network, cubic Hermite Early Reflections and pre-delay, per-line HF/LF damping with Bass/High decay multipliers, an octave-up granular Shimmer feedback path, built-in/external-sidechain ducking, and a 64-bit 4-control Tail EQ, all wrapped in the signature Obsidian & Champagne Gold interface.

![nVerb plugin UI](docs/Plugin.png)

## Highlights

- **8 Reverb Algorithms** (with click-free **12 ms mode crossfade**):
  - **`PLATE`** — Dense, fast-onset metallic silk ideal for lead vocals and snare drums
  - **`HALL`** — Lush, spacious concert geometry with natural early reflections and smooth late bloom
  - **`ROOM`** — Tight, intimate studio ambience with enhanced early reflections presence
  - **`CHAMBER`** — Warm, mid-sized acoustic stone/wood chamber
  - **`SHIMMER`** — Expansive ambient cavern with a dual-head Hann granular **+12 semitone** octave-up feedback loop
  - **`NONLIN`** — 80s gated/non-linear reverb driven by an adaptive Nonlin envelope gate
  - **`SPRING`** — Vintage surf/amp spring tank character with dispersive metallic drip
  - **`BLACKHOLE`** — Massive modulated ambient void for cinematic washes and infinite swells
- **Studio-Grade Zero-Metallic DSP Architecture**:
  - **Cubic Hermite Pre-Delay & Early Reflections**: Stereo pre-delay (`0..250 ms` or host tempo-synced `1/32`–`1/4`) and 6-tap stereo ER (`ER LEVEL` `0..100%`) with cubic Hermite interpolation
  - **4-Stage Stereo Input Allpass Diffusers** with continuous `DIFFUSION` (`0..100%`)
  - **8-Channel Orthonormal Hadamard FDN**: Mutually coprime modulated delay lines + modulated loop allpass diffusion (`DECAY` `0.2..20.0 s`, `SIZE` `20..150%`, `MOD RATE` `0.1..5.0 Hz`, `MOD DEPTH` `0..100%`), smooth **`tanh` FDN soft-limiting**, and **clamped `FREEZE` stabilizer** for clean infinite sustain
  - **Frequency-Shaped Decay & Low-CPU Core**: Per-line damping (`DAMPING` `1..20 kHz`) with `BASS MULT` (`0.5–2.0x`) & `HIGH MULT` (`0.25–1.5x`), **32-sample control-rate decay cache** (eliminating 24× `pow()`/sample), chunked `scScratch` (zero RT heap allocations), `CachedParam` zero-lookup RT audio, and native **Mono-in → Stereo-out** bus handling
- **Built-In & Sidechain Ducking (`MOD & DUCKING`)**:
  - Internal dry-signal or **External Sidechain (`EXT SC`)** envelope follower cleanly ducks the wet tail during active phrases (`DUCK` `0..100%`, `DUCK REL` `20..500 ms`) with a live amber ducking meter and OLED GR trace
- **64-Bit Tail EQ (`TAIL EQ`)**:
  - `HPF` (`20..800 Hz`), `LPF` (`1..20 kHz`), `LOW SHELF` (`-12..+12 dB` @ 250 Hz), and `HIGH SHELF` (`-12..+12 dB` @ 4 kHz), all plotted live on the OLED response curve
- **v2 Output & Workflow**:
  - Mid/Side `WIDTH` (`0..200%`), equal-power `MIX` (`0..100%`), `MIX LOCK`, `KILL DRY` send mode, tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, `A/B` compare, order-fixed `UndoManager` `UNDO / REDO`, `SafePointer` async dialogs, `75% – 150%` UI scaling, and **19 Curated Factory Presets** across `Vocals`, `Drums & Rooms`, `Halls & Plates`, and `Ambient & Shimmer` with the in-overlay `PresetBrowser` (including inline rename).

## Build & Verify

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.nverb`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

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

- **Latest Verified Result (`nVerbAnalysis`)**: **14/14 PASS**, **`0.94%` CPU**.

# nDelay — Creative & Studio Delay

**nDelay** is a studio-grade stereo creative delay effect (VST3 / AU) built in C++17 / JUCE for the **nBundle Audio** suite. Featuring click-free 4-point Hermite fractional delay lines, five distinct delay characters (`TAPE`, `BBD`, `DIGITAL`, `PING-PONG`, `DUAL`), ADAA1 `tanh` feedback saturation, zero-delay-feedback HPF/LPF tone shaping, tempo-synced divisions with stereo offset/swing, built-in vocal ducking, and an Obsidian & Champagne Gold interface with a live OLED tap, filter response, and ducking visualizer.

![nDelay plugin UI](docs/Plugin.png)

## Highlights

- **5 Authentic Delay Modes**:
  - **`TAPE`** — Warm ADAA1 `tanh` saturation with asymmetric tape bias, HF head rolloff, capstan pitch-glide, and organic wow/flutter
  - **`BBD`** — Darker bucket-brigade clock rolloff (`4.8 kHz`), warm compander-style saturation, and quadrature chorus shimmer
  - **`DIGITAL`** — Crystal-clear studio stereo delay with sample-accurate timing
  - **`PING-PONG`** — True `L -> R -> L` alternating stereo ping-pong echo
  - **`DUAL`** — Independent Left/Right delay lines with stereo offset/swing
- **Timing, Sync & Groove**:
  - Independent Left & Right delay times (`1..2000 ms`) or 12 tempo-synced note divisions (`1/32..1/1` including triplets & dotted) with `SYNC` and `LINK` toggles
  - Bipolar **`OFFSET / SWING`** (`-20..+20%`) for instant stereo width, Haas offset, or swung ping-pong grooves
- **Feedback, Tone & Saturation**:
  - **`FEEDBACK`** (`0..110%`) with musical soft-limiter safety for controlled dub self-oscillation
  - **`DRIVE / SAT`** (`0..100%`) using first-order Antiderivative Antialiasing (`ADAA1`) `tanh` inside the feedback loop
  - Zero-delay-feedback (TPT SVF) **`HPF`** (`20..2000 Hz`) and **`LPF`** (`500..20000 Hz`) inside the feedback path
- **Modulation, Ducking & Performance**:
  - Quadrature LFO **`MOD RATE`** (`0.05..8 Hz`) & **`MOD DEPTH`** (`0..100%`)
  - Built-in **`DUCKING`** (`Duck Amount` `0..100%`, `Duck Release` `20..500 ms`) keyed by dry input so delay tails tuck cleanly behind vocals and leads
  - **`FREEZE`** infinite loop sustain, M/S **`WIDTH`** (`0..200%`), equal-power **`MIX`** (`0..100%`), **`OUTPUT`** (`-12..+12 dB`), `A/B` compare, `UNDO / REDO`, and `75% – 150%` UI scaling
- **16 Curated Factory Presets**:
  - Organized across 4 categories (`Vocals`, `Tape & Vintage`, `Rhythmic`, `Ambient & Dub`) with searchable overlay Preset Browser and `.ndelaypreset` save/import support.

## Project Layout

- `JUCE/` — CMake project (`nDelay` VST3/AU + `nDelayAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NDelayProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`), embedded presets (`PresetLibrary.h`)
- `JUCE/Analysis/` — Offline DSP verification & 2x UI screenshot renderer (`AnalysisMain.cpp`)

## Build

```bash
cmake -S /Volumes/DATA/Coding/nBundle-Audio/nDelay/JUCE \
      -B /Volumes/DATA/Coding/nBundle-Audio/nDelay/JUCE/build \
      -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build /Volumes/DATA/Coding/nBundle-Audio/nDelay/JUCE/build --config Release -j 4
```

## Offline DSP Verification & Screenshot

```bash
./JUCE/build/nDelayAnalysis_artefacts/Release/nDelayAnalysis
./JUCE/build/nDelayAnalysis_artefacts/Release/nDelayAnalysis --screenshot docs/Plugin.png
```

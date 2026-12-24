# nDouble — 2/4-Voice Vocal Doubler & Diatonic Harmonizer

**nDouble** is a studio-grade 2/4-voice vocal doubler, stereo widener, and scale-aware Diatonic Harmonizer (`VST3` / `AU` / optional `CLAP`) built in C++17 / JUCE for the **nBundle Audio** suite. Combining phase-aligned WSOLA granular doubling, GCI peak-locked PSOLA formant preservation, and intelligent scale-locked harmony voices, nDouble turns mono leads into lush pop stacks, micro-shifted choruses, or gospel triads with zero comb-flam.

![Plugin UI](./docs/Plugin.png)

## Key Features

- **2-Voice & 4-Voice Stereo Ensemble**:
  - Instant switching between `2 VOICES` and `4 VOICES`, with independent per-voice **Pan** (`-1.0..+1.0`) and **Trim** (`-12..+6 dB`).
- **10 Scale-Aware Diatonic Harmony Modes**:
  - `UNISON`, `+12 ST`, `-12 ST`, `OCT +/-`, `+7 ST`, `3RD UP`, `3RD DN`, `3RD +/-`, `6TH UP`, and `5TH/3RD` across all **12 keys** (`C`–`B`) and **5 scales** (`Major`, `Minor`, `Dorian`, `Mixolydian`, `Pentatonic`).
- **Vocal Doubling, Formant & Tone Shaping**:
  - **Detune** (`0–50 ct`), **Delay / Spread** (`0–40 ms`), **Modulation** (`0–100%`), and **Pre-Delay** (`0–80 ms` free or host tempo-synced `1/64` to `1/4`).
  - **Formant Spread** (`-100..+100%`) and **Vocal Lock** (PSOLA formant-locked pitch shifting for natural vocal harmonies).
  - **Wet HPF** (`20–600 Hz`), **Wet LPF** (`2–20 kHz`), **Stereo Width** (`0–200%`), and **Low Mono** crossover (`20–250 Hz`).
- **Mix-Ready Dynamics & Utility**:
  - Built-in self-**Duck** (`0–100%`), **Sibilance Guard** (`0–100%`) to keep stacked consonants smooth, equal-power **Mix** (`0–100%`), **Kill Dry** send mode, and **Output** (`-12..+12 dB`).
- **16 Factory Presets**:
  - Organized across `Vocals`, `Instruments`, `Synths`, `Creative`, and `Utility`, including micro-shift doubles, 4-voice thickeners, and triad harmonies.

## DSP Architecture

- **Exact 2304-Sample PDC Alignment**: Reports exact 2304-sample latency via `AsyncLatencyReporter`, time-aligning **Granular WSOLA**, **PSOLA (`Vocal Lock`)**, and the **Dry** signal path to completely eliminate 23 ms flam when blending or toggling modes.
- **GCI Peak-Locking in PSOLA**: Locks pitch-synchronous synthesis grains to Glottal Closure Instants for clean, artifact-free vocal formant preservation.
- **Anti-Aliased YIN Tracker with ±35c Diatonic Hysteresis**: Pre-filtered pitch detection paired with ±35-cent note-boundary hysteresis prevents interval chatter during expressive vocal vibrato.
- **Low-CPU Real-Time Core**: Integer allpass dispersion reads, control-rate trigonometry updates, `CachedParam` zero-lookup RT parameter reads, and native **Mono-in → Stereo-out** bus handling.

## UI & Workflow

- **Obsidian & Champagne Gold `nbundle::LookAndFeel`**: Tactile controls, `TooltipWindow` hover hints, and IEC **MeterBridge v2**.
- **Interactive OLED Voice Stage & Phase Scope**: Drag individual voice nodes directly on the OLED stage to sculpt stereo Pan and Level trim (double-click to reset), alongside real-time correlation and stereo phase telemetry.
- **Studio Workflow**: Searchable in-overlay **PresetBrowser** with inline preset rename, `SafePointer`-guarded async file dialogs, **A/B compare**, order-fixed `UndoManager` **Undo/Redo**, and **75%–150%** UI scaling.

## Build & Verification

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.ndouble`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build build --config Release -j 4
```

Run the offline DSP verification suite and render a 2× Retina UI screenshot:

```bash
./build/nDoubleAnalysis_artefacts/Release/nDoubleAnalysis
./build/nDoubleAnalysis_artefacts/Release/nDoubleAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nDoubleAnalysis`)**: **16/16 PASS**, **`0.52%` CPU**.

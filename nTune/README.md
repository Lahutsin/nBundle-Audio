# nTune — Real-Time Vocal Pitch Correction & Formant Shaper

**nTune** is a transparent, breath-preserving studio vocal pitch corrector and formant shaper (`VST3` / `AU` / optional `CLAP`) built in C++17 / JUCE for the **nBundle Audio** suite. Engineered around a Harmonic-Plus-Residual (HPR) GCI-locked TD-PSOLA engine and a 2× decimated YIN pitch tracker, nTune delivers everything from invisible ballad intonation to instant modern pop hard-tune with zero chipmunk breath artifacts.

![Plugin UI](./docs/Plugin.png)

## Key Features

- **Melodyne-Style Graph Mode, 4-Voice Poly Harmony & Just Intonation (APVTS)**:
  - **Non-Destructive Graph Mode (`kGraphMode`, `kGraphCapture`)**: Lock-free pitch contour capture → automatic Note-Blob segmentation (`GraphNoteBlob`: `startSec`, `endSec`, `detectedMidi`, `targetMidi`, `pitchDriftScale`, `vibratoScale`, `formantShiftSt`, `gainDb`, `muted`), `editGraphBlob`, `splitGraphBlob`, `joinGraphBlobs`, DAW timeline-synced double-buffered playback, and XML session persistence (`<GraphBlobs>`).
  - **4-Voice Polyphonic Harmony Engine (`kHarmonyMode`, `kHarmonyMix`, `kHarmonySpread`, `kHarmonyVoice1/2`)**: Fixed stereo intervals or live Polyphonic MIDI chord harmonies with zero extra PDC.
  - **5-Limit Just Intonation (`kJustIntonation`) & Per-Pitch-Class Microtonal Cents**: Pure harmonic tuning relative to the active Key (`-13.69 ct` major 3rd, etc.).
- **Scale-Aware & MIDI-Guided Pitch Correction**:
  - **12 Keys** (`C`–`B`) and **7 Scale Modes** (`Chromatic`, `Major`, `Minor`, `Dorian`, `Pentatonic`, `Custom` 12-note mask, and `Bypass/Monitor`) with automatic **Key & Scale histogram detection**.
  - **Voice Range Targeting** (`All`, `Soprano`, `Alto/Tenor`, `Low Male`), adjustable **A4 Reference** (`415.0–466.0 Hz`), and optional **MIDI Target** note guidance.
- **Expressive Tuning & Formant Controls**:
  - **Retune Speed** (`0–100 ms`), **Note Transition** (`0–100 ms`), **Correction Amount** (`0–100%`), and dead-zone **Tolerance** (`0–50 ct`).
  - **Humanize** (`0–100%`) sustain-aware relaxation and **Vibrato** (`0–100%`) preservation/attenuation.
  - **Formant Shift** (`-12.0..+12.0 st`), fine **Detune** (`-50..+50 ct`), **Unvoiced Bypass**, **Mix** (`0–100%`), and **Output** (`-12..+12 dB`).
- **Dual Latency Modes (`STUDIO` / `LIVE`)**:
  - Switch cleanly between high-precision **STUDIO** lookahead and low-latency **LIVE** tracking with a dropout-free **10 ms crossfade** and automatic host PDC via `AsyncLatencyReporter`.
- **14 Factory Presets**:
  - Curated across `Vocal Tuning`, `Creative & Formant`, `Natural & Subtle`, and `Utility`, with `.ntunepreset` save/load support.

## DSP Architecture

- **HPR Breath-Preserving GCI-Locked TD-PSOLA**: Glottal Closure Instant (GCI) peak-locked time-domain PSOLA pitch shifting with downward-shift double-pulse prevention for clean, glitch-free vocal transposition.
- **5.0 kHz Aperiodicity-Gated HPR Split**: Separates pitched harmonic body from unvoiced breath/sibilance above 5.0 kHz with an LR4 allpass dry-path phase match (`5 kHz Mix50 = 0.353 vs 0.354`), keeping consonants and air natural even at aggressive retune speeds.
- **Robust 2× Decimated YIN Pitch Tracker**: Anti-aliased HPF/LPF pre-filtered YIN detector with a **30 ms voicing hangover**, **octave-jump guard**, and **YIN-rate 5.8 Hz vibrato filter**.
- **Real-Time & Bus Safety**: `CachedParam` zero-lookup audio-thread parameter reads and native **Mono-in → Stereo-out** bus handling.

## UI & Workflow

- **Obsidian & Champagne Gold `nbundle::LookAndFeel`**: Tactile rotary encoders, `TooltipWindow` hover hints, and IEC **MeterBridge v2**.
- **Interactive OLED Pitch Visualizer**: Live detected vs. target pitch trace with click-and-drag gestures for `Retune Speed` (horizontal) and `Humanize` (vertical), plus an interactive 12-note custom scale keyboard.
- **Studio Workflow**: Searchable in-overlay **PresetBrowser** with inline preset rename, `SafePointer`-guarded async file dialogs, **A/B compare**, order-fixed `UndoManager` **Undo/Redo**, and **75%–150%** UI scaling.

## Build & Verification

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.ntune`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build build --config Release -j 4
```

Run the offline DSP verification suite and render a 2× Retina UI screenshot:

```bash
./build/nTuneAnalysis_artefacts/Release/nTuneAnalysis
./build/nTuneAnalysis_artefacts/Release/nTuneAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nTuneAnalysis`)**: **19/19 PASS**, **`0.74%` CPU** (Graph Mode capture/segment/edit/split/XML round-trip, 4-Voice Harmony & Just Intonation via APVTS).

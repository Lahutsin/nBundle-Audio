# nMBDuck — 3-Band Multiband Ducking & Volume Shaper

**nMBDuck** is a flagship 3-band multiband ducking, rhythmic volume shaper, and Trackspacer-style dynamic sidechain processor (`VST3` / `AU` / optional `CLAP`) built in C++17 / JUCE for the **nBundle Audio** suite. Built around a phase-coherent 64-bit `TptSvf64` 4th-order Linkwitz-Riley (`LR4`) crossover, `nMBDuck` gives **LOW**, **MID**, and **HIGH** bands completely independent editable spline curves, independent polyrhythmic rates, per-band M/S targeting, Solo/Bypass/Makeup, 8 MIDI-switchable curve banks, and 4 trigger engines (`SYNC`, `MIDI`, `AUDIO` with PDC Lookahead, and 3-band `ENV FOLLOW`).

![nMBDuck plugin UI](docs/Plugin.png)

## Key Features

- **Phase-Coherent 3-Band `TptSvf64` LR4 Crossover (`0.0000 dB` Neutral Flat Sum)**:
  - Independent **LOW** (`20 Hz – Low Xover`), **MID** (`Low Xover – High Xover`), and **HIGH** (`High Xover – 20 kHz`) bands with exact matched allpass phase alignment (`Low + Mid + High` sums flat within `0.0000 dB` at zero latency).
  - Adjustable crossovers (`Low Xover` `40–1000 Hz`, `High Xover` `600–12000 Hz`), click-free during live DAW automation.
- **3 Independent Editable Breakpoint Curves & 8 MIDI Curve Banks**:
  - Each band owns an independent breakpoint curve (up to 64 points) with exponential segment tension (`-1..+1`), 4096-point wait-free double-buffered LUTs, Invert, Flip, Copy-to-All, and 11 factory shapes (`Classic Pump`, `Sub Clean`, `Short Duck`, `Long Duck`, `Gentle Dip`, `Hard Cut`, `Soft Swell`, `Tail Duck`, `Double Pump`, `Gate 1/16`, `Flat Unity`).
  - **8 Curve Banks (`C1–G1` MIDI Bank Switching)**: Lock-free live bank switching via MIDI notes `36–43` or automation.
- **Per-Band Independent Shaper Controls**:
  - `Depth` (`0–100%`), `Offset` (`-50..+50%`), `Smooth` (`0–20 ms`, backed by a `0.35 ms` anti-click slew floor), `Gain` (`-12..+12 dB`), `Rate Link` + independent polyrhythmic `Rate` (`4/1` to `1/32T`), per-band `Channel Target` (`ST / MID / SIDE`), `Solo`, and `Bypass`.
- **4 Trigger & Sidechain Engines**:
  - **`SYNC`**: Sample-accurate host PPQ grid lock (with free-run fallback) + raised-cosine cycle wrap `Fade` (`0–50 ms`).
  - **`MIDI`**: Sample-accurate MIDI note-on one-shot trigger (independent per-band cycle lengths).
  - **`AUDIO`**: External sidechain (or internal) peak trigger with `SC Threshold`, `3 dB` hysteresis, `SC Hold`, `SC Filter` (`OFF/LPF/BPF/HPF`), `SC Listen`, and `0–15 ms` **Lookahead with automatic async PDC**.
  - **`ENV` (`ENV FOLLOW`)**: True 3-band LR4 sidechain envelope follower (Trackspacer-style band-selective dynamic carving — e.g., vocal mid energy ducks only the `MID` band while leaving `LOW` and `HIGH` untouched).
- **Mastering Polish & Safety**:
  - **Bass Mono** (`20–500 Hz` LR4 Side HPF + phase-matched Mid allpass, `38.3 dB` side collapse at 50 Hz), exact phase-aligned **`DELTA`** audition (`dry - wet`), parallel `Mix`, `Output Gain`, **12 Curated Factory Presets**, A/B compare, Undo/Redo, `75%–150%` UI scaling, `MeterBridge` v2, and `OutputSafetyGuard`.

## Build & Verification

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.nmbduck`, Manufacturer `NBUD`, Code `nMbD`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S nMBDuck -B nMBDuck/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nPhase/build/_deps/juce-src
cmake --build nMBDuck/build --config Release --target nMBDuck_AU nMBDuck_VST3 nMBDuckAnalysis -j 8

# Run 12-gate offline DSP & CPU benchmark verification suite
./nMBDuck/build/nMBDuckAnalysis_artefacts/Release/nMBDuckAnalysis

# Regenerate 2x Retina UI screenshot
./nMBDuck/build/nMBDuckAnalysis_artefacts/Release/nMBDuckAnalysis --screenshot nMBDuck/docs/Plugin.png
```

- **Latest Verified Result (`nMBDuckAnalysis`)**: **12 / 12 PASS**, **`0.19%` RT CPU**.

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for the complete 12-gate acceptance matrix.

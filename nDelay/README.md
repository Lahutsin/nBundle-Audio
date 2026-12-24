# nDelay — Creative & Studio Delay + Looper

**nDelay** is a studio-grade stereo creative delay & live looper effect (VST3 / AU / CLAP) built in C++17 / JUCE for the **nBundle Audio** suite. Featuring click-free 4-point Hermite fractional delay lines (up to 16 s via clock multiply), five delay characters (`TAPE`, `BBD`, `DIGITAL`, `PING-PONG`, `DUAL`), six tap routing topologies (`PARALLEL`, `CLASSIC`, `REVERB`, `SERIES`, `PING-PONG`, `CRISS-X`), ADAA1 `tanh` feedback saturation, zero-delay-feedback HPF/LPF tone shaping, a built-in **Looper & One-Shot Sampler** around the delay memory, audio-rate VCO modulation, vocal ducking / AUX sidechain injection, and an Obsidian & Champagne Gold interface with a live OLED tap, waveform, filter response, and ducking visualizer.

![nDelay plugin UI](docs/Plugin.png)

## Highlights

- **5 Authentic Delay Modes & 6 Routing Topologies**:
  - **`TAPE`** — Warm ADAA1 `tanh` saturation with asymmetric tape bias, HF head rolloff, capstan pitch-glide, and organic multi-component wow/flutter
  - **`BBD`** — Darker bucket-brigade clock rolloff (`4.8 kHz`), warm compander-style saturation, and quadrature chorus shimmer
  - **`DIGITAL`** — Crystal-clear studio stereo delay with sample-accurate timing
  - **`PING-PONG`** / **`DUAL`** — Alternating stereo ping-pong and independent dual-line stereo delay
  - **6 Routing Algorithms** — `PARALLEL`, `CLASSIC` (summed hardware feedback), `REVERB` (sustained wash without runaway), `SERIES` (`L -> R` cascading echoes), `PING-PONG`, and `CRISS-X` (crossed feedback)
- **Clock Multiply, Varispeed & Prime Timing**:
  - Independent Left & Right delay times (`1..2000 ms`) or 12 tempo-synced note divisions (`1/32..1/1` including triplets & dotted) with `SYNC`, `LINK`, `TAP`, and `REPITCH / FADE` time modes
  - **`DELAY MULTIPLY`** (`1X`, `2X`, `4X`, `8X`) — doubles delay time up to **16 s** while progressively darkening bandwidth (`12 kHz -> 6 kHz -> 3 kHz -> 1.5 kHz`) and adding clock-rate grit; drops frozen loops by exact octaves
  - **`DELAY ADJUST`** (`0.50x..1.50x`) — global smooth varispeed pitch-bend for both delay taps and frozen loops
  - **`PRIME`** — snaps delay times to prime-number millisecond steps to avoid periodic comb stacking
  - **`LIVE REV`**, **`IN: FULL / TRANS / BODY`** (transient/sustain send splitter), and bipolar **`TAP WARP`** (`-100..+100%` bouncing-ball / accelerando-ritardando multi-tap curve)
  - Bipolar **`OFFSET / SWING`** (`-20..+20%`) and 5 **Multi-Tap** rhythmic patterns (`SINGLE`, `3-TAP`, `4-TAP`, `GOLDEN`, `CASCADE`)
- **Looper & One-Shot Sampler (`LOOPER & SAMPLER` Strip)**:
  - **`FREEZE`** captures the delay memory into a wait-free double-buffered live stereo loop with click-free **3.5 ms raised-cosine loop splice**, OLED waveform display, interactive **draggable `S / E` Trim handles** (with host automation gestures and zero-crossing snap), and **`Shift + Drag` WAV export directly to your DAW**
  - **`THROW` + `SEND`** (momentary input send gate for instant vocal throws) and **`BRAKE`** (tape-stop deceleration)
  - **`PITCH`** (`-12..+12 st`), **`TUNE`** (`-100..+100 ct`), **`SNAP`** (tape glide vs semitone steps), tuning strobe indicator, and click-free **`REV`** (reverse playback)
  - **`TRIG PAD`** (`LAYER / SOLO`, `PAD GAIN`, `FX` send into live delay) — triggers the trimmed slice as a one-shot even after releasing Freeze, playable chromatically via **MIDI C2–C4** (plus Sustain Pedal **CC64** as Freeze footswitch, handled via lock-free MIDI overrides + `AsyncUpdater` with zero RT APVTS writes)
  - **`MUTE`** silent punch-in overdub during Freeze, **`CUT REL`** (instant cut vs fade overwrite on release), **`GRID`** gesture quantization (`1/4`, `1/8`, `1/16`, `1/8T`), O(1) `fastClear()`, and epoch-gated **`LOAD / SAVE WAV`** loop file I/O
- **Feedback, Tone & Phase**:
  - Linkable or independent **`FEEDBACK L / R`** (`0..110%`) with dynamic self-oscillation warning & soft-limiter safety, **`CROSS FB`**, **`DRIVE`** (`ADAA1 tanh`), resonant **`HPF` / `LPF`** (`FILTER RESONANCE Q 0.50–4.50`), **`DIFFUSE`** (4-stage Schroeder allpass), and **`PITCH / FREQ FB`** (`+12 ST`, `-12 ST`, `+7 ST`, `DETUNE`, `FREQ +Hz`, `FREQ -Hz`, `FREQ WIDE` bilinear SR-scaled `HilbertFreqShifter`)
  - **`CLEAN 1ST`** — applies feedback filters/saturation only to recirculated repeats, leaving the first echo clean
  - **`PHASE INV`** (`NORM`, `INV IN`, `INV L`, `INV R`) for phase alignment and tunable comb filtering
- **VCO Modulation, Ducking & Output Mixer**:
  - 4-waveform **`VCO`** (`SINE`, `TRI`, `RAMP`, `SQR`) with **`VCO SYNC`** (transport phase lock) and audio-rate range (`0.05..256 Hz`), modulating both live delay and frozen loops
  - Built-in **`DUCKING`** (`Duck`, `Threshold`, `Release`), **`ENV -> LPF`** (16-sample TPT SVF dynamic envelope-driven feedback filter sweep), and **`EXT SC`** selectable between **`SC: DUCK`** and **`SC: AUX`** (injects external sidechain audio directly into the delay input)
  - Per-tap **`PAN L / R`**, output fader-pull **`MUTE L / R`**, **`M/S`** matrix, **`WIDTH`**, **`MIX`**, **`OUTPUT`**, **`KILL DRY`**, **`MIX LOCK`**, **`TAIL`** (Keep-Running vs Clear-Buffer bypass), **Hover Audition** (`Cmd+Opt` hover), live bottom **Help Strip**, tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, `SafePointer` async dialogs, `A/B` compare, order-fixed `UndoManager` `UNDO / REDO`, `CachedParam` zero-lookup RT audio, native **Mono-in → Stereo-out** bus handling, and `75% – 150%` UI scaling
- **34 Curated Factory Presets**:
  - Organized across 6 categories (`Vocals`, `Tape & Vintage`, `Rhythmic`, `Ambient & Dub`, `Clock & Looper`, `Creative & FX`) with searchable in-overlay `PresetBrowser` (including inline rename) and `.ndelaypreset` save/import support.

## Project Layout

- `JUCE/` — CMake project (`nDelay` VST3/AU + guarded optional CLAP + `nDelayAnalysis` offline DSP harness)
- `JUCE/Source/` — DSP engine (`NDelayProcessor.*`), parameters (`Parameters.h`), processor (`PluginProcessor.*`), UI (`PluginEditor.*`), embedded presets (`PresetLibrary.h`)
- `JUCE/Analysis/` — 24-gate offline DSP verification suite & 2x UI screenshot renderer (`AnalysisMain.cpp`)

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

- **Latest Verified Result (`nDelayAnalysis`)**: **24/24 PASS**, **`0.59%` CPU**.

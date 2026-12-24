# nTape — Vintage Tape, Cassette & Vinyl Retro Color Machine

![nTape Vintage Retro Color Machine](docs/Plugin.png)

**nTape** is a modular creative vintage tape, cassette, vinyl, and retro-color processor from **nBundle Audio** (`VST3` / `AU` / optional `CLAP`). Inspired by classic reel-to-reel studio tape machines, dusty vinyl crates, VHS decks, and vintage 12-bit hardware samplers, `nTape` combines **6 independent retro engines** under one global **`MAGNITUDE`** macro knob with exact linear-phase 2× oversampled PDC alignment.

## Features

- **6 Modular Vintage Color Engines** (each with independent illuminated `ON/OFF` toggles):
  1. **NOISE & VINYL**: Procedural stereo generator with 5 authentic textures (`VINYL CRACKLE`, `CASSETTE HISS`, `TAPE 15IPS`, `VHS HUM`, `RADIO STATIC`), stochastic stereo vinyl dust pops, 60/120/180 Hz VHS mains hum, `TptSvf64` tilt `TONE` EQ, and a responsive **Envelope Follower (`FOLLOW`)** that ducks cleanly in silence and breathes naturally with the audio.
  2. **WOBBLE (Wow & Flutter)**: 4-point cubic Hermite fractional delay line driven by **organic non-periodic dual-oscillator + filtered pink-noise drift** (slow capstan `WOW` + fast guide `FLUTTER`) with stereo phase spread (`STEREO`) for lush cassette and open-reel pitch warble.
  3. **DISTORT (2× OS Magnetic Tape Saturation)**: 2× linear-phase equiripple oversampled `nbundle::dsp::AdaaTanh` saturation with 5 analog topologies (`REEL 15IPS`, `CASSETTE`, `TUBE PRE`, `CRUNCH`, `OVERDRIVE`), asymmetric magnetic `BIAS` (warm even-order H2 harmonics), tape head-bump EQ + HF self-erasure `FOCUS`, and a 5 Hz `DcBlocker` at 2× rate.
  4. **DIGITAL (Bit & Sample-Rate Crush)**: Sample-rate-scaled decimation (`1–48 kHz`, identical character across 44.1 / 48 / 96 / 192 kHz) + TPDF-dithered/clean bit quantization (`4–24 bit`) + analog reconstruction post-smoothing (`SMOOTH`) for SP-1200 / MPC-60 grit.
  5. **MAGNETIC (Wear & Dropouts)**: Stochastic Poisson-triggered asymmetric smooth magnetic tape dropouts (`DROPOUTS`, linked or L/R-independent via `STEREO`) coupled with dynamic oxide HF roll-off and continuous wandering `WEAR`.
  6. **SPACE & TONE**: Compact 4-line orthonormal Hadamard FDN vintage spring/plate space (`DECAY` `0.1–3.0 s`, `MIX`), dual `TptSvf64` 12 dB/oct Butterworth `HPF` (`20–2000 Hz`) & `LPF` (`1–20 kHz`) band-limiting, and M/S stereo `WIDTH` (`0–200%`).
- **Master Console & `MAGNITUDE` Macro**:
  - Single hero **`MAGNITUDE`** knob (`0–100%`) smoothly scales all 6 retro engines, tone filters, and width from exact unity passthrough (`0.0000 dB`, exact PDC) to full vintage character.
  - Parallel PDC-aligned `MIX`, `INPUT` / `OUTPUT` trims, and silence-aware RMS **`AUTO GAIN`** compensation.
  - Supports **Stereo-in → Stereo-out**, **Mono-in → Mono-out**, and **Mono-in → Stereo-out** expansion.
- **Flagship `1120 × 620` Obsidian & Champagne Gold UI & 16 Factory Presets**:
  - Animated **Twin Magnetic Tape Reels** whose rotation speed responds live to Wow & Flutter pitch excursion, paired with `CRACKLE` / `DROPOUT` LEDs, live oscilloscope waveform, orchid-violet wobble excursion ribbon, and **interactive draggable `HPF` / `LPF` Tone EQ curve** directly on the OLED.
  - Unified 46 px header (`Power`, `< PresetDisplay >`, `SAVE`, `A / > / B`, `UNDO / REDO`, `2x OS` badge, `75%–150%` UI scale), overlay `PresetBrowser`, `TooltipWindow`, and `nbundle::MeterBridge` v2.
  - 16 curated factory presets: *Vinyl 1 (Classic Lo-Fi)*, *Vinyl 2 (Dusty Crate)*, *VHS Dream*, *Cassette Warmth*, *Reel 15 IPS Master*, *Reel 7.5 IPS Glue*, *SP-1200 Crunch*, *Broken Tape Dropouts*, *Lo-Fi Piano Keys*, *Dusty Boom-Bap Drums*, *Indie Guitar Wobble*, *Bedroom Vocal Radio*, *80s Synth Drift*, *Warm Analog Bus*, *Subtle Mastering Sheen*, *Init Clean*.

## Build & Install (macOS)

```bash
cmake -S nTape -B nTape/build -DCMAKE_BUILD_TYPE=Release
cmake --build nTape/build --config Release --target nTape_AU nTape_VST3 nTapeAnalysis -j 6

# Run offline 10-gate DSP verification suite (10 / 10 PASS)
./nTape/build/nTapeAnalysis_artefacts/Release/nTapeAnalysis

# Install AU & VST3 bundles
cp -R nTape/build/nTape_artefacts/Release/AU/nTape.component ~/Library/Audio/Plug-Ins/Components/
cp -R nTape/build/nTape_artefacts/Release/VST3/nTape.vst3 ~/Library/Audio/Plug-Ins/VST3/
auval -v aufx nTp1 NBUD
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for the complete 10-gate DSP verification report and host QA checklist.

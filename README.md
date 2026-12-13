# nBundle-Audio

A suite of **23 studio audio plugins** for mixing, mastering, vocal production, sound design, and metering, unified under an **Obsidian & Champagne Gold** visual design.

- **Formats**: `AU` (macOS), `VST3`, `CLAP` (via `clap-juce-extensions`)
- **Shared Features**: Unified preset browser (Factory + User XML presets), A/B comparison, Undo/Redo, UI scaling (`75%–150%`), unified `MeterBridge`, and `OutputSafetyGuard` protection against clipping, `NaN`/`Inf`, and sudden level spikes
- **Verification**: Each plugin includes an offline DSP analysis CLI (`*Analysis`), 2x UI screenshot rendering, and passes Apple `auval`

---

## Plugin Catalog (23 Plugins)

### 1. Dynamics, Transients & Mastering
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nComp](./nComp/)** | Compressor | Multiple compression models, sidechain, parallel `Mix`, OLED transfer curve and GR meter | [Plugin.png](./nComp/docs/Plugin.png) |
| **[nStrip](./nStrip/)** | Channel Strip | Gate/Expander, dynamic compression, EQ, and saturation in a single strip | [Plugin.png](./nStrip/docs/Plugin.png) |
| **[nLimit](./nLimit/)** | True Peak Mastering Limiter | Transparent/Punchy/Aggressive modes, ISP True Peak limiting, LUFS / DR metering, Dither, A/B Auto-Gain | [Plugin.png](./nLimit/docs/Plugin.png) |
| **[nClip](./nClip/)** | Mastering Clipper | Hard / Soft / Oversampled + Multiband clipping with real-time waveform display | [Plugin.png](./nClip/docs/Plugin.png) |
| **[nTraShaper](./nTraShaper/)** | Multiband Transient Shaper | Independent Attack / Sustain across 1–3 bands with soft output clipper | [Plugin.png](./nTraShaper/docs/Plugin.png) |
| **[nGate](./nGate/)** | Precision Gate & Expander | `GATE` / `EXPANDER` / `UPWARD EXP` / `DUCK GATE`, `Lookahead`, `DYN CLOSE`, `DELTA`, `EXT SC`, draggable OLED `Threshold`/`Hysteresis` | [Plugin.png](./nGate/docs/Plugin.png) |
| **[nDeEss](./nDeEss/)** | De-Esser & Resonance Suppressor | Dynamic/spectral sibilance and harshness control with `Delta` audition | [Plugin.png](./nDeEss/docs/Plugin.png) |
| **[nDuck](./nDuck/)** | Ducking / Sidechain Shaper | Custom ducking curve editor, audio and MIDI triggering (`nDuck` + `nDuck MIDI`) | [Plugin.png](./nDuck/docs/Plugin.png) |

### 2. EQ, Saturation & Bass
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nEQ](./nEQ/)** | Parametric Equalizer | Multiband EQ with spectrum analyzer and Mid/Side processing | [Plugin.png](./nEQ/docs/Plugin.png) |
| **[nSat](./nSat/)** | Multiband Saturator | Tape (15/30 IPS, Wow/Flutter), Triode/Pentode, Transformer, M/S saturation, oversampling + Auto-Gain | [Plugin.png](./nSat/docs/Plugin.png) |
| **[nSub](./nSub/)** | Sub-Bass & Harmonic Enhancer | Sub-octave synthesis and psychoacoustic harmonics for 30–100 Hz low end | [Plugin.png](./nSub/docs/Plugin.png) |

### 3. Vocals & Pitch
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nTune](./nTune/)** | Pitch & Formant Correction | 2x YIN pitch detector, TD-PSOLA, `CONS BYPASS` for unvoiced consonants, `CUSTOM` 12-note scale mask, interactive OLED pitch graph | [Plugin.png](./nTune/docs/Plugin.png) |
| **[nDouble](./nDouble/)** | Vocal Doubler & Harmonizer | 2/4 stereo voices, all-pass mono-safe decorrelation, `HARMONY` (`±12 st`, `+7 st`), built-in `DUCK`, tempo-synced `PRE-DELAY` | [Plugin.png](./nDouble/docs/Plugin.png) |

### 4. Space, Delay, Filters & Modulation
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nVerDel](./nVerDel/)** | Hybrid Reverb + Echo | 8 FDN reverb modes (`DIFFUSION`, `PRE SYNC`, loop `SHIMMER`) + 12 echo modes, L/R Sync, `PING-PONG`, `PARALLEL`, `KILL DRY`, `EXT SC`, interactive OLED EQ | [Plugin.png](./nVerDel/docs/Plugin.png) |
| **[nVerb](./nVerb/)** | Algorithmic Reverb | Plate / Hall / Room / Chamber / Shimmer, built-in ducking, tempo-synced Pre-Delay, Freeze | [Plugin.png](./nVerb/docs/Plugin.png) |
| **[nDelay](./nDelay/)** | Studio & Creative Delay | Tape / BBD / Digital / Ping-Pong / Dual, feedback saturation, filter, modulation, and ducking | [Plugin.png](./nDelay/docs/Plugin.png) |
| **[nConv](./nConv/)** | Convolution IR Processor | Zero-latency FFT convolution, 8 built-in IRs + `.wav`/`.aiff` loader, `Dual IR Blend`, `IR Stretch`, `Tail Mod`, `Ducking`, interactive `TAIL EQ` | [Plugin.png](./nConv/docs/Plugin.png) |
| **[nMod](./nMod/)** | Multi-Modulator | Analog BBD Chorus, Flanger, Phaser, Dimension, and Tremolo with unified OLED visualizer | [Plugin.png](./nMod/docs/Plugin.png) |
| **[nFilter](./nFilter/)** | Creative Modulated Filter | Dual Filter A+B (`SINGLE`/`SERIAL`/`PARALLEL`), 6 modes (including `COMB`), LFO, Env Follower, 8-Step Sequencer, `Transient Trigger Reset`, OLED XY pad | [Plugin.png](./nFilter/docs/Plugin.png) |

### 5. Stereo, Phase, Metering & Synthesis
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nImage](./nImage/)** | 3-Band Stereo Imager | LR4 crossover, `Mono Maker`, phase-safe `Stereoize`, `MONO CHECK`, `DYN WIDTH`, draggable OLED crossover handles and goniometer | [Plugin.png](./nImage/docs/Plugin.png) |
| **[nAlign](./nAlign/)** | Phase & Time Alignment | Sub-sample delay, `EXT SIDECHAIN`, `AUTO ALIGN` + `AUTO TRACK`, Multi-Band LR4 Phase, live `WAVEFORM` overlay and phase scope | [Plugin.png](./nAlign/docs/Plugin.png) |
| **[nMeter](./nMeter/)** | Studio Analyzer & Reference Player | LUFS (M/S/I), True Peak, spectrum + Tonal Balance, correlation/goniometer, reference track loader with A/B | [Plugin.png](./nMeter/docs/Plugin.png) |
| **[nSynth](./nSynth/)** | Polyphonic Synthesizer | Polyphonic synth engine with envelopes, filtering, modulation, and preset manager | [Plugin.png](./nSynth/docs/Plugin.png) |

---

## Shared Architecture (`Common/`)

All plugins share core modules from [`./Common/`](./Common/):
- `NBundleLookAndFeel.h` — **Obsidian & Champagne Gold** theme, custom rotary knobs, buttons, cards, and typography
- `NBundleDsp.h` — shared DSP utilities (`syncDivisionToMs`, `OutputSafetyGuard`, parameter smoothing, filters)
- `PresetDisplay.h` / `PresetBrowser.h` — unified factory and user XML preset browser
- `MeterBridge.h` — standardized `IN / GR / OUT` metering bar
- `clap-juce-extensions/` — **CLAP** format wrapper

---

## Building from Source (macOS)

Requirements: **CMake >= 3.22**, **Xcode / Clang (C++17)**.

Most plugins keep their CMake project inside a `JUCE/` subdirectory (e.g., `nVerDel/JUCE`), while 6 plugins (`nAlign`, `nConv`, `nDouble`, `nGate`, `nImage`, `nTune`) place `CMakeLists.txt` at their root.

Example Release build (`AU`, `VST3`, `CLAP`, and `*Analysis`):

```bash
# For plugins with a JUCE/ subdirectory (e.g. nVerDel)
cmake -S nVerDel/JUCE -B nVerDel/JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build nVerDel/JUCE/build --config Release -j 4

# For plugins with CMakeLists.txt at root (e.g. nTune)
cmake -S nTune -B nTune/build -DCMAKE_BUILD_TYPE=Release
cmake --build nTune/build --config Release -j 4
```

> If `JUCE` is already fetched locally (for example in `nSynth/JUCE/build/_deps/juce-src`), you can configure offline via:
> `-DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src`

### macOS Installation & Validation

Built bundles are output under `*_artefacts/Release/{AU,VST3,CLAP}/`:
- AU: `~/Library/Audio/Plug-Ins/Components/`
- VST3: `~/Library/Audio/Plug-Ins/VST3/`
- CLAP: `~/Library/Audio/Plug-Ins/CLAP/`

Validate an Audio Unit with `auval`:
```bash
auval -v aufx nVd1 NVRD   # example for nVerDel
```

---

## License

See [LICENSE](./LICENSE).

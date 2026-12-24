# nBundle-Audio

A suite of **26 studio audio plugins** for mixing, mastering, vocal production, sound design, performance, and metering, unified under an **Obsidian & Champagne Gold** visual design.

- **Formats**: `AU` (macOS), `VST3`, `CLAP` (via `clap-juce-extensions`)
- **Shared Features**: Unified preset browser (Factory + User XML presets with right-click rename/delete), right-click typed numeric entry on rotary knobs, A/B comparison, Undo/Redo, UI scaling (`75%–150%`), click-to-reset `MeterBridge`, async PDC reporting, and `OutputSafetyGuard` protection against clipping, `NaN`/`Inf`, and sudden level spikes
- **Verification**: Each plugin includes an offline DSP analysis CLI (`*Analysis`), 2x UI screenshot rendering, and passes Apple `auval`

---

## Plugin Catalog (26 Plugins)

### 1. Dynamics, Transients & Mastering
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nComp](./nComp/)** | Compressor | 7 compression models, oversampled `SoftClip`, M/S detector linking, SC `HPF/LPF/Focus`, `AUTO REL`, parallel `Mix`, OLED transfer curve & GR meter | [Plugin.png](./nComp/docs/Plugin.png) |
| **[nStrip](./nStrip/)** | Channel Strip | Gate (`Lookahead`, `Hysteresis`, `2:1/4:1`), unlinked `M/S` dynamics, per-band `ST/M/S` Dynamic EQ, `SC LISTEN`, preamp & saturation | [Plugin.png](./nStrip/docs/Plugin.png) |
| **[nLimit](./nLimit/)** | True Peak Mastering Limiter | 5 algorithms, BS.1770-4 4x FIR True Peak + ISP catch, `Transient/Release Link`, Noise-Shaped Dither + Auto-Blanking, LUFS target presets, `Unity` & `Delta` | [Plugin.png](./nLimit/docs/Plugin.png) |
| **[nClip](./nClip/)** | Mastering Clipper | ADAA1 `Hard`/`Soft`/`Tube`/`Cubic` + Multiband (`Solo`/`Bypass` & curve selector), `STRICT CEILING` ISP guard, `GAIN LINK`, `L/R \| M/S \| LINKED` | [Plugin.png](./nClip/docs/Plugin.png) |
| **[nTraShaper](./nTraShaper/)** | Multiband Transient Shaper | 1–3 bands LR4, per-band `TIGHT/NORM/LOOSE`, separate `Att/Sus Tone Tilt`, 2x OS clipper, `STEREO/M-S/DUAL`, `EXT SC` + SC `HPF/LPF` | [Plugin.png](./nTraShaper/docs/Plugin.png) |
| **[nGate](./nGate/)** | Precision Gate & Expander | `GATE`/`EXP`/`UPWARD`/`DUCK`, `TRANSIENT` trigger, 2-band `Split-Band Gate`, `Ratio`/`Knee`, PDC `Lookahead`, 12/24 dB SC, `MIDI IN/OUT` | [Plugin.png](./nGate/docs/Plugin.png) |
| **[nDeEss](./nDeEss/)** | De-Esser & Resonance Suppressor | 513-bin `SPECTRAL` (STFT 1024-pt OLA) + TPT SVF 16-band resonance, 3-node OLED sensitivity curve, `STEREO/MID/SIDE/DUAL`, `Voiced Guard`, `EXT SC` | [Plugin.png](./nDeEss/docs/Plugin.png) |
| **[nDuck](./nDuck/)** | Ducking & Phase Shaper | `SYNC/MIDI/AUDIO` trigger + PDC `Lookahead`, 2-band LR4 `SPLIT` ducking, `STEREO/MID/SIDE`, `DELTA`, `SNAP` + tension handles, Hilbert `Phase Match` & `Bass Mono` | [Plugin.png](./nDuck/docs/Plugin.png) |

### 2. EQ, Saturation & Bass
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nEQ](./nEQ/)** | Parametric Equalizer | 6 models, TPT SVF Dynamic EQ with `EXT SC`, selectable Linear-Phase (`LOW/MED/HIGH`), per-band `ST/M/S`, `LF/HF Q`, spectrum analyzer | [Plugin.png](./nEQ/docs/Plugin.png) |
| **[nSat](./nSat/)** | Multiband Saturator | 7 models (magnetic hysteresis + HF self-erasure on `TAPE`/`XFMR`), per-band override, bipolar `Dyn Drive`, `Sag`, pre-shaper `M/S`, `Pre HPF`/`Post LPF` | [Plugin.png](./nSat/docs/Plugin.png) |
| **[nSub](./nSub/)** | Sub-Bass & Harmonic Enhancer | Tri-engine sub (`Divider` / YIN-tracked `PLL Synth` / `Resonator`), `Order Tilt` harmonics, `AUTO PHASE` correlator, `Orig Bass` trim, `Sub Tight` & `Sub Limiter` | [Plugin.png](./nSub/docs/Plugin.png) |

### 3. Vocals & Pitch
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nTune](./nTune/)** | Pitch & Formant Correction | HPR breath-preserving GCI-locked TD-PSOLA, `LIVE` 14.7 ms mode, `Amount`/`Tolerance`/`Transition`, `MIDI Target` (+ Bend/ModWheel), `DETECT KEY`, A4 ref | [Plugin.png](./nTune/docs/Plugin.png) |
| **[nDouble](./nDouble/)** | Vocal Doubler & Harmonizer | 2/4 stereo voices, scale-aware Diatonic Harmonizer (`3rd`/`6th`/`5th-3rd`), WSOLA + true PSOLA `VOCAL LOCK` formant shift, `Sibilance Guard`, `Low Mono` | [Plugin.png](./nDouble/docs/Plugin.png) |

### 4. Space, Delay, Filters & Modulation
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nVerDel](./nVerDel/)** | Hybrid Reverb + Echo | 8 FDN reverb + 12 echo modes, Echo Feedback `Pitch-Shift` (`±12/±7 st`), multi-tap `Pattern`, clean `Freeze`, `Cross-Send`, Duck `HPF/LPF`, `TAP`, `GLIDE/FADE` | [Plugin.png](./nVerDel/docs/Plugin.png) |
| **[nVerb](./nVerb/)** | Algorithmic Reverb | 8 modes (`Plate`/`Hall`/`Room`/`Chamber`/`Shimmer`/`Nonlin`/`Spring`/`Blackhole`), 3-band FDN `Low/Mid/High RT60`, `ER/Late`, `Diffusion`, `EXT SC`, interactive OLED EQ | [Plugin.png](./nVerb/docs/Plugin.png) |
| **[nDelay](./nDelay/)** | Studio & Creative Delay | Tape/BBD/Digital decoupled from `Ping-Pong`/`Cross FB`, visual `Multi-Tap` patterns, `Pitch FB` (`±12/+7/Detune`), `M/S` matrix, clean `Freeze`, `Diffusion`, `TAP` | [Plugin.png](./nDelay/docs/Plugin.png) |
| **[nConv](./nConv/)** | Convolution IR Processor | Off-thread IR builder, 4-ch `True Stereo`, Dual Custom IR A+B + `◀/▶` folder browser, `LUFS Auto-Norm`, 5-band interactive OLED Tail EQ, `Start/End Trim` & `Attack` | [Plugin.png](./nConv/docs/Plugin.png) |
| **[nMod](./nMod/)** | Multi-Modulator | BBD Compander Chorus, phase-aligned `TZF` Flanger, `Barberpole` Phaser, Dimension, `Harmonic Tremolo`, `SINE/TRI/DRIFT` + PPQ Lock, `EXT SC` + `Env Duck` | [Plugin.png](./nMod/docs/Plugin.png) |
| **[nFilter](./nFilter/)** | Creative Modulated Filter | Dual A+B, nonlinear 4-pole ZDF Ladder + self-osc + 2x OS/ADAA1, 3-band `VOWEL FORMANT`, Drive `PRE/POST/BOTH`, PPQ Lock, `Step Glide` 2–8, `EXT SC`, MIDI Vel & ADSR | [Plugin.png](./nFilter/docs/Plugin.png) |
| **[nStageFX](./nStageFX/)** | Performance Multi-FX Station | 10-mode `Macro FX` + `Freeze` + `Auto-Build Ramp` (`2–16B` + Auto-Drop), 3-band LR4 `Band FX`, 6-zone `Pad Roll` (Drag-Drop WAV, `Decay`/`Tone`, `Pre/Post`, 32-step `Overdub`, Chromatic MIDI), `FX Duck` (`1/4 Pump`/`Audio`/`EXT SC`), `Mono Sub` + `Build Width`, `S1–S4` Morph Snapshots, `Exit` Lever | [Plugin.png](./nStageFX/docs/Plugin.png) |

### 5. Stereo, Phase, Metering & Synthesis
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nImage](./nImage/)** | 3-Band Stereo Imager | LR4 crossover, `Mono Maker`, `Stereoize` (`Classic`/`Clean AP`), per-band `Dyn Width` & `Correlation Guard`, `ST/MONO/SIDE/L/R/SWAP`, `Auto-Gain` | [Plugin.png](./nImage/docs/Plugin.png) |
| **[nAlign](./nAlign/)** | Phase & Time Alignment | `ZERO LAT` / `PDC ±20ms` negative-delay advance, off-thread FFT `GCC-PHAT` + `Focus HPF/LPF`, `AUTO ALIGN` + `AUTO PHASE`, `TARGET/SUM/REF/DIFF` monitor | [Plugin.png](./nAlign/docs/Plugin.png) |
| **[nAlignMix](./nAlignMix/)** | Multi-Track Group Auto-Aligner | Inter-instance 8-group (`A–H`) live drum/multi-mic auto-aligner (no sidechain needed), 1-click `ALIGN GROUP` (`Weighted GCC-PHAT` + `TIME+PHASE` All-Pass + 1024-tap `SPECTRAL` FIR), uniform `PDC ±25ms` & smart `ZERO LAT`, `GROUP MATRIX` + `CORR+WAVE` OLED | [Plugin.png](./nAlignMix/docs/Plugin.png) |
| **[nPhase](./nPhase/)** | Plugin Rack & Phase Linearizer | Async `AU`/`VST3` serial rack with per-slot `ON/OFF`, `BYP ALL`, side-by-side floating UIs, muted Farina Log-Sweep `CALIBRATE` + Welch `AUTO LEARN`, unreported `FIX PDC` repair, Unity-Magnitude All-Pass FIR (`1024–8192` taps), `Pre-Ring Guard`, `LINKED`/`DUAL`/`M-S`, enlarged `PHASE`/`GROUP DLY`/`IMPULSE` OLED | [Plugin.png](./nPhase/docs/Plugin.png) |
| **[nMeter](./nMeter/)** | Studio Analyzer & Reference Player | Isolated Live vs `REF` metering, BS.1770-4 4x FIR True Peak + `Overs`, `LRA`, delivery targets, Loudness History, 4096-pt `M/S` FFT, Scrub/Loop A-B/DAW Sync | [Plugin.png](./nMeter/docs/Plugin.png) |
| **[nSynth](./nSynth/)** | Polyphonic Synthesizer | Dual-layer 128-voice MPE synth, Per-Layer Arpeggiator, Mod Matrix `Via`, DDS1 Multi-Frame Wavetable Scan + `Phase Warp`, smart voice stealing, Live Scope | [Plugin.png](./nSynth/docs/Plugin.png) |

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

Most plugins keep their CMake project inside a `JUCE/` subdirectory (e.g., `nVerDel/JUCE`), while 8 plugins (`nAlign`, `nAlignMix`, `nConv`, `nDouble`, `nGate`, `nImage`, `nPhase`, `nTune`) place `CMakeLists.txt` at their root.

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

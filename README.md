# nBundle-Audio

A suite of **23 studio audio plugins** for mixing, mastering, vocal production, sound design, and metering, unified under an **Obsidian & Champagne Gold** visual design.

- **Formats**: `AU` (macOS), `VST3`, `CLAP` (via `clap-juce-extensions`)
- **Shared Features**: Unified preset browser (Factory + User XML presets with right-click rename/delete), right-click typed numeric entry on rotary knobs, A/B comparison, Undo/Redo, UI scaling (`75%–150%`), click-to-reset `MeterBridge`, async PDC reporting, and `OutputSafetyGuard` protection against clipping, `NaN`/`Inf`, and sudden level spikes
- **Verification**: Each plugin includes an offline DSP analysis CLI (`*Analysis`), 2x UI screenshot rendering, and passes Apple `auval`

---

## Plugin Catalog (23 Plugins)

### 1. Dynamics, Transients & Mastering
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nComp](./nComp/)** | Compressor | 7 compression models, oversampled `SoftClip`, M/S detector linking, SC `HPF/LPF/Focus`, `AUTO REL`, parallel `Mix`, OLED transfer curve & GR meter | [Plugin.png](./nComp/docs/Plugin.png) |
| **[nStrip](./nStrip/)** | Channel Strip | Gate (`Lookahead`, `Hysteresis`, `2:1/4:1`), unlinked `M/S` dynamics, per-band `ST/M/S` Dynamic EQ, `SC LISTEN`, preamp & saturation | [Plugin.png](./nStrip/docs/Plugin.png) |
| **[nLimit](./nLimit/)** | True Peak Mastering Limiter | 5 algorithms, BS.1770-4 4x FIR True Peak + ISP catch, `Transient/Release Link`, Noise-Shaped Dither + Auto-Blanking, LUFS target presets, `Unity` & `Delta` | [Plugin.png](./nLimit/docs/Plugin.png) |
| **[nClip](./nClip/)** | Mastering Clipper | ADAA1 `Hard`/`Soft`/`Tube`/`Cubic` + Multiband (`Solo`/`Bypass` & curve selector), `STRICT CEILING` ISP guard, `GAIN LINK`, `L/R \| M/S \| LINKED` | [Plugin.png](./nClip/docs/Plugin.png) |
| **[nTraShaper](./nTraShaper/)** | Multiband Transient Shaper | Independent Attack / Sustain (`Att Speed` / `Sus Speed`) across 1–3 bands, `STEREO/M-S/DUAL`, `EXT SC` + SC `HPF/LPF`, adjustable `Clip Ceiling` | [Plugin.png](./nTraShaper/docs/Plugin.png) |
| **[nGate](./nGate/)** | Precision Gate & Expander | `GATE`/`EXPANDER`/`UPWARD EXP`/`DUCK GATE`, `Ratio`/`Knee`, PDC `Lookahead`, 12/24 dB/oct SC filters, `LINKED/DUAL/M-S`, `MIDI IN/OUT`, draggable OLED | [Plugin.png](./nGate/docs/Plugin.png) |
| **[nDeEss](./nDeEss/)** | De-Esser & Resonance Suppressor | TPT SVF dynamic/overlap-normalized 16-band resonance control, `STEREO/MID/SIDE/DUAL`, `Voiced Guard`, `SC LISTEN`, `EXT SC`, `Delta` audition | [Plugin.png](./nDeEss/docs/Plugin.png) |
| **[nDuck](./nDuck/)** | Ducking / Sidechain Shaper | Custom ducking curve editor, audio and MIDI triggering (`nDuck` + `nDuck MIDI`) | [Plugin.png](./nDuck/docs/Plugin.png) |

### 2. EQ, Saturation & Bass
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nEQ](./nEQ/)** | Parametric Equalizer | 6 models, TPT SVF Dynamic EQ with `EXT SC`, selectable Linear-Phase (`LOW/MED/HIGH`), per-band `ST/M/S`, `LF/HF Q`, spectrum analyzer | [Plugin.png](./nEQ/docs/Plugin.png) |
| **[nSat](./nSat/)** | Multiband Saturator | 7 models with per-band model override, true pre-shaper `M/S`, `Sag/Dynamics`, phase-coherent Multiband Mix, `Pre HPF`/`Post LPF`, OS + Auto-Gain | [Plugin.png](./nSat/docs/Plugin.png) |
| **[nSub](./nSub/)** | Sub-Bass & Harmonic Enhancer | Tri-engine sub (`Divider`/`PLL Synth`/`Resonator`), psychoacoustic harmonics, `AUTO PHASE` correlator, `Orig Bass` trim & `Sub Tight` | [Plugin.png](./nSub/docs/Plugin.png) |

### 3. Vocals & Pitch
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nTune](./nTune/)** | Pitch & Formant Correction | Pre-filtered YIN + `Voice Range`, GCI-locked TD-PSOLA, `LIVE` low-latency mode, `MIDI Target`, `DETECT KEY`, A4 ref calibration, `CONS BYPASS` | [Plugin.png](./nTune/docs/Plugin.png) |
| **[nDouble](./nDouble/)** | Vocal Doubler & Harmonizer | 2/4 stereo voices with `HARMONY` in both modes, WSOLA + `VOCAL LOCK` PSOLA formant preservation, wet `Sibilance Guard`, draggable OLED voice stage | [Plugin.png](./nDouble/docs/Plugin.png) |

### 4. Space, Delay, Filters & Modulation
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nVerDel](./nVerDel/)** | Hybrid Reverb + Echo | 8 FDN reverb modes + 12 echo modes, clean `Freeze`, `Echo HPF/LPF`, series `Cross-Send`, Duck `BOTH/REV/ECHO` + Release, `TAP`, `GLIDE/FADE` | [Plugin.png](./nVerDel/docs/Plugin.png) |
| **[nVerb](./nVerb/)** | Algorithmic Reverb | Plate / Hall / Room / Chamber / Shimmer, `ER/Late` balance, `Bass RT60` multiplier, `Mono→Stereo`, `EXT SC`, `Mix Lock`, interactive OLED Tail EQ | [Plugin.png](./nVerb/docs/Plugin.png) |
| **[nDelay](./nDelay/)** | Studio & Creative Delay | Tape / BBD / Digital decoupled from `Ping-Pong`/`Cross FB`, clean `Freeze`, 4-stage `Diffusion`, `REPITCH/FADE`, `Kill Dry`, `Mix Lock`, `TAP` | [Plugin.png](./nDelay/docs/Plugin.png) |
| **[nConv](./nConv/)** | Convolution IR Processor | Off-thread IR builder, 4-ch `True Stereo`, Dual Custom IR A+B Blend + Drag-and-Drop, `Start/End Trim` & `Attack`, Hermite stretch, `Pre-Delay Sync`, `EXT SC` | [Plugin.png](./nConv/docs/Plugin.png) |
| **[nMod](./nMod/)** | Multi-Modulator | BBD Chorus, Flanger (`TZF` phase-aligned), Phaser, Dimension, `Harmonic Tremolo`, `SINE/TRI/DRIFT` + Host PPQ Lock, `Manual/Center Freq` | [Plugin.png](./nMod/docs/Plugin.png) |
| **[nFilter](./nFilter/)** | Creative Modulated Filter | Dual Filter A+B, nonlinear 4-pole ZDF Ladder + self-oscillation + 2x OS/ADAA1, Hermite `COMB`, PPQ Lock, `Step Glide` & 2–8 steps, `EXT SC` + MIDI | [Plugin.png](./nFilter/docs/Plugin.png) |

### 5. Stereo, Phase, Metering & Synthesis
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nImage](./nImage/)** | 3-Band Stereo Imager | LR4 crossover, `Mono Maker`, `Stereoize` (`Classic`/`Clean AP`), per-band `Dyn Width` & `Correlation Guard`, `ST/MONO/SIDE/L/R/SWAP`, `Auto-Gain` | [Plugin.png](./nImage/docs/Plugin.png) |
| **[nAlign](./nAlign/)** | Phase & Time Alignment | `ZERO LAT` / `PDC ±20ms` negative-delay advance, off-thread FFT `GCC-PHAT` + `Focus HPF/LPF`, `AUTO ALIGN` + `AUTO PHASE`, `TARGET/SUM/REF/DIFF` monitor | [Plugin.png](./nAlign/docs/Plugin.png) |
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

# nBundle-Audio

A suite of **35 studio audio plugins** for mixing, mastering, audio restoration, guitar/bass amp modeling, vocal production, sound design, drums, performance, and metering, unified under an **Obsidian & Champagne Gold** visual design.

- **Formats**: `AU` (macOS), `VST3`, `CLAP` (optional via `clap-juce-extensions`)
- **Shared Features**: Unified preset browser (Factory + User XML presets with in-overlay rename/delete and favourites), tactile hardware-styled rotary knobs with right-click typed numeric entry and tabular monospace readouts, `TooltipWindow` across the suite, A/B comparison, Undo/Redo, persistent UI scaling (`75%–150%`), click-to-reset IEC `MeterBridge` v2 with peak-hold & clip readout, lock-free cached parameters, async PDC reporting, and `OutputSafetyGuard` protection against clipping, `NaN`/`Inf`, and sudden level spikes
- **Verification**: Each plugin includes an offline DSP analysis CLI (`*Analysis`), 2x UI screenshot rendering, and passes Apple `auval`

---

## Plugin Catalog (35 Plugins)

### 1. Dynamics, Transients & Mastering
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nComp](./nComp/)** | Compressor | 7 compression models + 9-tube/iron `Tube Stage` (`COLOR/LINE`, `NFB` B+ sag, `Tran` snap, passive `MEQ Tone/Freq`), oversampled `SoftClip`, M/S linking, SC `HPF/LPF/Focus`, `AUTO REL`, parallel `Mix`, OLED curve & harmonic meter | [Plugin.png](./nComp/docs/Plugin.png) |
| **[nMBComp](./nMBComp/)** | Multiband Compressor / OTT | 4-band `TptSvf64` LR4 (`0 smp`) & 1025-tap `Linear-Phase` FIR (`512 smp`), downward + upward (`OTT` macro), per-band `Tube Stage` (`COLOR/LINE/VARI-MU`, `NFB` sag, `Tran`), `ST/M/S`, `Solo`/`Bypass`, `Lookahead` PDC, `EXT SC`, BS.1770-4 `Auto-Gain`, interactive FFT OLED | [Plugin.png](./nMBComp/docs/Plugin.png) |
| **[nStrip](./nStrip/)** | Channel Strip | Gate (`Lookahead`, `Hysteresis`, `2:1/4:1`), unlinked `M/S` dynamics, per-band `ST/M/S` Dynamic EQ, `SC LISTEN`, preamp & saturation | [Plugin.png](./nStrip/docs/Plugin.png) |
| **[nLimit](./nLimit/)** | True Peak Mastering Limiter | 5 algorithms, BS.1770-4 4x FIR True Peak + ISP catch, `Transient/Release Link`, Noise-Shaped Dither + Auto-Blanking, LUFS target presets, `Unity` & `Delta` | [Plugin.png](./nLimit/docs/Plugin.png) |
| **[nClip](./nClip/)** | Mastering Clipper | ADAA1 `Hard`/`Soft`/`Tube`/`Cubic` + Multiband (`Solo`/`Bypass` & curve selector), `STRICT CEILING` ISP guard, `GAIN LINK`, `L/R \| M/S \| LINKED` | [Plugin.png](./nClip/docs/Plugin.png) |
| **[nTraShaper](./nTraShaper/)** | Multiband Transient Shaper | 1–3 bands LR4, per-band `TIGHT/NORM/LOOSE`, separate `Att/Sus Tone Tilt`, 2x OS clipper, `STEREO/M-S/DUAL`, `EXT SC` + SC `HPF/LPF` | [Plugin.png](./nTraShaper/docs/Plugin.png) |
| **[nGate](./nGate/)** | Precision Gate & Expander | `GATE`/`EXP`/`UPWARD`/`DUCK`, `TRANSIENT` trigger, 2-band `Split-Band Gate`, `Ratio`/`Knee`, PDC `Lookahead`, 12/24 dB SC, `MIDI IN/OUT` | [Plugin.png](./nGate/docs/Plugin.png) |
| **[nDeEss](./nDeEss/)** | De-Esser & Resonance Suppressor | 513-bin `SPECTRAL` (STFT 1024-pt OLA) + TPT SVF 16-band resonance, 3-node OLED sensitivity curve, `STEREO/MID/SIDE/DUAL`, `Voiced Guard`, `EXT SC` | [Plugin.png](./nDeEss/docs/Plugin.png) |
| **[nClean](./nClean/)** | Audio Restoration Suite | `ADAPTIVE`/`LEARNED`/`NEURAL` (22-band ERB GRU voice isolator) OM-LSA `De-Noise` + 5 draggable emerald threshold nodes in OLED, Spectral `De-Reverb`, `CLICK \| CLIP/PLOS` UI (Cubic Hermite `De-Clip`, dynamic `De-Plosive`, zero-latency `De-Click`), 1–8 harmonic `50/60 Hz De-Hum`, 24 dB/oct Rumble HPF, `DIFF` audition | [Plugin.png](./nClean/docs/Plugin.png) |
| **[nDuck](./nDuck/)** | Ducking & Phase Shaper | `SYNC/MIDI/AUDIO` trigger + PDC `Lookahead`, 2/3-band LR4 `SPLIT` ducking + 8 MIDI-switchable curve banks, `STEREO/MID/SIDE`, `DELTA`, `SNAP` + tension handles, Hilbert `Phase Match` & `Bass Mono` | [Plugin.png](./nDuck/docs/Plugin.png) |
| **[nMBDuck](./nMBDuck/)** | 3-Band Multiband Ducker | Phase-coherent 3-band `TptSvf64` LR4 (`0.0000 dB` flat sum), 3 independent spline curves + 8 MIDI banks, independent polyrhythmic rates, `SYNC`/`MIDI`/`AUDIO` (PDC `Lookahead`) & Trackspacer-style 3-band `ENV FOLLOW`, per-band `ST/MID/SIDE`, `Solo`/`Bypass`/`Gain`, `Bass Mono`, `DELTA` | [Plugin.png](./nMBDuck/docs/Plugin.png) |

### 2. EQ, Saturation & Bass
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nEQ](./nEQ/)** | Mastering & Spectral Dynamic EQ | 6 models, interactive 20-band OLED (`4 classic + 16 extra` dbl-click/drag/right-click + XML persistence), floating `SPEC` WOLA Spectral Dynamics drawer, `HUB` Cross-Instance List & red Collision Heatmap, `MATCH` EQ Match, Dynamic EQ with `EXT SC`, Linear-Phase (`LOW/MED/HIGH`), per-band `ST/M/S`, live RTA | [Plugin.png](./nEQ/docs/Plugin.png) |
| **[nSat](./nSat/)** | Multiband Saturator | 7 models (magnetic hysteresis + HF self-erasure on `TAPE`/`XFMR`), per-band override, bipolar `Dyn Drive`, `Sag`, pre-shaper `M/S`, `Pre HPF`/`Post LPF` | [Plugin.png](./nSat/docs/Plugin.png) |
| **[nTape](./nTape/)** | Vintage Tape, Cassette & Vinyl | 6 modular retro engines (`Noise/Vinyl + Follow`, Hermite `Wow & Flutter`, 2× OS ADAA `Tape Distort`, `Bit/SR Crush`, `Magnetic Dropouts`, `Spring/Plate Space`) + hero `MAGNITUDE` macro, animated tape reels OLED | [Plugin.png](./nTape/docs/Plugin.png) |
| **[nAmp](./nAmp/)** | Neural & Tube Amp + Dual Cab IR | Native `.nam` (**LSTM** & **WaveNet**) loader with 6 built-in `.nam` profiles + drag-and-drop, 5 multi-stage 4× OS tube amps, switchable `PEDALS` rack (Gate, Pre-Comp, Tube Screamer OD, Stereo Chorus, Tape Ping-Pong Delay), live OLED `TUNER`, 4096-tap Hybrid FFT Dual Cab IR + custom WAV, `Room` | [Plugin.png](./nAmp/docs/Plugin.png) |
| **[nSub](./nSub/)** | Sub-Bass & Harmonic Enhancer | Tri-engine sub (`Divider` / YIN-tracked `PLL Synth` / `Resonator`), `Order Tilt` harmonics, `AUTO PHASE` correlator, `Orig Bass` trim, `Sub Tight` & `Sub Limiter` | [Plugin.png](./nSub/docs/Plugin.png) |

### 3. Vocals & Pitch
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nTune](./nTune/)** | Pitch, Graph Mode & Harmony | Interactive Piano-Roll **Graph Mode** UI (`CAP`/`SEGMENT`/`SPLIT`/`JOIN`, draggable note blobs for pitch/drift/vibrato/formant/gain + XML persistence), HPR breath-preserving GCI-locked TD-PSOLA, `LIVE` 14.7 ms mode, `TONE \| HARMONY` 4-Voice Poly Harmony & `JUST INT`, `MIDI Target`, `DETECT KEY` | [Plugin.png](./nTune/docs/Plugin.png) |
| **[nDouble](./nDouble/)** | Vocal Doubler & Harmonizer | 2/4 stereo voices, scale-aware Diatonic Harmonizer (`3rd`/`6th`/`5th-3rd`), WSOLA + true PSOLA `VOCAL LOCK` formant shift, `Sibilance Guard`, `Low Mono` | [Plugin.png](./nDouble/docs/Plugin.png) |

### 4. Space, Delay, Filters & Modulation
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nVerDel](./nVerDel/)** | Hybrid Reverb + Echo | 8 FDN reverb + 12 echo modes, Echo Feedback `Pitch-Shift` (`±12/±7 st`), multi-tap `Pattern`, clean `Freeze`, `Cross-Send`, Duck `HPF/LPF`, `TAP`, `GLIDE/FADE` | [Plugin.png](./nVerDel/docs/Plugin.png) |
| **[nVerb](./nVerb/)** | Algorithmic Reverb | 8 modes (`Plate`/`Hall`/`Room`/`Chamber`/`Shimmer`/`Nonlin`/`Spring`/`Blackhole`), 3-band FDN `Low/Mid/High RT60`, `ER/Late`, `Diffusion`, `EXT SC`, interactive OLED EQ | [Plugin.png](./nVerb/docs/Plugin.png) |
| **[nDelay](./nDelay/)** | Studio & Creative Delay | Tape/BBD/Digital decoupled from `Ping-Pong`/`Cross FB`, visual `Multi-Tap` patterns, `Pitch FB` (`±12/+7/Detune`), `M/S` matrix, clean `Freeze`, `Diffusion`, `TAP` | [Plugin.png](./nDelay/docs/Plugin.png) |
| **[nConv](./nConv/)** | Convolution IR Processor | Off-thread IR builder, 4-ch `True Stereo` spaces & paired `*_L`/`*_R` WAV auto-loader, `ER / 3B` UI (3-band LR4 Decay + ER/Late Split & OLED marker), Dual Custom IR A+B + `◀/▶` folder browser, `LUFS Auto-Norm`, 5-band interactive OLED Tail EQ, `Start/End Trim` & `Attack` | [Plugin.png](./nConv/docs/Plugin.png) |
| **[nMod](./nMod/)** | Multi-Modulator | BBD Compander Chorus, phase-aligned `TZF` Flanger, `Barberpole` Phaser, Dimension, `Harmonic Tremolo`, `SINE/TRI/DRIFT` + PPQ Lock, `EXT SC` + `Env Duck` | [Plugin.png](./nMod/docs/Plugin.png) |
| **[nFilter](./nFilter/)** | Creative Modulated Filter | Dual A+B, nonlinear 4-pole ZDF Ladder + self-osc + 2x OS/ADAA1, 3-band `VOWEL FORMANT`, Drive `PRE/POST/BOTH`, PPQ Lock, `Step Glide` 2–8, `EXT SC`, MIDI Vel & ADSR | [Plugin.png](./nFilter/docs/Plugin.png) |
| **[nStageFX](./nStageFX/)** | Performance Multi-FX Station | 10-mode `Macro FX` + `Freeze` + `Auto-Build Ramp` (`2–16B` + Auto-Drop), 3-band LR4 `Band FX`, 6-zone `Pad Roll` (Drag-Drop WAV, `Decay`/`Tone`, `Pre/Post`, 32-step `Overdub`, Chromatic MIDI), `FX Duck` (`1/4 Pump`/`Audio`/`EXT SC`), `Mono Sub` + `Build Width`, `S1–S4` Morph Snapshots, `Exit` Lever | [Plugin.png](./nStageFX/docs/Plugin.png) |

### 5. Stereo, Phase, Metering, Drums & Synthesis
| Plugin | Purpose | Key Features | UI |
| :--- | :--- | :--- | :---: |
| **[nImage](./nImage/)** | 3-Band Stereo Imager | TPT SVF LR4 crossover, `Mono Maker`, `Stereoize` (`Classic`/`Clean AP`), per-band `Dyn Width` & exact quadratic `Correlation Guard`, `ST/MONO/SIDE/L/R/SWAP`, `Auto-Gain` | [Plugin.png](./nImage/docs/Plugin.png) |
| **[nAlign](./nAlign/)** | Phase & Time Alignment | `ZERO LAT` / `PDC ±20ms` negative-delay advance, SR-scaled off-thread FFT `GCC-PHAT` + `Focus HPF/LPF`, notch-free `TptSvf64` `AUTO PHASE`, `TARGET/SUM/REF/DIFF` monitor | [Plugin.png](./nAlign/docs/Plugin.png) |
| **[nAlignMix](./nAlignMix/)** | Multi-Track Group Auto-Aligner | Inter-instance 8-group (`A–H`) live drum/multi-mic auto-aligner (no sidechain needed), 1-click `ALIGN GROUP` (`Weighted GCC-PHAT` + `TIME+PHASE` All-Pass + persistent 1024-tap `SPECTRAL` FIR), uniform `PDC ±25ms` & smart `ZERO LAT`, `GROUP MATRIX` + `CORR+WAVE` OLED | [Plugin.png](./nAlignMix/docs/Plugin.png) |
| **[nPhase](./nPhase/)** | Plugin Rack & Phase Linearizer | Async `AU`/`VST3` serial rack with per-slot `ON/OFF`, `BYP ALL`, side-by-side floating UIs, muted Farina Log-Sweep `CALIBRATE` + Welch `AUTO LEARN`, persistent session IR, unreported `FIX PDC` repair, Unity-Magnitude All-Pass FIR (`1024–8192` taps), `Pre-Ring Guard`, `LINKED`/`DUAL`/`M-S`, enlarged `PHASE`/`GROUP DLY`/`IMPULSE` OLED | [Plugin.png](./nPhase/docs/Plugin.png) |
| **[nMix](./nMix/)** | AI Mix Console & 2.5D Mix Stage | Multi-instance `TRACK`+`MASTER` mixing console (up to 32 tracks), interactive 2.5D acoustic `Mix Stage` (`Pan`/`Depth`/`Width`), 8 Genre Stages & Tonal Balance corridors + `REF WAV` match, real-time inter-track `Anti-Masking`, GCC-PHAT `Auto-Align`, 7-module per-track rack + sub-ms analytical `nPhase` FIR (`512 smp` uniform PDC), Master Bus finishing & Global `RAW A/B` | [Plugin.png](./nMix/docs/Plugin.png) |
| **[nMeter](./nMeter/)** | Studio Analyzer & Reference Player | Isolated Live vs async-loaded `REF` metering, exact symmetric ITU-R BS.1770-4 4x FIR True Peak + `Overs`, `LRA`, delivery targets, Loudness History, 4096-pt `M/S` FFT, Scrub/Loop A-B/DAW Sync | [Plugin.png](./nMeter/docs/Plugin.png) |
| **[nRASS](./nRASS/)** | Real-Time Acoustic & Spectral Suite | Off-thread 7/8-stage multirate `MR-FFT` (`0.73 Hz` LF / `21 ms` HF, `0.14%` CPU), `MIX SPECTRUM` (`L+R`/`M`/`S` + Target Curves + Resonance Callouts), `H1` Transfer Fn + `Coherence`, Multi-Mic `Spatial Averaging` (Power & Complex), `LINK TX-RX`, `Live IR/ETC/RT60`, `RTA + Spectrograph`, IEC 61672 `1m/15m LAeq` Compliance Logger + Alarm & CSV Export | [Mix_Spectrum.png](./nRASS/docs/Mix_Spectrum.png) |
| **[nDrumix](./nDrumix/)** | Multi-Out Drum Sampler | 32-pad lock-free drum machine (32 stereo outs, 128 voices), Per-Pad FX Strip (`TPT SVF` Filter, `ADAA1` Punch Drive, Pitch Env, Transient Shaper), up to 8 Velocity & Round-Robin Layers, 16-Step Sequencer + `.mid` export, XO-style `2D MAP` & 1-click `SIMILAR` swap, AHDSR, `NDK1`/`NDK2`+`EXT3` kits | [Plugin.png](./nDrumix/docs/Plugin.png) |
| **[nSynth](./nSynth/)** | Polyphonic Synthesizer | Dual-layer 128-voice MPE synth, Drag-and-Drop Mod Matrix + 16 MSEGs, DDS1 Multi-Frame Wavetable Scan & `Phase Warp`, Serum/Vital multi-frame `.wav` import & FFT `SPECTRAL MORPH`, 8 reorderable FX including 3-Band **OTT Multiband Compressor**, Per-Layer Arp, Live Scope | [Plugin.png](./nSynth/docs/Plugin.png) |
| **[n1080](./n1080/)** | 64-Voice 2U Rack Synthesizer | Brand-free hardware-accurate 2U rackmount PCM synth module with exact front-panel buttons, backlit `40×2` LCD, `VALUE` jog dial, `VOLUME (PUSH: PREVIEW)`, `PALETTE`/`COMPARE`/`WRITE`/`ROM PLAY`, 64-voice 4-Tone **10 Structures** (incl. Ring Mod & Boost), 128-wave 32 kHz PCM ROM + FXM, **40 EFX** + Chorus + 8-mode FDN Reverb, 16-part `PERFORM`/`GM` & `RHYTHM` modes, plus toggleable Deep Editor & Playable Keyboard | [Plugin.png](./n1080/docs/Plugin.png) |

---

## Shared Architecture (`Common/`)

All plugins share core header-only modules from [`./Common/`](./Common/):
- `NBundleTheme.h` — **Obsidian & Champagne Gold** palette, `kCardTop` lighting, `drawOledFrame`, `drawGlowingPath`, UI & tabular monospace font helpers
- `NBundleLookAndFeel.h` — tactile hardware-styled rotary knobs, full JUCE control overrides (`ComboBox`, `PopupMenu`, `ToggleButton`, `LinearSlider`, `ScrollBar`, `Tooltip`), lifetime-safe right-click numeric entry, persistent UI scaling, and IEC `MeterBridge` v2
- `NBundleDsp.h` — exact symmetric 48-tap ITU-R BS.1770-4 `TruePeak4xFir`, exact bilinear `KWeightFilter`, `TptSvf64` & `LinkwitzRiley3Band`, `ThiranHalfSampleDelay`, `AdaaTanh`, `CachedParam`, `AsyncLatencyReporter`, and `OutputSafetyGuard`
- `NBundleTube.h` / `NBundleTubePanel.h` — shared ADAA1 9-tube & dual-transformer stage (`COLOR / LINE / VARI-MU`, `VINTAGE / STOCK / MODERN`, open-loop `+5 dB` `NFB` with B+ sag, `Headroom`, `H2 / H3`, `Input / Output Iron`, `Tran` remote-cutoff shaper, passive `MEQ-A Tone / Freq`, and live `H2..H7` OLED analyzer)
- `NBundlePresetDisplay.h` / `NBundlePresetBrowser.h` — unified factory and user XML preset browser with in-overlay rename and favourites
- `clap-juce-extensions/` — optional **CLAP** format wrapper (auto-skipped if not initialized)

---

## Building & Installing (macOS, Linux, Windows)

Requirements: **CMake >= 3.22**, **C++17 toolchain** (Xcode/Clang on macOS, GCC/Clang + Ninja on Linux, Visual Studio 2022/MSVC on Windows).

### One-Command Full-Suite Build & Install Scripts (`scripts/`)

Each platform script discovers all 34 plugins automatically, reuses a single local JUCE checkout across builds, compiles Release bundles, and installs them into the OS standard plugin folders:

- **macOS** (`AU` + `VST3` + optional `CLAP`, ad-hoc codesign, refreshes `AudioComponentRegistrar`, optional `--auval`):
  ```bash
  ./scripts/build_install_macos.sh                  # Build & install all 34 plugins to ~/Library/Audio/Plug-Ins
  ./scripts/build_install_macos.sh --auval          # Build, install, and validate all AUs with Apple auval
  ./scripts/build_install_macos.sh --only nEQ nMBDuck # Build & install selected plugins only
  ./scripts/build_install_macos.sh --system         # Install system-wide (/Library/Audio/Plug-Ins)
  ```
- **Linux** (`VST3` + optional `CLAP`, uses Ninja when available):
  ```bash
  ./scripts/build_install_linux.sh                  # Build & install all 34 plugins to ~/.vst3 (~/.clap)
  ./scripts/build_install_linux.sh --system         # Install system-wide (/usr/local/lib/vst3)
  ./scripts/build_install_linux.sh --only nMBComp nMBDuck
  ```
- **Windows (PowerShell)** (`VST3` + optional `CLAP`):
  ```powershell
  .\scripts\build_install_windows.ps1                      # Build & install all 34 plugins to %LOCALAPPDATA%\Programs\Common\VST3
  .\scripts\build_install_windows.ps1 -SystemWide          # Install to C:\Program Files\Common Files\VST3
  .\scripts\build_install_windows.ps1 -Only nTape,nMBDuck
  ```

### Single-Plugin Manual Build

Most plugins keep their CMake project inside a `JUCE/` subdirectory (e.g., `nVerDel/JUCE`), while 16 plugins (`nAlign`, `nAlignMix`, `nAmp`, `nClean`, `nConv`, `nDouble`, `nDrumix`, `nGate`, `nImage`, `nMBComp`, `nMBDuck`, `nMix`, `nPhase`, `nRASS`, `nTape`, `nTune`) place `CMakeLists.txt` at their root.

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

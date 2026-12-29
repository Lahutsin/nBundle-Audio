# nClean — 3-in-1 Studio Audio Restoration

**nClean** is a flagship 3-stage studio audio restoration plugin from **nBundle Audio** (`VST3` / `AU` / optional `CLAP`), combining precision **De-Hum & Subsonic Rumble**, zero-latency **Transient De-Click**, and a dual-engine **Spectral STFT De-Noise + De-Reverb** processor in one clean Obsidian & Champagne Gold interface.

## DSP Architecture

1. **Stage 1 — Precision De-Hum & Subsonic Rumble HPF (Zero-Latency Pre-Stage)**
   - **Subsonic Rumble HPF (`OFF / 20–180 Hz`)**: 4th-order (`24 dB/oct`) maximally-flat Butterworth cascaded `TptSvf64` high-pass filter eliminating mic stand rumble, plosive thumps, and sub-bass air-handling noise.
   - **Surgical De-Hum Comb (`OFF / 50 Hz / 60 Hz`, `1–8` Harmonics)**: Ultra-narrow high-Q (`Q = 34..44.5`) `TptSvf64` notch comb stripping AC mains hum and odd/even overtones with `< 0.02 dB` coloration on vocal tones.
2. **Stage 2 — Zero-Latency Transient De-Click, De-Plosive & Cubic Hermite De-Clip**
   - **Transient De-Click / Mouth De-Pop**: 3rd-order backward-difference high-pass innovation detector against an adaptive local roughness baseline (`> 34 dB` click reduction, `0.0000%` clean sine THD).
   - **Dynamic De-Plosive (`dePlosiveAmount`, `0–100%`)**: 20–165 Hz air-blast transient vs 300–3500 Hz vocal-body detector driving a smooth `TptSvf64` dynamic low-shelf (`-11.7 dB` on 55 Hz plosives with `0.00 dB` loss at 800 Hz).
   - **Cubic Hermite De-Clip (`deClipAmount`, `deClipThresh`)**: Reconstructs flat-topped clipped waveform crests inside the STFT frame with zero extra latency (restores `0.45` hard-clipped sine peak to `0.81`, slashing THD from `21.76%` down to `1.63%`).
3. **Stage 3 — Tri-Engine Spectral STFT Restoration (`1024`-pt Periodic Hann OLA, 75% Overlap, Exact `1024`-smp PDC)**
   - **Spectral De-Noise (`ADAPTIVE` / `LEARNED` / `NEURAL`, `0–36 dB` Reduction, `-18..+18 dB` Threshold, `Smoothness`)**:
     - **`LEARN NOISE`**: Captures an exact 513-bin noise power profile and Base64-serializes it in DAW project state (`learnedNoiseB64`) and user presets.
     - **`ADAPTIVE`**: Sliding Minimum-Statistics + Spectral-Valley Tonal Guard tracks broadband room hiss and HVAC automatically while protecting sustained musical notes and vocal harmonics.
     - **`NEURAL` (22-Band ERB Recurrent Voice Isolator)**: Real-time Glasberg-Moore 22-band ERB acoustic feature extractor (harmonic comb pitch strength, spectral tonality, crest) + per-band & global GRU recurrent speech-presence network suppressing sudden **non-stationary noise bursts** by **`-26.0 dB`** with only **`0.24 dB`** voice loss.
     - **5-Node Multi-Band Spectral Threshold Shaping** (`120 Hz / 500 Hz / 1.5 kHz / 4 kHz / 10 kHz`, `-18..+18 dB` per node via `setBandThresholdOffsetDb`).
     - **Cohen OM-LSA / Ephraim-Malah Decision-Directed MMSE Suppression**: Combines `alpha = 0.94..0.98` a-priori SNR smoothing, Speech Presence Probability weighting, 3-bin spectral smoothing, and zero-phase Tukey IR gain-mask windowing for artifact-free restoration with zero musical noise.
   - **Spectral De-Reverb (`0–100%` Amount, `100–1500 ms` Tail, `Focus`)**: Per-bin Late-Reverb Tail Estimator with a `~21 ms` early/direct guard window and onset/decay discrimination that removes late diffuse room ring while preserving direct attacks.
   - **Spectral Tone Preservation (`Voice Air`, `0–100%`)**: Protects tonal vocal presence and upper harmonic air (`1.2–15 kHz`) from over-damping.
4. **Master Monitoring & Safety**
   - **Listen Modes**: `CLEAN`, `DIFF` (exact phase-aligned delta `dryAligned - clean`), `NOISE ONLY` (Stage 3 spectral residual), and `BYPASS`.
   - Phase-aligned `Mix` (`0–100%`), smooth `Power` crossfade, `Output Trim` (`-12..+12 dB`), `OutputSafetyGuard`, and `AsyncLatencyReporter` (`1024 smp`).

## Flagship UI & Presets

- `1040 × 600` scalable (`75%–150%`) Obsidian & Champagne Gold UI with unified 46 px header (`Power`, `PresetDisplay`, `PresetBrowser`, `A/B`, `Undo/Redo`, `CLEAN | DIFF | NOISE | BYP`, `Scale`).
- **Interactive Spectral Restoration OLED**: Live Input Spectrum (amber), Cleaned Output Spectrum (glowing cyan), Tracked/Learned Noise Floor (dashed gold), real-time Reduction Activity wash, Rumble/De-Hum frequency markers, hover readout, and live GR/Hum/Click/PDC telemetry pills.
- **4 Module Cards** (`DE-HUM & RUMBLE`, `DE-CLICK`, `SPECTRAL DE-NOISE`, `DE-REVERB & VOICE PROTECT`) + full-height IEC **`MeterBridge` v2**.
- **16 Curated Factory Presets** across `Vocals`, `Dialogue`, `De-Reverb`, `Broadband`, `De-Hum`, `De-Click`, `Instruments`, and `Utility`.

## Build & Verification (macOS)

```bash
cmake -S nClean -B nClean/build -DCMAKE_BUILD_TYPE=Release
cmake --build nClean/build --target nClean_AU nClean_VST3 nCleanAnalysis -j 6

# Run 11-gate offline DSP verification suite (11 / 11 PASS, 0.68% RT CPU)
./nClean/build/nCleanAnalysis_artefacts/Release/nCleanAnalysis

# Install AU & VST3 bundles
cp -R nClean/build/nClean_artefacts/Release/AU/nClean.component ~/Library/Audio/Plug-Ins/Components/
cp -R nClean/build/nClean_artefacts/Release/VST3/nClean.vst3 ~/Library/Audio/Plug-Ins/VST3/
auval -v aufx nCln NBUD
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for full verification metrics.

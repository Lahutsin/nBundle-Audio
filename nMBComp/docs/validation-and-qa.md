# nMBComp Validation And QA

`nMBComp` is validated with an automated 13-gate offline DSP verification suite (`nMBCompAnalysis`) plus real-world DAW host QA checks.

## Offline Verification (`nMBCompAnalysis`)

Build and run from the repository root:

```bash
cmake -S nMBComp -B nMBComp/build -DCMAKE_BUILD_TYPE=Release
cmake --build nMBComp/build --config Release --target nMBComp_AU nMBComp_VST3 nMBCompAnalysis -j 8
./nMBComp/build/nMBCompAnalysis_artefacts/Release/nMBCompAnalysis
```

To regenerate the 2x Retina UI screenshot (`2160 x 1448`):

```bash
./nMBComp/build/nMBCompAnalysis_artefacts/Release/nMBCompAnalysis --screenshot nMBComp/docs/Plugin.png
```

## Automated Acceptance Gates (13 / 13 Passing)

| Gate | Scenario | Measured Baseline | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | Neutral 4-Band LR4 Unity Sum Flatness (`40 Hz - 16 kHz`) | `maxErr = 0.00025 dB`, `latency = 0 smp` | `< 0.05 dB`, `0 smp` | PASS |
| **Gate 2** | Linear-Phase 4-Band Unity Sum & Exact PDC | `maxErr = 0.00021 dB`, `reportedPDC = 512 smp`, `impulsePeak = 512 smp` | `< 0.05 dB`, exact `512 smp` | PASS |
| **Gate 3** | Per-Band Frequency Isolation (LOW vs 4 kHz; HIGH vs 80 Hz) | `LOW@80Hz = -15.22 dB`, `LOW@4kHz = 0.0000 dB`; `HIGH@10kHz = -17.47 dB`, `HIGH@80Hz = 0.0000 dB` | `< -12 dB` in-band, `< 0.05 dB` out-of-band | PASS |
| **Gate 4** | Downward Compression Ratio (4:1 @ -20 dB) & Threshold + GR Metering | `aboveGain = -9.03 dB` (exp `-9.00`), `meterB2 = -9.05 dB`, `belowGain = -0.0000 dB` | `±0.35 dB`, `< 0.05 dB` below | PASS |
| **Gate 5** | Upward Compression / OTT Quiet Lift & Loud Tame + Silence Gate | `quiet(-42 dB) = +14.00 dB`, `loud(-4 dB) = -9.47 dB`, `silenceRms = 0.00000000` | `> +8 dB`, `< -8 dB`, `< 1e-7` | PASS |
| **Gate 6** | Lookahead (`5.0 ms`) PDC Alignment & Neutral `DELTA` Null | `minPDC = 240 smp`, `minNull = -162.6 dB`; `linPDC = 752 smp`, `linNull = -163.6 dB` | Exact PDC, `< -80 dB` | PASS |
| **Gate 7** | M/S Per-Band Independence (Compressing HIGH `SIDE` only) | `MID change = 0.0000 dB`, `SIDE change = -18.29 dB` | `MID < 0.05 dB`, `SIDE < -12 dB` | PASS |
| **Gate 8** | External Sidechain Band Ducking (`LOW` keyed by 75 Hz SC) | `busLayout = OK`, `ducking = -16.80 dB` | `< -12 dB` | PASS |
| **Gate 9** | Mono-in -> Stereo-out Bus & Oversized Block Chunking (`2048 > 512`) | `applied = OK`, `rmsL = 0.1917`, `rmsR = 0.1917`, `maxLRDiff = 0.0000000` | Finite, identical L/R | PASS |
| **Gate 10** | State Round-Trip + `NaN`/`Inf` `OutputSafetyGuard` + CPU Headroom | `state = OK`, `safety = OK`, `MIN_CPU = 1.06%`, `LIN_CPU = 3.56%` | `< 5.0%` RT CPU | PASS |
| **Gate 11** | Per-Band `Tube Stage` (`H2/H3`, `LINE`/`VARI-MU`, `Headroom`, `NFB` + B+ Sag, `Tran` Snap, Recall & Automation) | `H3 fold = -93.4 dBr`, `NFB lift = +8.1/+13.7 dB` (`0.29 dB` drift, `0.85 dB` sag), `Tran = 10.6 / 7.1 / 5.1 dB` (`+8.1 dB` crest) | `< -65 dBr` fold, `< 1.8 dB` drift, `< 1e-4` DC | PASS |
| **Gate 12** | LMF `Tube Stage` `SIDE` Routing, Band Bypass Isolation & `40 Hz` Sub-Bass Retention | `Mid = 0.400000`, `Side H3 = -26.44 dBr`, `bypass H3 = -140.00 dBr`, `40 Hz = 0.399997` | Exact Mid/40 Hz unity, `bypass < -100 dBr` | PASS |
| **Gate 13** | Legacy Pre-Tube Project State Migration | `4/4` bands reset to `Tube Stage = Off` when loading pre-tube XML | All bands `mode == 0` | PASS |

## Real-Time & Thread-Safety Guarantees

- **Zero Audio-Thread Allocations or String Lookups**: All 99 parameters (15 global + 48 dynamics + 36 per-band Tube Stage) are bound via `nbundle::dsp::CachedParam`; delay lines, lookahead smoothers, and FIR rings are pre-allocated in `prepareToPlay()`; oversized host buffers are automatically chunked (`<= 512` samples).
- **Zero-Drift Lookahead Smoother**: `LookaheadGainSmoother` uses a fixed-point `int64_t` (`2^24` scale) 2-pass running sum, providing $O(1)$ raised-cosine smoothing with zero floating-point accumulation drift and bit-exact `0.0 dB` unity at neutral.
- **Lock-Free Visualization**: Pre/Post 2048-pt FFT spectrum rings and per-band GR/level meters publish via relaxed/release-acquire atomics without any mutexes on the audio thread.
- **UI & Host Lifecycle Safety**: `undoManager` is declared before `apvts`, async `FileChooser` callbacks capture `juce::Component::SafePointer`, all interactive OLED drags pair `beginChangeGesture()` / `endChangeGesture()` (with destructor cleanup), and `OutputSafetyGuard` protects downstream outputs against `NaN`/`Inf` or runaway peaks.

## Host QA Checklist

- Validate Audio Unit with `auval -v aufx nMb1 NBUD` after installation.
- Verify DAW PDC updates cleanly when toggling `MIN PH` <-> `LIN PH` (`0` <-> `512` samples) and sweeping `Lookahead` (`0..10 ms`).
- Confirm interactive OLED dragging of `X1 / X2 / X3`, band `Threshold`, and `Makeup` records smooth automation lanes in the host.
- Test external sidechain routing (`EXT SC`) on stereo tracks and Mono-to-Stereo insertion on mono vocal/bass tracks.
- Verify full state recall across session save/reopen and A/B slot switching.

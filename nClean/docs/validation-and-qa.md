# nClean Validation And QA

Automated offline DSP verification is provided by the `nCleanAnalysis` console harness, exercising `NCleanAudioProcessor` end-to-end across all 3 restoration stages, bus layouts, state serialization, safety guards, and real-time CPU budgets.

## Running the Harness

```bash
cmake -S nClean -B nClean/build -DCMAKE_BUILD_TYPE=Release
cmake --build nClean/build --target nCleanAnalysis -j 6
./nClean/build/nCleanAnalysis_artefacts/Release/nCleanAnalysis
```

## Automated Acceptance Gates (11 / 11 Passing)

| Gate | Scenario | Measured Result | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | Unity Neutral Passthrough (`0 dB` reduction, all stages off) + exact PDC | `pdc = 1024 smp`, `flatnessErr = 0.00000 dB`, `maxSampleErr = 0.00000` | `< 0.05 dB`, `1024 smp` | PASS |
| **Gate 2** | Precision De-Hum `50 Hz` & `60 Hz` (`f0`, `2f0`, `3f0` notches + `440 Hz` vocal tone) | `50 Hz minNotch = 25.98 dB (440 Hz loss = 0.01 dB)`, `60 Hz minNotch = 30.74 dB (440 Hz loss = 0.02 dB)` | `> 25 dB`, `< 0.5 dB` | PASS |
| **Gate 3** | Subsonic Rumble `24 dB/oct` Butterworth HPF (`85 Hz` cutoff) | `30 Hz atten = 36.19 dB`, `200 Hz loss = 0.00 dB` | `> 20 dB`, `< 0.5 dB` | PASS |
| **Gate 4** | Zero-Latency De-Click (`1-smp` & `3-smp` clicks on `1 kHz` sine) + Sine Purity | `clickRed = 34.50 dB`, `clean 1 kHz THD = 0.0000%` | `> 12 dB`, `< 0.5%` | PASS |
| **Gate 5** | Learned Spectral De-Noise (OM-LSA, pink noise + `1 kHz` / `2.5 kHz` tones) | `noiseRed = 21.43 dB`, `1 kHz loss = 0.11 dB`, `2.5 kHz loss = 0.08 dB` | `> 18 dB`, `< 1.5 dB` | PASS |
| **Gate 6** | Adaptive Spectral De-Noise (Minimum-Statistics + Spectral-Valley Guard, no Learn) | `SNR 18.57 dB -> 40.57 dB (+22.00 dB gain)` | `> +12 dB` | PASS |
| **Gate 7** | Spectral De-Reverb (20 ms direct burst + `500 ms` RT60 diffuse tail) | `tailRed = 11.88 dB`, `directBurstLoss = 0.79 dB` | `> 8 dB`, `< 1.5 dB` | PASS |
| **Gate 8** | `DIFF` (Delta) Audition Exactness (`dryAligned - clean`) | `maxErr = 0.00000`, `diffRms = 0.1678` | `< 1e-3`, non-zero | PASS |
| **Gate 9** | `Mono -> Stereo` Bus Handling & Oversized `2048`-smp Block (prepared for `512`) | `layoutOK = YES`, `oversized2048 = OK`, `maxLRDiff = 0.000000e+00`, `ch1Rms = 0.244` | Supported, L=R, finite | PASS |
| **Gate 10** | State Round-Trip (`learnedNoiseB64`), NaN/Inf `OutputSafetyGuard`, CPU Headroom | `stateOK = YES`, `profileErr = 0.000000e+00`, `NaN/InfGuard = OK`, `CPU = 0.68% RT` | Exact recall, finite, `< 4% RT` | PASS |
| **Gate 11** | De-Clip + De-Plosive + `NEURAL` 22-Band ERB GRU Voice Isolator + 5-Band Threshold Curve | `DeClip(pk=0.81, THD 21.76%->1.63%)`, `DePlos(55Hz=-11.70 dB, 800Hz=0.00 dB)`, `Neural(burst=-26.01 dB, voiceLoss=0.24 dB)`, `5Band4kDelta=22.45 dB` | Crest restore, plosive cut, non-stationary burst cut `> 14 dB` | PASS |

## Real-Time & Engineering Guarantees

- **Zero Audio-Thread Allocations / String Lookups**: All 18 parameters read via `nbundle::dsp::CachedParam`; all STFT, overlap-add, and delay buffers preallocated in `DspProcessor`.
- **Exact COLA & PDC**: Periodic 1024-pt Hann analysis × synthesis (`1/1.5` normalization) at 75% overlap (`256`-sample hop) with exact `1024`-sample dry & Stage-2 alignment delay rings (`0.00000 dB` neutral flatness error).
- **Safe Lifecycle & Concurrency**: `undoManager` declared before `apvts`; `SafePointer`-guarded async file dialog; `SpinLock::ScopedTryLockType` non-blocking telemetry & profile handoff on audio thread; `AsyncLatencyReporter` + `OutputSafetyGuard`.
- **Session Persistence**: Captured 513-bin learned noise profiles serialize via Base64 (`learnedNoiseB64`) in both DAW session state (`getStateInformation`/`setStateInformation`) and user XML presets.

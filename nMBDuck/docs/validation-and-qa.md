# nMBDuck Validation And QA

Automated offline DSP, crossover flatness, polyrhythmic timing, sidechain lookahead PDC, dynamic `ENV FOLLOW`, state persistence, bus-layout, safety-guard, and CPU verification is provided by `nMBDuckAnalysis` (12 gates).

## Running the Harness

```bash
cmake -S nMBDuck -B nMBDuck/build -DCMAKE_BUILD_TYPE=Release
cmake --build nMBDuck/build --config Release --target nMBDuckAnalysis -j 8
./nMBDuck/build/nMBDuckAnalysis_artefacts/Release/nMBDuckAnalysis
```

## Automated Acceptance Gates (12 / 12 Passing)

| Gate | Scenario | Measured Result | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | 3-Band LR4 Unity Flat Sum (`60 Hz`, `1 kHz`, `8 kHz`) & Zero Latency | `pdc = 0 smp`, `maxFlatErr = 0.0000 dB` (`0.0000 / 0.0000 / 0.0000`) | `< 0.05 dB`, `0 smp` | PASS |
| **Gate 2** | True 3-Band Independent Ducking Isolation | `Low(60Hz = 38.3 dB, 1k = 0.0, 8k = 0.0)`, `Mid(1k = 32.0 dB)`, `High(8k = 43.6 dB)` | `> 20 dB` target, `< 0.5 dB` bleed | PASS |
| **Gate 3** | Independent Per-Band Breakpoint Curves (Low front-duck, High tail-duck) | `Low(early = 0.004, late = 0.300)`, `High(early = 0.300, late = 0.002)` | Opposite phase windows | PASS |
| **Gate 4** | Polyrhythmic Per-Band Independent Rates (`Low = 1/4`, `Mid = 1/8`) | `t = 0.77 s: Low(open) = 0.296, Mid(ducked) = 0.008` | Independent phase periods | PASS |
| **Gate 5** | Per-Band Solo, Bypass & `+6 dB` Makeup Gain | `SoloLow+6dB(60Hz = +5.89 dB, 1kCut = 53.64 dB, 8kCut = 106.02 dB)`, `BypMidLoss = 0.00 dB` | Accurate gain, `> 24 dB` mute | PASS |
| **Gate 6** | Per-Band M/S Channel Target (`Low = MID`, `High = SIDE`) | `LowMID(cut = 22.98 dB, sideLoss = 0.03 dB)`, `HighSIDE(cut = 46.17 dB, midLoss = 0.00 dB)` | `> 20 dB` cut, `< 0.5 dB` bleed | PASS |
| **Gate 7** | MIDI & Audio Sidechain Trigger + `10 ms` Lookahead PDC | `PDC = 480 smp` (`exp 480`), `AudioSC = 32.9 dB`, `MIDI = 33.2 dB` | Exact PDC, `> 18 dB` duck | PASS |
| **Gate 8** | 3-Band `ENV FOLLOW` (Trackspacer-Style `1 kHz` Sidechain) | `LowCut = 0.19 dB`, `MidCut = 23.54 dB`, `HighCut = 0.06 dB` | `> 12 dB` Mid, `< 0.8 dB` other | PASS |
| **Gate 9** | `DELTA` Audition Exactness (`dry - wet`) & Bass Mono (`150 Hz`) | `deltaMaxErr = 8.51e-06`, `bassMono50HzSideCut = 38.3 dB` | `< 1e-3`, `> 20 dB` | PASS |
| **Gate 10** | `Mono -> Stereo` Bus, Oversized `2048`-smp Block & `NaN`/`Inf` Guard | `Mono->Stereo = OK`, `ch1Rms = 0.109`, `NaN/InfGuard = OK` | Supported, finite | PASS |
| **Gate 11** | Full State XML Round-Trip (APVTS + All 3 Band Curves) | `xover = (240, 3800)`, `b2Depth = 82%`, `curveMatch = YES` | Exact state & curve recall | PASS |
| **Gate 12** | Full 3-Band Polyrhythmic + Bass Mono CPU Headroom (`5 s @ 48 kHz`) | `CPU = 0.19% RT` | `< 3.0% RT` | PASS |

## Real-Time & Engineering Guarantees

- **Zero Audio-Thread Allocations or Locks**: All 50 APVTS parameters read via lock-free `CachedParam`; all `3 × 8` curve LUTs swap via wait-free double buffering (`activeLutSlot`); telemetry uses `ScopedTryLockType`.
- **Safe Lifecycle**: `undoManager` declared before `apvts`; `stopTimer()` and `setLookAndFeel(nullptr)` in editor destructor; `SafePointer`-guarded async file dialogs and context menus.
- **Exact PDC & Speaker Safety**: `AsyncLatencyReporter` updates host latency smoothly when `SC Lookahead` changes (`0..15 ms`); `OutputSafetyGuard` protects against `NaN`, `Inf`, and output runaway.

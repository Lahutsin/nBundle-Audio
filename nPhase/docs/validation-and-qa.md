# nPhase Validation And QA

This plugin includes two validation layers:

1. Automated offline DSP & live macOS AudioUnit hosting verification via `nPhaseAnalysis` (11 gates).
2. Real-world DAW host QA (Logic Pro, Ableton Live, Reaper, Cubase, Studio One) and listening passes.

## Offline Verification (`nPhaseAnalysis`)

Build and run from the repository root:

```bash
cmake -S nPhase -B nPhase/build -DCMAKE_BUILD_TYPE=Release
cmake --build nPhase/build --target nPhaseAnalysis -j 6
./nPhase/build/nPhaseAnalysis_artefacts/Release/nPhaseAnalysis
```

To regenerate the 2× Retina UI screenshot (`1960×1320`):

```bash
./nPhase/build/nPhaseAnalysis_artefacts/Release/nPhaseAnalysis --render-ui nPhase/docs/Plugin.png
```

## Automated Acceptance Gates (11 / 11 Passing)

| Gate | Scenario | Measured Baseline | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | Empty Rack Unity Pass-Through | `maxMagErr = 0.0000 dB`, `phaseRMS = 0.0000°` | `< 0.02 dB`, `< 0.5°` | PASS |
| **Gate 2** | IIR 4-pole HPF (80 Hz) + Bell (+6 dB @ 450 Hz) + Shelf (-3 dB @ 4 kHz) | `phaseRMS 59.43° → 0.17°`, `EQ magDiff = 0.11 dB` | `< 6.0°`, `< 0.25 dB` | PASS |
| **Gate 3** | Multi-Plugin Chain (LR4 3-Band + 128 smp Latency + 180° Invert) | `polDet = YES`, `lat = 128`, `107.40° → 0.35°`, `magDiff = 0.09 dB` | `< 8.0°`, `< 0.25 dB` | PASS |
| **Gate 4** | Nonlinear Chain (IIR EQ + ADAA Tanh Saturator) — Farina Harmonic Rejection | `phaseRMS 73.01° → 8.58°`, `firRipple = 0.08 dB` | `< 30% of raw`, `< 0.35 dB` | PASS |
| **Gate 5** | Pre-Ring Guard (`GUARD` 0% vs 85%) on 4-pole HPF | `farPreRing -34.2 dB → -45.2 dB`, `ripple = 0.34 dB` | `>= 10 dB` pre-ring drop, `< 0.35 dB` | PASS |
| **Gate 6** | Parallel 50% `MIX` Comb-Notch Elimination (LR4 3-Band) | Worst notch `-75.8 dB → -0.0 dB` | `> -1.0 dB` | PASS |
| **Gate 7** | Live `AUTO LEARN` on Broadband Signal (No Sweep) | `coh = 1.00`, `phaseRMS 92.05° → 7.02°` | `< 18.0°`, `coh > 0.70` | PASS |
| **Gate 8** | State Serialization Round-Trip + `NaN`/`Inf` `OutputSafetyGuard` | `state = OK`, `finite = OK` | Exact recall & finite output | PASS |
| **Gate 9** | Real macOS AudioUnit Hosting (`AUFilter` + multi-bus `AUDynamicsProcessor`) | `loaded = 2`, blocks `64/512/2048`, Cocoa UI open/close, `calibrated = OK` | Zero crash, finite, zero leaks | PASS |
| **Gate 10** | Per-Slot `ON/OFF`, `ALL OFF` Unity Bypass & Large-Block Chunking (`2048 > 512`) | `bypassErr = 0.0000 dB / 0.0000°`, `bigBlock = OK` | `< 0.02 dB`, `< 0.5°` | PASS |
| **Gate 11** | Unreported Plugin Latency PDC Repair (`FIX PDC`, 180 smp hidden latency) | `detected = 180 smp`, `totalPDC = 1204` (`off = 1024`) | Exact ±1 smp | PASS |

## Memory & Thread-Safety Guarantees

- **Zero Audio-Thread Heap Allocations or Deletes**: `PluginHostChain` uses a pre-allocated 16-channel `slotScratch` and atomic `ChainSnapshot` swap; `FastPartitionedConvolver` performs lock-free epoch-based kernel reclamation on the worker thread (zero RT deletes even when the editor is closed, and zero RT `wakeEvent.signal()` calls).
- **Async Hosting & UI Safety**: `addPluginAsync` is guarded by a shared `aliveFlag` so destroyed processors never run stale callbacks; `monMode` and `channelMode` transitions are click-free smoothed; `paint()` uses a cached plugin catalog count rather than locking/querying per frame.
- **Session Calibration Persistence**: DAW session XML persists `<PHASE_CALIBRATION>` alongside hosted plugin states so calibrated and locked FIR corrections recall immediately on project reopen.
- **AudioUnit Safety**: `configureProcessorBuses()` calls `releaseResources()` before `setBusesLayout()`; `ScopedAudioSuspend` enforces a lock-free Dekker barrier around `prepareToPlay`/`reset` so `AudioUnitUninitialize` never races `AudioUnitRender`; Cocoa windows close asynchronously via `MessageManager::callAsync`.
- **Clean Module Unload**: `PluginCatalog` is managed via `juce::SharedResourcePointer<PluginCatalog>` so no global `juce::Timer` outlives the host's `MessageManager`.

## Host QA Checklist

- Validate Audio Unit with `auval -v aufx nPh1 NBUD` after installation.
- Load both **AU** (including sidechain-capable AUs like compressors/gates) and **VST3** effects into the same rack.
- Confirm hosted plugin UI windows open **beside `nPhase`** (right or left edge, always on top, cascading for multiple open editors) and close cleanly.
- Toggle individual slots **`ON / OFF`** and **`BYP ALL / ALL ON`** during playback — verify click-free switching and automatic phase curve refresh.
- Verify PDC-matched, click-free A/B toggling between `PHASE FIX` ON/OFF, `LINKED / DUAL L/R / M/S` channel modes, and `FIXED / RAW / DRY / SUM / DELTA` monitor modes.
- Save and reopen a DAW session with multiple hosted AU/VST3 plugins and a calibrated/locked phase curve — verify full slot order, bypass state, plugin internal state, and `<PHASE_CALIBRATION>` FIR restoration.

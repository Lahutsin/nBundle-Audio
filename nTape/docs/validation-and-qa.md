# nTape Validation And QA

`nTape` is validated through two layers:

1. Automated 10-gate offline DSP, bus-layout, safety, and CPU headroom verification via `nTapeAnalysis`.
2. Real-world DAW host QA (Logic Pro, Ableton Live, Reaper, Cubase, Studio One) and listening passes.

## Offline Verification (`nTapeAnalysis`)

Build and run from the repository root:

```bash
cmake -S nTape -B nTape/build -DCMAKE_BUILD_TYPE=Release
cmake --build nTape/build --target nTape_AU nTape_VST3 nTapeAnalysis -j 6
./nTape/build/nTapeAnalysis_artefacts/Release/nTapeAnalysis
```

To regenerate the 2× Retina UI screenshot (`2240×1240`):

```bash
./nTape/build/nTapeAnalysis_artefacts/Release/nTapeAnalysis --render-ui nTape/docs/Plugin.png
```

## Automated Acceptance Gates (10 / 10 Passing)

| Gate | Scenario | Measured Baseline | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | Bypass (`POWER OFF`) & `MAGNITUDE 0%` Unity Passthrough + Exact PDC | `bypErr = 0.0000 dB (lagErr=0)`, `mag0Err = 0.0000 dB (lagErr=0)` | `< 0.02 dB`, `±1 smp` PDC | PASS |
| **Gate 2** | Noise Generator (`VINYL CRACKLE`) + Envelope Follower (`FOLLOW 100%`) | `active = -40.6 dBFS`, `silent = -180.0 dBFS` (`duck = 139.4 dB`), `follow0 = -40.8 dBFS` | Active noise + `> 22 dB` silence duck | PASS |
| **Gate 3** | Wobble Pitch Modulation (4-pt Cubic Hermite Continuity, Zero Clicks) | `range = 948.6..1063.3 Hz` (`excursion = 114.8 Hz`), `stereoDiff = -5.8 dBFS`, `maxStep = 0.0697` | `> 25 Hz` excursion, `< 0.14` step | PASS |
| **Gate 4** | 2× OS ADAA Tape Saturation (`TUBE PRE` / `REEL 15IPS` Aliasing & DC) | `H2 = -15.2 dBc`, `H3 = -14.8 dBc`, `DC = -125.8 dBFS`, `Alias5 = -110.3 dBc` | Strong H2/H3, `DC < -55 dBFS`, `Alias < -62 dBc` | PASS |
| **Gate 5** | Digital Bit/SR Crush (`6 bit`, `6 kHz`) Sample-Rate Consistency (48 vs 96 kHz) | `THD+N@48k = -16.42 dB`, `@96k = -16.36 dB` (`diff = 0.05 dB`) | `> -24 dB` grit, `< 2.0 dB` SR diff | PASS |
| **Gate 6** | Magnetic Dropouts (`85%` Dropouts, `35%` Wear, `60%` Stereo) | `peakWin = -9.2 dBFS`, `minDip = -17.7 dBFS` (`dip = 8.5 dB`), `maxStep = 0.0641` | `> 3.5 dB` smooth dips, `< 0.14` step | PASS |
| **Gate 7** | Space 4-Line Hadamard FDN Decay (`1.0 s`) & Tone HPF/LPF (`500 Hz / 3 kHz`) | `earlyTail = -45.8 dBFS`, `lateTail = -108.1 dBFS`; `Tone(100/1.2k/12k) = -28.0 / -0.2 / -28.1 dB` | Clean RT60 decay, `> 16 dB` stopband | PASS |
| **Gate 8** | Master `MAGNITUDE` Scaling (`0%` → `50%` → `100%`) | `colorDiff = 0.00000 / 0.0457 / 0.1116`, `wobbleHz = 0.0 / 41.9 / 83.8 Hz` | Strict monotonic scaling, clean `0%` | PASS |
| **Gate 9** | Mono-In → Stereo-Out Bus Expansion & Oversized Block Chunking (`2048 > 512`) | `layout = OK`, `outL = -12.0 dBFS`, `outR = -11.7 dBFS`, `stereoSide = -11.9 dBFS` | Finite, true stereo bloom, zero overrun | PASS |
| **Gate 10** | State Round-Trip + `NaN`/`Inf` `OutputSafetyGuard` + Worst-Case CPU (All 6 ON) | `state = OK`, `safety = OK`, `cpu = 1.39% RT` | Exact recall, finite `<= +12 dBFS`, `< 4% RT` | PASS |

## Real-Time & Thread-Safety Guarantees

- **Zero Audio-Thread Allocations**: All buffers (`wetScratch`, `wobbleTraceScratch`, `dryDelayBuf`, Hermite delay lines, 4-line Hadamard FDN, and 2× oversampler) are pre-allocated in `prepare()` and chunked safely to `preparedMaxBlock` when hosts deliver oversized blocks.
- **Zero String Lookups on Audio Thread**: All 34 parameters use `nbundle::dsp::CachedParam` relaxed atomic pointers bound once during construction.
- **Lock-Free Telemetry & Exact PDC**: Meter levels, wobble excursion, dropout/crackle flash indicators, and the 128-point OLED scope ring buffer publish via relaxed/release-acquire atomics; exact linear-phase 2× oversampling latency (`31 samples` at 48 kHz) is reported via `nbundle::dsp::AsyncLatencyReporter` and matched on the bypass/dry path.
- **UI & Lifecycle Hygiene**: `undoManager` is declared before `apvts`, all parameters use `ParameterID(id, 1)`, async `FileChooser` callbacks are guarded by `juce::Component::SafePointer`, OLED HPF/LPF dragging wraps edits in `beginChangeGesture()` / `endChangeGesture()`, and `OutputSafetyGuard` protects speakers against `NaN`/`Inf` or runaway input spikes.

## Host QA Checklist

- Validate Audio Unit with `auval -v aufx nTp1 NBUD` after installation.
- Verify Stereo-to-Stereo, Mono-to-Mono, and Mono-to-Stereo track inserts in Logic Pro / Ableton Live / Reaper.
- Confirm smooth, click-free automation of `MAGNITUDE` from `0%` to `100%` and toggling individual module `ON/OFF` switches during playback.
- Drag the `HPF` and `LPF` nodes directly on the OLED frequency response plot and verify DAW automation recording & `UNDO / REDO`.
- Save and reopen a DAW project with custom user presets and A/B compare states.

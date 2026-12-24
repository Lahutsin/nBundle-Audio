# nAlignMix Validation And QA

Automated multi-track DSP verification is provided by the `nAlignMixAnalysis` console harness, instantiating multiple live `NAlignMixAudioProcessor` instances simultaneously through the shared `AlignGroupHub`.

## Running the Harness

```bash
cmake -S nAlignMix -B nAlignMix/build -DCMAKE_BUILD_TYPE=Release
cmake --build nAlignMix/build --target nAlignMixAnalysis -j 6
./nAlignMix/build/nAlignMixAnalysis_artefacts/Release/nAlignMixAnalysis
```

## Automated Acceptance Gates (6 / 6 Passing)

| Gate | Scenario | Measured Baseline | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | 6-Mic Live Drum Kit (`OH`, `Kick In/Out`, `Snare Top/Bot`, `Room +11.6 ms` late, 2× `180°` inverted) in `PDC ±25ms` | `maxErr = 0.001 ms`, `pol = 6/6 OK`, bus punch `+13.07 dB` | `< 0.15 ms`, `6/6`, `> +3 dB` | PASS |
| **Gate 2** | `ZERO LAT` Group Auto-Shift to Latest Mic (`OH`, `Kick -3 ms`, `Room +8 ms`) | `OH = +8.00 ms`, `Kick = +11.00 ms`, `Room = 0.00 ms` (`PDC = 0`) | `±0.15 ms`, `PDC = 0` | PASS |
| **Gate 3** | `TIME + PHASE` Joint All-Pass + Polarity Optimizer | `corr -0.12 → 1.00`, `delay = +1.80 ms` | `corr > 0.80` | PASS |
| **Gate 4** | `SPECTRAL` 1024-Tap Unity-Magnitude Phase Match (Bass DI + LR4 Amp) | `corr -0.07 → 0.99`, `delay = -2.54 ms` | `corr > 0.78` | PASS |
| **Gate 5** | Independent Multi-Group Isolation (`Group E` vs `Group F`) | `grpE = +4.00 ms`, `grpF = 0.00 → -6.00 ms` | Isolated, `±0.15 ms` | PASS |
| **Gate 6** | State Round-Trip (`trackName`, `group`, `delay`, `invert`) + `OutputSafetyGuard` | `state = OK`, `finite = OK` | Exact recall & finite | PASS |

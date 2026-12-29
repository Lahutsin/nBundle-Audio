# nAmp Validation And QA

This plugin includes two validation layers:

1. Automated offline DSP, `.nam` neural inference, 4096-tap Hybrid FFT Cab IR, pedalboard, tuner, custom IR persistence, bus-layout, safety-guard, and RT CPU verification via `nAmpAnalysis` (12 gates).
2. Real-world DAW host QA (Logic Pro, Ableton Live, Reaper, Cubase, Studio One) and guitar/bass DI listening passes.

## Offline Verification (`nAmpAnalysis`)

Build and run from the repository root:

```bash
cmake -S /Volumes/DATA/Coding/nBundle-Audio/nAmp \
      -B /Volumes/DATA/Coding/nBundle-Audio/nAmp/build \
      -DCMAKE_BUILD_TYPE=Release \
      -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nPhase/build/_deps/juce-src
cmake --build /Volumes/DATA/Coding/nBundle-Audio/nAmp/build --config Release --target nAmp_AU nAmp_VST3 nAmpAnalysis -j 6
/Volumes/DATA/Coding/nBundle-Audio/nAmp/build/nAmpAnalysis_artefacts/Release/nAmpAnalysis
```

To regenerate the 2× Retina UI screenshot (`2240×1240`):

```bash
/Volumes/DATA/Coding/nBundle-Audio/nAmp/build/nAmpAnalysis_artefacts/Release/nAmpAnalysis --screenshot /Volumes/DATA/Coding/nBundle-Audio/nAmp/docs/Plugin.png
```

## Automated Acceptance Gates (12 / 12 Passing)

| Gate | Scenario | Measured Result | Threshold | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Gate 1** | Power Bypass Unity Passthrough & Exact PDC (4× HQ) | `PDC = 38 smp`, `magErr = 0.00000 dB`, `maxSampleErr = 0.00000` | `< 0.02 dB`, exact integer PDC | PASS |
| **Gate 2** | 5 Distinct Tube Amp Models (THD Progression, Vox H2, SVT 60 Hz) | `THD% [Tweed=5.8, Brit=28.5, Modern=38.3, Vox=17.1 (H2=6.0%), SVT=15.7]`, `SVT 60Hz = +1.0 dB vs Modern = -6.6 dB` | `Clean < Crunch < High-Gain`, SVT 60 Hz preserved | PASS |
| **Gate 3** | Precision Input Noise Gate (`-65 dBFS` hiss vs `-12 dBFS` pick) | `Hiss cut = 44.15 dB`, `Pick delta = 0.00 dB` | `> 30 dB` hiss cut, `< 0.5 dB` pick loss | PASS |
| **Gate 4** | Tube Screamer Overdrive Pedal (Mid Saturation & Sub Tighten) | `850 Hz THD: 1.4% -> 30.9%`, `Sub (80Hz/850Hz) tighten = 16.6 dB` | `> +6%` THD, `> 5 dB` sub tighten | PASS |
| **Gate 5** | Tone Stack & NFB Controls (`Bass / Mid / Treble / Presence / Depth`) | `Bass = +11.9 dB`, `Mid = +20.7 dB`, `Treble = +15.0 dB`, `Presence = +10.7 dB`, `Depth = +16.0 dB` | All 5 controls `> 4.0 dB` delta | PASS |
| **Gate 6** | 4× OS High-Gain Anti-Aliasing, Zero DC Offset & Smooth Cab HF Rolloff | `DC = -65.5 dBFS`, `Cab HF rolloff = 51.6 dB`, `AliasFloor = -140.0 dBFS` | `DC < -60 dBFS`, `HF rolloff > 15 dB`, `Alias < -55 dBFS` | PASS |
| **Gate 7** | Dual Cab IR Engine (Cab A vs B, Blend, Cab Off HF, Phase Invert) | `V30 vs 1x15 tilt = 14.0 dB` (`50% blend = 9.3`), `CabOff 10k = +17.5 dB`, `PhaseInv cancel = 115.6 dB` | `> 8 dB` cab delta, monotonic blend, `> 12 dB` Cab Off, `> 30 dB` cancel | PASS |
| **Gate 8** | Custom WAV IR Loading & Session State Persistence Round-Trip | `loaded = YES`, `persisted = YES`, `9 kHz: BuiltIn = -40.2 dB -> Custom = -27.5 dB -> Restored = -27.5 dB` | Load + audio change + exact recall `< 0.5 dB` | PASS |
| **Gate 9** | Mono-in → Stereo-out Bus Handling & Oversized Block Chunking (`2048 > 512`) | `Mono->Stereo = OK`, `2048>512 = OK`, `L = -18.6 dB`, `R = -19.1 dB`, `StereoDiff = -31.4 dB` | Supported, finite, true stereo room output | PASS |
| **Gate 10** | State Round-Trip + `NaN`/`Inf` `OutputSafetyGuard` + 4× OS RT CPU | `State = OK`, `NaN/Inf = SAFE`, `4x OS Full-Rig CPU = 2.93%` | Exact state, finite output, `< 6.0%` RT CPU | PASS |
| **Gate 11** | 4096-Tap Hybrid FFT Cab IR & Stereo Spread | `LongIR(3000 taps): deltaTap=2400 (exp 2400), echoRatio=0.625, stereoDiff=13.775` | Exact long tail + stereo spread | PASS |
| **Gate 12** | Native `.nam` (LSTM & WaveNet), Pre/Post Pedalboard & Chromatic Tuner | `NAM(LSTM=0.512, WaveNet=0.718)`, `Tuner(A2=110.000 Hz, err=0.004 ct)`, `PedalTail=134.749` | LSTM+WaveNet active, `< 1 ct` tuner, stereo delay tail | PASS |

## Memory, Thread-Safety & Engineering Guarantees

- **Zero Audio-Thread Allocations or Blocking**: All oversampling buffers, PDC dry-delay ring buffers, 1024-tap doubled-history FIR convolvers, and stereo room delay lines are pre-allocated in `prepare()`. Custom IR swaps use atomic generation counters and `try_to_lock` on the audio thread with click-free 12 ms kernel crossfades.
- **Safe Async UI**: All `FileChooser::launchAsync(...)` callbacks guard `this` via `juce::Component::SafePointer<NAmpAudioProcessorEditor>`. `undoManager` is declared before `apvts` so destruction order is always safe.
- **Cached Parameters & Automation Safety**: Every audio-thread parameter read uses `nbundle::dsp::CachedParam` (relaxed atomic load, zero string lookups); OLED `CAB HPF` / `CAB LPF` drags wrap edits in `beginChangeGesture()` / `endChangeGesture()`.
- **Exact PDC & Speaker Safety**: `AsyncLatencyReporter` updates host PDC safely on `2x HQ / 4x HQ` switches without audio-thread locks, and `OutputSafetyGuard` catches any `NaN`, `Inf`, or runaway peaks at the final output stage.

## Host QA Checklist

- Validate Audio Unit with `auval -v aufx nAp1 NBUD` after installing `nAmp.component`.
- Insert `nAmp` on a **Mono guitar/bass DI track → Stereo bus** in Logic Pro / Ableton Live / Reaper and confirm true stereo Room Mic output and crisp Mono→Stereo routing.
- Toggle `Power` on/off during playback and confirm click-free, PDC-matched unity bypass.
- Switch between `2x HQ` and `4x HQ` oversampling and confirm DAW PDC updates seamlessly.
- Drag `CAB HPF` and `CAB LPF` handles on the OLED while recording automation in a DAW, and drag-and-drop custom `.wav` IRs onto the OLED (normal = Cab A, Shift+drop = Cab B).
- Save and reopen a DAW project with custom WAV IRs loaded in Cab A and Cab B and verify full recall.

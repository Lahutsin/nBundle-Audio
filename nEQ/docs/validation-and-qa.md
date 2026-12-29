# nEQ Validation And QA

This project includes two validation layers:

1. Automated offline DSP analysis via the `nEQAnalysis` console target.
2. Manual host QA and blind listening passes for real-world DAW behaviour.

## Offline Analysis

Build and run the analysis harness from the repository root:

```bash
cd /Volumes/DATA/Coding/nBundle-Audio/nEQ
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build --target nEQAnalysis -j8
./JUCE/build/nEQAnalysis_artefacts/Release/nEQAnalysis
```

The harness verifies:

- **Frequency-response accuracy & zero Nyquist cramping** at 44.1 kHz (`LF @ 30 Hz`, `Peak @ 1 kHz`, `HF @ 16 kHz`) across all three phase modes (`MIN`, `NAT`, `LIN`)
- **Bipolar Dynamic EQ response** (quiet pass-through stability, loud dynamic attenuation, and loud dynamic upward expansion)
- **DC-offset rejection** across all 6 circuit topologies (`CLEAN`, `BRI-E`, `BRI-G`, `USA`, `CL-A`, `AIR`) under 65% Drive (with ADAA1 `BRI-E`/`AIR` + `ThiranHalfSampleDelay`)
- **Latency-aligned `DELTA` null test** in both Minimum Phase (`MIN`) and Linear Phase (`LIN`) modes, plus latency-aligned Linear-Phase `SOLO` and dual-mono per-band M/S routing
- **Background worker-thread 8192-pt Linear-Phase FFT** triple-buffer swap & steady-state OLA crossfade under live parameter sweeps
- **Stereo-linked BS.1770-4 K-weighted Auto-Gain** L/R image stability on asymmetric stereo material (`12.04 dB` offset)
- **Zero-allocation RT audio (`CachedParam`) & CPU headroom** across 10 seconds of stereo 48 kHz audio in `MIN`, `NAT`, and `LIN` modes

## Latest Verified Baseline (`nEQAnalysis`: 13/13 PASS)

| Check | Latest Verified Result | Gate |
| --- | --- | --- |
| Overall suite | `13/13 PASS` (0 failures) | All gates pass |
| Flat `DELTA` residual (`MIN`) | `-180 dB` | `< -70 dBFS` |
| Flat `DELTA` residual (`LIN`) | `-143 dB` | `< -70 dBFS` |
| 8192-pt `LIN` live sweep max block time | `0.15 ms` | Glitch-free RT budget |
| Spectral Dynamics (`3 kHz` resonance) | `-8.68 dB` selective cut (`0 smp` latency when off) | `> 4 dB` resonance cut |
| 20-Band Precision Bank (`ExtraBand 12`) | `-12.00 dB` exact Bell/Shelf/Notch/AllPass/Tilt | `±0.2 dB` accuracy |
| Cross-Instance Hub (`InstanceHub`) | `3` instances tracked, `MaxColl = 0.98` | Lock-free collision detect |
| CPU Headroom (`MIN` / `LIN`) | `1.31%` MIN / `0.58%` LIN | `< 15%` RT |
| Audio-thread parameter allocations | `0` (`CachedParam`, zero RT heap allocs) | Zero RT heap allocs |

## Acceptance Gates

Treat `nEQ` as release-ready only when every gate passes simultaneously:

- `LF @ 30 Hz`, `Peak @ 1 kHz`, and `HF @ 16 kHz` accuracy within target bounds across `MIN / NAT / LIN`
- Dynamic EQ quiet pass-through within `±0.35 dB`, dynamic cut `<= -3.0 dB`, dynamic expand `>= +3.0 dB`
- DC offset `< -65 dBFS` across all 6 topologies under heavy drive
- Flat `DELTA` residual `< -70 dBFS` in both `MIN` and `LIN` modes
- Stereo-linked Auto-Gain L/R image drift `<= 0.05 dB`
- CPU usage `< 15%` realtime on the reference machine (current baseline: `~0.6% – 1.3%`)
- Host QA and blind listening passes both clear

## Host QA Matrix

Verify manually in target DAWs (Logic Pro, Ableton Live, Reaper, Cubase, Pro Tools / Studio One):

- Instantiation as VST3, AU (macOS), and optional CLAP (when `Common/clap-juce-extensions` is present), with Mono→Mono, Mono→Stereo, and Stereo→Stereo bus layouts
- Dynamic latency reporting updates cleanly when switching `MIN` / `NAT` / `LIN`, `LIN` resolution (`LOW / MED / HIGH`), and `1x` / `2x` / `4x` / `8x`
- Click-free switching on Power bypass, `M/S`, per-band `ST / M / S` placement, `DELTA`, `CLIP`, `SOLO`, and `A/B` slots during playback
- Smooth automation of `Gain`, `Freq`, `Q`, `Dyn Thresh`, `Dyn Range`, `Drive`, `Width`, and `HPF/LPF`
- Preset recall from both the host program list and the in-plugin `PresetBrowser` (including User Preset `LOAD / SAVE` and inline rename)
- Interactive OLED node dragging with DAW automation change gestures, mouse-wheel `Q`, `Alt+wheel` Dynamic Range, double-click reset, right-click band enable, and right-click numeric knob entry
- UI scaling (`75% / 100% / 125% / 150%`) and state restore across session save/reopen

## Listening Passes & Blind A/B Protocol

Evaluate against at least two flagship mastering EQs, level-matched to within `0.1 dB`:

- **Mastering Linear Phase Air & Sub Tightening** (`LIN` mode on full masters)
- **Dynamic Vocal De-Essing & Harshness Control** (`HMF/HF` negative dynamic range)
- **Drum Bus Punch & Upward Transient Expansion** (`LF/HMF` positive dynamic range + `USA` / `BRI-G` topology)
- **M/S Stereo Sculpting** (`Side HPF @ 135 Hz` + `Side Air Lift` + `Mid Vocal Carve`)
- **Console Color at Flat EQ** (`CL-A` / `AIR` / `USA` Drive sweep at 0 dB EQ)

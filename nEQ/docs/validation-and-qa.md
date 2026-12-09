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
- **DC-offset rejection** across all 6 circuit topologies (`CLEAN`, `BRI-E`, `BRI-G`, `USA`, `CL-A`, `AIR`) under 65% Drive
- **Latency-aligned `DELTA` null test** in both Minimum Phase (`MIN`) and Linear Phase (`LIN`) modes
- **Stereo-linked K-weighted Auto-Gain** L/R image stability on asymmetric stereo material (`12.04 dB` offset)
- **CPU headroom** across 10 seconds of stereo 48 kHz audio in `MIN`, `NAT`, and `LIN` modes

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

- Instantiation as VST3 and AU (macOS), mono-to-mono and stereo-to-stereo buses
- Dynamic latency reporting updates cleanly when switching `MIN` / `NAT` / `LIN` and `1x` / `2x` / `4x` / `8x`
- Click-free switching on Power bypass, `M/S`, `DELTA`, `CLIP`, `SOLO`, and `A/B` slots during playback
- Smooth automation of `Gain`, `Freq`, `Q`, `Dyn Thresh`, `Dyn Range`, `Drive`, `Width`, and `HPF/LPF`
- Preset recall from both the host program list and the in-plugin categorized menu, plus User Preset `LOAD / SAVE`
- Interactive OLED node dragging, mouse-wheel `Q`, `Alt+wheel` Dynamic Range, double-click reset, and right-click band enable
- UI scaling (`75% / 100% / 125% / 150%`) and state restore across session save/reopen

## Listening Passes & Blind A/B Protocol

Evaluate against at least two flagship mastering EQs, level-matched to within `0.1 dB`:

- **Mastering Linear Phase Air & Sub Tightening** (`LIN` mode on full masters)
- **Dynamic Vocal De-Essing & Harshness Control** (`HMF/HF` negative dynamic range)
- **Drum Bus Punch & Upward Transient Expansion** (`LF/HMF` positive dynamic range + `USA` / `BRI-G` topology)
- **M/S Stereo Sculpting** (`Side HPF @ 135 Hz` + `Side Air Lift` + `Mid Vocal Carve`)
- **Console Color at Flat EQ** (`CL-A` / `AIR` / `USA` Drive sweep at 0 dB EQ)

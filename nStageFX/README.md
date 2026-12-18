# nStageFX

**Performance Multi-FX Station** (`AU` / `VST3` / `CLAP`) for build-ups, breakdowns, automated drops, rhythmic band sculpting, tactile beat-roll sampling, live 1-bar overdubbing, sidechain FX ducking, and instant bail-out transitions.

![nStageFX UI](./docs/Plugin.png)

## Modules & Killer Features

1. **Macro FX (Build-Up & Break-Down + Freeze + Auto-Build Ramp)**
   - **Build-Up (5 modes)**: `NOISE`, `ECHO`, `BPF ECHO`, `SPIRAL UP`, `REVERB UP`
   - **Break-Down (5 modes)**: `HPF ECHO`, `LPF ECHO`, `CRUSH ECHO`, `SPIRAL DN`, `REVERB DN`
   - **`FREEZE`**: Freezes Macro delay/reverb tails into an infinite playable drone.
   - **`AUTO RAMP` (Automated Build-Up & Drop Engine)**: `2B / 4B / 8B / 16B` tempo-synced ramp (`LIN / EXP / S-CRV`) that sweeps `MACRO`, carves `LOW`, accelerates `PAD ROLL` (`1/4 → 1/8 → 1/16 → 1/32`) with rising `PITCH`, and triggers `EXIT FX` on the final beat before cleanly resetting on Beat 1 of the drop.

2. **Band FX (3-Band LR4 Isolator & Rhythm)**
   - Phase-coherent 4th-order Linkwitz-Riley crossover (`LOW` < 250 Hz, `MID` 250 Hz–2.8 kHz, `HIGH` > 2.8 kHz)
   - 3 bipolar performance modes: `CUT / ADD`, `CHOP / ROLL`, and `GATE / DRIVE`.

3. **Pad Roll (Touch Strip Sampler, Shaper, Drag & Drop & Live Overdub)**
   - Interactive 6-zone touch strip (`1/1`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`) with right-click hold latch
   - 4 built-in synthesized percussion voices (`KICK`, `SNARE`, `CLAP`, `HI-HAT`) + **Drag & Drop** custom `.wav`/`.aiff`/`.flac` loading onto any slot + live `IN ROLL`
   - Real-time `PITCH` (`±12 st`), `DECAY` tightener, bipolar `TONE` tilt filter, `PRE FX / POST FX` routing, `REV`, `HOLD`, and quantized 32-step 1-bar `OVERDUB` looper.

4. **Exit FX (Bail-Out Transition Lever)**
   - 3 transition modes: `VINYL BRAKE`, `BACKSPIN`, `ECHO OUT`
   - Spring-loaded performance lever (`PULL EXIT`, right-click to latch) with `TIME` and `AUTO RST`.

5. **Master Dynamics, Club Drop Polish & 4 Snapshots**
   - **`FX DUCK`**: `1/4 PUMP` (tempo-synced), `AUDIO` (self-duck), or `EXT SC` (external stereo sidechain bus) ducking on Macro wet tails.
   - **`MONO SUB`** (< 120 Hz side HPF) & **`BUILD WIDTH`** (auto-widens Macro wet tails during build-ups, snapping back on the drop).
   - **4 Performance Snapshots (`S1–S4`)**: Left-click to smoothly morph between scenes, right-click to store. Every one of the **18 Factory Presets** ships with 4 tailored scenes pre-loaded.

## MIDI Trigger Map
- `C1 (36)` – `D#1 (39)`: Trigger Pad Roll (`KICK`, `SNARE`, `CLAP`, `HI-HAT`)
- `E1 (40)`: Trigger `IN ROLL`
- `F1 (41)`: Engage `EXIT` Lever
- `F#1 (42)`: Trigger `AUTO RAMP`
- `G1 (43)`: Toggle `FREEZE`
- `G#1 (44)` – `B1 (47)`: Recall Snapshots `S1`–`S4`
- `C2 (48)` – `C4 (72)`: Chromatic Pad Roll Pitch (center `C3 = 60`)

## Build & Verify
```bash
cmake -S nStageFX/JUCE -B nStageFX/JUCE/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build nStageFX/JUCE/build --config Release -j 6
./nStageFX/JUCE/build/nStageFXAnalysis_artefacts/Release/nStageFXAnalysis
auval -v aumf nSf1 NBUD
```

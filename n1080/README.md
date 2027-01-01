# n1080 — 64-Voice 2U Rack Synthesizer Module

Brand-free, hardware-accurate emulation of the classic 1994 2U 64-voice rackmount PCM synthesizer module with exact front-panel buttons, backlit 40×2 dot-matrix LCD, 10-structure 4-tone engine, 40-algorithm EFX, dedicated Chorus & Reverb, 16-part multitimbral Performance/GM modes, and Rhythm drum sets.

![n1080 Front Panel](./docs/Plugin.png)

## Highlights
- **Exact Brand-Free 2U Hardware Front Panel**:
  - `POWER` switch, `PHONES` 1/4" jack, `VOLUME (PUSH: PREVIEW)` rotary knob, `DATA` & `PCM` PCMCIA card slots
  - `MIDI MESSAGE` LED + **40×2 Backlit Yellow-Green Dot-Matrix LCD** with live contrast control
  - `MODE` (`PERFORM`, `PATCH`, `GM`, `RHYTHM`) & `EFFECTS SW` (`EFX`, `CHORUS`, `REVERB`) switches
  - `UTILITY`, `SYSTEM`, `EFFECTS`, `COMPARE`, `INFO`, `PALETTE` (4-Tone simultaneous edit), `WRITE`
  - Recessed `VALUE` jog dial with rotating finger dimple, `DEC` / `INC`, `SHIFT`, `EXIT`, `ENTER` (`SHIFT+ENTER = ROM PLAY`), and 4-way `CURSOR` cross
  - Right-hand `BANK/GRP`, `TONE SW`, `TONE SEL`, `PARAM` context switches + **16-Button Dual-Legend Hardware Matrix (`1–16`)** with glowing top-slit LEDs
  - Toggleable **Deep Visual Editor** (live 10-Structure diagram, WG/TVF/TVA envelope plots, 40-EFX panel) and **5-Octave Playable Keyboard** drawers
- **Authentic Synthesis Architecture**:
  - **64-Voice Polyphony**, **4 Tones per Patch**, **10 Exact Patch Structures** (Parallel, Serial, Dual-Filter, Ring Mod, Post-TVA Ring Mod) + **Booster (`0 / +6 / +12 / +18 dB`)**
  - **128-Waveform Clean-Room 32 kHz PCM Wave ROM** (`INT-A`, `INT-B`, `XP-A..D` Expansion Boards + Drum ROM) with 3-zone multi-sampled acoustic splits, Hermite interpolation, seamless crossfaded loops, and **FXM** (Frequency Cross-Modulation)
  - **XP-32k Silicon Engine**: Exact **32.0 kHz internal chip clock domain** (with 4-point Hermite resampling to 44.1/48/96 kHz + 18-bit TPDF-dithered DAC + 4th-order 14.4 kHz analog reconstruction filter), **24-bit fixed-point resonant TVF saturation**, and 128-entry hardware LUTs (`T1–T4` times, TVA log taper, TVF cutoff, LFO rates), switchable live to `HI-RES 64-BIT`
  - **User-Supplied Hardware ROM (`.rom`/`.bin`), `.sf2` SoundFont 2 & `.wav`/`.aiff`/`.flac` Loader**: Mount your own legally dumped JV-1080 / SR-JV80 hardware ROMs (auto-detects Roland Mask ROM pin-scrambling & DPCM decoding), SoundFont 2 banks, or auto-key-mapped WAV folders into the `PCM` Card and `EXP A–D` slots — routed through the full 10-structure / FXM / TVF / 40-EFX engine (ships zero copyrighted ROM data)
  - **Authentic JV-1080 `.syx` SysEx DT1 Patch & Bank Importer / Exporter** (Model ID `6A`, Temp Patch + 128 User slots, semantic 448-wave ROM mapping)
  - **TVF** (`OFF`/`LPF`/`BPF`/`HPF`/`PKG` 12 dB/oct ZDF resonant filter + exponential `T1–T4` envelope + 7 velocity curves + Env Time Keyfollow), **TVA** (exponential envelope + 7 velocity curves + Bias Point/Level + pan/alt-pan/random-pan), **Pitch Env**, **Dual LFOs**, **Per-Tone 4-Slot Matrix Control** (16 routes/patch with live `LFO Rate` modulation), and direct **Rhythm Key LCD Editing**
  - **40 Insert EFX Algorithms** with per-algorithm named parameters + **Dedicated Stereo Chorus** + **8-Mode Hadamard FDN Reverb** + optional 32 kHz vintage DAC smoothing + `OutputSafetyGuard`
  - **Factory Banks**: `PR-A` (128), `PR-B` (128), `PR-C` (128), `GM` (128), `XP-A..D` (4×32), `USER` (128 writable slots persisted in XML), `PERFORM` (16), and `RHYTHM` (8 kits)

## Build & Validation
```bash
# Build, install AU + VST3, and run Apple auval
./scripts/build_install_macos.sh --only n1080 --auval
```

# nAlignMix — Multi-Track Live Group Auto-Aligner

![nAlignMix Multi-Track Auto-Aligner](docs/Plugin.png)

**nAlignMix** is an inter-instance multi-track audio alignment plugin from **nBundle Audio**, purpose-built for live drum kits, multi-mic guitar cabinets, bass DI + amp layers, acoustic instruments, and room microphones — with **zero sidechain routing required**.

## Features

- **1-Click Multi-Track `ALIGN GROUP` (No Sidechain Routing)**:
  - Insert `nAlignMix` on 2 to 32 live tracks in the same group (`GROUP A`–`GROUP H`, up to 8 independent groups simultaneously via `SharedResourcePointer<AlignGroupHub>`).
  - Auto-reads DAW track names via `updateTrackProperties()` (with inline manual rename) and synchronizes across tracks using DAW `AudioPlayHead` timeline timestamps.
  - Press Play and click **`ALIGN GROUP`** on *any* track in the group (or click while paused to enter **`ARMED`** auto-trigger mode) — all tracks align simultaneously in milliseconds.
- **Live `GROUP MATRIX` + `CORR + WAVE` OLED**:
  - See every microphone in the active group inside a single OLED matrix: role (`REF` / `T2..T16`), signal LED, bipolar `-25..+25 ms` offset bar, exact delay, polarity (`0° / 180°`), phase angle, and Before → After correlation.
  - Click any row's role badge in the matrix to reassign the **`REF`** track instantly; switch to **`CORR + WAVE`** for the Weighted GCC-PHAT curve and aligned transient waveform overlay.
- **3 Alignment Engines**:
  - **`TIME ONLY`**: Sub-sample Catmull-Rom delay (`< 0.05` sample precision) + automatic `180°` polarity correction.
  - **`TIME + PHASE`**: Adds joint `(polarity, frequency, angle)` 2nd-order All-Pass phase optimization with zero pre-ringing.
  - **`SPECTRAL`**: Adds a 1024-tap Unity-Magnitude All-Pass FIR phase matcher (`8-partition Overlap-Save`, fits inside the 25 ms group PDC with zero extra latency) for heavy cabinet/crossover phase dispersion.
- **Uniform Group PDC (`PDC ±25ms`) & Smart `ZERO LAT`**:
  - In **`PDC ±25ms`**, every instance in the group reports an identical fixed 25 ms PDC so `REF` stays locked to the grid while distant Room/OH mics advance up to `-25.00 ms` ahead in time.
  - In **`ZERO LAT`**, the solver automatically shifts the entire group relative to the latest microphone so all tracks align with **0 samples of PDC**.
- **12 Factory Presets**: Organized across `Drums`, `Bass`, `Guitars`, `Acoustic`, `Live`, `Ambience`, and `Utility`.

## Build & Install (macOS)

```bash
cmake -S nAlignMix -B nAlignMix/build -DCMAKE_BUILD_TYPE=Release
cmake --build nAlignMix/build --config Release -j 6

# Run 6-mic live drum kit & multi-group verification suite (6 gates)
./nAlignMix/build/nAlignMixAnalysis_artefacts/Release/nAlignMixAnalysis

# Install AU & VST3 bundles
cp -R nAlignMix/build/nAlignMix_artefacts/Release/AU/nAlignMix.component ~/Library/Audio/Plug-Ins/Components/
cp -R nAlignMix/build/nAlignMix_artefacts/Release/VST3/nAlignMix.vst3 ~/Library/Audio/Plug-Ins/VST3/
auval -v aufx nAm1 NBUD
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for the complete verification report.

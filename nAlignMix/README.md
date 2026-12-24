# nAlignMix — Multi-Track Live Group Auto-Aligner

![nAlignMix Multi-Track Auto-Aligner](docs/Plugin.png)

**nAlignMix** is an inter-instance multi-track audio alignment plugin from **nBundle Audio** (`VST3` / `AU` / optional `CLAP`), purpose-built for live drum kits, multi-mic guitar cabinets, bass DI + amp layers, acoustic instruments, and room microphones — with **zero sidechain routing required**.

## Features

- **1-Click Multi-Track `ALIGN GROUP` (No Sidechain Routing)**:
  - Insert `nAlignMix` on 2 to 32 live tracks in the same group (`GROUP A`–`GROUP H`, up to 8 independent groups simultaneously via lock-free `SharedResourcePointer<AlignGroupHub>` synchronization — no RT-mutex `parameterChanged` listener on the audio thread).
  - Auto-reads DAW track names via `updateTrackProperties()` (with inline manual rename) and synchronizes across tracks using DAW `AudioPlayHead` timeline timestamps.
  - Press Play and click **`ALIGN GROUP`** on *any* track in the group (or click while paused to enter **`ARMED`** auto-trigger mode) — an $O(N \log N)$ FFT cross-correlation solver with sample-rate-scaled `maxGdSec` aligns all tracks simultaneously in milliseconds.
- **Live `GROUP MATRIX` + `CORR + WAVE` OLED**:
  - See every microphone in the active group inside a single OLED matrix: role (`REF` / `T2..T16`), signal LED, bipolar `-25..+25 ms` offset bar, exact delay, polarity (`0° / 180°`), phase angle, and Before → After correlation.
  - Click any row's role badge in the matrix to reassign the **`REF`** track instantly; switch to **`CORR + WAVE`** for the Weighted GCC-PHAT curve and aligned transient waveform overlay.
- **3 Alignment Engines**:
  - **`TIME ONLY`**: Sub-sample Catmull-Rom delay (`< 0.05` sample precision) + automatic `180°` polarity correction.
  - **`TIME + PHASE`**: Adds joint `(polarity, frequency, angle)` notch-free `TptSvf64` 2nd-order All-Pass phase optimization with zero pre-ringing.
  - **`SPECTRAL`**: Adds an exact 1024-tap Unity-Magnitude All-Pass FIR phase matcher (`SpectralFirConvolver`: 8-partition Overlap-Save with `srcBase = p * 128`, wait-free atomic kernel swap, and epoch-based off-thread reclamation) for heavy cabinet/crossover phase dispersion. The calibrated `SPECTRAL` FIR IR persists in DAW session state (`spectralIrB64`) across reloads.
- **Uniform Group PDC (`PDC ±25ms`) & Smart `ZERO LAT`**:
  - In **`PDC ±25ms`**, every instance in the group reports an identical fixed 25 ms PDC so `REF` stays locked to the grid while distant Room/OH mics advance up to `-25.00 ms` ahead in time (with `SPECTRAL` fitting inside the 25 ms budget with zero extra latency).
  - In **`ZERO LAT`**, the solver automatically shifts the entire group relative to the latest microphone so `TIME ONLY` / `TIME + PHASE` run with **0 samples of PDC**, while **`ZERO LAT + SPECTRAL`** reports the exact convolver PDC (**`640 smp`** = `512 + 128`).
- **Flagship v2 UI & 12 Factory Presets**:
  - Tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, in-overlay `PresetBrowser` with inline rename, `SafePointer`-guarded async UI, safe `UndoManager` lifecycle order, zero UTF-8 mojibake, and guarded optional CLAP CMake.
  - 12 factory presets organized across `Drums`, `Bass`, `Guitars`, `Acoustic`, `Live`, `Ambience`, and `Utility`.

## Build & Install (macOS)

```bash
cmake -S nAlignMix -B nAlignMix/build -DCMAKE_BUILD_TYPE=Release
cmake --build nAlignMix/build --config Release -j 6

# Run 6-mic live drum kit & multi-group verification suite (6 / 6 PASS)
./nAlignMix/build/nAlignMixAnalysis_artefacts/Release/nAlignMixAnalysis

# Install AU & VST3 bundles
cp -R nAlignMix/build/nAlignMix_artefacts/Release/AU/nAlignMix.component ~/Library/Audio/Plug-Ins/Components/
cp -R nAlignMix/build/nAlignMix_artefacts/Release/VST3/nAlignMix.vst3 ~/Library/Audio/Plug-Ins/VST3/
auval -v aufx nAm1 NBUD
```

See [docs/validation-and-qa.md](docs/validation-and-qa.md) for the complete verification report.

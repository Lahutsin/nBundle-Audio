# nVerDel — Dual-Engine Reverb & 12-Mode Color Echo

**nVerDel** is a dual-engine algorithmic **Reverb + 12-Mode Color Echo** JUCE audio plugin (`VST3` / `AU` / optional `CLAP`) by **nBundle Audio**, inspired by Valhalla FutureVerb.

![nVerDel plugin UI](docs/Plugin.png)

## Features
- **3 Flexible Routing Topologies**: `ECHO > REV` (echoes feed into reverb), `REV > ECHO` (reverb tail feeds into echo), or `PARALLEL`, with continuous `CROSS-SEND` (`0..100%`).
- **8 Reverb Modes**: `ROOM`, `CHAMBER`, `PLATE`, `HALL`, `CATHEDRAL`, `SPACE`, `FROZEN`, and sample-rate-scaled `NONLIN`, built on an 8-channel orthonormal Hadamard FDN with Catmull-Rom cubic modulated delay lines, 4-stage stereo allpass input diffusers, early reflections, HPF/LPF tail EQ, selectable `SHIMMER` (`-12`, `-7`, `+5`, `+7`, `+12 st`), and `FREEZE`.
- **12 Echo Modes**: `MODERN`, `TAPE` (`AdaaTanh` saturation + wow/flutter + NAB HF rolloff), `DIGITAL` (companded bit-crunch), `ANALOG` (`AdaaTanh` warm BBD repeats), sample-rate-scaled `LOFI`, `DETUNE`, window-locked click-free `REVERSE` / `REV OCT UP` / `REV OCT DN` / `REV UP/DN` (modes 7–9), decoupled stereo-pitch `SPARKLE` (+12 st shimmer), and `SWARM` — plus `ECHO PITCH`, `ECHO PATTERN` (`STRAIGHT`, `GOLDEN`, `TRIPLET`, `CASCADE`), `GLIDE`/`FADE` time modes, and `ECHO FREEZE`.
- **4 Color Modes**: `BRIGHT`, `NEUTRAL`, `DARK`, `STUDIO` shaping both reverb damping/EQ and echo tone.
- **Lock-Free RT Architecture**: Lock-free atomic history ring + **O(1) `fastClearTails()`** (eliminating SpinLock contention and 16 MB RT clear stalls), `CachedParam` zero-lookup RT audio, and native **Mono-in → Stereo-out** bus handling.
- **Targeted Ducking & Global Controls**: `MIX` + `MIX LOCK`, `KILL DRY`, `WIDTH` (`-100%..+200%`), `DUCK` (`BOTH` / `REV` / `ECHO` targets, release, duck HPF/LPF, and `EXT SC`), and `OUTPUT` (`-12..+12 dB`).
- **v2 UI & Workflow**: Interactive OLED drag gestures (draggable HPF/LPF handles with host automation gestures), tactile `nbundle::LookAndFeel`, `TooltipWindow`, IEC `MeterBridge` v2, **18 Factory Presets** with in-overlay `PresetBrowser` (inline rename), `SafePointer` async dialogs, A/B compare, order-fixed `UndoManager` Undo/Redo, and 75%–150% UI scaling.

## Build & Verification

Formats: **VST3**, **AU** (macOS, `com.nbundleaudio.nverdel`), and optional **CLAP** (auto-enabled when `Common/clap-juce-extensions` is present).

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build JUCE/build --config Release -j 4
```

Run the offline DSP verification suite and render a 2× Retina UI screenshot:

```bash
./JUCE/build/nVerDelAnalysis_artefacts/Release/nVerDelAnalysis
./JUCE/build/nVerDelAnalysis_artefacts/Release/nVerDelAnalysis --screenshot docs/Plugin.png
```

- **Latest Verified Result (`nVerDelAnalysis`)**: **21/21 PASS**, **`1.10%` CPU**.

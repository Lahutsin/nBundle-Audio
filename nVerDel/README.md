# nVerDel

**nVerDel** is a dual-engine algorithmic **Reverb + 12-Mode Color Echo** JUCE audio plugin (`VST3` / `AU`) by **nBundle Audio**, inspired by Valhalla FutureVerb.

## Features
- **Flexible Routing**: `ECHO > REV` (echoes feed into reverb) or `REV > ECHO` (reverb tail feeds into echo).
- **8 Reverb Modes**: `ROOM`, `CHAMBER`, `PLATE`, `HALL`, `CATHEDRAL`, `SPACE`, `FROZEN`, `NONLIN` built on an 8-channel orthonormal Hadamard FDN with Catmull-Rom cubic modulated delay lines, 4-stage stereo allpass input diffusers, early reflections, HPF/LPF tail EQ, and `FREEZE`.
- **12 Echo Modes**: `MODERN`, `TAPE` (ADAA1 saturation + wow/flutter + NAB HF rolloff), `DIGITAL` (companded bit-crunch), `ANALOG` (warm BBD repeats), `LOFI`, `DETUNE`, `REVERSE`, `REV OCT UP`, `REV OCT DN`, `REV UP/DN`, `SPARKLE` (+12 st shimmer), `SWARM`.
- **4 Color Modes**: `BRIGHT`, `NEUTRAL`, `DARK`, `STUDIO` shaping both reverb damping/EQ and echo tone.
- **Global Controls**: `MIX` + `MIX LOCK`, `WIDTH` (-100%..+200%), `DUCK` (self-ducking), `OUTPUT` (-12..+12 dB), 16 Factory Presets, A/B compare, Undo/Redo, and 75%-150% UI scaling.

## Build
```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_SOURCE_DIR_JUCE=/Volumes/DATA/Coding/nBundle-Audio/nSynth/JUCE/build/_deps/juce-src
cmake --build JUCE/build --config Release -j 4
```

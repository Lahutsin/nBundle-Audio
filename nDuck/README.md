# nDuck

A tempo-synced volume ducker with kick/bass phase alignment, built with JUCE (VST3/AU).

![nDuck plugin UI](docs/Plugin.png)

The plan, architecture and QA checklist are in [docs/PLAN.md](docs/PLAN.md) (in Russian).

## Features

- **Curve**: draw the ducking curve. Points always move freely, and the grid is only a visual guide.
  Ready-made shapes, Invert, Flip and Grid lines are in the right-click menu.
  **Rate** is in the curve header. On the left: Depth, Smooth, Fade, Mix and Track Gain.
- **Fade** (0-50 ms, default 10): a cosine transition into each new cycle. It ends exactly on the
  beat, so the bass fades out before the kick instead of being cut mid-wave.
- **Kick and bass behind the curve**: the kick on the sidechain input and the processed bass are
  averaged over the last cycles, and the picture glides smoothly between updates. The bass is built
  from its averaged 0 and 90 degree components, using the current rotation, so turning ROTATE shows
  immediately. If the bass is not locked to the kick (its phase changes from hit to hit), it averages
  down to a small wave. That shows rotation cannot fix it.
- **Phase strip under the curve**:
  - **PHASE** turns phase rotation on or off.
  - **ROTATE** sets the angle, and **-1 / +1** step it by one degree.
  - **MATCH** listens to about 2 s of kick, counting only while the kick plays, then sets the angle
    below the **BELOW** frequency. It takes the Bass Mono phase shift into account.
  - **CORR** shows the live correlation with the kick.
- **Phase panel** (bottom): clash status, a correlation meter, the track level against the kick,
  MATCH results, and **Bass Mono**.
- **Scope** (SCOPE button): kick, bass and curve over a window of 1/2 beat to 1 bar, with Freeze.
- Presets (10 factory, plus your own `.nduckpreset` files) and A/B comparison.
- Zero latency.

![Scope](docs/Scope.png)

## Build

Requirements are the same as for nComp: CMake 3.22+, a C++17 compiler, and Git.

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release
cmake --build JUCE/build -j8
```

Outputs:

- `JUCE/build/nDuck_artefacts/Release/VST3/nDuck.vst3`
- `JUCE/build/nDuck_artefacts/Release/AU/nDuck.component` (macOS, `aufx`)
- `JUCE/build/nDuckMIDI_artefacts/Release/AU/nDuck MIDI.component` (macOS, `aumf`, for MIDI triggering in Logic)

`COPY_PLUGIN_AFTER_BUILD` is enabled, so the build also copies the plug-in into the user plug-in folders.

To reuse a JUCE checkout you already have instead of cloning it again:

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
```

## Tests and tools

```bash
./JUCE/build/nDuckTests_artefacts/Release/nDuckTests    # 80 DSP/model checks + CPU measurement
auval -v aufx nDck NDCK && auval -v aumf nDkM NDCK      # AU validation (macOS)
# UI screenshot with a synthetic kick (sidechain) and bass:
# <png> [preset] [unused] [scope 0/1] [press MATCH 0/1] [bass Hz, 56 = locked to the kick] [seconds]
./JUCE/build/nDuckSnapshot_artefacts/Release/nDuckSnapshot docs/Plugin.png 0 0 0 1
```

## Host notes

- **Logic Pro**: the build installs two AUs:
  - **nDuck** (`aufx`, a normal audio effect like nComp) is under *Audio FX → Audio Units → nBundle Audio → nDuck*.
    To see the kick behind the curve and use MATCH, pick the kick track in the plug-in header's **Side Chain** menu.
  - **nDuck MIDI** (`aumf`, a MIDI-controlled effect) is the same plug-in, but it can receive MIDI.
    The trigger-mode controls (SYNC/MIDI/AUDIO) were removed from the UI in v0.3.2: the curve always
    follows the host grid. nDuck MIDI is kept only for older projects.
  - If Logic does not show a newly built version, quit Logic, run `killall -9 AudioComponentRegistrar`
    and start Logic again. You can also use *Settings → Plug-in Manager → Reset & Rescan Selection*.
- **Ableton Live**: choose the kick track in the VST3's sidechain input.
- **Reaper**: send the kick to channels 3/4 of the nDuck track.
- The kick behind the curve, the scope and the Phase tools all need the kick on the sidechain input.
  The curve always follows the host grid; the kick is only used for display and phase analysis.

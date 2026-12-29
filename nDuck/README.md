# nDuck

A tempo-synced volume ducker with kick/bass phase alignment, built with JUCE (`VST3` / `AU` / optional `CLAP`) for the **nBundle Audio** suite. For full 3-band independent multiband ducking with per-band curves, polyrhythmic rates, and Trackspacer-style 3-band `ENV FOLLOW` sidechain, see companion plugin **[nMBDuck](../nMBDuck/)**.

![nDuck plugin UI](docs/Plugin.png)

## Features

- **Curve**: draw the ducking curve. Points always move freely, and the grid is only a visual guide.
  Ready-made shapes, Invert, Flip and Grid lines are in the right-click menu.
  **Rate** is in the curve header. On the left: Depth, Smooth, Fade, Mix and Track Gain.
- **Fade** (0-50 ms, default 10): a cosine transition into each new cycle. It ends exactly on the
  beat, so the bass fades out before the kick instead of being cut mid-wave, backed by a **0.35 ms anti-click slew floor**.
- **Kick and bass behind the curve**: the kick on the sidechain input and the processed bass are
  averaged over the last cycles, and the picture glides smoothly between updates. The bass is built
  from its averaged 0 and 90 degree components, using the current rotation, so turning ROTATE shows
  immediately. If the bass is not locked to the kick (its phase changes from hit to hit), it averages
  down to a small wave. That shows rotation cannot fix it.
- **Phase strip under the curve**:
  - **PHASE** turns phase rotation on or off with a **dispersion-free Hilbert rotation crossfade**.
  - **ROTATE** sets the angle, and **-1 / +1** step it by one degree.
  - **MATCH** listens to about 2 s of kick, counting only while the kick plays, then sets the angle
    below the **BELOW** frequency. It takes the Bass Mono phase shift into account.
  - **CORR** shows the live correlation with the kick.
- **Precision 64-Bit DSP & Hilbert Architecture**:
  - 64-bit `double` `Biquad` / `LinkwitzRiley` filters paired with a **12th-order Orchard-Bedrosian bilinear elliptic SR-scaled `HilbertPair`** (±0.7° across 20 Hz–20 kHz @ 44.1–192 kHz).
  - Zero latency, lock-free RT audio processing, and native **Mono-in → Stereo-out** bus handling.
- **Phase panel** (bottom): clash status, a correlation meter, the track level against the kick,
  MATCH results, and **Bass Mono**.
- **Scope** (SCOPE button): kick, bass and curve over a window of 1/2 beat to 1 bar, with Freeze.
- **v2 UI & Studio Workflow**: rebased onto tactile `nbundle::LookAndFeel` with **right-click numeric entry**, `TooltipWindow`, 10 factory presets (plus `.nduckpreset` files) with in-overlay `PresetBrowser` inline rename, `SafePointer` async dialogs, A/B comparison, `UndoManager` (order-fixed Undo/Redo), 75%–150% UI scaling, and `stopTimer()` lifecycle safety.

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
- Optional **CLAP** (auto-enabled via guarded CMake when `Common/clap-juce-extensions` is present)

To reuse a JUCE checkout you already have instead of cloning it again:

```bash
cmake -S JUCE -B JUCE/build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
```

## Tests and tools

```bash
./JUCE/build/nDuckTests_artefacts/Release/nDuckTests    # 130/130 PASS DSP/model checks + CPU measurement (0.37% CPU)
auval -v aufx nDck NDCK && auval -v aumf nDkM NDCK      # AU validation (macOS)
# UI screenshot with a synthetic kick (sidechain) and bass:
# <png> [preset] [unused] [scope 0/1] [press MATCH 0/1] [bass Hz, 56 = locked to the kick] [seconds]
./JUCE/build/nDuckSnapshot_artefacts/Release/nDuckSnapshot docs/Plugin.png 0 0 0 1
```

- **Latest Verified Result (`nDuckTests`)**: **130/130 PASS**, **`0.37%` CPU**.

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

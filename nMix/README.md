# nMix — multi-track mixing console

![Master mix stage and selected track EQ](./docs/Plugin.png)

| Tonal balance and master bus | Track view and dynamics |
| --- | --- |
| ![Tonal balance](./docs/Plugin_TonalBalance.png) | ![Track mode](./docs/Plugin_TrackMode.png) |

## Mix a song

1. Put one **TRACK** instance after the instrument and any sound-design inserts on each source. Put one **MASTER** instance on the stereo master bus. Avoid counting the same audio on both individual channels and a subgroup.
2. Check **MIX CHANNELS** on the master. Use the same plug-in format and host process for every instance. A separate sandbox per instance prevents communication. The shared console can also see instances from another open project in the same process, so check the list before making changes.
3. For an initial balance, try unity gain and centered pan on the DAW mixer. Downstream gain, panning, sends, automation and other inserts all affect what reaches the master. nMix controls its own parameters and leaves DAW mixer faders in place.
4. Choose a genre. Optionally load one or more references using **REF WAV** and wait for analysis to finish. Changing genre clears the active reference. Set any important roles manually or leave them on **AUTO**.
5. Stop playback, press **RESET SCAN**, then play the song through once. Include the busiest section. Scan time indicates active audio, so a sparse part can show much less time than the transport. Looping a section gives it more weight.
6. Stop and press **AUTO MIX** on the master. The status shows the number of tracks mixed, timing adjustments and common gain trim. The track editors can stay closed. Use **RAW A/B** to compare the whole signal chain at a comfortable monitoring level. The comparison can change loudness.
7. Fine-tune the result in **MIX CHANNELS** or the stage. **UNDO** and **REDO** on the master recall the automatic pass across participating tracks. Saving the project stores plug-in settings and the measured reference profile. For a fresh analysis after reopening or changing the source audio, repeat step 5.

## How AUTO MIX decides

- Each track scans both input channels before its rack and fader. An overlapping Hann FFT measures 32 bands. The scan also records active level percentiles, sample peaks, side energy and when instruments play together. At 48 kHz the scan uses 8192 samples per FFT and a 2048-sample hop.
- Level and spectrum totals accumulate for the entire pass. Arrangement detail uses 2048 time slots of 400 ms each, about 13 minutes 39 seconds before slots are reused. The host sample position is used during playback when available.
- The scan gates quiet frames at −55 dBFS. A track needs at least 120 ms of active signal, a usable spectrum and active RMS of at least −52 dBFS. nMix mute, power and solo controls affect participation. The plug-in cannot read all host mixer states.
- A manual role takes precedence. **AUTO** uses the track name when supplied by the host and falls back to spectral and dynamic features. Check ambiguous names and unusual instruments before mixing.
- Simultaneous layers of one role share an allowance for level. Alternating parts retain their own level. Dynamics, stereo energy and masking affect compression, width, pan, EQ and effects. The solver estimates each track's contribution, fits levels within the genre or reference tolerance, adjusts the four EQ bands and fits levels again.
- Peak estimates use concurrent sections and a synchronized mono capture when available. They help reserve bus headroom. Check the actual master meters, especially with parallel sends, heavy processing or correlated doubles.
- **AUTO MIX** uses absolute fader values. It reapplies track processing on each pass, so finish automatic passes before manual adjustments. It does not write a moving volume automation envelope. Anti-masking, dynamics, tonal matching and limiting continue during playback.
- **AUTO ALIGN** estimates relative delay and polarity. The automatic mix requires additional transient agreement and skips ambiguous matches. **GENRE STAGE** applies templates directly to all connected tracks, including tracks without a scan.

## Controls and signal path

The stage maps horizontal movement to pan and vertical movement to depth or gain. Drag capsule edges to adjust width. Use the scrollable channel list to select overlapping tracks and see gain in dB. The selected track moves to the front of the display.

| Module | Controls and behavior |
| --- | --- |
| ALIGN | Fractional delay up to ±15 ms, polarity and all-pass phase rotation |
| EQ + SCULPT | High-pass and low-pass filters, four EQ bands, dynamic spectral shaping and eight zones of inter-track anti-masking |
| DYNAMICS | Compressor, transient shaping, gated upward compression and two-band soft clipping |
| EXCITER | Three-band saturation with crossover-matched parallel paths |
| WIDTH | Mid/side width and a mono bass crossover |
| SPACE | Depth, air absorption, ducked reverb and stereo delay |
| PHASE LIN | Analytical FIR phase correction with 512 samples of latency per enabled instance. Negative timing offsets and the master limiter can add latency independently. |

The master provides eight-band tonal matching, bus compression, color, width and a lookahead limiter. **TONAL BALANCE** shows the 32-band target, four frequency zones, loudness, peak and correlation. The LUFS target is guidance. Check delivery loudness on the finished render.

The 24 genre profiles cover pop, hip-hop, R&B, electronic music, rock, metal, funk, jazz, acoustic, lo-fi and cinematic music. **REF WAV** analyzes audio in chunks on a background thread. For several files, it combines the measured curves and estimates a tolerance per band. The project stores the profile without embedding the audio.

## Build and verify

Run from the nBundle-Audio directory.

```bash
cmake -S nMix -B nMix/build -DCMAKE_BUILD_TYPE=Release
cmake --build nMix/build --config Release -j 4
./nMix/build/nMixAnalysis_artefacts/Release/nMixAnalysis
```

CMake builds VST3 and, on macOS, AU with manufacturer code `NBUD` and plug-in code `nMx1`. CLAP is optional when `Common/clap-juce-extensions` is initialized. See [validation and QA](./docs/validation-and-qa.md) for measurements and limitations.

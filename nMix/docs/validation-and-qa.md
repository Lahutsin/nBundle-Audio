# nMix validation and QA

The macOS arm64 Release build passed **33 of 33** checks in `nMixAnalysis`. The default block is 512 samples at 48 kHz. The suite instantiates the same processors used by the plug-in and processes generated signals. The largest test has 32 track instances and one master.

## Six-track comparison

[ArrangementCheck.h](../Analysis/ArrangementCheck.h) generates four bars at 120 BPM with kick, bass, snare, lead, guitar and a stereo pad. It processes an initial pass, runs **AUTO MIX** in Modern Pop, then renders again. The lead is a modulated harmonic signal named Lead Vocal. Levels for the lead and guitar come from their processed track outputs in the dense section. The stereo difference comes from the master's left and right RMS levels in that section. Peaks cover the entire pass.

Both builds used the same signals. For the earlier build, the comparison explicitly synchronized pending track changes before the second render to measure the mix it intended to apply.

| Measurement | Earlier build | Updated build |
| --- | ---: | ---: |
| Lead relative to guitar before AUTO MIX | −16.51 dB | −16.53 dB |
| Lead relative to guitar after AUTO MIX | −7.96 dB | +1.14 dB |
| Left minus right after AUTO MIX | +3.49 dB | +0.01 dB |
| Peak before the master | −2.39 dBFS | −5.24 dBFS |
| Peak after the master | −1.00 dBFS | −2.32 dBFS |

This fixture tests recovery of a quiet lead, stereo balance with a single guitar, and bus headroom. The measured ratios are specific to the fixture. Different arrangements and artistic choices call for different balances.

## Regression checks

| Test | What it covers | Observed result |
| --- | --- | --- |
| 1–2 | Analytical phase correction and neutral track with zero delay | Phase RMS fell from 64.92° to 1.73°. The FIR impulse peaked at sample 512. Neutral pass-through had zero measured error. |
| 3–5 | Six-track genre stage, masking and depth | 2.42 dB carve under the lead at 1.6 kHz. Depth reduced 10 kHz by 9.77 dB in the test. |
| 6–7 | Timing, polarity and reference analysis | Recovered −3.00 ms and inversion. Reference at 63 Hz measured +7.5 dB relative to midrange. |
| 8–11 | Master dynamics, aligned bypass, channel layouts and state | Output peak −1.06 dBFS, bypass error below 0.0004, mono-to-stereo processing at 2048 samples, state recall and finite output. |
| 12–14 | Processing time, track ceiling and fader fit | One fully enabled track used 2.00% of one core's real-time budget in one run. Hot track peak −0.44 dBFS, six-tone bus peak −7.56 dBFS. |
| 15–18 | Silent ending, profiles, master EQ, wet filtering and dynamics | Recovered −2 ms and inversion after silence. Checked 24 genres and two references. EQ jitter 0.01 dB. Quiet lift +2.91 dB, noise lift 0.00 dB. |
| 19 | Closed editors, stopped transport, immediate save and repeated AUTO MIX | The guitar stayed at −16.4 dB through recall. Repeated pass drift dropped from 7.7 dB to 0 dB. |
| 20–21 | Eligibility, automatic role and reset | All three silent, muted or powered-off tracks were left alone. Lead Guitar resolved to Guitar with AUTO retained. A reset prevented changes based on stale audio. |
| 22 | Opposite-polarity stereo signal with −18 dB track gain | Detected input peak 0.35 and 0.68 s of activity. Width stayed at 100%. |
| 23 | Parallel exciter and clipper at 250 Hz | With 20% drive and 42% clipping the level change improved from −30.04 dB to −0.20 dB. |
| 24 | Six-track render | See the comparison above. |
| 25–26 | Overlapping layers and master undo/redo | Alternating guitar gain −2.1 dB, simultaneous gain −5.2 dB. Undo and redo restored both tracks across a scan reset. |
| 27–28 | Short stereo references and saved profiles | Rejected silence, recalled two side-only references and measured a +7 dB bass-to-lead fader shift between contrasting targets. |
| 29–30 | Right channel only, 127-sample blocks | Input peak and active duration passed at 44.1 and 96 kHz. |
| 31 | 32 identical 80 Hz tracks summed into a master | No timing or polarity changes. Settled peaks were −3.18 dBFS before and −1.06 dBFS after the master. |
| 32 | Phase kernel changes during crossfades | 100 updates with 61-sample blocks retained finite, symmetric output. |
| 33 | Flat power per Hz from a centered impulse | All 32 bands were within 0.01 dB of the expected energy at 44.1, 48 and 96 kHz for both live and song FFTs. |

## Installed plug-ins

Both installed bundles matched the Release outputs and passed strict local code-signature checks. The AU passed `auval -v aufx nMx1 NBUD`. A separate JUCE VST3 test host loaded the installed bundle as two tracks and one master at 48 kHz with 256-sample blocks. Soloing the first track silenced the second. Clearing solo brought it back while the master continued processing. The host also retrieved a nonempty master state.

## Reproduce and interpret

Follow the [build instructions](../README.md#build-and-verify) and run `nMixAnalysis` for the numbered tests. Pass `--snapshot /path/to/Plugin.png` to export the three editor views from the harness. Use an empty output directory because these images replace any files with the same names.

These checks use synthetic audio. Sample peaks are distinct from true-peak measurements. The single-track timing check cannot predict CPU use for an entire project. Listening on recorded multitracks, host automation, project isolation, latency compensation in a DAW and long real-time sessions still need separate evaluation.

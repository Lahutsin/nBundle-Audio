# nComp Curated Studio Presets

All **48 factory presets** are embedded directly inside the `nComp` plugin binary and organized into categorized submenus — no manual installation is required.

This folder provides the same curated `.ncompreset` files for archival, sharing, or customization.

## Categories

- `01_Mastering` (7 presets) — Invisible 20dB Leveler, Transparent Glue, Vari-Mu Silk, M/S Focus & Width, Analog Finish, Transparent Peak Catch, Loudness Polish
- `02_Mix_Bus` (6 presets) — Classic VCA Glue, Open & Punchy, Warm Vari-Mu Console, Parallel Tube Lift, Modern Pop Density, Wide M/S Bus Glue
- `03_Drums` (7 presets) — Drum Bus Punch, Parallel FET Smash, Snare Crack, Room Explode, Kick Tightener, Overhead Smooth, M/S Punch & Air
- `04_Vocals` (6 presets) — Silky Opto Leveller, Upfront Pop FET, Warm Tube Lead, De-Harsh Air, Aggressive Rap Bite, Gentle Intimate
- `05_Bass` (5 presets) — DI Bass Lock, Sub-Safe Bus Glue, Thick Tube Weight, Clean Synth Control, Vari-Mu Roundness
- `06_Instruments` (7 presets) — Acoustic Guitar Tame, Electric Crunch Glue, Dual-Mono Wide Guitars, Piano Body & Sustain, Keys M/S Velvet, Strings & Pads Silk, Funk Guitar Snap
- `07_Sidechain_Creative` (5 presets) — Clean Kick Duck, Pumping House Groove, Vocal-Keyed Bed Duck, Heavy Transformer Color, Parallel Energy Boost
- `08_Tube` (5 presets) — Vari-Mu Mix Bus, Vocal Velvet, Line Amp, Broadcast 6A Slam, MEQ Vocal Presence

## User Preset Folder

User presets saved from inside `nComp` are stored in:

- **macOS**: `~/Music/Audio Music Apps/nComp/Presets`
- **Windows**: `C:\Users\<user>\Music\Audio Music Apps\nComp\Presets`
- **Linux**: `/home/<user>/Music/Audio Music Apps/nComp/Presets`

To regenerate the `.ncompreset` files in this repository (and optionally copy to the user folder with `--install-user`):

```bash
ruby scripts/generate_presets.rb
```

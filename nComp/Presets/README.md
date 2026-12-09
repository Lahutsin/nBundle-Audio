# nComp Curated Studio Presets

All **42 factory presets** are embedded directly inside the `nComp` plugin binary and organized into categorized submenus — no manual installation is required.

This folder provides the same curated `.ncompreset` files for archival, sharing, or customization.

## Categories

- `01_Mastering` (6 presets) — Transparent glue, Vari-Mu silk, M/S Focus & Width, Analog Finish, Peak Catch, Loudness Polish
- `02_Mix_Bus` (6 presets) — Classic VCA glue, Open & Punchy, Warm Vari-Mu console, Parallel Tube lift, Modern Pop density, Wide M/S Bus glue
- `03_Drums` (7 presets) — Bus Punch, Parallel FET Smash, Snare Crack, Room Explode, Kick Tightener, Overhead Smooth, M/S Punch & Air
- `04_Vocals` (6 presets) — Silky Opto Leveller, Upfront Pop FET, Warm Tube Lead, De-Harsh Air, Aggressive Rap Bite, Gentle Intimate
- `05_Bass` (5 presets) — DI Bass Lock, Sub-Safe Bus Glue, Thick Tube Weight, Clean Synth Control, Vari-Mu Roundness
- `06_Instruments` (7 presets) — Acoustic Guitar Tame, Electric Crunch Glue, Dual-Mono Wide Guitars, Piano Body & Sustain, Keys M/S Velvet, Strings & Pads Silk, Funk Guitar Snap
- `07_Sidechain_Creative` (5 presets) — Clean Kick Duck, Pumping House Groove, Vocal-Keyed Bed Duck, Heavy Transformer Color, Parallel Energy Boost

## User Preset Folder

User presets saved from inside `nComp` are stored in:

- **macOS**: `~/Music/Audio Music Apps/nComp/Presets`
- **Windows**: `C:\Users\<user>\Music\Audio Music Apps\nComp\Presets`
- **Linux**: `/home/<user>/Music/Audio Music Apps/nComp/Presets`

To regenerate the `.ncompreset` files in this repository (and optionally copy to the user folder with `--install-user`):

```bash
ruby scripts/generate_presets.rb
```

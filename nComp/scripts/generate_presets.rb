#!/usr/bin/env ruby

require 'fileutils'

PROJECT_ROOT = File.expand_path('..', __dir__)
REPO_ROOT = File.join(PROJECT_ROOT, 'Presets')
USER_ROOT = File.expand_path('~/Music/Audio Music Apps/nComp/Presets')

PARAM_ORDER = %w[
  input1 input2 output1 output2 threshold1 threshold2 ratio1 ratio2 attack1 attack2
  release1 release2 mix character linkAmount sidechainHpf sidechainTilt sidechainFocus
  knee range drive lookahead link mslr power autoGain ab sidechain sidechainListen
  oversampling delta softClip meterMode meterL meterR
].freeze

CURATED_PRESETS = [
  # 01 Mastering (7)
  { folder: '01_Mastering', name: '00_Invisible_20dB_Leveler', char: 6, link: 0, mslr: 0, sc: 0, auto: 1, clip: 0, os: 2, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -34.0, thr2: -34.0, rat1: 6.0, rat2: 6.0, att1: 45.0, att2: 45.0, rel1: 750.0, rel2: 750.0, mix: 100.0, link_amt: 100.0, hpf: 100.0, tilt:  0.0, foc: 0.0, knee: 22.0, range: 36.0, drive:  0.0, la: 2.5 },
  { folder: '01_Mastering', name: '01_Transparent_Glue',       char: 0, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.0, in2: 0.0, out1: 0.5, out2: 0.5, thr1: -15.0, thr2: -15.0, rat1: 1.4, rat2: 1.4, att1: 30.0, att2: 30.0, rel1: 250.0, rel2: 250.0, mix: 100.0, link_amt: 100.0, hpf: 85.0,  tilt:  0.0, foc: 0.0, knee: 10.0, range:  4.0, drive:  5.0, la: 0.5 },
  { folder: '01_Mastering', name: '02_Vari_Mu_Silk',           char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.3, in2: 0.3, out1: 0.7, out2: 0.7, thr1: -16.0, thr2: -16.0, rat1: 1.8, rat2: 1.8, att1: 40.0, att2: 40.0, rel1: 450.0, rel2: 450.0, mix: 100.0, link_amt: 100.0, hpf: 90.0,  tilt: -0.8, foc: 0.0, knee: 14.0, range:  5.0, drive: 22.0, la: 0.3 },
  { folder: '01_Mastering', name: '03_MS_Focus_and_Width',     char: 1, link: 1, mslr: 1, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.0, in2: 0.0, out1: 0.4, out2: 1.2, thr1: -14.0, thr2: -18.0, rat1: 1.8, rat2: 1.4, att1: 25.0, att2: 45.0, rel1: 180.0, rel2: 320.0, mix: 100.0, link_amt: 100.0, hpf: 100.0, tilt: -0.3, foc: 0.0, knee:  8.0, range:  6.0, drive: 15.0, la: 0.3 },
  { folder: '01_Mastering', name: '04_Analog_Finish',          char: 5, link: 0, mslr: 0, sc: 0, auto: 0, clip: 1, os: 2, in1: 0.6, in2: 0.6, out1: 0.4, out2: 0.4, thr1: -15.5, thr2: -15.5, rat1: 1.6, rat2: 1.6, att1: 35.0, att2: 35.0, rel1: 350.0, rel2: 350.0, mix: 100.0, link_amt: 100.0, hpf: 80.0,  tilt: -0.4, foc: 0.0, knee: 12.0, range:  6.0, drive: 32.0, la: 0.3 },
  { folder: '01_Mastering', name: '05_Transparent_Peak_Catch', char: 0, link: 0, mslr: 0, sc: 0, auto: 0, clip: 1, os: 2, in1: 0.0, in2: 0.0, out1: 0.8, out2: 0.8, thr1:  -8.0, thr2:  -8.0, rat1: 6.0, rat2: 6.0, att1:  0.2, att2:  0.2, rel1:  60.0, rel2:  60.0, mix: 100.0, link_amt: 100.0, hpf: 30.0,  tilt:  0.0, foc: 0.0, knee:  3.0, range:  4.0, drive:  0.0, la: 2.0 },
  { folder: '01_Mastering', name: '06_Loudness_Polish',        char: 1, link: 0, mslr: 0, sc: 0, auto: 1, clip: 1, os: 2, in1: 1.0, in2: 1.0, out1: 0.0, out2: 0.0, thr1: -14.0, thr2: -14.0, rat1: 2.0, rat2: 2.0, att1: 20.0, att2: 20.0, rel1: 160.0, rel2: 160.0, mix: 100.0, link_amt: 100.0, hpf: 95.0,  tilt:  0.2, foc: 0.0, knee:  8.0, range:  6.0, drive: 18.0, la: 0.5 },

  # 02 Mix Bus (6)
  { folder: '02_Mix_Bus',   name: '01_Classic_VCA_Glue',       char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.5, in2: 0.5, out1: 0.8, out2: 0.8, thr1: -14.0, thr2: -14.0, rat1: 2.0, rat2: 2.0, att1: 30.0, att2: 30.0, rel1: 120.0, rel2: 120.0, mix: 100.0, link_amt: 100.0, hpf: 110.0, tilt:  0.3, foc: 0.0, knee:  6.0, range: 36.0, drive: 18.0, la: 0.3 },
  { folder: '02_Mix_Bus',   name: '02_Open_and_Punchy',        char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.0, in2: 1.0, out1: 0.9, out2: 0.9, thr1: -16.0, thr2: -16.0, rat1: 4.0, rat2: 4.0, att1: 30.0, att2: 30.0, rel1: 100.0, rel2: 100.0, mix:  80.0, link_amt:  92.0, hpf: 125.0, tilt:  0.4, foc: 0.0, knee:  5.0, range: 36.0, drive: 22.0, la: 0.2 },
  { folder: '02_Mix_Bus',   name: '03_Warm_Vari_Mu_Console',   char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.8, in2: 0.8, out1: 0.9, out2: 0.9, thr1: -15.0, thr2: -15.0, rat1: 2.5, rat2: 2.5, att1: 35.0, att2: 35.0, rel1: 380.0, rel2: 380.0, mix: 100.0, link_amt: 100.0, hpf:  90.0, tilt: -0.7, foc: 0.0, knee: 12.0, range: 36.0, drive: 30.0, la: 0.3 },
  { folder: '02_Mix_Bus',   name: '04_Parallel_Tube_Lift',     char: 5, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 3.5, in2: 3.5, out1:-0.5, out2:-0.5, thr1: -24.0, thr2: -24.0, rat1: 5.0, rat2: 5.0, att1: 10.0, att2: 10.0, rel1: 140.0, rel2: 140.0, mix:  35.0, link_amt:  88.0, hpf:  95.0, tilt:  0.4, foc: 0.0, knee:  8.0, range: 36.0, drive: 55.0, la: 0.3 },
  { folder: '02_Mix_Bus',   name: '05_Modern_Pop_Density',     char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 1, os: 1, in1: 1.2, in2: 1.2, out1: 1.1, out2: 1.1, thr1: -18.0, thr2: -18.0, rat1: 3.0, rat2: 3.0, att1: 10.0, att2: 10.0, rel1:  90.0, rel2:  90.0, mix: 100.0, link_amt:  95.0, hpf: 115.0, tilt:  0.5, foc: 0.5, knee:  5.0, range:  6.0, drive: 22.0, la: 0.3 },
  { folder: '02_Mix_Bus',   name: '06_Wide_MS_Bus_Glue',       char: 4, link: 1, mslr: 1, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.4, in2: 0.4, out1: 0.5, out2: 1.1, thr1: -15.0, thr2: -19.0, rat1: 2.2, rat2: 1.6, att1: 30.0, att2: 50.0, rel1: 280.0, rel2: 400.0, mix: 100.0, link_amt: 100.0, hpf:  95.0, tilt: -0.5, foc: 0.0, knee: 12.0, range: 36.0, drive: 26.0, la: 0.3 },

  # 03 Drums (7)
  { folder: '03_Drums',     name: '01_Drum_Bus_Punch',         char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.5, in2: 1.5, out1: 1.2, out2: 1.2, thr1: -17.0, thr2: -17.0, rat1: 4.0, rat2: 4.0, att1: 15.0, att2: 15.0, rel1:  80.0, rel2:  80.0, mix:  90.0, link_amt:  88.0, hpf: 130.0, tilt:  0.8, foc: 0.0, knee:  4.0, range: 36.0, drive: 25.0, la: 0.0 },
  { folder: '03_Drums',     name: '02_Parallel_FET_Smash',     char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 4.0, in2: 4.0, out1: 0.0, out2: 0.0, thr1: -28.0, thr2: -28.0, rat1:12.0, rat2:12.0, att1:  0.3, att2:  0.3, rel1:  50.0, rel2:  50.0, mix:  40.0, link_amt:  70.0, hpf: 140.0, tilt:  1.5, foc: 1.5, knee:  2.0, range: 36.0, drive: 65.0, la: 0.0 },
  { folder: '03_Drums',     name: '03_Snare_Crack',            char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.5, in2: 1.5, out1: 1.4, out2: 1.4, thr1: -18.0, thr2: -18.0, rat1: 6.0, rat2: 6.0, att1:  6.0, att2:  6.0, rel1:  60.0, rel2:  60.0, mix: 100.0, link_amt: 100.0, hpf: 110.0, tilt:  1.0, foc: 3.0, knee:  2.0, range: 36.0, drive: 45.0, la: 0.0 },
  { folder: '03_Drums',     name: '04_Room_Explode',           char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 1, os: 2, in1: 4.5, in2: 4.5, out1: 0.5, out2: 0.5, thr1: -30.0, thr2: -30.0, rat1:20.0, rat2:20.0, att1:  0.2, att2:  0.2, rel1:  90.0, rel2:  90.0, mix:  75.0, link_amt:  60.0, hpf:  80.0, tilt:  1.2, foc: 0.0, knee:  1.0, range: 36.0, drive: 75.0, la: 0.0 },
  { folder: '03_Drums',     name: '05_Kick_Tightener',         char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.0, in2: 1.0, out1: 1.0, out2: 1.0, thr1: -16.0, thr2: -16.0, rat1: 4.0, rat2: 4.0, att1: 12.0, att2: 12.0, rel1:  70.0, rel2:  70.0, mix: 100.0, link_amt: 100.0, hpf:  40.0, tilt: -1.2, foc: 0.0, knee:  3.0, range: 36.0, drive: 20.0, la: 0.0 },
  { folder: '03_Drums',     name: '06_Overhead_Smooth',        char: 3, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 1.1, out2: 1.1, thr1: -18.0, thr2: -18.0, rat1: 3.0, rat2: 3.0, att1: 20.0, att2: 20.0, rel1: 280.0, rel2: 280.0, mix: 100.0, link_amt:  85.0, hpf: 180.0, tilt:  1.0, foc: 0.0, knee: 10.0, range: 36.0, drive: 20.0, la: 0.3 },
  { folder: '03_Drums',     name: '07_MS_Punch_and_Air',       char: 1, link: 1, mslr: 1, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.0, in2: 1.0, out1: 1.2, out2: 1.5, thr1: -16.0, thr2: -22.0, rat1: 4.0, rat2: 2.5, att1: 12.0, att2: 25.0, rel1:  80.0, rel2: 180.0, mix:  90.0, link_amt: 100.0, hpf: 115.0, tilt:  0.6, foc: 0.0, knee:  5.0, range: 36.0, drive: 28.0, la: 0.2 },

  # 04 Vocals (6)
  { folder: '04_Vocals',    name: '01_Silky_Opto_Leveller',    char: 3, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 2.0, out2: 2.0, thr1: -20.0, thr2: -20.0, rat1: 3.0, rat2: 3.0, att1: 25.0, att2: 25.0, rel1: 350.0, rel2: 350.0, mix: 100.0, link_amt: 100.0, hpf:  90.0, tilt:  0.2, foc: 0.0, knee: 12.0, range: 36.0, drive: 22.0, la: 0.3 },
  { folder: '04_Vocals',    name: '02_Upfront_Pop_FET',        char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.2, in2: 1.2, out1: 1.8, out2: 1.8, thr1: -19.0, thr2: -19.0, rat1: 4.0, rat2: 4.0, att1:  1.5, att2:  1.5, rel1:  70.0, rel2:  70.0, mix: 100.0, link_amt: 100.0, hpf: 110.0, tilt:  1.0, foc: 2.0, knee:  3.0, range: 36.0, drive: 35.0, la: 0.2 },
  { folder: '04_Vocals',    name: '03_Warm_Tube_Lead',         char: 5, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.0, in2: 1.0, out1: 1.6, out2: 1.6, thr1: -19.0, thr2: -19.0, rat1: 3.5, rat2: 3.5, att1: 12.0, att2: 12.0, rel1: 200.0, rel2: 200.0, mix: 100.0, link_amt: 100.0, hpf:  85.0, tilt: -0.2, foc: 0.5, knee:  9.0, range: 36.0, drive: 42.0, la: 0.3 },
  { folder: '04_Vocals',    name: '04_De_Harsh_Air',           char: 3, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 1.2, out2: 1.2, thr1: -18.0, thr2: -18.0, rat1: 3.5, rat2: 3.5, att1:  8.0, att2:  8.0, rel1: 180.0, rel2: 180.0, mix: 100.0, link_amt: 100.0, hpf: 120.0, tilt:  2.8, foc: 3.5, knee:  8.0, range: 10.0, drive: 18.0, la: 0.4 },
  { folder: '04_Vocals',    name: '05_Aggressive_Rap_Bite',    char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 1, os: 2, in1: 2.0, in2: 2.0, out1: 2.2, out2: 2.2, thr1: -22.0, thr2: -22.0, rat1: 8.0, rat2: 8.0, att1:  0.5, att2:  0.5, rel1:  55.0, rel2:  55.0, mix:  90.0, link_amt: 100.0, hpf: 115.0, tilt:  1.4, foc: 2.5, knee:  2.0, range: 36.0, drive: 55.0, la: 0.0 },
  { folder: '04_Vocals',    name: '06_Gentle_Intimate',        char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.2, in2: 0.2, out1: 1.4, out2: 1.4, thr1: -21.0, thr2: -21.0, rat1: 2.2, rat2: 2.2, att1: 20.0, att2: 20.0, rel1: 320.0, rel2: 320.0, mix: 100.0, link_amt: 100.0, hpf:  80.0, tilt: -0.4, foc: 0.0, knee: 14.0, range: 36.0, drive: 18.0, la: 0.3 },

  # 05 Bass (5)
  { folder: '05_Bass',      name: '01_DI_Bass_Lock',           char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.5, in2: 1.5, out1: 1.5, out2: 1.5, thr1: -20.0, thr2: -20.0, rat1: 6.0, rat2: 6.0, att1:  4.0, att2:  4.0, rel1:  75.0, rel2:  75.0, mix: 100.0, link_amt: 100.0, hpf:  35.0, tilt: -0.5, foc: 0.0, knee:  4.0, range: 36.0, drive: 40.0, la: 0.0 },
  { folder: '05_Bass',      name: '02_Sub_Safe_Bus_Glue',      char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.8, in2: 0.8, out1: 1.0, out2: 1.0, thr1: -17.0, thr2: -17.0, rat1: 3.5, rat2: 3.5, att1: 18.0, att2: 18.0, rel1: 110.0, rel2: 110.0, mix: 100.0, link_amt: 100.0, hpf:  95.0, tilt: -1.0, foc: 0.0, knee:  6.0, range: 36.0, drive: 20.0, la: 0.2 },
  { folder: '05_Bass',      name: '03_Thick_Tube_Weight',      char: 5, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.8, in2: 1.8, out1: 1.2, out2: 1.2, thr1: -18.0, thr2: -18.0, rat1: 3.0, rat2: 3.0, att1: 15.0, att2: 15.0, rel1: 220.0, rel2: 220.0, mix: 100.0, link_amt: 100.0, hpf:  40.0, tilt: -1.5, foc: 0.0, knee: 10.0, range: 36.0, drive: 55.0, la: 0.3 },
  { folder: '05_Bass',      name: '04_Clean_Synth_Control',    char: 0, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 1.2, out2: 1.2, thr1: -16.0, thr2: -16.0, rat1: 4.0, rat2: 4.0, att1:  3.0, att2:  3.0, rel1:  90.0, rel2:  90.0, mix: 100.0, link_amt: 100.0, hpf:  30.0, tilt:  0.0, foc: 0.0, knee:  4.0, range: 36.0, drive:  0.0, la: 0.8 },
  { folder: '05_Bass',      name: '05_Vari_Mu_Roundness',      char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.6, in2: 0.6, out1: 1.0, out2: 1.0, thr1: -18.0, thr2: -18.0, rat1: 2.8, rat2: 2.8, att1: 22.0, att2: 22.0, rel1: 280.0, rel2: 280.0, mix: 100.0, link_amt: 100.0, hpf:  50.0, tilt: -0.8, foc: 0.0, knee: 12.0, range: 36.0, drive: 35.0, la: 0.3 },

  # 06 Instruments (7)
  { folder: '06_Instruments', name: '01_Acoustic_Guitar_Tame',   char: 3, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 1.2, out2: 1.2, thr1: -19.0, thr2: -19.0, rat1: 3.0, rat2: 3.0, att1: 18.0, att2: 18.0, rel1: 260.0, rel2: 260.0, mix: 100.0, link_amt: 100.0, hpf: 110.0, tilt:  0.6, foc: 0.5, knee: 10.0, range: 36.0, drive: 20.0, la: 0.3 },
  { folder: '06_Instruments', name: '02_Electric_Crunch_Glue',   char: 1, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.8, in2: 0.8, out1: 1.0, out2: 1.0, thr1: -17.0, thr2: -17.0, rat1: 3.5, rat2: 3.5, att1: 12.0, att2: 12.0, rel1: 100.0, rel2: 100.0, mix: 100.0, link_amt:  90.0, hpf: 100.0, tilt:  0.4, foc: 1.5, knee:  5.0, range: 36.0, drive: 28.0, la: 0.2 },
  { folder: '06_Instruments', name: '03_Dual_Mono_Wide_Guitars', char: 5, link: 1, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.0, in2: 1.0, out1: 1.0, out2: 1.0, thr1: -18.0, thr2: -18.0, rat1: 3.0, rat2: 3.0, att1: 14.0, att2: 14.0, rel1: 180.0, rel2: 180.0, mix: 100.0, link_amt:   0.0, hpf:  95.0, tilt:  0.0, foc: 0.0, knee:  8.0, range: 36.0, drive: 38.0, la: 0.2 },
  { folder: '06_Instruments', name: '04_Piano_Body_and_Sustain', char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.2, in2: 0.2, out1: 1.0, out2: 1.0, thr1: -19.0, thr2: -19.0, rat1: 2.5, rat2: 2.5, att1: 25.0, att2: 25.0, rel1: 380.0, rel2: 380.0, mix: 100.0, link_amt: 100.0, hpf:  65.0, tilt: -0.4, foc: 0.0, knee: 13.0, range: 36.0, drive: 24.0, la: 0.3 },
  { folder: '06_Instruments', name: '05_Keys_MS_Velvet',         char: 3, link: 1, mslr: 1, sc: 0, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 0.4, out2: 1.4, thr1: -17.0, thr2: -21.0, rat1: 2.8, rat2: 2.0, att1: 25.0, att2: 40.0, rel1: 300.0, rel2: 420.0, mix: 100.0, link_amt: 100.0, hpf:  80.0, tilt: -0.2, foc: 0.0, knee: 11.0, range: 36.0, drive: 22.0, la: 0.3 },
  { folder: '06_Instruments', name: '06_Strings_and_Pads_Silk',  char: 4, link: 0, mslr: 0, sc: 0, auto: 1, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -20.0, thr2: -20.0, rat1: 2.0, rat2: 2.0, att1: 45.0, att2: 45.0, rel1: 600.0, rel2: 600.0, mix: 100.0, link_amt: 100.0, hpf:  90.0, tilt: -0.6, foc: 0.0, knee: 16.0, range: 36.0, drive: 20.0, la: 0.4 },
  { folder: '06_Instruments', name: '07_Funk_Guitar_Snap',       char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 1, in1: 1.0, in2: 1.0, out1: 1.4, out2: 1.4, thr1: -18.0, thr2: -18.0, rat1: 5.0, rat2: 5.0, att1:  8.0, att2:  8.0, rel1:  50.0, rel2:  50.0, mix: 100.0, link_amt: 100.0, hpf: 120.0, tilt:  1.0, foc: 2.0, knee:  3.0, range: 36.0, drive: 32.0, la: 0.0 },

  # 07 Sidechain & Creative (5)
  { folder: '07_Sidechain_Creative', name: '01_Clean_Kick_Duck',        char: 0, link: 0, mslr: 0, sc: 1, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -24.0, thr2: -24.0, rat1: 6.0, rat2: 6.0, att1:  0.5, att2:  0.5, rel1:  95.0, rel2:  95.0, mix: 100.0, link_amt: 100.0, hpf: 120.0, tilt:  0.0, foc: 0.0, knee:  3.0, range: 36.0, drive:  0.0, la: 0.5 },
  { folder: '07_Sidechain_Creative', name: '02_Pumping_House_Groove',   char: 1, link: 0, mslr: 0, sc: 1, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -28.0, thr2: -28.0, rat1: 8.0, rat2: 8.0, att1:  1.0, att2:  1.0, rel1: 140.0, rel2: 140.0, mix: 100.0, link_amt: 100.0, hpf: 100.0, tilt:  0.4, foc: 0.0, knee:  4.0, range: 36.0, drive: 15.0, la: 0.3 },
  { folder: '07_Sidechain_Creative', name: '03_Vocal_Keyed_Bed_Duck',   char: 3, link: 0, mslr: 0, sc: 1, auto: 0, clip: 0, os: 1, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -26.0, thr2: -26.0, rat1: 3.5, rat2: 3.5, att1: 15.0, att2: 15.0, rel1: 280.0, rel2: 280.0, mix: 100.0, link_amt: 100.0, hpf: 140.0, tilt:  0.5, foc: 1.0, knee: 10.0, range:  6.0, drive: 10.0, la: 0.3 },
  { folder: '07_Sidechain_Creative', name: '04_Heavy_Transformer_Color',char: 5, link: 0, mslr: 0, sc: 0, auto: 0, clip: 1, os: 2, in1: 2.5, in2: 2.5, out1:-1.5, out2:-1.5, thr1:  -6.0, thr2:  -6.0, rat1: 1.2, rat2: 1.2, att1: 40.0, att2: 40.0, rel1: 300.0, rel2: 300.0, mix:  85.0, link_amt: 100.0, hpf:  60.0, tilt: -0.5, foc: 0.0, knee: 12.0, range: 36.0, drive: 90.0, la: 0.0 },
  { folder: '07_Sidechain_Creative', name: '05_Parallel_Energy_Boost',  char: 2, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 3.5, in2: 3.5, out1: 0.2, out2: 0.2, thr1: -26.0, thr2: -26.0, rat1:10.0, rat2:10.0, att1:  2.0, att2:  2.0, rel1:  75.0, rel2:  75.0, mix:  30.0, link_amt:  80.0, hpf: 110.0, tilt:  1.0, foc: 1.0, knee:  3.0, range: 36.0, drive: 60.0, la: 0.0 },
  # 08 Tube (5)
  { folder: '08_Tube', name: '01_Vari_Mu_Mix_Bus',    char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -17.0, thr2: -17.0, rat1: 2.0, rat2: 2.0, att1: 30.0, att2: 30.0, rel1: 200.0, rel2: 200.0, mix: 100.0, link_amt: 100.0, hpf:  90.0, tilt: 0.0, foc: 0.0, knee:  9.0, range:  4.0, drive: 28.0, la: 0.3, tube: [1, 1,  3.0, -25.0, 30.0, 25.0, 0,   0.0,  0.0, 1800.0] },
  { folder: '08_Tube', name: '02_Vocal_Velvet',       char: 3, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -21.0, thr2: -21.0, rat1: 3.0, rat2: 3.0, att1: 12.0, att2: 12.0, rel1: 165.0, rel2: 165.0, mix: 100.0, link_amt: 100.0, hpf: 100.0, tilt: 0.0, foc: 0.0, knee:  8.0, range:  8.0, drive: 42.0, la: 0.5, tube: [1, 0,  2.0, -58.0, 22.0, 34.0, 0,   0.0,  0.0, 1800.0] },
  { folder: '08_Tube', name: '03_Line_Amp',           char: 5, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.0, in2: 0.0, out1: 0.0, out2: 0.0, thr1: -18.0, thr2: -18.0, rat1: 2.0, rat2: 2.0, att1: 20.0, att2: 20.0, rel1: 180.0, rel2: 180.0, mix: 100.0, link_amt: 100.0, hpf:  80.0, tilt: 0.0, foc: 0.0, knee:  6.0, range:  8.0, drive: 45.0, la: 0.0, tube: [2, 0, -1.0, -38.0, 60.0, 55.0, 0,   0.0,  0.0, 1800.0] },
  { folder: '08_Tube', name: '04_Broadcast_6A_Slam',  char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 1.5, in2: 1.5, out1: 0.5, out2: 0.5, thr1: -21.0, thr2: -21.0, rat1: 4.5, rat2: 4.5, att1: 18.0, att2: 18.0, rel1: 240.0, rel2: 240.0, mix: 100.0, link_amt: 100.0, hpf:  85.0, tilt: 0.0, foc: 0.0, knee: 10.0, range: 14.0, drive: 52.0, la: 0.2, tube: [1, 0, -2.0, -42.0, 62.0, 54.0, 1,  35.0, -1.8,  340.0] },
  { folder: '08_Tube', name: '05_MEQ_Vocal_Presence', char: 4, link: 0, mslr: 0, sc: 0, auto: 0, clip: 0, os: 2, in1: 0.5, in2: 0.5, out1: 1.2, out2: 1.2, thr1: -20.0, thr2: -20.0, rat1: 3.0, rat2: 3.0, att1: 22.0, att2: 22.0, rel1: 260.0, rel2: 260.0, mix: 100.0, link_amt: 100.0, hpf:  95.0, tilt: 0.0, foc: 0.0, knee: 12.0, range: 12.0, drive: 38.0, la: 0.3, tube: [1, 0,  1.5, -65.0, 35.0, 40.0, 0, -45.0,  2.8, 2400.0] },
].freeze

TUBE_ORDER = %w[tubeMode tubeVoice tubeHeadroom tubeBalance tubeInputIron tubeOutputIron tubeNfb tubeTran tubeTone tubeFreq].freeze

def to_attrs(p)
  attrs = {
    'input1' => p[:in1],
    'input2' => p[:in2],
    'output1' => p[:out1],
    'output2' => p[:out2],
    'threshold1' => p[:thr1],
    'threshold2' => p[:thr2],
    'ratio1' => p[:rat1],
    'ratio2' => p[:rat2],
    'attack1' => p[:att1],
    'attack2' => p[:att2],
    'release1' => p[:rel1],
    'release2' => p[:rel2],
    'mix' => p[:mix],
    'character' => p[:char],
    'linkAmount' => p[:link_amt],
    'sidechainHpf' => p[:hpf],
    'sidechainTilt' => p[:tilt],
    'sidechainFocus' => p[:foc],
    'knee' => p[:knee],
    'range' => p[:range],
    'drive' => p[:drive],
    'lookahead' => p[:la],
    'link' => p[:link],
    'mslr' => p[:mslr],
    'power' => 0,
    'autoGain' => p[:auto],
    'ab' => 0,
    'sidechain' => p[:sc],
    'sidechainListen' => 0,
    'oversampling' => p[:os],
    'delta' => 0,
    'softClip' => p[:clip],
    'meterMode' => 0,
    'meterL' => 0.0,
    'meterR' => 0.0
  }
  if p[:tube]
    attrs.merge!('sidechainLpf' => 20000.0, 'sidechainFocusFreq' => 2500.0, 'autoRelease' => 1)
    attrs.merge!(TUBE_ORDER.zip(p[:tube]).to_h)
  end
  attrs
end

def preset_xml(attrs)
  xml = String.new
  xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
  xml << "<ncomp_params>\n"
  (PARAM_ORDER | attrs.keys).each do |key|
    value = attrs.fetch(key)
    formatted = value.is_a?(Integer) ? value.to_s : format('%.4f', value)
    xml << "  <PARAM id=\"#{key}\" value=\"#{formatted}\"/>\n"
  end
  xml << "</ncomp_params>\n"
  xml
end

def write_library(root)
  FileUtils.mkdir_p(root)
  %w[STD VCA FET OPTO MU TUBE 01_Mastering 02_Mix_Bus 03_Drums 04_Vocals 05_Bass 06_Instruments 07_Sidechain_Creative 08_Tube].each do |dir|
    FileUtils.rm_rf(File.join(root, dir))
  end

  CURATED_PRESETS.each do |preset|
    dir = File.join(root, preset[:folder])
    FileUtils.mkdir_p(dir)
    file_path = File.join(dir, "#{preset[:name]}.ncompreset")
    File.write(file_path, preset_xml(to_attrs(preset)))
  end
end

write_library(REPO_ROOT)
write_library(USER_ROOT) if ARGV.include?('--install-user')

puts "Generated #{CURATED_PRESETS.size} curated presets into #{REPO_ROOT}"

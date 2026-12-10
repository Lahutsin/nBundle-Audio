#!/usr/bin/env ruby
# Generates archival .nstrippreset XML files under Presets/ and embeds them in JUCE/Source/PresetLibrary.h

require 'fileutils'

ROOT = File.expand_path('..', __dir__)
PRESET_DIR = File.join(ROOT, 'Presets')
HEADER_PATH = File.join(ROOT, 'JUCE', 'Source', 'PresetLibrary.h')

DEFAULTS = {
  'stripIn' => 1.0,
  'oversampling' => 1.0,
  'msMode' => 0.0,
  'stereoWidth' => 100.0,
  'eqPreDyn' => 0.0,
  'filtToSc' => 0.0,
  'eqToSc' => 0.0,
  'extSc' => 0.0,
  'analogMode' => 0.0,
  'delta' => 0.0,
  'softClip' => 0.0,
  'autoGain' => 0.0,
  'globalMix' => 100.0,
  'outputGain' => 0.0,
  'outDrive' => 12.0,

  'preIn' => 1.0,
  'preMicLine' => 0.0,
  'preModel' => 0.0,
  'preGain' => 12.0,
  'preDrive' => 25.0,
  'preHarmMorph' => 0.0,
  'preImpedance' => 1.0,
  'preAutoTrim' => 1.0,
  'prePad' => 0.0,
  'prePhase' => 0.0,

  'hpfEnable' => 0.0,
  'hpfFreq' => 30.0,
  'hpfSlope' => 2.0,
  'lpfEnable' => 0.0,
  'lpfFreq' => 20000.0,
  'lpfSlope' => 1.0,

  'compIn' => 0.0,
  'compMode' => 0.0,
  'compDetRms' => 0.0,
  'compScTilt' => 0.0,
  'compThresh' => -14.0,
  'compRatio' => 4.0,
  'compAttack' => 10.0,
  'compFastAtk' => 0.0,
  'compRelease' => 200.0,
  'compAutoRel' => 0.0,
  'compKnee' => 3.0,
  'compMakeup' => 0.0,
  'compMix' => 100.0,
  'compScHpf' => 20.0,

  'gateIn' => 0.0,
  'gateExpMode' => 1.0,
  'gateInvert' => 0.0,
  'gateThresh' => -42.0,
  'gateRange' => 20.0,
  'gateAttack' => 0.5,
  'gateHold' => 40.0,
  'gateRelease' => 250.0,

  'eqIn' => 1.0,
  'eqVoicing' => 0.0,
  'eqScale' => 100.0,
  'eqAir' => 0.0,
  'lfEnable' => 1.0,
  'lfBell' => 0.0,
  'lfGain' => 0.0,
  'lfFreq' => 80.0,
  'lmfEnable' => 1.0,
  'lmfGain' => 0.0,
  'lmfFreq' => 500.0,
  'lmfQ' => 1.0,
  'hmfEnable' => 1.0,
  'hmfGain' => 0.0,
  'hmfFreq' => 2500.0,
  'hmfQ' => 1.0,
  'hfEnable' => 1.0,
  'hfBell' => 0.0,
  'hfGain' => 0.0,
  'hfFreq' => 8000.0
}.freeze

PRESETS = [
  # 01 Preamp Color (10)
  ['01 Preamp Color', 'Vintage 76 Console Default', { 'preGain' => 14.0, 'preDrive' => 28.0, 'analogMode' => 1.0, 'outDrive' => 14.0 }],
  ['01 Preamp Color', 'Nickel Xfmr Warm Sheen', { 'preGain' => 22.0, 'preDrive' => 42.0, 'preImpedance' => 1.0, 'analogMode' => 1.0, 'oversampling' => 2.0 }],
  ['01 Preamp Color', 'Driven Console Grit', { 'preGain' => 38.0, 'preDrive' => 68.0, 'preImpedance' => 0.0, 'outDrive' => 28.0, 'oversampling' => 2.0, 'softClip' => 1.0 }],
  ['01 Preamp Color', 'Cranked 70s Rock Crunch', { 'preGain' => 52.0, 'preDrive' => 88.0, 'preImpedance' => 0.0, 'outDrive' => 42.0, 'oversampling' => 2.0, 'softClip' => 1.0 }],
  ['01 Preamp Color', 'Balanced Line Amp Glue', { 'preMicLine' => 1.0, 'preGain' => 10.0, 'preDrive' => 22.0, 'outDrive' => 18.0, 'analogMode' => 1.0 }],
  ['01 Preamp Color', 'Wideband 90s Pure Even H2', { 'preModel' => 1.0, 'preGain' => 24.0, 'preDrive' => 48.0, 'preHarmMorph' => -85.0, 'eqVoicing' => 1.0, 'eqAir' => 2.0, 'oversampling' => 2.0 }],
  ['01 Preamp Color', 'Wideband 90s Gritty Odd H3', { 'preModel' => 1.0, 'preGain' => 32.0, 'preDrive' => 65.0, 'preHarmMorph' => 90.0, 'eqVoicing' => 1.0, 'oversampling' => 2.0 }],
  ['01 Preamp Color', 'Class-A Iron Core Warmth', { 'preModel' => 2.0, 'preGain' => 26.0, 'preDrive' => 52.0, 'preHarmMorph' => -35.0, 'eqVoicing' => 2.0, 'eqAir' => 1.8, 'oversampling' => 2.0 }],
  ['01 Preamp Color', 'American Discrete Op-Amp Punch', { 'preModel' => 3.0, 'preGain' => 24.0, 'preDrive' => 46.0, 'preHarmMorph' => 25.0, 'eqVoicing' => 3.0, 'oversampling' => 2.0 }],
  ['01 Preamp Color', 'High-Z Airy Open Pre', { 'preModel' => 0.0, 'preGain' => 18.0, 'preDrive' => 32.0, 'preImpedance' => 3.0, 'hfGain' => 1.2, 'hfFreq' => 12000.0, 'eqAir' => 2.4 }],

  # 02 Vocals (10)
  ['02 Vocals', 'Lead Vocal Console Strip', { 'preGain' => 20.0, 'preDrive' => 35.0, 'hpfEnable' => 1.0, 'hpfFreq' => 85.0, 'compIn' => 1.0, 'compThresh' => -16.0, 'compRatio' => 4.0, 'compAttack' => 6.0, 'compAutoRel' => 1.0, 'compMakeup' => 3.0, 'lmfGain' => -2.0, 'lmfFreq' => 320.0, 'lmfQ' => 1.3, 'hmfGain' => 2.2, 'hmfFreq' => 3200.0, 'hmfQ' => 1.1, 'hfGain' => 2.5, 'hfFreq' => 10500.0, 'eqAir' => 1.5 }],
  ['02 Vocals', 'Modern Pop Sheen Vocal', { 'preModel' => 1.0, 'preGain' => 18.0, 'preDrive' => 28.0, 'preHarmMorph' => -55.0, 'hpfEnable' => 1.0, 'hpfFreq' => 95.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compThresh' => -17.0, 'compRatio' => 3.5, 'compAttack' => 5.0, 'compAutoRel' => 1.0, 'compMakeup' => 3.0, 'eqVoicing' => 1.0, 'lmfGain' => -2.2, 'lmfFreq' => 280.0, 'hmfGain' => 2.0, 'hmfFreq' => 3500.0, 'hfGain' => 2.8, 'hfFreq' => 11000.0, 'eqAir' => 3.0 }],
  ['02 Vocals', 'Class-A Silky Ballad Vocal', { 'preModel' => 2.0, 'preGain' => 22.0, 'preDrive' => 38.0, 'preHarmMorph' => -40.0, 'hpfEnable' => 1.0, 'hpfFreq' => 75.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -18.0, 'compRatio' => 3.0, 'compAttack' => 12.0, 'compRelease' => 280.0, 'compMakeup' => 2.5, 'eqVoicing' => 2.0, 'lfGain' => 1.2, 'lfFreq' => 120.0, 'hfGain' => 2.5, 'hfFreq' => 12000.0, 'eqAir' => 2.5 }],
  ['02 Vocals', 'Rap & Hip-Hop Front Vocal', { 'preModel' => 3.0, 'preGain' => 26.0, 'preDrive' => 42.0, 'hpfEnable' => 1.0, 'hpfFreq' => 90.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -19.0, 'compRatio' => 5.0, 'compAttack' => 3.0, 'compRelease' => 90.0, 'compMakeup' => 4.5, 'eqVoicing' => 3.0, 'lmfGain' => -2.8, 'lmfFreq' => 340.0, 'hmfGain' => 3.0, 'hmfFreq' => 2800.0, 'hfGain' => 2.2, 'hfFreq' => 10000.0, 'softClip' => 1.0 }],
  ['02 Vocals', 'Aggressive Rock Vocal', { 'preGain' => 36.0, 'preDrive' => 62.0, 'preHarmMorph' => 35.0, 'hpfEnable' => 1.0, 'hpfFreq' => 110.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -20.0, 'compRatio' => 6.0, 'compFastAtk' => 1.0, 'compRelease' => 120.0, 'compMakeup' => 5.5, 'compMix' => 80.0, 'lmfGain' => -2.5, 'lmfFreq' => 280.0, 'hmfGain' => 3.5, 'hmfFreq' => 2600.0, 'softClip' => 1.0 }],
  ['02 Vocals', 'Female Airy Presence', { 'preModel' => 1.0, 'preGain' => 16.0, 'preDrive' => 24.0, 'preImpedance' => 3.0, 'hpfEnable' => 1.0, 'hpfFreq' => 115.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -16.0, 'compRatio' => 3.0, 'compAttack' => 10.0, 'compAutoRel' => 1.0, 'compMakeup' => 2.5, 'lmfGain' => -1.8, 'lmfFreq' => 420.0, 'hfGain' => 3.0, 'hfFreq' => 12500.0, 'eqAir' => 3.2 }],
  ['02 Vocals', 'Backing Vocal Wide Stack', { 'preMicLine' => 1.0, 'preGain' => 14.0, 'preDrive' => 22.0, 'hpfEnable' => 1.0, 'hpfFreq' => 140.0, 'lpfEnable' => 1.0, 'lpfFreq' => 12000.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compThresh' => -18.0, 'compRatio' => 4.0, 'compAttack' => 6.0, 'compAutoRel' => 1.0, 'compMakeup' => 3.5, 'hmfGain' => -1.5, 'hmfFreq' => 2400.0, 'stereoWidth' => 128.0 }],
  ['02 Vocals', 'Broadcast & Podcast Voice', { 'preGain' => 22.0, 'preDrive' => 30.0, 'hpfEnable' => 1.0, 'hpfFreq' => 75.0, 'gateIn' => 1.0, 'gateExpMode' => 1.0, 'gateThresh' => -44.0, 'gateRange' => 18.0, 'compIn' => 1.0, 'compThresh' => -18.0, 'compRatio' => 4.5, 'compAttack' => 4.0, 'compRelease' => 180.0, 'compMakeup' => 4.0, 'lfGain' => 1.8, 'lfFreq' => 110.0, 'hmfGain' => 2.0, 'hmfFreq' => 3800.0 }],
  ['02 Vocals', 'Parallel Vocal Crush', { 'preModel' => 2.0, 'preGain' => 30.0, 'preDrive' => 55.0, 'hpfEnable' => 1.0, 'hpfFreq' => 100.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compThresh' => -24.0, 'compRatio' => 8.0, 'compFastAtk' => 1.0, 'compRelease' => 100.0, 'compMakeup' => 7.0, 'compMix' => 42.0 }],
  ['02 Vocals', 'De-Esser Sidechain Sculpt', { 'preGain' => 14.0, 'preDrive' => 20.0, 'eqToSc' => 1.0, 'compIn' => 1.0, 'compThresh' => -20.0, 'compRatio' => 5.0, 'compFastAtk' => 1.0, 'compRelease' => 70.0, 'hmfGain' => 9.0, 'hmfFreq' => 6200.0, 'hmfQ' => 2.2 }],

  # 03 Drums & Percussion (12)
  ['03 Drums & Percussion', 'Kick Punch & Sub Weight', { 'preGain' => 26.0, 'preDrive' => 45.0, 'hpfEnable' => 1.0, 'hpfFreq' => 30.0, 'gateIn' => 1.0, 'gateExpMode' => 0.0, 'gateThresh' => -34.0, 'gateRange' => 24.0, 'gateAttack' => 0.2, 'gateHold' => 60.0, 'gateRelease' => 180.0, 'compIn' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -14.0, 'compRatio' => 4.0, 'compAttack' => 22.0, 'compRelease' => 110.0, 'compMakeup' => 3.0, 'lfGain' => 4.0, 'lfFreq' => 60.0, 'lfBell' => 1.0, 'lmfGain' => -4.5, 'lmfFreq' => 340.0, 'lmfQ' => 1.6, 'hmfGain' => 3.5, 'hmfFreq' => 3500.0, 'hmfQ' => 1.2 }],
  ['03 Drums & Percussion', 'Tight Modern Sub Kick', { 'preModel' => 3.0, 'preGain' => 22.0, 'preDrive' => 38.0, 'hpfEnable' => 1.0, 'hpfFreq' => 26.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 2.0, 'compThresh' => -15.0, 'compRatio' => 4.0, 'compAttack' => 28.0, 'compRelease' => 95.0, 'compMakeup' => 2.5, 'eqVoicing' => 3.0, 'lfGain' => 3.5, 'lfFreq' => 52.0, 'lmfGain' => -5.0, 'lmfFreq' => 290.0, 'lmfQ' => 1.8, 'hmfGain' => 3.0, 'hmfFreq' => 4200.0 }],
  ['03 Drums & Percussion', 'Snare Crack & Snap', { 'preGain' => 30.0, 'preDrive' => 54.0, 'hpfEnable' => 1.0, 'hpfFreq' => 90.0, 'gateIn' => 1.0, 'gateExpMode' => 1.0, 'gateThresh' => -32.0, 'gateRange' => 16.0, 'compIn' => 1.0, 'compThresh' => -16.0, 'compRatio' => 4.5, 'compAttack' => 15.0, 'compRelease' => 120.0, 'compMakeup' => 3.5, 'lfGain' => 2.8, 'lfFreq' => 190.0, 'lfBell' => 1.0, 'lmfGain' => -3.0, 'lmfFreq' => 520.0, 'lmfQ' => 1.8, 'hfGain' => 3.5, 'hfFreq' => 7500.0 }],
  ['03 Drums & Percussion', 'Fat Vintage Class-A Snare', { 'preModel' => 2.0, 'preGain' => 32.0, 'preDrive' => 58.0, 'preHarmMorph' => -30.0, 'hpfEnable' => 1.0, 'hpfFreq' => 80.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compThresh' => -17.0, 'compRatio' => 4.0, 'compAttack' => 18.0, 'compRelease' => 150.0, 'compMakeup' => 3.5, 'eqVoicing' => 2.0, 'lfGain' => 3.5, 'lfFreq' => 170.0, 'lfBell' => 1.0, 'hfGain' => 2.5, 'hfFreq' => 8500.0, 'eqAir' => 2.0 }],
  ['03 Drums & Percussion', 'Crisp Hi-Hat & Cymbal Silk', { 'preModel' => 1.0, 'preGain' => 12.0, 'preDrive' => 18.0, 'hpfEnable' => 1.0, 'hpfFreq' => 260.0, 'hpfSlope' => 2.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compThresh' => -14.0, 'compRatio' => 2.5, 'compAttack' => 6.0, 'compRelease' => 90.0, 'hmfGain' => -2.2, 'hmfFreq' => 4800.0, 'hmfQ' => 1.6, 'eqAir' => 2.8 }],
  ['03 Drums & Percussion', 'Punchy Rack & Floor Toms', { 'preModel' => 3.0, 'preGain' => 24.0, 'preDrive' => 42.0, 'hpfEnable' => 1.0, 'hpfFreq' => 55.0, 'gateIn' => 1.0, 'gateExpMode' => 1.0, 'gateThresh' => -36.0, 'gateRange' => 22.0, 'gateHold' => 80.0, 'gateRelease' => 320.0, 'compIn' => 1.0, 'compThresh' => -15.0, 'compRatio' => 3.5, 'compAttack' => 20.0, 'compRelease' => 160.0, 'eqVoicing' => 3.0, 'lfGain' => 3.0, 'lfFreq' => 95.0, 'lfBell' => 1.0, 'lmfGain' => -4.0, 'lmfFreq' => 420.0, 'hmfGain' => 3.2, 'hmfFreq' => 3800.0 }],
  ['03 Drums & Percussion', 'Overhead Silk & Control', { 'preGain' => 14.0, 'preDrive' => 22.0, 'preImpedance' => 3.0, 'hpfEnable' => 1.0, 'hpfFreq' => 160.0, 'hpfSlope' => 1.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -15.0, 'compRatio' => 2.5, 'compAttack' => 14.0, 'compRelease' => 240.0, 'lmfGain' => -2.0, 'lmfFreq' => 420.0, 'hfGain' => 2.2, 'hfFreq' => 11500.0, 'eqAir' => 2.2 }],
  ['03 Drums & Percussion', 'Drum Room Smash', { 'preGain' => 42.0, 'preDrive' => 75.0, 'hpfEnable' => 1.0, 'hpfFreq' => 45.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -24.0, 'compRatio' => 10.0, 'compFastAtk' => 1.0, 'compRelease' => 160.0, 'compMakeup' => 8.0, 'compMix' => 75.0, 'softClip' => 1.0, 'oversampling' => 2.0 }],
  ['03 Drums & Percussion', 'Parallel Drum Bus Glue', { 'preMicLine' => 1.0, 'preGain' => 18.0, 'preDrive' => 36.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 2.0, 'compThresh' => -18.0, 'compRatio' => 4.0, 'compAttack' => 18.0, 'compAutoRel' => 1.0, 'compMakeup' => 4.0, 'compMix' => 45.0, 'compScHpf' => 90.0, 'lfGain' => 1.8, 'lfFreq' => 65.0, 'hfGain' => 1.5, 'hfFreq' => 10000.0 }],
  ['03 Drums & Percussion', 'Diode-Bridge Class-A Drum Smash', { 'preModel' => 2.0, 'preGain' => 28.0, 'preDrive' => 52.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compScTilt' => 1.0, 'compThresh' => -20.0, 'compRatio' => 6.0, 'compAttack' => 8.0, 'compAutoRel' => 1.0, 'compMakeup' => 5.0, 'compMix' => 65.0, 'eqVoicing' => 2.0, 'lfGain' => 2.2, 'lfFreq' => 70.0, 'eqAir' => 2.0, 'oversampling' => 2.0 }],
  ['03 Drums & Percussion', 'American Punchy Drum Bus', { 'preModel' => 3.0, 'preGain' => 22.0, 'preDrive' => 44.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 2.0, 'compThresh' => -16.0, 'compRatio' => 4.0, 'compAttack' => 15.0, 'compRelease' => 140.0, 'compMakeup' => 3.5, 'eqVoicing' => 3.0, 'lfGain' => 2.5, 'lfFreq' => 65.0, 'hmfGain' => 2.0, 'hmfFreq' => 3200.0, 'oversampling' => 2.0 }],
  ['03 Drums & Percussion', 'Percussion & Shaker Snap', { 'preModel' => 3.0, 'preGain' => 16.0, 'preDrive' => 25.0, 'hpfEnable' => 1.0, 'hpfFreq' => 180.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -15.0, 'compRatio' => 3.5, 'compAttack' => 12.0, 'compRelease' => 85.0, 'hmfGain' => 2.2, 'hmfFreq' => 4500.0, 'eqAir' => 1.8 }],

  # 04 Bass (8)
  ['04 Bass', 'DI Bass Transformer Growl', { 'preModel' => 0.0, 'preGain' => 34.0, 'preDrive' => 62.0, 'preImpedance' => 0.0, 'hpfEnable' => 1.0, 'hpfFreq' => 34.0, 'compIn' => 1.0, 'compThresh' => -16.0, 'compRatio' => 5.0, 'compAttack' => 12.0, 'compRelease' => 140.0, 'compMakeup' => 3.5, 'lfGain' => 3.0, 'lfFreq' => 75.0, 'lmfGain' => -2.2, 'lmfFreq' => 360.0, 'hmfGain' => 2.8, 'hmfFreq' => 1400.0, 'oversampling' => 2.0 }],
  ['04 Bass', 'Sub Bass Class-A Foundation', { 'preModel' => 2.0, 'preGain' => 24.0, 'preDrive' => 50.0, 'preHarmMorph' => -45.0, 'hpfEnable' => 1.0, 'hpfFreq' => 28.0, 'lpfEnable' => 1.0, 'lpfFreq' => 4500.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compThresh' => -15.0, 'compRatio' => 4.0, 'compAttack' => 16.0, 'compRelease' => 180.0, 'eqVoicing' => 2.0, 'lfGain' => 3.5, 'lfFreq' => 55.0 }],
  ['04 Bass', 'Tight Funk Slap Bass', { 'preModel' => 3.0, 'preGain' => 22.0, 'preDrive' => 38.0, 'compIn' => 1.0, 'compThresh' => -18.0, 'compRatio' => 6.0, 'compAttack' => 8.0, 'compRelease' => 95.0, 'compMakeup' => 4.0, 'eqVoicing' => 3.0, 'lfGain' => 2.2, 'lfFreq' => 85.0, 'lmfGain' => -3.5, 'lmfFreq' => 450.0, 'hmfGain' => 3.2, 'hmfFreq' => 2800.0 }],
  ['04 Bass', 'Picked Rock Bass Grit', { 'preModel' => 0.0, 'preGain' => 38.0, 'preDrive' => 70.0, 'preHarmMorph' => 45.0, 'hpfEnable' => 1.0, 'hpfFreq' => 40.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -18.0, 'compRatio' => 5.0, 'compAttack' => 10.0, 'compRelease' => 120.0, 'compMakeup' => 4.0, 'lfGain' => 2.0, 'lfFreq' => 70.0, 'hmfGain' => 3.5, 'hmfFreq' => 1800.0, 'softClip' => 1.0, 'oversampling' => 2.0 }],
  ['04 Bass', 'Warm Fingered Motown Bass', { 'preModel' => 2.0, 'preGain' => 22.0, 'preDrive' => 42.0, 'preHarmMorph' => -60.0, 'lpfEnable' => 1.0, 'lpfFreq' => 3800.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -16.0, 'compRatio' => 3.5, 'compAttack' => 18.0, 'compRelease' => 220.0, 'eqVoicing' => 2.0, 'lfGain' => 3.0, 'lfFreq' => 90.0, 'lmfGain' => 1.8, 'lmfFreq' => 240.0 }],
  ['04 Bass', '808 Sub Harmonic Saturation', { 'preModel' => 1.0, 'preGain' => 30.0, 'preDrive' => 64.0, 'preHarmMorph' => -35.0, 'hpfEnable' => 1.0, 'hpfFreq' => 28.0, 'lpfEnable' => 1.0, 'lpfFreq' => 2800.0, 'lfGain' => 2.8, 'lfFreq' => 50.0, 'softClip' => 1.0, 'oversampling' => 2.0 }],
  ['04 Bass', 'Synth Bass Wide Punch', { 'preModel' => 3.0, 'preGain' => 20.0, 'preDrive' => 40.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -15.0, 'compRatio' => 4.0, 'compAttack' => 12.0, 'compRelease' => 110.0, 'lfGain' => 2.5, 'lfFreq' => 65.0, 'hmfGain' => 2.0, 'hmfFreq' => 1600.0 }],
  ['04 Bass', 'Synth Bass Sidechain Duck', { 'preGain' => 18.0, 'preDrive' => 32.0, 'extSc' => 1.0, 'gateIn' => 1.0, 'gateExpMode' => 0.0, 'gateInvert' => 1.0, 'gateThresh' => -24.0, 'gateRange' => 12.0, 'gateAttack' => 0.5, 'gateHold' => 20.0, 'gateRelease' => 140.0 }],

  # 05 Guitars (8)
  ['05 Guitars', 'Electric Guitar Console Bite', { 'preGain' => 28.0, 'preDrive' => 48.0, 'hpfEnable' => 1.0, 'hpfFreq' => 95.0, 'lpfEnable' => 1.0, 'lpfFreq' => 9500.0, 'compIn' => 1.0, 'compThresh' => -14.0, 'compRatio' => 3.5, 'compAttack' => 15.0, 'compRelease' => 160.0, 'lmfGain' => -2.0, 'lmfFreq' => 320.0, 'hmfGain' => 2.6, 'hmfFreq' => 2400.0, 'hmfQ' => 1.2 }],
  ['05 Guitars', 'Clean Single-Coil Sparkle', { 'preModel' => 1.0, 'preGain' => 16.0, 'preDrive' => 24.0, 'preHarmMorph' => -50.0, 'hpfEnable' => 1.0, 'hpfFreq' => 85.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -15.0, 'compRatio' => 3.0, 'compAttack' => 16.0, 'compRelease' => 200.0, 'hfGain' => 2.5, 'hfFreq' => 9500.0, 'eqAir' => 2.4 }],
  ['05 Guitars', 'Heavy Rhythm Wall Tight', { 'preModel' => 3.0, 'preGain' => 24.0, 'preDrive' => 44.0, 'hpfEnable' => 1.0, 'hpfFreq' => 105.0, 'lpfEnable' => 1.0, 'lpfFreq' => 8500.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -14.0, 'compRatio' => 3.0, 'compAttack' => 18.0, 'compRelease' => 120.0, 'eqVoicing' => 3.0, 'lmfGain' => -3.2, 'lmfFreq' => 260.0, 'hmfGain' => 2.5, 'hmfFreq' => 2200.0 }],
  ['05 Guitars', 'Lead Guitar Solo Cut', { 'preModel' => 2.0, 'preGain' => 28.0, 'preDrive' => 52.0, 'hpfEnable' => 1.0, 'hpfFreq' => 110.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compThresh' => -16.0, 'compRatio' => 4.0, 'compAttack' => 10.0, 'compAutoRel' => 1.0, 'compMakeup' => 3.0, 'eqVoicing' => 2.0, 'hmfGain' => 3.2, 'hmfFreq' => 1900.0, 'hfGain' => 1.8, 'hfFreq' => 6500.0 }],
  ['05 Guitars', 'Acoustic Fingerpick Shimmer', { 'preGain' => 16.0, 'preDrive' => 22.0, 'preImpedance' => 3.0, 'hpfEnable' => 1.0, 'hpfFreq' => 85.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -16.0, 'compRatio' => 2.8, 'compAttack' => 18.0, 'compRelease' => 260.0, 'lmfGain' => -2.4, 'lmfFreq' => 260.0, 'hfGain' => 2.8, 'hfFreq' => 11000.0, 'eqAir' => 2.6 }],
  ['05 Guitars', 'Acoustic Strummer Pop Pocket', { 'preModel' => 3.0, 'preGain' => 18.0, 'preDrive' => 28.0, 'hpfEnable' => 1.0, 'hpfFreq' => 120.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -17.0, 'compRatio' => 4.0, 'compAttack' => 8.0, 'compRelease' => 120.0, 'compMakeup' => 2.5, 'eqVoicing' => 3.0, 'lmfGain' => -3.0, 'lmfFreq' => 310.0, 'hfGain' => 3.2, 'hfFreq' => 10000.0 }],
  ['05 Guitars', 'Jazz Hollowbody Class-A Warmth', { 'preModel' => 2.0, 'preGain' => 18.0, 'preDrive' => 34.0, 'preHarmMorph' => -65.0, 'hpfEnable' => 1.0, 'hpfFreq' => 70.0, 'lpfEnable' => 1.0, 'lpfFreq' => 9000.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -15.0, 'compRatio' => 2.5, 'compAttack' => 22.0, 'compRelease' => 280.0, 'eqVoicing' => 2.0, 'lfGain' => 1.5, 'lfFreq' => 140.0 }],
  ['05 Guitars', 'Double-Track Guitar Bus Glue', { 'preMicLine' => 1.0, 'preGain' => 16.0, 'preDrive' => 28.0, 'analogMode' => 1.0, 'hpfEnable' => 1.0, 'hpfFreq' => 95.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compThresh' => -14.0, 'compRatio' => 2.5, 'compAttack' => 18.0, 'compAutoRel' => 1.0, 'stereoWidth' => 116.0 }],

  # 06 Keys & Synths (8)
  ['06 Keys & Synths', 'Concert Grand Piano Air', { 'preModel' => 1.0, 'preGain' => 12.0, 'preDrive' => 18.0, 'preHarmMorph' => -40.0, 'hpfEnable' => 1.0, 'hpfFreq' => 42.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -15.0, 'compRatio' => 2.2, 'compAttack' => 24.0, 'compRelease' => 320.0, 'eqVoicing' => 1.0, 'lmfGain' => -1.5, 'lmfFreq' => 320.0, 'hfGain' => 1.8, 'hfFreq' => 10500.0, 'eqAir' => 2.4 }],
  ['06 Keys & Synths', 'Pop Upright Piano Punch', { 'preModel' => 3.0, 'preGain' => 20.0, 'preDrive' => 34.0, 'hpfEnable' => 1.0, 'hpfFreq' => 75.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -16.0, 'compRatio' => 4.0, 'compAttack' => 14.0, 'compRelease' => 140.0, 'compMakeup' => 2.5, 'eqVoicing' => 3.0, 'lmfGain' => -2.2, 'lmfFreq' => 360.0, 'hmfGain' => 2.4, 'hmfFreq' => 2800.0 }],
  ['06 Keys & Synths', 'Warm Rhodes & Electric Piano', { 'preModel' => 2.0, 'preGain' => 20.0, 'preDrive' => 36.0, 'preHarmMorph' => -50.0, 'hpfEnable' => 1.0, 'hpfFreq' => 55.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -16.0, 'compRatio' => 2.5, 'compAttack' => 20.0, 'compRelease' => 300.0, 'eqVoicing' => 2.0, 'lfGain' => 1.6, 'lfFreq' => 110.0, 'hmfGain' => 1.5, 'hmfFreq' => 1800.0, 'stereoWidth' => 118.0 }],
  ['06 Keys & Synths', 'Vintage Organ Console Grit', { 'preModel' => 0.0, 'preGain' => 34.0, 'preDrive' => 62.0, 'preHarmMorph' => 30.0, 'hpfEnable' => 1.0, 'hpfFreq' => 65.0, 'lpfEnable' => 1.0, 'lpfFreq' => 10000.0, 'hmfGain' => 2.2, 'hmfFreq' => 2200.0, 'oversampling' => 2.0 }],
  ['06 Keys & Synths', 'Analog Synth Lead Presence', { 'preModel' => 0.0, 'preGain' => 24.0, 'preDrive' => 44.0, 'hpfEnable' => 1.0, 'hpfFreq' => 90.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compThresh' => -15.0, 'compRatio' => 3.5, 'compAttack' => 10.0, 'compRelease' => 120.0, 'hmfGain' => 2.5, 'hmfFreq' => 3000.0, 'eqAir' => 2.0 }],
  ['06 Keys & Synths', 'Wide Synth Pad Polish', { 'preMicLine' => 1.0, 'preGain' => 14.0, 'preDrive' => 25.0, 'msMode' => 1.0, 'stereoWidth' => 132.0, 'hpfEnable' => 1.0, 'hpfFreq' => 70.0, 'hfGain' => 2.0, 'hfFreq' => 9500.0, 'eqAir' => 2.8 }],
  ['06 Keys & Synths', 'Synth Pluck Transient Snap', { 'preModel' => 3.0, 'preGain' => 18.0, 'preDrive' => 30.0, 'hpfEnable' => 1.0, 'hpfFreq' => 110.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compThresh' => -14.0, 'compRatio' => 3.5, 'compAttack' => 24.0, 'compRelease' => 95.0, 'hmfGain' => 2.0, 'hmfFreq' => 3400.0 }],
  ['06 Keys & Synths', 'Lush Class-A Strings', { 'preModel' => 2.0, 'preGain' => 16.0, 'preDrive' => 28.0, 'preHarmMorph' => -60.0, 'hpfEnable' => 1.0, 'hpfFreq' => 60.0, 'eqVoicing' => 2.0, 'lmfGain' => -1.2, 'lmfFreq' => 400.0, 'hfGain' => 2.0, 'hfFreq' => 11000.0, 'eqAir' => 3.0, 'stereoWidth' => 120.0 }],

  # 07 Mix Bus (8)
  ['07 Mix Bus', 'Classic Console Mix Bus Glue', { 'preMicLine' => 1.0, 'preGain' => 12.0, 'preDrive' => 20.0, 'analogMode' => 1.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -12.0, 'compRatio' => 2.0, 'compAttack' => 30.0, 'compAutoRel' => 1.0, 'compMakeup' => 1.5, 'compScHpf' => 85.0, 'lfGain' => 0.8, 'lfFreq' => 60.0, 'hfGain' => 1.0, 'hfFreq' => 12000.0, 'outDrive' => 16.0, 'oversampling' => 2.0 }],
  ['07 Mix Bus', 'Punchy 70s Console Bus', { 'preModel' => 0.0, 'preGain' => 18.0, 'preDrive' => 34.0, 'analogMode' => 1.0, 'compIn' => 1.0, 'compMode' => 0.0, 'compScTilt' => 1.0, 'compThresh' => -14.0, 'compRatio' => 3.0, 'compAttack' => 18.0, 'compAutoRel' => 1.0, 'compMakeup' => 2.0, 'compMix' => 70.0, 'compScHpf' => 95.0, 'lfGain' => 1.2, 'lfFreq' => 70.0, 'hmfGain' => 0.8, 'hmfFreq' => 2800.0, 'hfGain' => 1.4, 'hfFreq' => 11000.0, 'softClip' => 1.0, 'oversampling' => 2.0 }],
  ['07 Mix Bus', 'Wideband 90s Modern Bus', { 'preModel' => 1.0, 'preMicLine' => 1.0, 'preGain' => 10.0, 'preDrive' => 18.0, 'preHarmMorph' => -35.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compDetRms' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -12.0, 'compRatio' => 2.0, 'compAttack' => 28.0, 'compAutoRel' => 1.0, 'eqVoicing' => 1.0, 'eqAir' => 1.8, 'autoGain' => 1.0, 'oversampling' => 2.0 }],
  ['07 Mix Bus', 'Class-A Diode Warm Bus', { 'preModel' => 2.0, 'preMicLine' => 1.0, 'preGain' => 14.0, 'preDrive' => 26.0, 'analogMode' => 1.0, 'compIn' => 1.0, 'compMode' => 2.0, 'compScTilt' => 1.0, 'compThresh' => -14.0, 'compRatio' => 2.2, 'compAttack' => 22.0, 'compAutoRel' => 1.0, 'eqVoicing' => 2.0, 'lfGain' => 1.0, 'lfFreq' => 65.0, 'eqAir' => 1.6, 'autoGain' => 1.0, 'oversampling' => 2.0 }],
  ['07 Mix Bus', 'American Punchy Mix Bus', { 'preModel' => 3.0, 'preMicLine' => 1.0, 'preGain' => 14.0, 'preDrive' => 24.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 2.0, 'compThresh' => -13.0, 'compRatio' => 2.5, 'compAttack' => 20.0, 'compRelease' => 160.0, 'eqVoicing' => 3.0, 'lfGain' => 1.0, 'lfFreq' => 60.0, 'hfGain' => 1.0, 'hfFreq' => 10000.0, 'autoGain' => 1.0, 'oversampling' => 2.0 }],
  ['07 Mix Bus', 'Vocal Bus Cohesion', { 'preMicLine' => 1.0, 'preGain' => 14.0, 'preDrive' => 22.0, 'hpfEnable' => 1.0, 'hpfFreq' => 80.0, 'compIn' => 1.0, 'compMode' => 3.0, 'compThresh' => -16.0, 'compRatio' => 2.5, 'compAttack' => 12.0, 'compAutoRel' => 1.0, 'compMakeup' => 2.0, 'hfGain' => 1.5, 'hfFreq' => 10500.0, 'eqAir' => 1.5 }],
  ['07 Mix Bus', 'Instrument Bus Glue', { 'preMicLine' => 1.0, 'preGain' => 12.0, 'preDrive' => 20.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -14.0, 'compRatio' => 2.5, 'compAttack' => 22.0, 'compAutoRel' => 1.0, 'hmfGain' => -0.8, 'hmfFreq' => 2600.0, 'autoGain' => 1.0 }],
  ['07 Mix Bus', 'Wide Analog Stereo Bus', { 'preMicLine' => 1.0, 'preGain' => 14.0, 'preDrive' => 24.0, 'analogMode' => 1.0, 'stereoWidth' => 115.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compThresh' => -13.0, 'compRatio' => 2.0, 'compAttack' => 25.0, 'compAutoRel' => 1.0, 'compScHpf' => 100.0, 'outDrive' => 18.0 }],

  # 08 Mastering & Utility (6)
  ['08 Mastering & Utility', 'Mastering Clean Channel', { 'preModel' => 4.0, 'preGain' => 0.0, 'preDrive' => 0.0, 'outDrive' => 0.0, 'eqVoicing' => 4.0, 'oversampling' => 2.0, 'lfGain' => 0.6, 'lfFreq' => 55.0, 'hfGain' => 0.8, 'hfFreq' => 13000.0, 'eqAir' => 1.0, 'autoGain' => 1.0 }],
  ['08 Mastering & Utility', 'Mastering Wideband 90s Air', { 'preModel' => 1.0, 'preMicLine' => 1.0, 'preGain' => 8.0, 'preDrive' => 14.0, 'preHarmMorph' => -40.0, 'eqVoicing' => 1.0, 'eqAir' => 2.2, 'compIn' => 1.0, 'compMode' => 1.0, 'compDetRms' => 1.0, 'compScTilt' => 1.0, 'compThresh' => -12.0, 'compRatio' => 1.6, 'compAttack' => 30.0, 'compAutoRel' => 1.0, 'autoGain' => 1.0, 'oversampling' => 3.0 }],
  ['08 Mastering & Utility', 'Mastering Class-A Diode Glue', { 'preModel' => 2.0, 'preMicLine' => 1.0, 'preGain' => 12.0, 'preDrive' => 22.0, 'eqVoicing' => 2.0, 'eqAir' => 1.5, 'compIn' => 1.0, 'compMode' => 2.0, 'compScTilt' => 1.0, 'compThresh' => -14.0, 'compRatio' => 2.0, 'compAttack' => 22.0, 'compAutoRel' => 1.0, 'autoGain' => 1.0, 'softClip' => 1.0, 'oversampling' => 3.0 }],
  ['08 Mastering & Utility', 'Mastering Nickel Sheen', { 'preModel' => 0.0, 'preMicLine' => 1.0, 'preGain' => 10.0, 'preDrive' => 16.0, 'outDrive' => 10.0, 'lfGain' => 0.5, 'lfFreq' => 50.0, 'hfGain' => 0.7, 'hfFreq' => 14000.0, 'eqAir' => 1.2, 'autoGain' => 1.0, 'softClip' => 1.0, 'oversampling' => 3.0 }],
  ['08 Mastering & Utility', 'EQ Pre-Dynamics Surgical', { 'preModel' => 4.0, 'preGain' => 0.0, 'preDrive' => 0.0, 'outDrive' => 0.0, 'eqPreDyn' => 1.0, 'eqVoicing' => 3.0, 'hpfEnable' => 1.0, 'hpfFreq' => 35.0, 'compIn' => 1.0, 'compMode' => 1.0, 'compThresh' => -14.0, 'compRatio' => 2.5, 'compAttack' => 15.0, 'compAutoRel' => 1.0 }],
  ['08 Mastering & Utility', 'Init Flat Zero-Color', { 'preModel' => 4.0, 'preIn' => 0.0, 'preGain' => 0.0, 'preDrive' => 0.0, 'outDrive' => 0.0, 'eqVoicing' => 4.0, 'oversampling' => 0.0 }]
].freeze

FileUtils.rm_rf(PRESET_DIR)
FileUtils.mkdir_p(PRESET_DIR)

def build_xml(overrides)
  vals = DEFAULTS.merge(overrides)
  lines = ['<?xml version="1.0" encoding="UTF-8"?>', '<nstrip_params>']
  vals.each do |k, v|
    lines << %(  <PARAM id="#{k}" value="#{v}"/>)
  end
  lines << '</nstrip_params>'
  lines.join("\n")
end

header_entries = []

PRESETS.each_with_index do |(category, name, overrides), idx|
  cat_dir = File.join(PRESET_DIR, category.gsub(/[^A-Za-z0-9]+/, '_'))
  FileUtils.mkdir_p(cat_dir)
  slug = format('%02d_%s.nstrippreset', idx + 1, name.gsub(/[^A-Za-z0-9]+/, '_'))
  xml = build_xml(overrides)
  File.write(File.join(cat_dir, slug), xml + "\n")

  escaped_xml = xml.gsub('\\', '\\\\').gsub('"', '\\"').gsub("\n", "\\n")
  header_entries << %(    { "#{category}", "#{name}", "#{escaped_xml}" })
end

header = <<~CPP
  #pragma once

  #include <array>

  namespace NStrip::presets
  {
  struct FactoryPreset
  {
      const char* category;
      const char* name;
      const char* xml;
  };

  inline constexpr std::array<FactoryPreset, #{PRESETS.size}> kFactoryPresets {{
  #{header_entries.join(",\n")}
  }};
  } // namespace NStrip::presets
CPP

File.write(HEADER_PATH, header)
puts "Generated #{PRESETS.size} presets in #{PRESET_DIR} and wrote #{HEADER_PATH}"

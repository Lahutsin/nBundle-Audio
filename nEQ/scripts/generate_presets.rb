#!/usr/bin/env ruby
# frozen_string_literal: true

require 'fileutils'

PROJECT_ROOT = File.expand_path('..', __dir__)
PRESETS_DIR  = File.join(PROJECT_ROOT, 'Presets')
HEADER_PATH  = File.join(PROJECT_ROOT, 'JUCE', 'Source', 'PresetLibrary.h')

DEFAULTS = {
  eqIn: 1, msMode: 0, linkChannels: 1, eqModel: 0, phaseMode: 0, oversampling: 1,
  drive: 0.0, stereoWidth: 100.0, inputGain: 0.0, outputGain: 0.0,
  autoGain: 0, delta: 0, softClip: 0, soloBand: 0,
  blackMode: 0,
  hpfEnable: 0, hpfFreq: 25.0, hpfSlope: 1,
  lpfEnable: 0, lpfFreq: 22000.0, lpfSlope: 1,
  lfEnable: 1, lfBell: 0, lfFreq: 80.0, lfGain: 0.0, lfDynThresh: -18.0, lfDynRange: 0.0,
  lmfEnable: 1, lmfFreq: 450.0, lmfGain: 0.0, lmfQ: 1.0, lmfDynThresh: -18.0, lmfDynRange: 0.0,
  hmfEnable: 1, hmfFreq: 2400.0, hmfGain: 0.0, hmfQ: 1.0, hmfDynThresh: -18.0, hmfDynRange: 0.0,
  hfEnable: 1, hfBell: 0, hfFreq: 8000.0, hfGain: 0.0, hfDynThresh: -18.0, hfDynRange: 0.0
}.freeze

PATH_KEYS = %i[
  blackMode hpfEnable hpfFreq hpfSlope lpfEnable lpfFreq lpfSlope
  lfEnable lfBell lfFreq lfGain lfDynThresh lfDynRange
  lmfEnable lmfFreq lmfGain lmfQ lmfDynThresh lmfDynRange
  hmfEnable hmfFreq hmfGain hmfQ hmfDynThresh hmfDynRange
  hfEnable hfBell hfFreq hfGain hfDynThresh hfDynRange
].freeze

# Models: 0=CLEAN, 1=BRI-E, 2=BRI-G, 3=USA, 4=CL-A, 5=AIR
# Phase:  0=MIN, 1=NAT, 2=LIN
PRESETS = [
  # 01 Mastering (7)
  { cat: '01 Mastering', name: 'Init Mastering Clean', eqModel: 0, phaseMode: 0, oversampling: 1 },
  { cat: '01 Mastering', name: 'Linear Phase Air & Weight', eqModel: 0, phaseMode: 2, oversampling: 0,
    hpfEnable: 1, hpfFreq: 24.0, hpfSlope: 1,
    lfFreq: 55.0, lfGain: 1.4, lmfFreq: 280.0, lmfGain: -0.9, lmfQ: 0.85,
    hmfFreq: 3200.0, hmfGain: 0.7, hmfQ: 0.75, hfFreq: 12000.0, hfGain: 1.8 },
  { cat: '01 Mastering', name: 'Dynamic Master Polish', eqModel: 0, phaseMode: 1, oversampling: 2, autoGain: 1, softClip: 1,
    hpfEnable: 1, hpfFreq: 26.0, hpfSlope: 1,
    lfFreq: 65.0, lfGain: 1.0, lfDynThresh: -16.0, lfDynRange: -1.5,
    lmfFreq: 320.0, lmfGain: -0.6, lmfQ: 1.1, lmfDynThresh: -20.0, lmfDynRange: -1.8,
    hmfFreq: 2800.0, hmfGain: 0.6, hmfQ: 1.2, hmfDynThresh: -18.0, hmfDynRange: -1.5,
    hfFreq: 11000.0, hfGain: 1.5, hfDynThresh: -22.0, hfDynRange: -1.2 },
  { cat: '01 Mastering', name: 'Passive Tube Air Master', eqModel: 5, phaseMode: 1, oversampling: 2, drive: 22.0,
    hpfEnable: 1, hpfFreq: 22.0, hpfSlope: 0,
    lfFreq: 60.0, lfGain: 1.5, lmfFreq: 340.0, lmfGain: -0.8, lmfQ: 0.7,
    hmfFreq: 2200.0, hmfGain: 0.5, hmfQ: 0.7, hfFreq: 14000.0, hfGain: 2.2 },
  { cat: '01 Mastering', name: 'Class-A Vinyl Warmth', eqModel: 4, phaseMode: 1, oversampling: 2, drive: 30.0,
    hpfEnable: 1, hpfFreq: 28.0, hpfSlope: 1, lpfEnable: 1, lpfFreq: 18500.0, lpfSlope: 0,
    lfFreq: 75.0, lfGain: 1.6, lmfFreq: 420.0, lmfGain: -0.7, lmfQ: 0.8,
    hmfFreq: 3500.0, hmfGain: -0.8, hmfQ: 1.0, hmfDynThresh: -18.0, hmfDynRange: -1.5,
    hfFreq: 10000.0, hfGain: 1.0 },
  { cat: '01 Mastering', name: 'Loudness Ready Contour', eqModel: 2, phaseMode: 1, oversampling: 2, drive: 18.0, softClip: 1,
    hpfEnable: 1, hpfFreq: 30.0, hpfSlope: 2,
    lfFreq: 65.0, lfGain: 1.2, lfDynThresh: -14.0, lfDynRange: -2.0,
    lmfFreq: 260.0, lmfGain: -1.2, lmfQ: 1.0,
    hmfFreq: 2500.0, hmfGain: 1.1, hmfQ: 0.9, hfFreq: 11500.0, hfGain: 1.6 },
  { cat: '01 Mastering', name: 'Transparent Bright Tilt', eqModel: 0, phaseMode: 2, oversampling: 0,
    lfFreq: 140.0, lfGain: -1.2, lmfFreq: 450.0, lmfGain: -0.5, lmfQ: 0.6,
    hmfFreq: 2200.0, hmfGain: 0.6, hmfQ: 0.6, hfFreq: 7000.0, hfGain: 1.6 },

  # 02 Mix Bus (6)
  { cat: '02 Mix Bus', name: 'British E-Series Glue', eqModel: 1, phaseMode: 0, oversampling: 1, drive: 24.0,
    hpfEnable: 1, hpfFreq: 28.0, hpfSlope: 1,
    lfFreq: 70.0, lfGain: 1.8, lmfFreq: 320.0, lmfGain: -1.4, lmfQ: 0.9,
    hmfFreq: 2800.0, hmfGain: 1.2, hmfQ: 0.85, hfFreq: 10000.0, hfGain: 1.8 },
  { cat: '02 Mix Bus', name: 'British G-Black Punch', eqModel: 2, phaseMode: 0, oversampling: 1, drive: 28.0, blackMode: 1,
    hpfEnable: 1, hpfFreq: 30.0, hpfSlope: 1,
    lfFreq: 80.0, lfGain: 2.0, lfBell: 1,
    lmfFreq: 380.0, lmfGain: -1.6, lmfQ: 1.2, lmfDynThresh: -18.0, lmfDynRange: -1.5,
    hmfFreq: 3400.0, hmfGain: 1.5, hmfQ: 1.1, hfFreq: 12000.0, hfGain: 2.0 },
  { cat: '02 Mix Bus', name: 'American Proportional Punch', eqModel: 3, phaseMode: 1, oversampling: 2, drive: 32.0,
    hpfEnable: 1, hpfFreq: 28.0, hpfSlope: 1,
    lfFreq: 60.0, lfGain: 2.2, lmfFreq: 400.0, lmfGain: -1.5, lmfQ: 1.0,
    hmfFreq: 3000.0, hmfGain: 1.8, hmfQ: 1.0, hfFreq: 10000.0, hfGain: 2.0 },
  { cat: '02 Mix Bus', name: 'Class-A Console Weight', eqModel: 4, phaseMode: 1, oversampling: 2, drive: 38.0,
    hpfEnable: 1, hpfFreq: 25.0, hpfSlope: 1,
    lfFreq: 85.0, lfGain: 2.0, lmfFreq: 290.0, lmfGain: -1.0, lmfQ: 0.8,
    hmfFreq: 1800.0, hmfGain: 0.9, hmfQ: 0.8, hfFreq: 12000.0, hfGain: 1.6 },
  { cat: '02 Mix Bus', name: 'Dynamic Low-Mid De-Mud', eqModel: 0, phaseMode: 0, oversampling: 1,
    hpfEnable: 1, hpfFreq: 28.0, hpfSlope: 1,
    lfFreq: 70.0, lfGain: 0.8,
    lmfFreq: 280.0, lmfGain: -0.5, lmfQ: 1.4, lmfDynThresh: -22.0, lmfDynRange: -3.5,
    hmfFreq: 2600.0, hmfGain: 0.8, hmfQ: 1.0, hmfDynThresh: -20.0, hmfDynRange: -1.5,
    hfFreq: 10000.0, hfGain: 1.2 },
  { cat: '02 Mix Bus', name: 'Modern Pop Sheen & Width', eqModel: 5, phaseMode: 1, oversampling: 2, drive: 18.0, stereoWidth: 112.0,
    hpfEnable: 1, hpfFreq: 30.0, hpfSlope: 2,
    lfFreq: 60.0, lfGain: 1.5, lmfFreq: 350.0, lmfGain: -1.3, lmfQ: 1.1,
    hmfFreq: 3800.0, hmfGain: 1.2, hmfQ: 1.2, hmfDynThresh: -18.0, hmfDynRange: -2.0,
    hfFreq: 13500.0, hfGain: 2.6 },

  # 03 Vocals (6)
  { cat: '03 Vocals', name: 'Silky Lead Presence', eqModel: 5, phaseMode: 0, oversampling: 1, drive: 20.0,
    hpfEnable: 1, hpfFreq: 95.0, hpfSlope: 1,
    lfFreq: 160.0, lfGain: -1.5, lfBell: 1,
    lmfFreq: 340.0, lmfGain: -2.0, lmfQ: 1.6, lmfDynThresh: -22.0, lmfDynRange: -2.5,
    hmfFreq: 3200.0, hmfGain: 2.2, hmfQ: 1.1, hmfDynThresh: -18.0, hmfDynRange: -1.8,
    hfFreq: 12000.0, hfGain: 3.0, hfDynThresh: -24.0, hfDynRange: -2.0 },
  { cat: '03 Vocals', name: 'Dynamic De-Ess & Air', eqModel: 0, phaseMode: 0, oversampling: 1,
    hpfEnable: 1, hpfFreq: 100.0, hpfSlope: 1,
    lfFreq: 180.0, lfGain: -1.0, lfBell: 1,
    lmfFreq: 420.0, lmfGain: -1.2, lmfQ: 1.8, lmfDynThresh: -20.0, lmfDynRange: -2.0,
    hmfFreq: 6200.0, hmfGain: -0.5, hmfQ: 3.2, hmfDynThresh: -24.0, hmfDynRange: -5.5,
    hfFreq: 14000.0, hfGain: 2.8 },
  { cat: '03 Vocals', name: 'Intimate Class-A Vocal', eqModel: 4, phaseMode: 0, oversampling: 1, drive: 34.0,
    hpfEnable: 1, hpfFreq: 85.0, hpfSlope: 1,
    lfFreq: 140.0, lfGain: 1.2, lfBell: 1,
    lmfFreq: 380.0, lmfGain: -1.8, lmfQ: 1.4, lmfDynThresh: -20.0, lmfDynRange: -2.0,
    hmfFreq: 2600.0, hmfGain: 1.8, hmfQ: 1.0, hfFreq: 10500.0, hfGain: 2.2 },
  { cat: '03 Vocals', name: 'Upfront Pop Cut-Through', eqModel: 2, phaseMode: 0, oversampling: 1, drive: 26.0, blackMode: 1,
    hpfEnable: 1, hpfFreq: 115.0, hpfSlope: 2,
    lfFreq: 190.0, lfGain: -2.0, lfBell: 1,
    lmfFreq: 480.0, lmfGain: -2.2, lmfQ: 1.7,
    hmfFreq: 3500.0, hmfGain: 3.0, hmfQ: 1.3, hmfDynThresh: -18.0, hmfDynRange: -2.0,
    hfFreq: 12000.0, hfGain: 2.8 },
  { cat: '03 Vocals', name: 'Harshness Tamer (Dynamic)', eqModel: 0, phaseMode: 0, oversampling: 1,
    hpfEnable: 1, hpfFreq: 90.0, hpfSlope: 1,
    lmfFreq: 520.0, lmfGain: -1.0, lmfQ: 1.6, lmfDynThresh: -20.0, lmfDynRange: -2.5,
    hmfFreq: 2900.0, hmfGain: -0.8, hmfQ: 2.4, hmfDynThresh: -22.0, hmfDynRange: -4.5,
    hfFreq: 7500.0, hfBell: 1, hfGain: -0.5, hfDynThresh: -24.0, hfDynRange: -3.5 },
  { cat: '03 Vocals', name: 'Backing Vocal Pocket', eqModel: 1, phaseMode: 0, oversampling: 1, drive: 18.0, stereoWidth: 125.0,
    hpfEnable: 1, hpfFreq: 160.0, hpfSlope: 2, lpfEnable: 1, lpfFreq: 11500.0, lpfSlope: 1,
    lfFreq: 220.0, lfGain: -2.5, lmfFreq: 650.0, lmfGain: -1.5, lmfQ: 1.1,
    hmfFreq: 2800.0, hmfGain: -2.2, hmfQ: 1.2, hfFreq: 9500.0, hfGain: 1.8 },

  # 04 Drums (6)
  { cat: '04 Drums', name: 'Kick Sub & Click', eqModel: 3, phaseMode: 0, oversampling: 1, drive: 30.0,
    hpfEnable: 1, hpfFreq: 30.0, hpfSlope: 2,
    lfFreq: 58.0, lfBell: 1, lfGain: 4.2, lfDynThresh: -18.0, lfDynRange: 2.0,
    lmfFreq: 340.0, lmfGain: -4.8, lmfQ: 1.8,
    hmfFreq: 3800.0, hmfGain: 3.5, hmfQ: 1.5, hmfDynThresh: -20.0, hmfDynRange: 2.0,
    hfFreq: 9000.0, hfGain: 1.0 },
  { cat: '04 Drums', name: 'Snare Crack & Body', eqModel: 2, phaseMode: 0, oversampling: 1, drive: 34.0, blackMode: 1,
    hpfEnable: 1, hpfFreq: 85.0, hpfSlope: 1,
    lfFreq: 195.0, lfBell: 1, lfGain: 3.4, lfDynThresh: -18.0, lfDynRange: 1.8,
    lmfFreq: 620.0, lmfGain: -3.2, lmfQ: 2.2, lmfDynThresh: -20.0, lmfDynRange: -2.5,
    hmfFreq: 4200.0, hmfGain: 3.2, hmfQ: 1.4,
    hfFreq: 10000.0, hfGain: 2.6 },
  { cat: '04 Drums', name: 'Drum Bus Console Punch', eqModel: 3, phaseMode: 0, oversampling: 1, drive: 36.0, softClip: 1,
    hpfEnable: 1, hpfFreq: 32.0, hpfSlope: 1,
    lfFreq: 65.0, lfGain: 2.4, lfDynThresh: -16.0, lfDynRange: 1.5,
    lmfFreq: 380.0, lmfGain: -2.2, lmfQ: 1.2,
    hmfFreq: 3200.0, hmfGain: 1.8, hmfQ: 1.0,
    hfFreq: 11000.0, hfGain: 2.2, hfDynThresh: -20.0, hfDynRange: -1.8 },
  { cat: '04 Drums', name: 'Overhead Cymbal Silk', eqModel: 5, phaseMode: 0, oversampling: 1, drive: 16.0,
    hpfEnable: 1, hpfFreq: 240.0, hpfSlope: 1,
    lmfFreq: 480.0, lmfGain: -2.0, lmfQ: 1.2,
    hmfFreq: 3600.0, hmfGain: -1.2, hmfQ: 1.8, hmfDynThresh: -22.0, hmfDynRange: -3.5,
    hfFreq: 13000.0, hfGain: 2.5, hfDynThresh: -20.0, hfDynRange: -2.0 },
  { cat: '04 Drums', name: 'Drum Room Attitude', eqModel: 4, phaseMode: 0, oversampling: 1, drive: 55.0, softClip: 1,
    hpfEnable: 1, hpfFreq: 55.0, hpfSlope: 1, lpfEnable: 1, lpfFreq: 12000.0, lpfSlope: 1,
    lfFreq: 95.0, lfGain: 3.0, lmfFreq: 450.0, lmfGain: -2.5, lmfQ: 1.1,
    hmfFreq: 2400.0, hmfGain: 2.2, hmfQ: 1.0, hfFreq: 8000.0, hfGain: -1.5 },
  { cat: '04 Drums', name: 'Dynamic Transient Expander', eqModel: 1, phaseMode: 0, oversampling: 1, drive: 20.0,
    hpfEnable: 1, hpfFreq: 34.0, hpfSlope: 1,
    lfFreq: 68.0, lfBell: 1, lfGain: 1.2, lfDynThresh: -18.0, lfDynRange: 3.2,
    lmfFreq: 360.0, lmfGain: -1.5, lmfQ: 1.5, lmfDynThresh: -20.0, lmfDynRange: -2.0,
    hmfFreq: 4000.0, hmfGain: 1.0, hmfQ: 1.4, hmfDynThresh: -18.0, hmfDynRange: 3.0,
    hfFreq: 10000.0, hfGain: 1.2 },

  # 05 Bass (5)
  { cat: '05 Bass', name: 'Deep Sub Anchor', eqModel: 4, phaseMode: 0, oversampling: 1, drive: 32.0,
    hpfEnable: 1, hpfFreq: 28.0, hpfSlope: 2,
    lfFreq: 55.0, lfGain: 3.2, lfDynThresh: -16.0, lfDynRange: -2.2,
    lmfFreq: 220.0, lmfGain: -2.4, lmfQ: 1.5,
    hmfFreq: 950.0, hmfGain: 2.0, hmfQ: 1.2,
    hfFreq: 4500.0, hfGain: -1.5 },
  { cat: '05 Bass', name: 'Finger Bass Growl', eqModel: 3, phaseMode: 0, oversampling: 1, drive: 40.0,
    hpfEnable: 1, hpfFreq: 35.0, hpfSlope: 1,
    lfFreq: 85.0, lfBell: 1, lfGain: 2.5,
    lmfFreq: 300.0, lmfGain: -2.0, lmfQ: 1.4,
    hmfFreq: 1400.0, hmfGain: 3.4, hmfQ: 1.3, hmfDynThresh: -18.0, hmfDynRange: 1.8,
    hfFreq: 5500.0, hfGain: 1.2 },
  { cat: '05 Bass', name: '808 Harmonic Focus', eqModel: 4, phaseMode: 0, oversampling: 2, drive: 48.0, softClip: 1,
    hpfEnable: 1, hpfFreq: 26.0, hpfSlope: 2, lpfEnable: 1, lpfFreq: 6500.0, lpfSlope: 1,
    lfFreq: 48.0, lfBell: 1, lfGain: 3.0, lfDynThresh: -14.0, lfDynRange: -2.5,
    lmfFreq: 160.0, lmfGain: 1.8, lmfQ: 1.1,
    hmfFreq: 850.0, hmfGain: 2.2, hmfQ: 1.2 },
  { cat: '05 Bass', name: 'Dynamic Resonance Tamer', eqModel: 0, phaseMode: 0, oversampling: 1,
    hpfEnable: 1, hpfFreq: 32.0, hpfSlope: 1,
    lfFreq: 95.0, lfBell: 1, lfGain: 0.0, lfDynThresh: -18.0, lfDynRange: -4.5,
    lmfFreq: 210.0, lmfGain: -1.0, lmfQ: 2.4, lmfDynThresh: -18.0, lmfDynRange: -4.0,
    hmfFreq: 1200.0, hmfGain: 1.6, hmfQ: 1.1 },
  { cat: '05 Bass', name: 'Clean Synth Bass Pocket', eqModel: 0, phaseMode: 0, oversampling: 1,
    hpfEnable: 1, hpfFreq: 30.0, hpfSlope: 2,
    lfFreq: 62.0, lfGain: 2.0, lmfFreq: 260.0, lmfGain: -2.2, lmfQ: 1.3,
    hmfFreq: 1800.0, hmfGain: 1.8, hmfQ: 1.0, hfFreq: 8000.0, hfGain: 1.2 },

  # 06 Guitars & Keys (5)
  { cat: '06 Guitars & Keys', name: 'Acoustic Guitar Shimmer', eqModel: 5, phaseMode: 0, oversampling: 1, drive: 18.0,
    hpfEnable: 1, hpfFreq: 95.0, hpfSlope: 1,
    lfFreq: 160.0, lfBell: 1, lfGain: -1.8, lfDynThresh: -20.0, lfDynRange: -2.5,
    lmfFreq: 420.0, lmfGain: -1.5, lmfQ: 1.4,
    hmfFreq: 3200.0, hmfGain: 1.4, hmfQ: 1.1,
    hfFreq: 12000.0, hfGain: 3.2 },
  { cat: '06 Guitars & Keys', name: 'Electric Crunch Focus', eqModel: 2, phaseMode: 0, oversampling: 1, drive: 30.0, blackMode: 1,
    hpfEnable: 1, hpfFreq: 90.0, hpfSlope: 2, lpfEnable: 1, lpfFreq: 8500.0, lpfSlope: 1,
    lfFreq: 150.0, lfBell: 1, lfGain: 1.5, lfDynThresh: -16.0, lfDynRange: -3.0,
    lmfFreq: 380.0, lmfGain: -2.0, lmfQ: 1.5,
    hmfFreq: 2400.0, hmfGain: 2.8, hmfQ: 1.2,
    hfFreq: 5500.0, hfBell: 1, hfGain: -1.5, hfDynThresh: -20.0, hfDynRange: -2.5 },
  { cat: '06 Guitars & Keys', name: 'Concert Piano Body & Air', eqModel: 4, phaseMode: 1, oversampling: 2, drive: 20.0,
    hpfEnable: 1, hpfFreq: 42.0, hpfSlope: 1,
    lfFreq: 110.0, lfGain: 1.4, lmfFreq: 380.0, lmfGain: -1.6, lmfQ: 1.2,
    hmfFreq: 2800.0, hmfGain: 1.6, hmfQ: 0.9,
    hfFreq: 11000.0, hfGain: 2.2 },
  { cat: '06 Guitars & Keys', name: 'Synth Pad Velvet Pocket', eqModel: 5, phaseMode: 0, oversampling: 1, drive: 22.0, stereoWidth: 122.0,
    hpfEnable: 1, hpfFreq: 120.0, hpfSlope: 1,
    lmfFreq: 350.0, lmfGain: -2.2, lmfQ: 1.0,
    hmfFreq: 2200.0, hmfGain: -1.8, hmfQ: 1.0,
    hfFreq: 10000.0, hfGain: 2.4 },
  { cat: '06 Guitars & Keys', name: 'Rhodes Warm Bell', eqModel: 4, phaseMode: 0, oversampling: 1, drive: 34.0,
    hpfEnable: 1, hpfFreq: 65.0, hpfSlope: 1,
    lfFreq: 130.0, lfGain: 1.8, lmfFreq: 420.0, lmfGain: -1.2, lmfQ: 1.1,
    hmfFreq: 2100.0, hmfGain: 2.4, hmfQ: 1.3, hfFreq: 9500.0, hfGain: 1.5 },

  # 07 Dynamic & M-S (5)
  { cat: '07 Dynamic & M-S', name: 'MS Tight Mono Bass + Side Air', eqModel: 0, phaseMode: 1, oversampling: 2,
    msMode: 1, linkChannels: 0, stereoWidth: 110.0,
    # Path A (Mid):
    hpfEnable: 1, hpfFreq: 26.0, hpfSlope: 1,
    lfFreq: 65.0, lfGain: 1.8, lmfFreq: 320.0, lmfGain: -1.2, lmfQ: 1.1,
    hmfFreq: 2600.0, hmfGain: 1.0, hmfQ: 1.0, hfFreq: 10000.0, hfGain: 0.5,
    # Path B (Side):
    pathB: {
      hpfEnable: 1, hpfFreq: 135.0, hpfSlope: 2,
      lfFreq: 120.0, lfGain: -2.0, lmfFreq: 400.0, lmfGain: -1.0, lmfQ: 0.9,
      hmfFreq: 3400.0, hmfGain: 1.4, hmfQ: 0.85, hfFreq: 11000.0, hfGain: 2.8
    } },
  { cat: '07 Dynamic & M-S', name: 'MS Vocal Carve (Side Lift)', eqModel: 5, phaseMode: 1, oversampling: 2,
    msMode: 1, linkChannels: 0, drive: 18.0,
    hpfEnable: 1, hpfFreq: 28.0, hpfSlope: 1,
    lmfFreq: 300.0, lmfGain: -0.8, lmfQ: 1.0,
    hmfFreq: 2500.0, hmfGain: -1.8, hmfQ: 1.4, hmfDynThresh: -20.0, hmfDynRange: -2.0,
    pathB: {
      hpfEnable: 1, hpfFreq: 110.0, hpfSlope: 1,
      hmfFreq: 3200.0, hmfGain: 2.2, hmfQ: 0.9, hfFreq: 12000.0, hfGain: 2.5
    } },
  { cat: '07 Dynamic & M-S', name: 'Full-Band Dynamic Sculptor', eqModel: 0, phaseMode: 0, oversampling: 1, autoGain: 1,
    lfFreq: 75.0, lfGain: 0.5, lfDynThresh: -18.0, lfDynRange: -3.0,
    lmfFreq: 320.0, lmfGain: 0.0, lmfQ: 1.3, lmfDynThresh: -20.0, lmfDynRange: -3.5,
    hmfFreq: 3000.0, hmfGain: 0.0, hmfQ: 1.4, hmfDynThresh: -20.0, hmfDynRange: -3.0,
    hfFreq: 10000.0, hfGain: 0.8, hfDynThresh: -22.0, hfDynRange: -2.5 },
  { cat: '07 Dynamic & M-S', name: 'Console Color — Class-A Flat', eqModel: 4, phaseMode: 1, oversampling: 2, drive: 65.0 },
  { cat: '07 Dynamic & M-S', name: 'Console Color — USA Punch Flat', eqModel: 3, phaseMode: 1, oversampling: 2, drive: 60.0 }
].freeze

def build_param_map(preset)
  map = {}
  DEFAULTS.each { |k, v| map[k.to_s] = v }

  # Apply global + path A overrides
  preset.each do |k, v|
    next if k == :cat || k == :name || k == :pathB
    map[k.to_s] = v
  end

  # Path B defaults to Path A unless :pathB override provided
  path_b_src = preset[:pathB] || {}
  PATH_KEYS.each do |k|
    val = path_b_src.key?(k) ? path_b_src[k] : map[k.to_s]
    map["#{k}B"] = val
  end
  map
end

def to_xml(param_map)
  lines = ['<?xml version="1.0" encoding="UTF-8"?>', '<neq_params>']
  param_map.each do |id, val|
    formatted = val.is_a?(Float) ? format('%.4f', val) : val.to_s
    lines << "  <PARAM id=\"#{id}\" value=\"#{formatted}\"/>"
  end
  lines << '</neq_params>'
  lines.join("\n") + "\n"
end

FileUtils.rm_rf(PRESETS_DIR)
FileUtils.mkdir_p(PRESETS_DIR)

PRESETS.each_with_index do |preset, idx|
  folder = File.join(PRESETS_DIR, preset[:cat].tr(' &/', '___'))
  FileUtils.mkdir_p(folder)
  safe_name = preset[:name].gsub(/[^A-Za-z0-9]+/, '_').gsub(/^_|_$/, '')
  file_path = File.join(folder, format('%02d_%s.neqpreset', idx + 1, safe_name))
  File.write(file_path, to_xml(build_param_map(preset)))
end

File.open(HEADER_PATH, 'w') do |f|
  f << "#pragma once\n\n"
  f << "#include <array>\n\n"
  f << "namespace NEQ::presets\n{\n"
  f << "struct FactoryPreset\n{\n"
  f << "    const char* category;\n"
  f << "    const char* name;\n"
  f << "    const char* xml;\n"
  f << "};\n\n"
  f << "inline constexpr std::array<FactoryPreset, #{PRESETS.length}> kFactoryPresets {{\n"
  PRESETS.each do |preset|
    xml = to_xml(build_param_map(preset))
    f << "    { \"#{preset[:cat]}\", \"#{preset[:name]}\",\n"
    f << "      R\"NEQXML(#{xml})NEQXML\" },\n"
  end
  f << "}};\n"
  f << "} // namespace NEQ::presets\n"
end

puts "Generated #{PRESETS.length} presets in #{PRESETS_DIR} and #{HEADER_PATH}"

#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

namespace NFilter::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    int filterMode;      // 0..6
    float cutoff;        // Hz
    float resonance;     // %
    float drive;         // %
    float spread;        // -100..+100 %
    float mix;           // %
    float output;        // dB
    int lfoShape;        // 0..4
    bool lfoSync;
    float lfoRate;       // Hz
    int lfoSyncDiv;      // 0..11
    float lfoDepth;      // -100..+100 %
    float lfoStereo;     // 0..180 deg
    float envDepth;      // -100..+100 %
    float envAttack;     // ms
    float envRelease;    // ms
    float stepDepth;     // -100..+100 %
    bool stepSync;
    float stepRate;      // Hz
    int stepSyncDiv;     // 0..11
    std::array<float, 8> steps;
    int drivePos         = 0;     // 0=PRE, 1=POST, 2=BOTH
    float midiTrack      = 0.0f;  // %
    float midiVel        = 0.0f;  // %
    bool midiRetrig      = false;
    bool midiEnv         = false;
};

inline constexpr std::array<PresetSpec, 16> kFactoryPresets {{
    // Funk & Envelope (3)
    {
        "Auto-Wah Funk", "Funk & Envelope",
        0, 340.0f, 62.0f, 28.0f, 12.0f, 100.0f, 0.0f,
        0, false, 0.65f, 5, 10.0f, 15.0f,
        78.0f, 4.5f, 140.0f,
        0.0f, true, 4.0f, 2, { 0.85f, 0.35f, 0.65f, 0.20f, 0.95f, 0.45f, 0.70f, 0.30f }
    },
    {
        "Vocal Formant Envelope", "Funk & Envelope",
        5, 620.0f, 68.0f, 22.0f, 18.0f, 88.0f, 0.0f,
        0, false, 0.40f, 8, 12.0f, 30.0f,
        62.0f, 6.0f, 180.0f,
        0.0f, true, 4.0f, 5, { 0.50f, 0.70f, 0.40f, 0.85f, 0.60f, 0.30f, 0.75f, 0.55f }
    },
    {
        "Ducking Bass Sub-LP", "Funk & Envelope",
        0, 2400.0f, 34.0f, 35.0f, 0.0f, 100.0f, 0.5f,
        0, false, 0.50f, 8, 0.0f, 0.0f,
        -68.0f, 2.5f, 210.0f,
        0.0f, true, 4.0f, 5, { 0.80f, 0.40f, 0.80f, 0.40f, 0.80f, 0.40f, 0.80f, 0.40f }
    },

    // Rhythmic & Acid (4)
    {
        "1/8 Step Acid Gate", "Rhythmic & Acid",
        0, 280.0f, 76.0f, 48.0f, 15.0f, 100.0f, -0.5f,
        0, true, 2.0f, 5, 14.0f, 20.0f,
        22.0f, 5.0f, 95.0f,
        82.0f, true, 4.0f, 5, { 1.00f, 0.15f, 0.72f, 0.10f, 0.88f, 0.25f, 0.94f, 0.18f }
    },
    {
        "1/16 Trance Stutter", "Rhythmic & Acid",
        0, 420.0f, 58.0f, 24.0f, 25.0f, 100.0f, 0.0f,
        3, true, 4.0f, 2, 18.0f, 45.0f,
        0.0f, 8.0f, 120.0f,
        75.0f, true, 8.0f, 2, { 0.95f, 0.10f, 0.90f, 0.15f, 0.65f, 0.92f, 0.15f, 0.85f }
    },
    {
        "S&H Glitch Matrix", "Rhythmic & Acid",
        3, 950.0f, 64.0f, 32.0f, 35.0f, 92.0f, 0.0f,
        4, true, 6.0f, 2, 65.0f, 110.0f,
        15.0f, 3.0f, 80.0f,
        45.0f, true, 6.0f, 1, { 0.20f, 0.90f, 0.35f, 0.80f, 0.10f, 0.75f, 0.50f, 0.95f }
    },
    {
        "Dub Chord 1/8D Sweep", "Rhythmic & Acid",
        1, 520.0f, 52.0f, 30.0f, 22.0f, 95.0f, 0.0f,
        1, true, 1.5f, 6, 56.0f, 65.0f,
        28.0f, 10.0f, 240.0f,
        24.0f, true, 3.0f, 6, { 0.85f, 0.45f, 0.70f, 0.30f, 0.90f, 0.50f, 0.60f, 0.25f }
    },

    // Pads & Stereo Motion (4)
    {
        "Stereo Moving Pad LP", "Pads & Stereo",
        0, 1450.0f, 38.0f, 14.0f, 28.0f, 85.0f, 0.0f,
        0, true, 0.35f, 11, 52.0f, 135.0f,
        12.0f, 25.0f, 420.0f,
        0.0f, true, 1.0f, 8, { 0.50f, 0.60f, 0.70f, 0.80f, 0.70f, 0.60f, 0.50f, 0.40f }
    },
    {
        "Phaser Notch Drift", "Pads & Stereo",
        4, 1100.0f, 70.0f, 10.0f, 30.0f, 75.0f, 0.0f,
        1, false, 0.28f, 10, 64.0f, 160.0f,
        0.0f, 15.0f, 300.0f,
        0.0f, true, 2.0f, 8, { 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f }
    },
    {
        "Silk High-Pass Air", "Pads & Stereo",
        2, 260.0f, 32.0f, 8.0f, 18.0f, 100.0f, 0.0f,
        0, false, 0.42f, 10, 40.0f, 90.0f,
        18.0f, 18.0f, 280.0f,
        0.0f, true, 2.0f, 8, { 0.40f, 0.55f, 0.70f, 0.85f, 0.70f, 0.55f, 0.40f, 0.25f }
    },
    {
        "Wide Bandpass Breath", "Pads & Stereo",
        3, 1300.0f, 45.0f, 18.0f, 42.0f, 80.0f, 0.5f,
        0, false, 0.55f, 9, 48.0f, 120.0f,
        22.0f, 12.0f, 260.0f,
        18.0f, true, 2.0f, 5, { 0.30f, 0.50f, 0.75f, 0.90f, 0.75f, 0.50f, 0.30f, 0.20f }
    },

    // Comb & Creative FX (3)
    {
        "Comb Metallic Sweep", "Comb & Creative",
        5, 480.0f, 78.0f, 26.0f, 24.0f, 82.0f, -0.5f,
        1, false, 0.32f, 9, 58.0f, 95.0f,
        24.0f, 8.0f, 190.0f,
        0.0f, true, 4.0f, 5, { 0.60f, 0.80f, 0.40f, 0.90f, 0.50f, 0.75f, 0.35f, 0.65f }
    },
    {
        "Sawtooth BassGrowl", "Comb & Creative",
        0, 680.0f, 65.0f, 72.0f, 10.0f, 100.0f, -1.0f,
        2, true, 3.0f, 5, 55.0f, 35.0f,
        35.0f, 3.0f, 110.0f,
        30.0f, true, 4.0f, 5, { 0.90f, 0.30f, 0.75f, 0.20f, 0.85f, 0.40f, 0.65f, 0.25f }
    },
    {
        "Step Resonator Arp", "Comb & Creative",
        5, 760.0f, 72.0f, 18.0f, 30.0f, 78.0f, 0.0f,
        0, true, 1.0f, 8, 15.0f, 60.0f,
        0.0f, 5.0f, 120.0f,
        76.0f, true, 4.0f, 2, { 0.15f, 0.45f, 0.75f, 1.00f, 0.85f, 0.60f, 0.35f, 0.90f }
    },
    {
        "Vowel Morph A-E-I-O-U", "Funk & Envelope",
        6, 650.0f, 68.0f, 28.0f, 22.0f, 100.0f, 0.0f,
        0, true, 0.50f, 8, 58.0f, 60.0f,
        35.0f, 8.0f, 160.0f,
        0.0f, true, 4.0f, 5, { 0.20f, 0.50f, 0.80f, 0.40f, 0.95f, 0.65f, 0.30f, 0.75f },
        2, 0.0f, 0.0f, false, false
    },
    {
        "MIDI Playable Filter", "Comb & Creative",
        0, 320.0f, 62.0f, 45.0f, 14.0f, 100.0f, 0.0f,
        0, false, 0.80f, 5, 8.0f, 20.0f,
        75.0f, 3.0f, 220.0f,
        0.0f, true, 4.0f, 5, { 0.85f, 0.35f, 0.65f, 0.20f, 0.95f, 0.45f, 0.70f, 0.30f },
        1, 100.0f, 80.0f, true, true
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index, bool respectMixLock = true)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];
    const bool mixLocked = respectMixLock && nbundle::dsp::loadBool(apvts, params::kMixLock, false);

    nbundle::dsp::setParamPlain(apvts, params::kPower, 1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kFilterMode, static_cast<float>(p.filterMode));
    nbundle::dsp::setParamPlain(apvts, params::kFilterRouting, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kFilterBMode, 2.0f);
    nbundle::dsp::setParamPlain(apvts, params::kFilterBMorph, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kCutoff, p.cutoff);
    nbundle::dsp::setParamPlain(apvts, params::kResonance, p.resonance);
    nbundle::dsp::setParamPlain(apvts, params::kDrive, p.drive);
    nbundle::dsp::setParamPlain(apvts, params::kDrivePos, static_cast<float>(p.drivePos));
    nbundle::dsp::setParamPlain(apvts, params::kSpread, p.spread);
    if (!mixLocked)
        nbundle::dsp::setParamPlain(apvts, params::kMix, p.mix);
    nbundle::dsp::setParamPlain(apvts, params::kOutput, p.output);

    nbundle::dsp::setParamPlain(apvts, params::kLfoShape, static_cast<float>(p.lfoShape));
    nbundle::dsp::setParamPlain(apvts, params::kLfoSync, p.lfoSync ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kLfoRate, p.lfoRate);
    nbundle::dsp::setParamPlain(apvts, params::kLfoSyncDiv, static_cast<float>(p.lfoSyncDiv));
    nbundle::dsp::setParamPlain(apvts, params::kLfoDepth, p.lfoDepth);
    nbundle::dsp::setParamPlain(apvts, params::kLfoStereo, p.lfoStereo);

    nbundle::dsp::setParamPlain(apvts, params::kEnvDepth, p.envDepth);
    nbundle::dsp::setParamPlain(apvts, params::kEnvAttack, p.envAttack);
    nbundle::dsp::setParamPlain(apvts, params::kEnvRelease, p.envRelease);

    nbundle::dsp::setParamPlain(apvts, params::kStepDepth, p.stepDepth);
    nbundle::dsp::setParamPlain(apvts, params::kStepSync, p.stepSync ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kStepRate, p.stepRate);
    nbundle::dsp::setParamPlain(apvts, params::kStepSyncDiv, static_cast<float>(p.stepSyncDiv));
    nbundle::dsp::setParamPlain(apvts, params::kStepSmooth, 10.0f);
    nbundle::dsp::setParamPlain(apvts, params::kStepLength, 8.0f);
    nbundle::dsp::setParamPlain(apvts, params::kTrigReset, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kTrigThresh, -18.0f);
    nbundle::dsp::setParamPlain(apvts, params::kExtSc, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMidiTrack, p.midiTrack);
    nbundle::dsp::setParamPlain(apvts, params::kMidiVel, p.midiVel);
    nbundle::dsp::setParamPlain(apvts, params::kMidiRetrig, p.midiRetrig ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMidiEnv, p.midiEnv ? 1.0f : 0.0f);

    for (int i = 0; i < 8; ++i)
        nbundle::dsp::setParamPlain(apvts, params::kStepIds[static_cast<size_t>(i)], p.steps[static_cast<size_t>(i)]);
}
} // namespace NFilter::presets

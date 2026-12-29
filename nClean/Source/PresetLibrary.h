#pragma once

#include <algorithm>
#include <array>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NClean::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    float rumbleHz;
    int   deHumMode;        // 0=OFF, 1=50Hz, 2=60Hz
    float deHumAmount;
    int   deHumHarmonics;
    float deClickAmount;
    float deClickSens;
    int   denoiseMode;      // 0=ADAPTIVE, 1=LEARNED
    float denoiseReduction;
    float denoiseThresh;
    float smoothness;
    float dereverbAmount;
    float dereverbTailMs;
    float dereverbFocus;
    float voiceFocus;
    float mix;
    float outTrimDb;
};

inline constexpr std::array<FactoryPreset, 16> kFactoryPresets {{
    // Name, Category, rumble, humMode, humAmt, humH, clkAmt, clkSens, dnMode, dnRed, dnThr, smooth, revAmt, revTail, revFoc, voiceFoc, mix, trim
    { "Vocal Clean Studio",    "Vocals",      70.0f, 0,  0.0f, 5, 22.0f, 50.0f, 0, 10.0f, -1.5f, 55.0f, 12.0f,  380.0f, 50.0f, 55.0f, 100.0f, 0.0f },
    { "Podcast Home Room",     "Dialogue",    85.0f, 0,  0.0f, 5, 32.0f, 58.0f, 0, 14.0f,  0.5f, 52.0f, 35.0f,  420.0f, 60.0f, 45.0f, 100.0f, 0.0f },
    { "Dialogue De-Reverb",    "De-Reverb",   80.0f, 0,  0.0f, 5, 18.0f, 50.0f, 0,  8.0f, -2.0f, 55.0f, 65.0f,  650.0f, 68.0f, 45.0f, 100.0f, 0.0f },
    { "Aggressive Hiss Removal","Broadband",  50.0f, 0,  0.0f, 5,  0.0f, 50.0f, 0, 26.0f,  4.0f, 62.0f,  0.0f,  450.0f, 50.0f, 30.0f, 100.0f, 0.0f },
    { "Gentle Tape Hiss",      "Broadband",   35.0f, 0,  0.0f, 5,  0.0f, 50.0f, 0,  9.0f, -3.0f, 70.0f,  0.0f,  450.0f, 50.0f, 60.0f, 100.0f, 0.0f },
    { "50 Hz EU Hum Kill",     "De-Hum",      45.0f, 1, 92.0f, 6,  0.0f, 50.0f, 0,  6.0f, -2.0f, 50.0f,  0.0f,  450.0f, 50.0f, 40.0f, 100.0f, 0.0f },
    { "60 Hz US Hum Kill",     "De-Hum",      50.0f, 2, 92.0f, 6,  0.0f, 50.0f, 0,  6.0f, -2.0f, 50.0f,  0.0f,  450.0f, 50.0f, 40.0f, 100.0f, 0.0f },
    { "Mouth Click Tamer",     "De-Click",    70.0f, 0,  0.0f, 5, 78.0f, 68.0f, 0,  4.0f, -4.0f, 50.0f,  0.0f,  450.0f, 50.0f, 50.0f, 100.0f, 0.0f },
    { "Acoustic Guitar Clean", "Instruments", 65.0f, 0,  0.0f, 5, 25.0f, 52.0f, 0, 11.0f, -1.0f, 60.0f, 20.0f,  520.0f, 45.0f, 55.0f, 100.0f, 0.0f },
    { "Vinyl Click & Hiss",    "De-Click",    40.0f, 0,  0.0f, 5, 85.0f, 75.0f, 0, 16.0f,  1.0f, 58.0f,  0.0f,  450.0f, 50.0f, 45.0f, 100.0f, 0.0f },
    { "Broadcast Tight",       "Dialogue",    95.0f, 0,  0.0f, 5, 45.0f, 62.0f, 0, 16.0f,  1.0f, 50.0f, 40.0f,  380.0f, 65.0f, 50.0f, 100.0f, 0.0f },
    { "Breath & Room Control", "Vocals",      75.0f, 0,  0.0f, 5, 28.0f, 55.0f, 0, 12.0f,  0.0f, 55.0f, 45.0f,  500.0f, 58.0f, 55.0f, 100.0f, 0.0f },
    { "Live Stage Bleed",      "Broadband",  100.0f, 2, 65.0f, 4, 15.0f, 45.0f, 0, 18.0f,  2.0f, 48.0f, 35.0f,  700.0f, 60.0f, 35.0f, 100.0f, 0.0f },
    { "Voiceover Dry",         "Dialogue",    85.0f, 0,  0.0f, 5, 55.0f, 65.0f, 0, 18.0f,  1.5f, 52.0f, 55.0f,  450.0f, 65.0f, 50.0f, 100.0f, 0.0f },
    { "De-Reverb Tight Room",  "De-Reverb",   70.0f, 0,  0.0f, 5,  0.0f, 50.0f, 0,  6.0f, -2.5f, 55.0f, 75.0f,  800.0f, 75.0f, 40.0f, 100.0f, 0.0f },
    { "Init Clean",            "Utility",      0.0f, 0,  0.0f, 5,  0.0f, 55.0f, 0,  0.0f,  0.0f, 50.0f,  0.0f,  450.0f, 50.0f,  0.0f, 100.0f, 0.0f }
}};

inline constexpr int kInitPresetIndex = 15;

inline void applyPreset(juce::AudioProcessorValueTreeState& state, int index)
{
    const int clamped = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& pr = kFactoryPresets[static_cast<size_t>(clamped)];
    using namespace NClean::params;

    nbundle::dsp::setParamPlain(state, kPower,            1.0f);
    nbundle::dsp::setParamPlain(state, kListenMode,       0.0f);
    nbundle::dsp::setParamPlain(state, kRumbleHz,         pr.rumbleHz);
    nbundle::dsp::setParamPlain(state, kDeHumMode,        static_cast<float>(pr.deHumMode));
    nbundle::dsp::setParamPlain(state, kDeHumAmount,      pr.deHumAmount);
    nbundle::dsp::setParamPlain(state, kDeHumHarmonics,   static_cast<float>(pr.deHumHarmonics));
    nbundle::dsp::setParamPlain(state, kDeClickAmount,    pr.deClickAmount);
    nbundle::dsp::setParamPlain(state, kDeClickSens,      pr.deClickSens);
    nbundle::dsp::setParamPlain(state, kDeClipAmount,     0.0f);
    nbundle::dsp::setParamPlain(state, kDeClipThresh,     -0.3f);
    nbundle::dsp::setParamPlain(state, kDePlosiveAmount,  0.0f);
    nbundle::dsp::setParamPlain(state, kDenoiseMode,      static_cast<float>(pr.denoiseMode));
    nbundle::dsp::setParamPlain(state, kLearnNoise,       0.0f);
    nbundle::dsp::setParamPlain(state, kDenoiseReduction, pr.denoiseReduction);
    nbundle::dsp::setParamPlain(state, kDenoiseThresh,    pr.denoiseThresh);
    nbundle::dsp::setParamPlain(state, kSmoothness,       pr.smoothness);
    nbundle::dsp::setParamPlain(state, kDereverbAmount,   pr.dereverbAmount);
    nbundle::dsp::setParamPlain(state, kDereverbTailMs,   pr.dereverbTailMs);
    nbundle::dsp::setParamPlain(state, kDereverbFocus,    pr.dereverbFocus);
    nbundle::dsp::setParamPlain(state, kVoiceFocus,       pr.voiceFocus);
    nbundle::dsp::setParamPlain(state, kMix,              pr.mix);
    nbundle::dsp::setParamPlain(state, kOutTrimDb,        pr.outTrimDb);
}
} // namespace NClean::presets

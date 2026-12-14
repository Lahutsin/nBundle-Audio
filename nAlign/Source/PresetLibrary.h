#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NAlign::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int   mode;         // 0=STEREO L/R, 1=EXT SIDECHAIN
    float delayMs;
    float fineSamples;
    bool  invert;
    float phaseDeg;
    float phaseFreq;
    float mix;
    float trimDb;
};

inline constexpr std::array<FactoryPreset, 12> kFactoryPresets {{
    { "Init / Neutral",        "Utility",        0,  0.00f,  0.0f, false,   0.0f,  250.0f, 100.0f,  0.0f },
    { "Kick In/Out Align",     "Drums",          1,  1.85f,  0.0f, false,  45.0f,   85.0f, 100.0f,  0.0f },
    { "Snare Top/Bottom",      "Drums",          1,  0.35f,  2.0f, true,   20.0f,  220.0f, 100.0f,  0.0f },
    { "Bass DI + Amp",         "Bass",           1,  2.40f,  0.0f, false,  90.0f,  110.0f, 100.0f,  0.0f },
    { "Stereo Mic Fine Trim",  "Stereo",         0,  0.18f,  1.5f, false,   0.0f,  400.0f, 100.0f,  0.0f },
    { "Overhead vs Snare",     "Drums",          1,  4.60f,  0.0f, false,  30.0f,  320.0f, 100.0f, -0.5f },
    { "Guitar Cab Dual Mic",   "Guitars",        0,  0.42f, -3.0f, false,  60.0f,  180.0f, 100.0f,  0.0f },
    { "Room Mic Time Lock",    "Ambience",       1, 12.50f,  0.0f, false,   0.0f,  250.0f,  85.0f,  0.0f },
    { "Subwoofer Phase 90",    "Low End",        1,  0.00f,  0.0f, false,  90.0f,   75.0f, 100.0f,  0.0f },
    { "Subwoofer Phase 180",   "Low End",        1,  0.00f,  0.0f, false, 180.0f,   80.0f, 100.0f,  0.0f },
    { "Vocal Double Tight",    "Vocals",         0, -0.65f,  0.0f, false,  15.0f,  500.0f,  75.0f,  0.0f },
    { "Invert & Check",        "Utility",        0,  0.00f,  0.0f, true,    0.0f,  250.0f, 100.0f,  0.0f }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,       1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMode,        static_cast<float>(p.mode));
    nbundle::dsp::setParamPlain(apvts, params::kDelayMs,     p.delayMs);
    nbundle::dsp::setParamPlain(apvts, params::kFineSamples, p.fineSamples);
    nbundle::dsp::setParamPlain(apvts, params::kInvert,      p.invert ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kPhaseDeg,    p.phaseDeg);
    nbundle::dsp::setParamPlain(apvts, params::kPhaseFreq,   p.phaseFreq);
    nbundle::dsp::setParamPlain(apvts, params::kLowPhaseDeg, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kLowXoverHz,  160.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMix,         p.mix);
    nbundle::dsp::setParamPlain(apvts, params::kTrimDb,      p.trimDb);
    nbundle::dsp::setParamPlain(apvts, params::kAutoTrack,   0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDetectMode,  0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kFocusHpf,    20.0f);
    nbundle::dsp::setParamPlain(apvts, params::kFocusLpf,    20000.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMonitorMode, 0.0f);
}
} // namespace NAlign::presets

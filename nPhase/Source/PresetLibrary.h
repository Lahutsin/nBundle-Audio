#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NPhase::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    bool  phaseFix;
    float amount;
    float transparency;
    float lowLimitHz;
    float highLimitHz;
    float coherenceMin;
    int   quality;      // 0=1024, 1=2048, 2=4096, 3=8192
    int   channelMode;  // 0=LINKED, 1=DUAL, 2=M/S
    bool  autoPolarity;
    bool  autoLearn;
    float mix;
    float trimDb;
};

inline constexpr std::array<FactoryPreset, 12> kFactoryPresets {{
    { "Transparent Studio",    "Mix Bus",    true, 100.0f, 60.0f,  40.0f, 20000.0f, 60.0f, 1, 0, true,  true,  100.0f, 0.0f },
    { "Mastering Precision",   "Mastering",  true, 100.0f, 45.0f,  25.0f, 20000.0f, 65.0f, 2, 0, true,  false, 100.0f, 0.0f },
    { "Mastering Ultra M/S",   "Mastering",  true, 100.0f, 35.0f,  20.0f, 20000.0f, 65.0f, 3, 2, true,  false, 100.0f, 0.0f },
    { "Drum Bus Zero Pre-Ring","Drums",      true,  85.0f, 85.0f,  65.0f, 20000.0f, 60.0f, 1, 0, true,  true,  100.0f, 0.0f },
    { "Sub & Kick Tight",      "Low End",    true,  90.0f, 75.0f,  35.0f,  2500.0f, 60.0f, 2, 0, true,  true,  100.0f, 0.0f },
    { "Vocal Chain Clean",     "Vocals",     true, 100.0f, 65.0f,  70.0f, 20000.0f, 65.0f, 1, 0, true,  true,  100.0f, 0.0f },
    { "Analog EQ Linearize",   "EQ",         true, 100.0f, 20.0f,  25.0f, 20000.0f, 55.0f, 2, 1, true,  false, 100.0f, 0.0f },
    { "Saturator Safe Fix",    "Saturation", true,  85.0f, 60.0f,  45.0f, 16000.0f, 75.0f, 1, 0, true,  false, 100.0f, 0.0f },
    { "Parallel Bus 50%",      "Parallel",   true, 100.0f, 55.0f,  35.0f, 20000.0f, 60.0f, 1, 0, true,  true,   50.0f, 0.0f },
    { "Dual L/R Unlink Fix",   "Stereo",     true, 100.0f, 50.0f,  35.0f, 20000.0f, 60.0f, 2, 1, true,  true,  100.0f, 0.0f },
    { "Fast Low-Latency",      "Tracking",   true,  80.0f, 80.0f,  60.0f, 18000.0f, 60.0f, 0, 0, true,  true,  100.0f, 0.0f },
    { "Measure Only (Bypass)", "Utility",    false,100.0f, 60.0f,  40.0f, 20000.0f, 55.0f, 1, 0, false, true,  100.0f, 0.0f }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,        1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kPhaseFix,     p.phaseFix ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kAmount,       p.amount);
    nbundle::dsp::setParamPlain(apvts, params::kTransparency, p.transparency);
    nbundle::dsp::setParamPlain(apvts, params::kLowLimitHz,   p.lowLimitHz);
    nbundle::dsp::setParamPlain(apvts, params::kHighLimitHz,  p.highLimitHz);
    nbundle::dsp::setParamPlain(apvts, params::kCoherenceMin, p.coherenceMin);
    nbundle::dsp::setParamPlain(apvts, params::kQuality,      static_cast<float>(p.quality));
    nbundle::dsp::setParamPlain(apvts, params::kChannelMode,  static_cast<float>(p.channelMode));
    nbundle::dsp::setParamPlain(apvts, params::kAutoPolarity, p.autoPolarity ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kAutoLearn,    p.autoLearn ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kLockCurve,    0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMonitorMode,  0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMix,          p.mix);
    nbundle::dsp::setParamPlain(apvts, params::kTrimDb,       p.trimDb);
}
} // namespace NPhase::presets

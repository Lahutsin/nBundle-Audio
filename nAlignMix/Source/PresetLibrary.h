#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NAlignMix::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int   alignMode;    // 0=TIME, 1=TIME+PHASE, 2=SPECTRAL
    bool  pdcMode;
    float spectralAmt;
    float focusHpf;
    float focusLpf;
    float mix;
};

inline constexpr std::array<FactoryPreset, 12> kFactoryPresets {{
    { "Live Drum Kit (Full)",    "Drums",     1, true,  75.0f,  40.0f,  8000.0f, 100.0f },
    { "Drums Time-Pure (OH)",    "Drums",     0, true,   0.0f,  50.0f, 10000.0f, 100.0f },
    { "Drums Spectral Lock",     "Drums",     2, true,  85.0f,  35.0f,  6000.0f, 100.0f },
    { "Kick In + Out + Sub",     "Drums",     1, true,  80.0f,  25.0f,  1500.0f, 100.0f },
    { "Snare Top + Bottom",      "Drums",     1, true,  75.0f,  90.0f,  9000.0f, 100.0f },
    { "Bass DI + Cab Mic",       "Bass",      2, true,  90.0f,  25.0f,  2500.0f, 100.0f },
    { "Guitar Dual Mic Cab",     "Guitars",   2, true,  85.0f,  70.0f,  7500.0f, 100.0f },
    { "Acoustic Gtr Stereo+DI",  "Acoustic",  1, true,  70.0f,  80.0f, 12000.0f, 100.0f },
    { "Piano Multi-Mic",         "Acoustic",  0, true,   0.0f,  35.0f, 14000.0f, 100.0f },
    { "Live Stage Zero-Lat",     "Live",      1, false,  0.0f,  50.0f,  8000.0f, 100.0f },
    { "Room & Ambience Advance", "Ambience",  0, true,   0.0f,  45.0f,  6000.0f, 100.0f },
    { "Init / Neutral",          "Utility",   1, true,  75.0f,  40.0f,  8000.0f, 100.0f }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,       1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kAlignMode,   static_cast<float>(p.alignMode));
    nbundle::dsp::setParamPlain(apvts, params::kPdcMode,     p.pdcMode ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kSpectralAmt, p.spectralAmt);
    nbundle::dsp::setParamPlain(apvts, params::kFocusHpf,    p.focusHpf);
    nbundle::dsp::setParamPlain(apvts, params::kFocusLpf,    p.focusLpf);
    nbundle::dsp::setParamPlain(apvts, params::kMix,         p.mix);
}
} // namespace NAlignMix::presets

#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NRass::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int   viewMode;
    int   routeMode;
    int   smoothOct;
    int   avgMode;
    bool  cohWeight;
    float avgTimeSec;
    float cohBlankPct;
    int   magRangeDb;
    float rtaTilt;
    int   genMode;
    float genLevelDb;
    int   splWeight;
    float splCalDb;
    bool  autoNorm;
};

inline constexpr std::array<FactoryPreset, 12> kFactoryPresets {{
    { "Master Mix Spectrum HD",  "Mix Analyzer",  4, 0, 0, 1, false, 0.55f,  0.0f, 1, 4.5f, 0, -18.0f, 2, 105.0f, false },
    { "Dual-FFT Transfer Fn",    "System Tuning", 0, 0, 1, 0, true,  1.50f, 25.0f, 0, 0.0f, 0, -18.0f, 2, 105.0f, false },
    { "Mix Tonal Balance 1/6",   "Mix Analyzer",  4, 0, 3, 1, false, 0.85f,  0.0f, 1, 4.5f, 0, -18.0f, 2, 105.0f, false },
    { "DAW Sidechain EQ Curve",  "Plugin Chain",  0, 1, 1, 0, true,  0.80f, 15.0f, 0, 0.0f, 0, -18.0f, 2, 105.0f, false },
    { "Link Bus Pre (TX Bus A)", "Plugin Chain",  0, 2, 1, 0, true,  0.80f, 15.0f, 0, 0.0f, 0, -18.0f, 2, 105.0f, false },
    { "Link Bus Post (RX Bus A)","Plugin Chain",  0, 3, 1, 0, true,  0.80f, 15.0f, 0, 0.0f, 0, -18.0f, 2, 105.0f, false },
    { "PA Sub/Top Xover Align",  "System Tuning", 0, 0, 1, 0, true,  2.50f, 35.0f, 0, 0.0f, 0, -18.0f, 2, 110.0f, true  },
    { "Live Polar Room Balance", "System Tuning", 0, 0, 3, 1, true,  3.50f, 20.0f, 0, 0.0f, 0, -18.0f, 2, 108.0f, true  },
    { "1/12 RTA + Spectrograph", "Spectrum",      1, 0, 2, 1, false, 0.65f,  0.0f, 1, 0.0f, 0, -18.0f, 2, 105.0f, false },
    { "Live IR & Room RT60",     "Acoustics",     2, 0, 1, 0, true,  2.00f, 20.0f, 1, 0.0f, 0, -18.0f, 2, 105.0f, false },
    { "FOH Concert SPL & LEQ",   "Compliance",    3, 0, 3, 1, false, 1.00f,  0.0f, 0, 0.0f, 0, -18.0f, 0, 115.0f, false },
    { "Pink Noise Calibrator",   "Calibration",   0, 0, 2, 0, true,  1.20f, 20.0f, 0, 0.0f, 1, -18.0f, 2, 105.0f, false }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,       1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kViewMode,    static_cast<float>(p.viewMode));
    nbundle::dsp::setParamPlain(apvts, params::kRouteMode,   static_cast<float>(p.routeMode));
    nbundle::dsp::setParamPlain(apvts, params::kLinkBus,     0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRefDelayMs,  0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kFineSamples, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kInvertMeas,  0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDelayTrack,  0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kAutoNorm,    p.autoNorm ? 1.0f : 0.0f);

    nbundle::dsp::setParamPlain(apvts, params::kSmoothOct,   static_cast<float>(p.smoothOct));
    nbundle::dsp::setParamPlain(apvts, params::kAvgMode,     static_cast<float>(p.avgMode));
    nbundle::dsp::setParamPlain(apvts, params::kCohWeight,   p.cohWeight ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kAvgTimeSec,  p.avgTimeSec);
    nbundle::dsp::setParamPlain(apvts, params::kCohBlankPct, p.cohBlankPct);
    nbundle::dsp::setParamPlain(apvts, params::kMagRangeDb,  static_cast<float>(p.magRangeDb));
    nbundle::dsp::setParamPlain(apvts, params::kRtaTilt,     p.rtaTilt);

    nbundle::dsp::setParamPlain(apvts, params::kGenMode,     static_cast<float>(p.genMode));
    nbundle::dsp::setParamPlain(apvts, params::kGenToRef,    1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kGenLevelDb,  p.genLevelDb);
    nbundle::dsp::setParamPlain(apvts, params::kGenFreqHz,   1000.0f);
    nbundle::dsp::setParamPlain(apvts, params::kSplWeight,   static_cast<float>(p.splWeight));
    nbundle::dsp::setParamPlain(apvts, params::kSplCalDb,    p.splCalDb);
}
} // namespace NRass::presets

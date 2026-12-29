#pragma once

#include <algorithm>
#include <array>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "DuckCurve.h"

namespace NMBDuck::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int   triggerMode;     // 0=Sync, 1=MIDI, 2=Audio, 3=EnvFollow
    int   globalRate;      // index into kRates
    float xoverLowHz;
    float xoverHighHz;
    float fadeMs;
    bool  bassMono;
    float bassMonoFreq;
    std::array<float, 3> depth;
    std::array<bool,  3> rateLink;
    std::array<int,   3> rate;
    std::array<float, 3> offset;
    std::array<float, 3> smooth;
    std::array<int,   3> chMode;   // 0=ST, 1=MID, 2=SIDE
    std::array<int,   3> shapeIdx; // index into DuckCurve::getFactoryShapes()
};

inline constexpr std::array<FactoryPreset, 12> kFactoryPresets {{
    { "EDM Sub + Mid Pump",      "Pump",       0, 7, 180.0f, 2500.0f,  8.0f, true,  120.0f,
      { 100.0f, 65.0f,  15.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, { 0, 0, 0 }, { 1, 0, 4 } },
    { "Kick Sub Pocket",         "Bass",       0, 7, 160.0f, 2200.0f, 10.0f, true,  110.0f,
      { 100.0f,  0.0f,   0.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, { 0, 0, 0 }, { 1, 10, 10 } },
    { "Vocal Mid Carve (Env)",   "Sidechain",  3, 7, 220.0f, 4200.0f,  6.0f, false, 120.0f,
      {  10.0f, 80.0f,  25.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, { 0, 1, 0 }, { 4, 4, 4 } },
    { "Trackspacer 3-Band",      "Sidechain",  3, 7, 200.0f, 3000.0f,  5.0f, false, 120.0f,
      {  90.0f, 75.0f,  55.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, { 0, 0, 0 }, { 0, 0, 0 } },
    { "Polyrhythm 1/4-1/8-1/16", "Creative",   0, 7, 200.0f, 2800.0f,  6.0f, true,  120.0f,
      { 100.0f, 80.0f,  70.0f }, { false, false, false }, { 7, 10, 13  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.0f, 1.0f }, { 0, 0, 0 }, { 1, 2, 9 } },
    { "Trance Gate 3-Band",      "Creative",   0, 4, 180.0f, 2600.0f,  4.0f, true,  110.0f,
      {  90.0f, 95.0f,  85.0f }, { true,  true,  false }, { 4,  4, 10  }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.8f }, { 0, 0, 2 }, { 1, 9, 9 } },
    { "Wide Side Shimmer",       "Stereo",     0, 7, 180.0f, 2400.0f,  8.0f, true,  120.0f,
      {  95.0f, 55.0f,  75.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 12.0f }, { 1.5f, 1.5f, 1.5f }, { 1, 0, 2 }, { 1, 4, 6 } },
    { "Tight Bass + Crisp Top",  "Bass",       0, 7, 150.0f, 3200.0f, 10.0f, true,  120.0f,
      { 100.0f, 35.0f,   0.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, { 0, 0, 0 }, { 2, 4, 10 } },
    { "House Groove Pump",       "Pump",       0, 7, 190.0f, 2800.0f,  8.0f, true,  120.0f,
      { 100.0f, 80.0f,  45.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, { 0, 0, 0 }, { 0, 0, 2 } },
    { "Audio Trigger Kick",      "Sidechain",  2, 7, 180.0f, 2500.0f,  4.0f, true,  120.0f,
      { 100.0f, 70.0f,  20.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.2f, 1.2f, 1.2f }, { 0, 0, 0 }, { 2, 2, 4 } },
    { "MIDI Triggered 3-Band",   "Sidechain",  1, 7, 180.0f, 2500.0f,  4.0f, false, 120.0f,
      { 100.0f, 80.0f,  40.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.2f, 1.2f, 1.2f }, { 0, 0, 0 }, { 0, 2, 4 } },
    { "Init Neutral",            "Utility",    0, 7, 180.0f, 2500.0f,  8.0f, false, 120.0f,
      {   0.0f,  0.0f,   0.0f }, { true,  true,  true  }, { 7,  7,  7  }, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, { 0, 0, 0 }, { 0, 0, 0 } }
}};

inline constexpr int kInitPresetIndex = 11;

inline void applyPreset(juce::AudioProcessorValueTreeState& state,
                        std::array<DuckCurve, 3>& outBandCurves,
                        int index)
{
    const int clamped = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& pr = kFactoryPresets[static_cast<size_t>(clamped)];
    using namespace NMBDuck::params;

    nbundle::dsp::setParamPlain(state, kPower,          1.0f);
    nbundle::dsp::setParamPlain(state, kTriggerMode,    static_cast<float>(pr.triggerMode));
    nbundle::dsp::setParamPlain(state, kGlobalRate,     static_cast<float>(pr.globalRate));
    nbundle::dsp::setParamPlain(state, kFadeMs,         pr.fadeMs);
    nbundle::dsp::setParamPlain(state, kMix,            100.0f);
    nbundle::dsp::setParamPlain(state, kOutputDb,       0.0f);
    nbundle::dsp::setParamPlain(state, kDelta,          0.0f);
    nbundle::dsp::setParamPlain(state, kBassMono,       pr.bassMono ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(state, kBassMonoFreq,   pr.bassMonoFreq);
    nbundle::dsp::setParamPlain(state, kXoverLowHz,     pr.xoverLowHz);
    nbundle::dsp::setParamPlain(state, kXoverHighHz,    pr.xoverHighHz);
    nbundle::dsp::setParamPlain(state, kScThreshold,    -18.0f);
    nbundle::dsp::setParamPlain(state, kScHoldMs,       60.0f);
    nbundle::dsp::setParamPlain(state, kScLookaheadMs,  0.0f);
    nbundle::dsp::setParamPlain(state, kScGainDb,       0.0f);
    nbundle::dsp::setParamPlain(state, kScFilter,       0.0f);
    nbundle::dsp::setParamPlain(state, kScFreqHz,       150.0f);
    nbundle::dsp::setParamPlain(state, kScQ,            0.71f);
    nbundle::dsp::setParamPlain(state, kScListen,       0.0f);
    nbundle::dsp::setParamPlain(state, kEnvReleaseMs,   85.0f);

    for (int b = 0; b < NMBDuck::params::kNumBands; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        nbundle::dsp::setParamPlain(state, kBandDepth[bs],    pr.depth[bs]);
        nbundle::dsp::setParamPlain(state, kBandRateLink[bs], pr.rateLink[bs] ? 1.0f : 0.0f);
        nbundle::dsp::setParamPlain(state, kBandRate[bs],     static_cast<float>(pr.rate[bs]));
        nbundle::dsp::setParamPlain(state, kBandOffset[bs],   pr.offset[bs]);
        nbundle::dsp::setParamPlain(state, kBandSmooth[bs],   pr.smooth[bs]);
        nbundle::dsp::setParamPlain(state, kBandGainDb[bs],   0.0f);
        nbundle::dsp::setParamPlain(state, kBandChMode[bs],   static_cast<float>(pr.chMode[bs]));
        nbundle::dsp::setParamPlain(state, kBandBypass[bs],   0.0f);
        nbundle::dsp::setParamPlain(state, kBandSolo[bs],     0.0f);
        outBandCurves[bs] = DuckCurve::fromShape(pr.shapeIdx[bs]);
    }
}
} // namespace NMBDuck::presets

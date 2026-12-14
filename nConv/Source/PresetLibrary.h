#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NConv::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    int   irBank;
    float preDelay;
    float irTrim;
    float decay;
    bool  reverse;
    float hpf;
    float lpf;
    float width;
    float mix;
    bool  killDry;
    float output;
};

inline constexpr std::array<PresetSpec, 14> kFactoryPresets {{
    // Acoustic Spaces
    {
        "Real Concert Hall", "Acoustic Spaces",
        1, 22.0f, 100.0f, 100.0f, false, 70.0f, 12500.0f, 120.0f, 38.0f, false, 0.0f
    },
    {
        "Tight Drum Room IR", "Acoustic Spaces",
        0, 6.0f, 82.0f, 88.0f, false, 85.0f, 11000.0f, 108.0f, 34.0f, false, 0.0f
    },
    {
        "Scoring Stage Wide", "Acoustic Spaces",
        1, 34.0f, 100.0f, 95.0f, false, 60.0f, 10500.0f, 145.0f, 44.0f, false, 0.0f
    },
    {
        "Dry Booth Ambience", "Acoustic Spaces",
        0, 2.0f, 55.0f, 70.0f, false, 110.0f, 9500.0f, 90.0f, 24.0f, false, 0.0f
    },

    // Plates & Springs
    {
        "Vocal EMT Plate", "Plates & Springs",
        2, 18.0f, 92.0f, 90.0f, false, 140.0f, 14500.0f, 115.0f, 32.0f, false, 0.0f
    },
    {
        "Bright Gold Plate", "Plates & Springs",
        2, 14.0f, 100.0f, 100.0f, false, 110.0f, 18000.0f, 130.0f, 36.0f, false, 0.0f
    },
    {
        "Vintage Spring Verb", "Plates & Springs",
        3, 4.0f, 90.0f, 92.0f, false, 160.0f, 6500.0f, 95.0f, 40.0f, false, 0.0f
    },
    {
        "Surf Drip Tank", "Plates & Springs",
        3, 0.0f, 100.0f, 100.0f, false, 130.0f, 7800.0f, 110.0f, 48.0f, false, 0.0f
    },

    // Guitar & Bass Cabinets
    {
        "4x12 Guitar Cab Raw", "Cabinets",
        4, 0.0f, 100.0f, 100.0f, false, 75.0f, 8500.0f, 100.0f, 100.0f, true, 0.0f
    },
    {
        "1x12 Tweed Cab", "Cabinets",
        5, 0.0f, 100.0f, 100.0f, false, 85.0f, 7500.0f, 95.0f, 100.0f, true, 0.0f
    },
    {
        "Bass 8x10 Cab", "Cabinets",
        6, 0.0f, 100.0f, 100.0f, false, 35.0f, 6200.0f, 85.0f, 100.0f, true, 0.0f
    },

    // Creative & Reverse
    {
        "Bloom Reverse Swell", "Creative & Reverse",
        7, 15.0f, 100.0f, 100.0f, false, 120.0f, 13500.0f, 140.0f, 52.0f, false, 0.0f
    },
    {
        "Reverse Hall Ghost", "Creative & Reverse",
        1, 10.0f, 75.0f, 85.0f, true, 130.0f, 9800.0f, 135.0f, 48.0f, false, 0.0f
    },
    {
        "Backwards Plate", "Creative & Reverse",
        2, 8.0f, 68.0f, 80.0f, true, 150.0f, 12000.0f, 125.0f, 45.0f, false, 0.0f
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index, bool /*undoable*/)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];
    const bool mixLocked = nbundle::dsp::loadBool(apvts, params::kMixLock, false);

    nbundle::dsp::setParamPlain(apvts, params::kPower,        1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kIrBank,       static_cast<float>(p.irBank));
    nbundle::dsp::setParamPlain(apvts, params::kIrBankB,      2.0f);
    nbundle::dsp::setParamPlain(apvts, params::kIrBlend,      0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kIrAutoNorm,   0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kPreDelay,     p.preDelay);
    nbundle::dsp::setParamPlain(apvts, params::kPreDelaySync, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kPreDelayDiv,  3.0f);
    nbundle::dsp::setParamPlain(apvts, params::kIrStart,      0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kIrTrim,       p.irTrim);
    nbundle::dsp::setParamPlain(apvts, params::kIrAttack,     0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kIrStretch,    1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDecay,        p.decay);
    nbundle::dsp::setParamPlain(apvts, params::kReverse,      p.reverse ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kHpf,          p.hpf);
    nbundle::dsp::setParamPlain(apvts, params::kEqLowGain,    0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEqMidGain,    0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEqHighGain,   0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kLpf,          p.lpf);
    nbundle::dsp::setParamPlain(apvts, params::kWidth,        p.width);
    nbundle::dsp::setParamPlain(apvts, params::kTailMod,      0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDuck,         0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kExtSc,        0.0f);
    if (!mixLocked)
    {
        nbundle::dsp::setParamPlain(apvts, params::kMix,      p.mix);
        nbundle::dsp::setParamPlain(apvts, params::kKillDry,  p.killDry ? 1.0f : 0.0f);
    }
    nbundle::dsp::setParamPlain(apvts, params::kOutput,       p.output);
}
} // namespace NConv::presets

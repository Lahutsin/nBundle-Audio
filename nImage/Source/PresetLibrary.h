#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NImage::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    float xoverLow;
    float xoverHigh;
    bool monoMaker;
    float monoMakerFreq;
    float stereoize;
    float lowWidth;
    float lowPan;
    float midWidth;
    float midPan;
    float highWidth;
    float highPan;
    float output;
};

inline constexpr std::array<PresetSpec, 14> kFactoryPresets {{
    // Mastering (4)
    {
        "Master Clean Tight Low", "Mastering",
        180.0f, 3200.0f, true, 110.0f, 0.0f,
        65.0f, 0.0f, 106.0f, 0.0f, 122.0f, 0.0f, 0.0f
    },
    {
        "Neutral Reference", "Mastering",
        200.0f, 2800.0f, false, 100.0f, 0.0f,
        100.0f, 0.0f, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f
    },
    {
        "Airy Master Polish", "Mastering",
        160.0f, 3600.0f, true, 90.0f, 12.0f,
        80.0f, 0.0f, 104.0f, 0.0f, 138.0f, 0.0f, 0.0f
    },
    {
        "Focused Center Mix", "Mastering",
        220.0f, 2600.0f, true, 130.0f, 0.0f,
        40.0f, 0.0f, 88.0f, 0.0f, 115.0f, 0.0f, 0.0f
    },

    // Mix Bus & Vocals (4)
    {
        "Wide Vocal Bus", "Mix Bus & Vocals",
        240.0f, 3400.0f, true, 120.0f, 28.0f,
        55.0f, 0.0f, 118.0f, 0.0f, 142.0f, 0.0f, 0.0f
    },
    {
        "Drum Overhead Glue", "Mix Bus & Vocals",
        280.0f, 2400.0f, true, 140.0f, 0.0f,
        75.0f, 0.0f, 112.0f, 0.0f, 128.0f, 0.0f, 0.0f
    },
    {
        "Tight Bass & Wide Tops", "Mix Bus & Vocals",
        150.0f, 2200.0f, true, 125.0f, 15.0f,
        20.0f, 0.0f, 108.0f, 0.0f, 148.0f, 0.0f, 0.0f
    },
    {
        "Lo-Fi Mono Center", "Mix Bus & Vocals",
        300.0f, 2000.0f, true, 180.0f, 0.0f,
        0.0f, 0.0f, 45.0f, 0.0f, 70.0f, 0.0f, 0.0f
    },

    // Mono-to-Stereo & Synth (4)
    {
        "Mono Synth to Stereo", "Mono-to-Stereo",
        190.0f, 2600.0f, true, 110.0f, 68.0f,
        45.0f, 0.0f, 130.0f, 0.0f, 155.0f, 0.0f, 0.0f
    },
    {
        "Acoustic Guitar Spread", "Mono-to-Stereo",
        220.0f, 3000.0f, true, 100.0f, 52.0f,
        65.0f, 0.0f, 124.0f, 0.0f, 136.0f, 0.0f, 0.0f
    },
    {
        "Lush Pad Dimension", "Mono-to-Stereo",
        160.0f, 2400.0f, true, 85.0f, 82.0f,
        70.0f, 0.0f, 145.0f, 0.0f, 165.0f, 0.0f, 0.0f
    },
    {
        "Piano Concert Width", "Mono-to-Stereo",
        180.0f, 2800.0f, true, 90.0f, 36.0f,
        85.0f, -6.0f, 116.0f, 0.0f, 132.0f, 6.0f, 0.0f
    },

    // Electronic & Club (2)
    {
        "EDM Sub Mono + Air", "Electronic & Club",
        140.0f, 3200.0f, true, 135.0f, 24.0f,
        0.0f, 0.0f, 118.0f, 0.0f, 160.0f, 0.0f, 0.0f
    },
    {
        "Club Sub Anchor", "Electronic & Club",
        120.0f, 2500.0f, true, 150.0f, 10.0f,
        0.0f, 0.0f, 105.0f, 0.0f, 135.0f, 0.0f, 0.0f
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& state, int index, bool /*preserveMix*/ = false)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(state, params::kPower, 1.0f);
    nbundle::dsp::setParamPlain(state, params::kXoverLow, p.xoverLow);
    nbundle::dsp::setParamPlain(state, params::kXoverHigh, p.xoverHigh);
    nbundle::dsp::setParamPlain(state, params::kMonoMaker, p.monoMaker ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(state, params::kMonoMakerFreq, p.monoMakerFreq);
    nbundle::dsp::setParamPlain(state, params::kStereoize, p.stereoize);
    nbundle::dsp::setParamPlain(state, params::kLowWidth, p.lowWidth);
    nbundle::dsp::setParamPlain(state, params::kLowPan, p.lowPan);
    nbundle::dsp::setParamPlain(state, params::kLowSolo, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kMidWidth, p.midWidth);
    nbundle::dsp::setParamPlain(state, params::kMidPan, p.midPan);
    nbundle::dsp::setParamPlain(state, params::kMidSolo, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kHighWidth, p.highWidth);
    nbundle::dsp::setParamPlain(state, params::kHighPan, p.highPan);
    nbundle::dsp::setParamPlain(state, params::kHighSolo, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kDynWidth, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kStereoizeMode, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kCorrGuard, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kOutput, p.output);
}
} // namespace NImage::presets

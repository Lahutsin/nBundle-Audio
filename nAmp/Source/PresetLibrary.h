#pragma once

#include <array>
#include <algorithm>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NAmp::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    float input;
    float gateThresh;
    bool  odOn;
    float odDrive;
    float odTone;
    float odLevel;
    int   ampModel;
    float gain;
    float bass;
    float mid;
    float treble;
    float presence;
    float depth;
    float master;
    bool  bright;
    bool  cabOn;
    int   cabA;
    int   cabB;
    float cabBlend;
    float cabAHpf;
    float cabALpf;
    float cabBHpf;
    float cabBLpf;
    float cabAir;
    bool  cabBPhase;
    float roomMix;
    float output;
};

inline constexpr std::array<PresetSpec, 16> kFactoryPresets {{
    // 0: American Sparkle Clean
    {
        "American Sparkle Clean", "Clean",
        0.0f, -74.0f, false, 20.0f, 55.0f, 55.0f,
        0, 3.2f, 5.2f, 4.4f, 6.4f, 5.8f, 4.8f, 5.6f, true,
        true, 2, 3, 22.0f, 70.0f, 12500.0f, 80.0f, 11000.0f, 42.0f, false, 24.0f, 0.0f
    },
    // 1: Jazz Warm Neck
    {
        "Jazz Warm Neck", "Clean",
        0.0f, -76.0f, false, 15.0f, 40.0f, 50.0f,
        0, 2.4f, 6.0f, 5.6f, 3.4f, 3.8f, 5.4f, 5.2f, false,
        true, 3, 2, 18.0f, 65.0f, 6800.0f, 75.0f, 7200.0f, 25.0f, false, 20.0f, 0.5f
    },
    // 2: Edge of Breakup
    {
        "Edge of Breakup", "Clean",
        0.5f, -72.0f, false, 25.0f, 55.0f, 55.0f,
        3, 4.8f, 4.8f, 5.8f, 6.0f, 5.6f, 4.8f, 6.5f, false,
        true, 3, 1, 30.0f, 75.0f, 10200.0f, 85.0f, 9200.0f, 35.0f, false, 22.0f, 0.0f
    },
    // 3: Brit Plexi Crunch
    {
        "Brit Plexi Crunch", "Crunch",
        0.0f, -64.0f, false, 35.0f, 58.0f, 60.0f,
        1, 6.2f, 5.2f, 6.4f, 5.8f, 5.8f, 5.2f, 7.2f, true,
        true, 1, 0, 25.0f, 82.0f, 9200.0f, 85.0f, 8800.0f, 32.0f, false, 18.0f, -0.5f
    },
    // 4: Classic Rock Rhythm
    {
        "Classic Rock Rhythm", "Crunch",
        0.0f, -60.0f, false, 30.0f, 55.0f, 60.0f,
        1, 6.8f, 5.6f, 6.0f, 6.2f, 6.0f, 5.8f, 6.6f, false,
        true, 0, 1, 45.0f, 85.0f, 9000.0f, 80.0f, 8600.0f, 28.0f, false, 16.0f, -0.5f
    },
    // 5: 80s Lead Sustain
    {
        "80s Lead Sustain", "Crunch",
        0.5f, -54.0f, true, 52.0f, 62.0f, 74.0f,
        1, 7.4f, 4.6f, 6.8f, 6.4f, 6.5f, 5.5f, 6.8f, true,
        true, 0, 1, 30.0f, 95.0f, 9800.0f, 90.0f, 9000.0f, 38.0f, false, 28.0f, -1.0f
    },
    // 6: Modern Metal Tight
    {
        "Modern Metal Tight", "High-Gain",
        0.0f, -46.0f, false, 25.0f, 60.0f, 72.0f,
        2, 7.2f, 5.4f, 4.4f, 6.4f, 6.2f, 6.4f, 5.8f, false,
        true, 0, 1, 20.0f, 92.0f, 8600.0f, 95.0f, 8200.0f, 22.0f, false, 10.0f, -1.0f
    },
    // 7: Djent Boosted Gate
    {
        "Djent Boosted Gate", "High-Gain",
        0.0f, -42.0f, true, 18.0f, 68.0f, 82.0f,
        2, 6.8f, 4.6f, 5.8f, 6.8f, 6.8f, 5.6f, 5.4f, true,
        true, 0, 1, 15.0f, 108.0f, 9200.0f, 105.0f, 8600.0f, 24.0f, false, 8.0f, -1.0f
    },
    // 8: Shoegaze Room Clean
    {
        "Shoegaze Room Clean", "Clean",
        0.0f, -78.0f, false, 20.0f, 55.0f, 55.0f,
        0, 3.8f, 4.8f, 5.2f, 6.6f, 6.2f, 4.6f, 6.0f, true,
        true, 2, 3, 40.0f, 85.0f, 13000.0f, 90.0f, 11800.0f, 55.0f, false, 52.0f, 0.0f
    },
    // 9: Boutique AC Chime
    {
        "Boutique AC Chime", "Clean",
        0.0f, -72.0f, false, 20.0f, 60.0f, 55.0f,
        3, 4.2f, 4.6f, 5.4f, 6.8f, 6.6f, 4.5f, 6.2f, true,
        true, 3, 2, 28.0f, 75.0f, 11800.0f, 80.0f, 12200.0f, 44.0f, false, 26.0f, 0.0f
    },
    // 10: Blues Driver Grit
    {
        "Blues Driver Grit", "Crunch",
        0.0f, -66.0f, true, 58.0f, 52.0f, 68.0f,
        0, 4.4f, 5.4f, 6.2f, 5.6f, 5.4f, 5.0f, 6.4f, false,
        true, 2, 3, 35.0f, 78.0f, 9200.0f, 82.0f, 8800.0f, 34.0f, false, 22.0f, -0.5f
    },
    // 11: Funky Clean Comp
    {
        "Funky Clean Comp", "Clean",
        1.0f, -68.0f, false, 15.0f, 60.0f, 55.0f,
        0, 2.8f, 4.4f, 5.0f, 6.8f, 6.6f, 4.2f, 6.4f, true,
        true, 2, 3, 15.0f, 95.0f, 13500.0f, 90.0f, 12000.0f, 46.0f, false, 14.0f, 0.0f
    },
    // 12: SVT Rock Bass
    {
        "SVT Rock Bass", "Bass",
        0.0f, -66.0f, false, 25.0f, 50.0f, 55.0f,
        4, 5.4f, 6.2f, 5.8f, 5.4f, 5.4f, 6.2f, 6.2f, false,
        true, 4, 5, 25.0f, 40.0f, 7200.0f, 40.0f, 5600.0f, 20.0f, false, 10.0f, 0.0f
    },
    // 13: Modern P-Bass Grind
    {
        "Modern P-Bass Grind", "Bass",
        0.5f, -56.0f, true, 34.0f, 58.0f, 66.0f,
        4, 6.4f, 6.0f, 6.4f, 6.2f, 6.2f, 6.0f, 6.5f, true,
        true, 4, 5, 35.0f, 42.0f, 8400.0f, 40.0f, 6200.0f, 26.0f, false, 12.0f, -0.5f
    },
    // 14: Sub Vintage 1x15 Bass
    {
        "Sub Vintage 1x15 Bass", "Bass",
        0.0f, -72.0f, false, 15.0f, 45.0f, 50.0f,
        4, 4.2f, 7.0f, 4.6f, 4.0f, 4.2f, 7.2f, 5.8f, false,
        true, 5, 4, 15.0f, 40.0f, 4800.0f, 42.0f, 5400.0f, 16.0f, false, 14.0f, 0.5f
    },
    // 15: DI Raw (Cab Off)
    {
        "DI Raw (Cab Off)", "Utility",
        0.0f, -68.0f, false, 30.0f, 55.0f, 60.0f,
        1, 5.8f, 5.0f, 5.5f, 5.5f, 5.0f, 5.0f, 5.5f, false,
        false, 0, 1, 0.0f, 75.0f, 9500.0f, 80.0f, 8800.0f, 30.0f, false, 0.0f, -2.0f
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index, bool /*undoable*/)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,      1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kInput,      p.input);
    nbundle::dsp::setParamPlain(apvts, params::kGateThresh, p.gateThresh);
    nbundle::dsp::setParamPlain(apvts, params::kOdOn,       p.odOn ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kOdDrive,    p.odDrive);
    nbundle::dsp::setParamPlain(apvts, params::kOdTone,     p.odTone);
    nbundle::dsp::setParamPlain(apvts, params::kOdLevel,    p.odLevel);
    nbundle::dsp::setParamPlain(apvts, params::kAmpModel,   static_cast<float>(p.ampModel));
    nbundle::dsp::setParamPlain(apvts, params::kGain,       p.gain);
    nbundle::dsp::setParamPlain(apvts, params::kBass,       p.bass);
    nbundle::dsp::setParamPlain(apvts, params::kMid,        p.mid);
    nbundle::dsp::setParamPlain(apvts, params::kTreble,     p.treble);
    nbundle::dsp::setParamPlain(apvts, params::kPresence,   p.presence);
    nbundle::dsp::setParamPlain(apvts, params::kDepth,      p.depth);
    nbundle::dsp::setParamPlain(apvts, params::kMaster,     p.master);
    nbundle::dsp::setParamPlain(apvts, params::kBright,     p.bright ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kCabOn,      p.cabOn ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kCabA,       static_cast<float>(p.cabA));
    nbundle::dsp::setParamPlain(apvts, params::kCabB,       static_cast<float>(p.cabB));
    nbundle::dsp::setParamPlain(apvts, params::kCabBlend,   p.cabBlend);
    nbundle::dsp::setParamPlain(apvts, params::kCabAHpf,    p.cabAHpf);
    nbundle::dsp::setParamPlain(apvts, params::kCabALpf,    p.cabALpf);
    nbundle::dsp::setParamPlain(apvts, params::kCabBHpf,    p.cabBHpf);
    nbundle::dsp::setParamPlain(apvts, params::kCabBLpf,    p.cabBLpf);
    nbundle::dsp::setParamPlain(apvts, params::kCabAir,     p.cabAir);
    nbundle::dsp::setParamPlain(apvts, params::kCabBPhase,  p.cabBPhase ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRoomMix,    p.roomMix);
    nbundle::dsp::setParamPlain(apvts, params::kOutput,     p.output);
}
} // namespace NAmp::presets

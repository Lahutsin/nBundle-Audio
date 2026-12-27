#pragma once

#include <array>
#include "NBundleTube.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace NMBComp::params
{
inline constexpr int kNumBands = 4;
inline constexpr int kPhaseModeCount = 2;
inline constexpr int kBandModeCount = 3;

enum PhaseMode
{
    kMinPhase = 0,
    kLinPhase = 1
};

enum BandChannelMode
{
    kStereo = 0,
    kMid    = 1,
    kSide   = 2
};

inline constexpr std::array<nbundle::tube::Ids, kNumBands> kTube {{
    { "b1_tubeMode", "b1_tubeVoice", "b1_tubeDrive", "b1_tubeHeadroom", "b1_tubeBalance", "b1_tubeInputIron", "b1_tubeOutputIron", "b1_tubeNfb", "b1_tubeTran" },
    { "b2_tubeMode", "b2_tubeVoice", "b2_tubeDrive", "b2_tubeHeadroom", "b2_tubeBalance", "b2_tubeInputIron", "b2_tubeOutputIron", "b2_tubeNfb", "b2_tubeTran" },
    { "b3_tubeMode", "b3_tubeVoice", "b3_tubeDrive", "b3_tubeHeadroom", "b3_tubeBalance", "b3_tubeInputIron", "b3_tubeOutputIron", "b3_tubeNfb", "b3_tubeTran" },
    { "b4_tubeMode", "b4_tubeVoice", "b4_tubeDrive", "b4_tubeHeadroom", "b4_tubeBalance", "b4_tubeInputIron", "b4_tubeOutputIron", "b4_tubeNfb", "b4_tubeTran" }
}};

// Global parameters
inline constexpr const char* kPower      = "power";
inline constexpr const char* kPhaseMode  = "phaseMode";
inline constexpr const char* kXover1     = "xover1";
inline constexpr const char* kXover2     = "xover2";
inline constexpr const char* kXover3     = "xover3";
inline constexpr const char* kOtt        = "ott";
inline constexpr const char* kAutoRel    = "autoRel";
inline constexpr const char* kLookahead  = "lookahead";
inline constexpr const char* kStereoLink = "stereoLink";
inline constexpr const char* kExtSc      = "extSc";
inline constexpr const char* kMix        = "mix";
inline constexpr const char* kAutoGain   = "autoGain";
inline constexpr const char* kInGain     = "inGain";
inline constexpr const char* kOutGain    = "outGain";
inline constexpr const char* kDelta      = "delta";

struct BandParamIds
{
    const char* thresh;
    const char* ratio;
    const char* knee;
    const char* range;
    const char* upThresh;
    const char* upAmount;
    const char* attack;
    const char* release;
    const char* makeup;
    const char* solo;
    const char* bypass;
    const char* mode;
};

inline constexpr std::array<BandParamIds, kNumBands> kBandIds {{
    { "b1_thresh", "b1_ratio", "b1_knee", "b1_range", "b1_upThresh", "b1_upAmount",
      "b1_attack", "b1_release", "b1_makeup", "b1_solo", "b1_bypass", "b1_mode" },
    { "b2_thresh", "b2_ratio", "b2_knee", "b2_range", "b2_upThresh", "b2_upAmount",
      "b2_attack", "b2_release", "b2_makeup", "b2_solo", "b2_bypass", "b2_mode" },
    { "b3_thresh", "b3_ratio", "b3_knee", "b3_range", "b3_upThresh", "b3_upAmount",
      "b3_attack", "b3_release", "b3_makeup", "b3_solo", "b3_bypass", "b3_mode" },
    { "b4_thresh", "b4_ratio", "b4_knee", "b4_range", "b4_upThresh", "b4_upAmount",
      "b4_attack", "b4_release", "b4_makeup", "b4_solo", "b4_bypass", "b4_mode" }
}};

inline constexpr std::array<const char*, kNumBands> kBandShortNames {
    "LOW", "LMF", "HMF", "HIGH"
};

inline constexpr std::array<const char*, kNumBands> kBandLongNames {
    "LOW", "LOW-MID", "HIGH-MID", "HIGH"
};

inline constexpr std::array<const char*, kPhaseModeCount> kPhaseModeNames {
    "MIN", "LIN"
};

inline constexpr std::array<const char*, kBandModeCount> kBandModeNames {
    "ST", "MID", "SIDE"
};

inline constexpr std::array<float, kNumBands> kDefaultAttackMs  { 15.0f, 10.0f, 6.0f, 3.0f };
inline constexpr std::array<float, kNumBands> kDefaultReleaseMs { 160.0f, 120.0f, 90.0f, 60.0f };

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    auto addBool = [&](const char* id, const juce::String& name, bool defVal)
    {
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defVal));
    };

    auto addChoice = [&](const char* id, const juce::String& name, const juce::StringArray& choices, int defIdx)
    {
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defIdx));
    };

    auto addFloat = [&](const char* id, const juce::String& name, float minV, float maxV, float step, float skew, float defV)
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name, range, defV));
    };

    addBool(kPower, "Power", true);
    addChoice(kPhaseMode, "Phase Mode", juce::StringArray { "MIN", "LIN" }, kMinPhase);

    addFloat(kXover1,     "Crossover 1",   40.0f,   500.0f,  1.0f,  0.40f,  140.0f);
    addFloat(kXover2,     "Crossover 2",  250.0f,  3500.0f,  1.0f,  0.40f, 1000.0f);
    addFloat(kXover3,     "Crossover 3", 1500.0f, 14000.0f,  1.0f,  0.40f, 5500.0f);

    addFloat(kOtt,        "OTT Depth",      0.0f,   100.0f,  0.1f,  1.00f,    0.0f);
    addBool(kAutoRel,     "Auto Release", true);
    addFloat(kLookahead,  "Lookahead",      0.0f,    10.0f,  0.05f, 1.00f,    0.0f);
    addFloat(kStereoLink, "Stereo Link",    0.0f,   100.0f,  0.1f,  1.00f,  100.0f);
    addBool(kExtSc,       "Ext Sidechain", false);
    addFloat(kMix,        "Mix",            0.0f,   100.0f,  0.1f,  1.00f,  100.0f);
    addBool(kAutoGain,    "Auto-Gain",     false);
    addFloat(kInGain,     "Input Gain",   -18.0f,    18.0f,  0.1f,  1.00f,    0.0f);
    addFloat(kOutGain,    "Output Gain",  -18.0f,    18.0f,  0.1f,  1.00f,    0.0f);
    addBool(kDelta,       "Delta",         false);

    const juce::StringArray bandModeChoices { "ST", "MID", "SIDE" };
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto& ids = kBandIds[static_cast<size_t>(b)];
        const juce::String pfx = juce::String("Band ") + juce::String(b + 1) + " ";

        addFloat(ids.thresh,   pfx + "Threshold", -60.0f,    0.0f,  0.1f,  1.00f, -18.0f);
        addFloat(ids.ratio,    pfx + "Ratio",       1.0f,   20.0f,  0.05f, 0.45f,   2.5f);
        addFloat(ids.knee,     pfx + "Knee",        0.0f,   18.0f,  0.1f,  1.00f,   6.0f);
        addFloat(ids.range,    pfx + "Range",       0.0f,   36.0f,  0.1f,  1.00f,  18.0f);
        addFloat(ids.upThresh, pfx + "Up Thresh", -60.0f,   -6.0f,  0.1f,  1.00f, -36.0f);
        addFloat(ids.upAmount, pfx + "Up Amount",   0.0f,  100.0f,  0.1f,  1.00f,   0.0f);
        addFloat(ids.attack,   pfx + "Attack",      0.1f,  150.0f,  0.05f, 0.38f, kDefaultAttackMs[static_cast<size_t>(b)]);
        addFloat(ids.release,  pfx + "Release",    10.0f, 1500.0f,  0.5f,  0.42f, kDefaultReleaseMs[static_cast<size_t>(b)]);
        addFloat(ids.makeup,   pfx + "Makeup",    -12.0f,   18.0f,  0.1f,  1.00f,   0.0f);
        addBool(ids.solo,      pfx + "Solo",      false);
        addBool(ids.bypass,    pfx + "Bypass",    false);
        addChoice(ids.mode,    pfx + "Mode",      bandModeChoices, kStereo);
    }

    // Keep the original parameter ordering and Audio Unit version hints intact.
    for (size_t b = 0; b < kTube.size(); ++b)
        nbundle::tube::appendParameters(layout, kTube[b], juce::String(kBandShortNames[b]) + " Tube ", true);
    return { layout.begin(), layout.end() };
}
} // namespace NMBComp::params

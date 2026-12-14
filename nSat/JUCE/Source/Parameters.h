#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NSat::params
{
inline constexpr const char* power        = "power";
inline constexpr const char* model        = "model";
inline constexpr const char* multiband    = "multiband";
inline constexpr const char* lowXover     = "low_xover";
inline constexpr const char* highXover    = "high_xover";

inline constexpr const char* lowDrive     = "low_drive";
inline constexpr const char* lowLevel     = "low_level";
inline constexpr const char* lowSolo      = "low_solo";
inline constexpr const char* lowBypass    = "low_bypass";
inline constexpr const char* lowModel     = "low_model";

inline constexpr const char* midDrive     = "mid_drive";
inline constexpr const char* midLevel     = "mid_level";
inline constexpr const char* midSolo      = "mid_solo";
inline constexpr const char* midBypass    = "mid_bypass";
inline constexpr const char* midModel     = "mid_model";

inline constexpr const char* highDrive    = "high_drive";
inline constexpr const char* highLevel    = "high_level";
inline constexpr const char* highSolo     = "high_solo";
inline constexpr const char* highBypass   = "high_bypass";
inline constexpr const char* highModel    = "high_model";

inline constexpr const char* bias         = "bias";
inline constexpr const char* sag          = "sag";
inline constexpr const char* envDrive     = "env_drive";
inline constexpr const char* wowFlutter   = "wow_flutter";
inline constexpr const char* tone         = "tone";
inline constexpr const char* msBalance    = "ms_balance";
inline constexpr const char* preHpf       = "pre_hpf";
inline constexpr const char* postLpf      = "post_lpf";

inline constexpr const char* oversampling = "oversampling";
inline constexpr const char* autoGain     = "auto_gain";
inline constexpr const char* delta        = "delta";
inline constexpr const char* mix          = "mix";
inline constexpr const char* output       = "output";

inline constexpr int kModelCount = 7;
inline constexpr std::array<const char*, kModelCount> kModelNames {
    "TAPE 15", "TAPE 30", "TRIODE", "PENTODE", "XFMR", "SOFT CLIP", "HARD CLIP"
};

inline constexpr int kBandModelCount = 8;
inline constexpr std::array<const char*, kBandModelCount> kBandModelNames {
    "GLOBAL", "TAPE 15", "TAPE 30", "TRIODE", "PENTODE", "XFMR", "SOFT CLIP", "HARD CLIP"
};

inline constexpr int kOsCount = 3;
inline constexpr std::array<const char*, kOsCount> kOsNames {
    "1x", "2x", "4x"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto makeFloat = [](const char* id, const char* name, float minV, float maxV,
                        float defV, float step = 0.01f, float skew = 1.0f)
    {
        return std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float>(minV, maxV, step, skew), defV);
    };

    auto makeBool = [](const char* id, const char* name, bool defV)
    {
        return std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defV);
    };

    auto makeChoice = [](const char* id, const char* name, const juce::StringArray& choices, int defIdx)
    {
        return std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defIdx);
    };

    juce::StringArray modelChoices;
    for (const auto* n : kModelNames) modelChoices.add(n);

    juce::StringArray bandModelChoices;
    for (const auto* n : kBandModelNames) bandModelChoices.add(n);

    juce::StringArray osChoices;
    for (const auto* n : kOsNames) osChoices.add(n);

    p.push_back(makeBool(power, "Power", true));
    p.push_back(makeChoice(model, "Saturation Model", modelChoices, 0));
    p.push_back(makeBool(multiband, "Multiband", true));

    p.push_back(makeFloat(lowXover,  "Low Xover",  60.0f,   600.0f,  220.0f,  1.0f, 0.5f));
    p.push_back(makeFloat(highXover, "High Xover", 1200.0f, 8000.0f, 3200.0f, 1.0f, 0.5f));

    p.push_back(makeFloat(lowDrive,  "Low Drive",   0.0f, 100.0f, 32.0f, 0.1f));
    p.push_back(makeFloat(lowLevel,  "Low Level", -12.0f,  12.0f,  0.0f, 0.1f));
    p.push_back(makeBool(lowSolo,    "Low Solo",   false));
    p.push_back(makeBool(lowBypass,  "Low Bypass", false));
    p.push_back(makeChoice(lowModel, "Low Model",  bandModelChoices, 0));

    p.push_back(makeFloat(midDrive,  "Mid Drive",   0.0f, 100.0f, 38.0f, 0.1f));
    p.push_back(makeFloat(midLevel,  "Mid Level", -12.0f,  12.0f,  0.0f, 0.1f));
    p.push_back(makeBool(midSolo,    "Mid Solo",   false));
    p.push_back(makeBool(midBypass,  "Mid Bypass", false));
    p.push_back(makeChoice(midModel, "Mid Model",  bandModelChoices, 0));

    p.push_back(makeFloat(highDrive,  "High Drive",   0.0f, 100.0f, 25.0f, 0.1f));
    p.push_back(makeFloat(highLevel,  "High Level", -12.0f,  12.0f,  0.0f, 0.1f));
    p.push_back(makeBool(highSolo,    "High Solo",   false));
    p.push_back(makeBool(highBypass,  "High Bypass", false));
    p.push_back(makeChoice(highModel, "High Model",  bandModelChoices, 0));

    p.push_back(makeFloat(bias,       "Bias",        -100.0f, 100.0f,  12.0f, 0.1f));
    p.push_back(makeFloat(sag,        "Sag",            0.0f, 100.0f,   0.0f, 0.1f));
    p.push_back(makeFloat(envDrive,   "Dynamic Drive",-100.0f, 100.0f,  0.0f, 0.1f));
    p.push_back(makeFloat(wowFlutter, "Wow/Flutter",    0.0f, 100.0f,   8.0f, 0.1f));
    p.push_back(makeFloat(tone,       "Tone",          -6.0f,   6.0f,   0.0f, 0.05f));
    p.push_back(makeFloat(msBalance,  "M/S Balance", -100.0f, 100.0f,   0.0f, 0.1f));
    p.push_back(makeFloat(preHpf,     "Pre HPF",       20.0f, 300.0f,  20.0f, 1.0f, 0.5f));
    p.push_back(makeFloat(postLpf,    "Post LPF",    3000.0f, 20000.0f, 20000.0f, 10.0f, 0.5f));

    p.push_back(makeChoice(oversampling, "Oversampling", osChoices, 1));
    p.push_back(makeBool(autoGain, "Auto-Gain", true));
    p.push_back(makeBool(delta,    "Delta",     false));
    p.push_back(makeFloat(mix,     "Mix",        0.0f, 100.0f, 100.0f, 0.1f));
    p.push_back(makeFloat(output,  "Output",   -12.0f,  12.0f,   0.0f, 0.1f));

    return { p.begin(), p.end() };
}
} // namespace NSat::params

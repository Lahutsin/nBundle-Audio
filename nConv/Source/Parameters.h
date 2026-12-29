#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NConv::params
{
inline constexpr const char* kPower     = "power";
inline constexpr const char* kIrBank    = "irBank";
inline constexpr const char* kIrBankB   = "irBankB";
inline constexpr const char* kIrBlend   = "irBlend";
inline constexpr const char* kIrAutoNorm = "irAutoNorm";
inline constexpr const char* kPreDelay     = "preDelay";
inline constexpr const char* kPreDelaySync = "preDelaySync";
inline constexpr const char* kPreDelayDiv  = "preDelayDiv";
inline constexpr const char* kIrStart      = "irStart";
inline constexpr const char* kIrTrim       = "irTrim";
inline constexpr const char* kIrAttack     = "irAttack";
inline constexpr const char* kIrStretch    = "irStretch";
inline constexpr const char* kDecay        = "decay";
inline constexpr const char* kDecayLow     = "decayLow";
inline constexpr const char* kDecayHigh    = "decayHigh";
inline constexpr const char* kErSplitMs    = "erSplitMs";
inline constexpr const char* kErGainDb     = "erGainDb";
inline constexpr const char* kLateGainDb   = "lateGainDb";
inline constexpr const char* kReverse      = "reverse";
inline constexpr const char* kHpf          = "hpf";
inline constexpr const char* kEqLowGain    = "eqLowGain";
inline constexpr const char* kEqMidGain    = "eqMidGain";
inline constexpr const char* kEqHighGain   = "eqHighGain";
inline constexpr const char* kLpf          = "lpf";

inline constexpr double kEqLowFreqHz  = 220.0;
inline constexpr double kEqMidFreqHz  = 1200.0;
inline constexpr double kEqHighFreqHz = 4500.0;
inline constexpr double kEqShelfQ     = 0.70710678;
inline constexpr double kEqMidQ       = 1.0;
inline constexpr const char* kWidth        = "width";
inline constexpr const char* kTailMod      = "tailMod";
inline constexpr const char* kDuck         = "duck";
inline constexpr const char* kExtSc        = "extSc";
inline constexpr const char* kMix          = "mix";
inline constexpr const char* kMixLock      = "mixLock";
inline constexpr const char* kKillDry      = "killDry";
inline constexpr const char* kOutput       = "output";

inline constexpr int kPreDelayDivCount = 10;

inline const std::array<const char*, kPreDelayDivCount> kPreDelayDivNames {
    "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4"
};

inline constexpr std::array<double, kPreDelayDivCount> kPreDelayDivBeats {
    0.0625, 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0
};

inline constexpr int kIrBankCount = 8;

inline const std::array<const char*, kIrBankCount> kIrBankNames {
    "Studio Room",
    "Concert Hall",
    "EMT Plate",
    "Spring Tank",
    "4x12 V30 Cab",
    "1x12 Tweed Cab",
    "Bass 8x10 Cab",
    "Reverse Swell"
};

inline const std::array<const char*, kIrBankCount> kIrBankShortNames {
    "STUDIO ROOM",
    "CONCERT HALL",
    "EMT PLATE",
    "SPRING TANK",
    "4x12 V30 CAB",
    "1x12 TWEED",
    "BASS 8x10",
    "REV SWELL"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    auto addBool = [&](const char* id, const char* name, bool defVal)
    {
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defVal));
    };

    auto addChoice = [&](const char* id, const char* name, const juce::StringArray& choices, int defIdx)
    {
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defIdx));
    };

    auto addFloat = [&](const char* id, const char* name, float minV, float maxV, float step, float skew, float defV)
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name, range, defV));
    };

    addBool(kPower, "Power", true);

    {
        juce::StringArray irChoices;
        for (auto* s : kIrBankNames)
            irChoices.add(s);
        addChoice(kIrBank,  "IR Bank",   irChoices, 1); // Concert Hall
        addChoice(kIrBankB, "IR Bank B", irChoices, 2); // EMT Plate
    }

    addFloat(kIrBlend,      "IR Blend",       0.0f,    100.0f,   0.5f,  1.0f,  0.0f);
    addBool (kIrAutoNorm,   "Auto Norm",      false);
    addFloat(kPreDelay,     "Pre-Delay",      0.0f,    250.0f,   0.1f,  0.60f, 12.0f);
    addBool (kPreDelaySync, "Pre-Delay Sync", false);
    {
        juce::StringArray divChoices;
        for (auto* s : kPreDelayDivNames)
            divChoices.add(s);
        addChoice(kPreDelayDiv, "Pre-Delay Div", divChoices, 3); // 1/16
    }
    addFloat(kIrStart,      "IR Start",       0.0f,    50.0f,    0.5f,  1.0f,  0.0f);
    addFloat(kIrTrim,       "IR Length",      10.0f,   100.0f,   0.5f,  1.0f,  100.0f);
    addFloat(kIrAttack,     "IR Attack",      0.0f,    200.0f,   0.5f,  0.60f, 0.0f);
    addFloat(kIrStretch,    "IR Stretch",     0.5f,    2.0f,     0.01f, 1.0f,  1.0f);
    addFloat(kDecay,        "Decay",          10.0f,   100.0f,   0.5f,  1.0f,  100.0f);
    addFloat(kDecayLow,     "Decay Low",      10.0f,   200.0f,   0.5f,  1.0f,  100.0f);
    addFloat(kDecayHigh,    "Decay High",     10.0f,   200.0f,   0.5f,  1.0f,  100.0f);
    addFloat(kErSplitMs,    "ER Split",       15.0f,   120.0f,   0.5f,  1.0f,   55.0f);
    addFloat(kErGainDb,     "ER Gain",       -24.0f,    12.0f,   0.1f,  1.0f,    0.0f);
    addFloat(kLateGainDb,   "Late Gain",     -24.0f,    12.0f,   0.1f,  1.0f,    0.0f);
    addBool (kReverse,      "Reverse IR",     false);
    addFloat(kHpf,          "HPF",            20.0f,   800.0f,   1.0f,  0.40f, 60.0f);
    addFloat(kEqLowGain,    "EQ Low",        -12.0f,   12.0f,    0.1f,  1.0f,  0.0f);
    addFloat(kEqMidGain,    "EQ Mid",        -12.0f,   12.0f,    0.1f,  1.0f,  0.0f);
    addFloat(kEqHighGain,   "EQ High",       -12.0f,   12.0f,    0.1f,  1.0f,  0.0f);
    addFloat(kLpf,          "LPF",            1000.0f, 20000.0f, 1.0f,  0.40f, 14000.0f);
    addFloat(kWidth,        "Width",          0.0f,    200.0f,   0.5f,  1.0f,  100.0f);
    addFloat(kTailMod,      "Tail Mod",       0.0f,    100.0f,   0.5f,  1.0f,  0.0f);
    addFloat(kDuck,         "Ducking",        0.0f,    100.0f,   0.5f,  1.0f,  0.0f);
    addBool (kExtSc,        "Ext Sidechain",  false);
    addFloat(kMix,          "Mix",            0.0f,    100.0f,   0.5f,  1.0f,  38.0f);
    addBool (kMixLock,      "Mix Lock",       false);
    addBool (kKillDry,      "Kill Dry",       false);
    addFloat(kOutput,       "Output",        -12.0f,   12.0f,    0.1f,  1.0f,  0.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NConv::params

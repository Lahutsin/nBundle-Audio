#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NPhase::params
{
inline constexpr const char* kPower        = "power";        // Master bypass (PDC-matched)
inline constexpr const char* kPhaseFix     = "phaseFix";     // Enable/disable phase linearizer
inline constexpr const char* kAmount       = "amount";       // 0 .. 100 %
inline constexpr const char* kTransparency = "transparency"; // 0 .. 100 % (Pre-Ring Guard)
inline constexpr const char* kLowLimitHz   = "lowLimitHz";   // 20 .. 250 Hz (protect sub from pre-ringing)
inline constexpr const char* kHighLimitHz  = "highLimitHz";  // 1000 .. 20000 Hz
inline constexpr const char* kCoherenceMin = "coherenceMin"; // 20 .. 95 % (coherence gate threshold)
inline constexpr const char* kQuality      = "quality";      // 0=FAST(1024), 1=STUDIO(2048), 2=MASTER(4096), 3=ULTRA(8192)
inline constexpr const char* kChannelMode  = "channelMode";  // 0=LINKED, 1=DUAL L/R, 2=M/S
inline constexpr const char* kAutoPolarity = "autoPolarity"; // Auto-correct 180 deg inversion
inline constexpr const char* kFixPdc       = "fixPdc";       // Report detected unreported plugin latency to DAW PDC
inline constexpr const char* kAutoLearn    = "autoLearn";    // Live music transfer-function learning
inline constexpr const char* kLockCurve    = "lockCurve";    // Freeze correction IR (static render)
inline constexpr const char* kMonitorMode  = "monitorMode";  // 0=FIXED, 1=RAW CHAIN, 2=DRY(PDC), 3=SUM, 4=DELTA
inline constexpr const char* kMix          = "mix";          // 0 .. 100 % parallel dry/wet
inline constexpr const char* kTrimDb       = "trimDb";       // -12 .. +12 dB output trim

inline constexpr int kQualityCount = 4;
inline constexpr std::array<const char*, kQualityCount> kQualityNames {
    "FAST 1024", "STUDIO 2048", "MASTER 4096", "ULTRA 8192"
};
inline constexpr std::array<int, kQualityCount> kQualityTapSizes {
    1024, 2048, 4096, 8192
};

inline constexpr int kChannelModeCount = 3;
inline constexpr std::array<const char*, kChannelModeCount> kChannelModeNames {
    "LINKED", "DUAL L/R", "M/S"
};

inline constexpr int kMonitorModeCount = 5;
inline constexpr std::array<const char*, kMonitorModeCount> kMonitorModeNames {
    "FIXED", "RAW CHAIN", "DRY", "SUM", "DELTA"
};

inline int firSizeForQuality(int qualityIndex) noexcept
{
    return kQualityTapSizes[static_cast<size_t>(std::clamp(qualityIndex, 0, kQualityCount - 1))];
}

inline int firLatencyForQuality(int qualityIndex) noexcept
{
    return firSizeForQuality(qualityIndex) / 2;
}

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

    addBool(kPower,        "Power",         true);
    addBool(kPhaseFix,     "Phase Fix",     true);
    addFloat(kAmount,      "Amount",         0.0f,   100.0f,  0.5f, 1.0f, 100.0f);
    addFloat(kTransparency,"Transparency",   0.0f,   100.0f,  0.5f, 1.0f,  60.0f);
    addFloat(kLowLimitHz,  "Low Limit",     20.0f,   250.0f,  1.0f, 0.45f, 40.0f);
    addFloat(kHighLimitHz, "High Limit",  1000.0f, 20000.0f, 10.0f, 0.40f, 20000.0f);
    addFloat(kCoherenceMin,"Coherence",     20.0f,    95.0f,  1.0f, 1.0f,  60.0f);
    addChoice(kQuality,    "Quality",      juce::StringArray { "FAST 1024", "STUDIO 2048", "MASTER 4096", "ULTRA 8192" }, 1);
    addChoice(kChannelMode,"Channel Mode", juce::StringArray { "LINKED", "DUAL L/R", "M/S" }, 0);
    addBool(kAutoPolarity, "Auto Polarity", true);
    addBool(kFixPdc,       "Auto Fix PDC",  true);
    addBool(kAutoLearn,    "Auto Learn",    true);
    addBool(kLockCurve,    "Lock Curve",    false);
    addChoice(kMonitorMode,"Monitor Mode", juce::StringArray { "FIXED", "RAW CHAIN", "DRY", "SUM", "DELTA" }, 0);
    addFloat(kMix,         "Mix",            0.0f,   100.0f,  0.1f, 1.0f, 100.0f);
    addFloat(kTrimDb,      "Trim",         -12.0f,    12.0f,  0.1f, 1.0f,   0.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NPhase::params

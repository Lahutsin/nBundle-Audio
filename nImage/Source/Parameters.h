#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace NImage::params
{
inline constexpr const char* kPower         = "power";

// Crossover & Mono Maker & Stereoize
inline constexpr const char* kXoverLow      = "xoverLow";
inline constexpr const char* kXoverHigh     = "xoverHigh";
inline constexpr const char* kMonoMaker     = "monoMaker";
inline constexpr const char* kMonoMakerFreq = "monoMakerFreq";
inline constexpr const char* kStereoize     = "stereoize";

// Per-Band Width, M/S Balance (Pan), Solo
inline constexpr const char* kLowWidth      = "lowWidth";
inline constexpr const char* kLowPan        = "lowPan";
inline constexpr const char* kLowSolo       = "lowSolo";

inline constexpr const char* kMidWidth      = "midWidth";
inline constexpr const char* kMidPan        = "midPan";
inline constexpr const char* kMidSolo       = "midSolo";

inline constexpr const char* kHighWidth     = "highWidth";
inline constexpr const char* kHighPan       = "highPan";
inline constexpr const char* kHighSolo      = "highSolo";

// Global Output & Monitoring
inline constexpr const char* kOutput        = "output";
inline constexpr const char* kMonoCheck     = "monoCheck";
inline constexpr const char* kDynWidth      = "dynWidth";

// Pro Mastering & Phase-Safety Extensions (100% preset-compatible defaults)
inline constexpr const char* kMonitorMode   = "monitorMode";   // 0=STEREO, 1=MONO, 2=SIDE, 3=LEFT, 4=RIGHT, 5=SWAP
inline constexpr const char* kCorrGuard     = "corrGuard";     // 0=OFF, 1=0.0, 2=+0.2, 3=+0.4
inline constexpr const char* kStereoizeMode = "stereoizeMode"; // 0=CLASSIC, 1=CLEAN
inline constexpr const char* kAutoGain      = "autoGain";      // false=OFF, true=ON

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    auto addBool = [&](const char* id, const char* name, bool defVal)
    {
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defVal));
    };

    auto addFloat = [&](const char* id, const char* name, float minV, float maxV, float step, float skew, float defV)
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name, range, defV));
    };

    auto addChoice = [&](const char* id, const char* name, const juce::StringArray& choices, int defIdx)
    {
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defIdx));
    };

    addBool(kPower, "Power", true);

    addFloat(kXoverLow,      "Xover Low",       60.0f,   500.0f,  1.0f, 0.55f, 200.0f);
    addFloat(kXoverHigh,     "Xover High",      1000.0f, 8000.0f, 1.0f, 0.55f, 2800.0f);
    addBool(kMonoMaker,      "Mono Maker",      false);
    addFloat(kMonoMakerFreq, "Mono Maker Freq", 20.0f,   250.0f,  1.0f, 0.65f, 100.0f);
    addFloat(kStereoize,     "Stereoize",       0.0f,    100.0f,  0.1f, 1.0f,  0.0f);

    addFloat(kLowWidth,      "Low Width",       0.0f,    200.0f,  0.1f, 1.0f,  100.0f);
    addFloat(kLowPan,        "Low Balance",     -100.0f, 100.0f,  0.1f, 1.0f,  0.0f);
    addBool(kLowSolo,        "Low Solo",        false);

    addFloat(kMidWidth,      "Mid Width",       0.0f,    200.0f,  0.1f, 1.0f,  100.0f);
    addFloat(kMidPan,        "Mid Balance",     -100.0f, 100.0f,  0.1f, 1.0f,  0.0f);
    addBool(kMidSolo,        "Mid Solo",        false);

    addFloat(kHighWidth,     "High Width",      0.0f,    200.0f,  0.1f, 1.0f,  100.0f);
    addFloat(kHighPan,       "High Balance",    -100.0f, 100.0f,  0.1f, 1.0f,  0.0f);
    addBool(kHighSolo,       "High Solo",       false);

    addFloat(kOutput,        "Output",          -12.0f,  12.0f,   0.1f, 1.0f,  0.0f);
    addBool(kMonoCheck,      "Mono Check",      false);
    addFloat(kDynWidth,      "Dynamic Width",   0.0f,    100.0f,  0.1f, 1.0f,  0.0f);

    addChoice(kMonitorMode,   "Monitor Mode",      { "STEREO", "MONO", "SIDE", "LEFT", "RIGHT", "SWAP" }, 0);
    addChoice(kCorrGuard,     "Correlation Guard", { "OFF", "0.0", "+0.2", "+0.4" }, 0);
    addChoice(kStereoizeMode, "Stereoize Mode",    { "CLASSIC", "CLEAN" }, 0);
    addBool(kAutoGain,        "Auto Gain",         false);

    return { layout.begin(), layout.end() };
}
} // namespace NImage::params

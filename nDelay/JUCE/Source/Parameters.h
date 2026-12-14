#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NDelay::params
{
// Global & Header
inline constexpr const char* power     = "power";
inline constexpr const char* mode      = "mode";
inline constexpr const char* pingPong  = "pingPong";
inline constexpr const char* sync      = "sync";
inline constexpr const char* link      = "link";
inline constexpr const char* freeze    = "freeze";
inline constexpr const char* timeMode  = "timeMode";

// Timing & Offset
inline constexpr const char* timeL    = "timeL";
inline constexpr const char* timeR    = "timeR";
inline constexpr const char* divL     = "divL";
inline constexpr const char* divR     = "divR";
inline constexpr const char* offset   = "offset";

// Feedback & Tone
inline constexpr const char* feedback  = "feedback";
inline constexpr const char* crossFb   = "crossFb";
inline constexpr const char* drive     = "drive";
inline constexpr const char* hpf       = "hpf";
inline constexpr const char* lpf       = "lpf";
inline constexpr const char* diffusion = "diffusion";

// Modulation & Ducking
inline constexpr const char* modRate  = "modRate";
inline constexpr const char* modDepth = "modDepth";
inline constexpr const char* duck     = "duck";
inline constexpr const char* duckThr  = "duckThr";
inline constexpr const char* duckRel  = "duckRel";
inline constexpr const char* extSc    = "extSc";

// Output & Mix
inline constexpr const char* width    = "width";
inline constexpr const char* mix      = "mix";
inline constexpr const char* output   = "output";
inline constexpr const char* killDry  = "killDry";
inline constexpr const char* mixLock  = "mixLock";

enum TimeMode
{
    kTimeModeRepitch = 0,
    kTimeModeFade    = 1,
    kTimeModeCount   = 2
};

inline constexpr std::array<const char*, kTimeModeCount> kTimeModeNames {{
    "REPITCH", "FADE"
}};

enum DelayMode
{
    kModeTape     = 0,
    kModeBbd      = 1,
    kModeDigital  = 2,
    kModePingPong = 3,
    kModeDual     = 4,
    kModeCount    = 5
};

inline constexpr std::array<const char*, kModeCount> kModeNames {{
    "TAPE", "BBD", "DIGITAL", "PING-PONG", "DUAL"
}};

inline constexpr std::array<const char*, kModeCount> kModeDescriptions {{
    "Warm ADAA tape saturation, HF rolloff & wow/flutter",
    "Dark bucket-brigade rolloff & lush chorus shimmer",
    "Crystal-clear studio stereo delay with exact timing",
    "True L -> R -> L alternating stereo ping-pong echo",
    "Independent dual-line stereo delay with offset swing"
}};

inline constexpr int kNoteDivCount = static_cast<int>(nbundle::dsp::kSyncDivNames.size());

inline float divisionToMs(int divIndex, double bpm) noexcept
{
    const double ms = nbundle::dsp::syncDivisionToMs(divIndex, bpm);
    return static_cast<float>(juce::jlimit(1.0, 2000.0, ms));
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto makeChoice = [](const char* id, const char* name, const juce::StringArray& items, int defIdx)
    {
        return std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(id, 1), name, items, defIdx);
    };

    auto makeBool = [](const char* id, const char* name, bool defVal)
    {
        return std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(id, 1), name, defVal);
    };

    auto makeFloat = [](const char* id, const char* name, float minV, float maxV, float step,
                        float skew, float defV, const juce::String& suffix = {})
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        return std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(id, 1), name, range, defV,
            juce::AudioParameterFloatAttributes().withLabel(suffix));
    };

    juce::StringArray modeChoices;
    for (auto* m : kModeNames)
        modeChoices.add(m);

    juce::StringArray divChoices;
    for (auto* d : nbundle::dsp::kSyncDivNames)
        divChoices.add(d);

    juce::StringArray timeModeChoices;
    for (auto* tm : kTimeModeNames)
        timeModeChoices.add(tm);

    p.push_back(makeBool(power, "Power", true));
    p.push_back(makeChoice(mode, "Delay Mode", modeChoices, kModeTape));
    p.push_back(makeBool(pingPong, "Ping-Pong", false));
    p.push_back(makeBool(sync, "Tempo Sync", false));
    p.push_back(makeBool(link, "Link L/R", true));
    p.push_back(makeBool(freeze, "Freeze", false));
    p.push_back(makeChoice(timeMode, "Time Mode", timeModeChoices, kTimeModeRepitch));

    p.push_back(makeFloat(timeL,  "Time L",        1.0f, 2000.0f, 0.1f, 0.45f, 375.0f, "ms"));
    p.push_back(makeFloat(timeR,  "Time R",        1.0f, 2000.0f, 0.1f, 0.45f, 375.0f, "ms"));
    p.push_back(makeChoice(divL,  "Division L",    divChoices, 8)); // 1/4
    p.push_back(makeChoice(divR,  "Division R",    divChoices, 6)); // 1/8D
    p.push_back(makeFloat(offset, "Offset / Swing", -20.0f, 20.0f, 0.1f, 1.0f, 0.0f, "%"));

    p.push_back(makeFloat(feedback,  "Feedback",       0.0f,   110.0f,   0.1f, 1.0f,  42.0f,   "%"));
    p.push_back(makeFloat(crossFb,   "Cross Feedback", 0.0f,   100.0f,   0.1f, 1.0f,  0.0f,    "%"));
    p.push_back(makeFloat(drive,     "Drive / Sat",    0.0f,   100.0f,   0.1f, 1.0f,  18.0f,   "%"));
    p.push_back(makeFloat(hpf,       "Feedback HPF",   20.0f,  2000.0f,  1.0f, 0.32f, 120.0f,  "Hz"));
    p.push_back(makeFloat(lpf,       "Feedback LPF",   500.0f, 20000.0f, 1.0f, 0.35f, 8500.0f, "Hz"));
    p.push_back(makeFloat(diffusion, "Diffusion",      0.0f,   100.0f,   0.1f, 1.0f,  0.0f,    "%"));

    p.push_back(makeFloat(modRate,  "Mod Rate",     0.05f,  8.0f,     0.01f, 0.42f, 0.65f,  "Hz"));
    p.push_back(makeFloat(modDepth, "Mod Depth",    0.0f,   100.0f,   0.1f,  1.0f,  16.0f,  "%"));
    p.push_back(makeFloat(duck,     "Duck Amount",    0.0f,   100.0f,   0.1f,  1.0f,  22.0f,  "%"));
    p.push_back(makeFloat(duckThr,  "Duck Threshold", -48.0f, 0.0f,     0.1f,  1.0f, -24.0f,  "dB"));
    p.push_back(makeFloat(duckRel,  "Duck Release",   20.0f,  500.0f,   1.0f,  0.50f, 180.0f, "ms"));
    p.push_back(makeBool(extSc,     "External Sidechain", false));

    p.push_back(makeFloat(width,    "Stereo Width", 0.0f,   200.0f,   0.1f,  1.0f,  100.0f, "%"));
    p.push_back(makeFloat(mix,      "Mix",          0.0f,   100.0f,   0.1f,  1.0f,  32.0f,  "%"));
    p.push_back(makeFloat(output,   "Output",       -12.0f, 12.0f,    0.1f,  1.0f,  0.0f,   "dB"));
    p.push_back(makeBool(killDry,   "Kill Dry",     false));
    p.push_back(makeBool(mixLock,   "Mix Lock",     false));

    return { p.begin(), p.end() };
}
} // namespace NDelay::params

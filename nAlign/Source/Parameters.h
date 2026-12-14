#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NAlign::params
{
inline constexpr const char* kPower       = "power";
inline constexpr const char* kMode        = "mode";        // 0 = STEREO L/R, 1 = EXT SIDECHAIN
inline constexpr const char* kDelayMs     = "delayMs";     // -20.0 .. +20.0 ms
inline constexpr const char* kFineSamples = "fineSamples"; // -50.0 .. +50.0 samples
inline constexpr const char* kInvert      = "invert";      // 180 deg polarity invert
inline constexpr const char* kPhaseDeg    = "phaseDeg";    // 0 .. 360 deg all-pass rotation
inline constexpr const char* kPhaseFreq   = "phaseFreq";   // 40 .. 2000 Hz all-pass center freq
inline constexpr const char* kLowPhaseDeg = "lowPhaseDeg"; // -180 .. +180 deg low-band all-pass rotation
inline constexpr const char* kLowXoverHz  = "lowXoverHz";  // 60 .. 400 Hz LR2 crossover freq
inline constexpr const char* kMix         = "mix";         // 0 .. 100 %
inline constexpr const char* kTrimDb      = "trimDb";      // -12 .. +12 dB
inline constexpr const char* kAutoTrack   = "autoTrack";   // continuous auto-tracking
inline constexpr const char* kPdcMode     = "pdcMode";     // false = ZERO LAT, true = PDC +/-20ms
inline constexpr const char* kDetectMode  = "detectMode";  // 0 = GCC-PHAT, 1 = BROADBAND
inline constexpr const char* kFocusHpf    = "focusHpf";    // 20 .. 500 Hz detector HPF
inline constexpr const char* kFocusLpf    = "focusLpf";    // 200 .. 20000 Hz detector LPF
inline constexpr const char* kMonitorMode = "monitorMode"; // 0 = TARGET, 1 = SUM, 2 = REF, 3 = DIFF

inline constexpr int kModeCount = 2;
inline const std::array<const char*, kModeCount> kModeNames {
    "STEREO L/R", "EXT SIDECHAIN"
};

inline constexpr int kDetectModeCount = 2;
inline const std::array<const char*, kDetectModeCount> kDetectModeNames {
    "GCC-PHAT", "BROADBAND"
};

inline constexpr int kMonitorModeCount = 4;
inline const std::array<const char*, kMonitorModeCount> kMonitorModeNames {
    "TARGET", "SUM (R+T)", "REF", "DIFF"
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
    addChoice(kMode, "Mode", juce::StringArray { "STEREO L/R", "EXT SIDECHAIN" }, 0);
    addFloat(kDelayMs,     "Delay",        -20.0f,  20.0f,   0.01f, 1.0f, 0.0f);
    addFloat(kFineSamples, "Fine Samples", -50.0f,  50.0f,   0.05f, 1.0f, 0.0f);
    addBool(kInvert,       "Polarity Invert", false);
    addFloat(kPhaseDeg,    "Phase Rotation", 0.0f,  360.0f,  0.5f,  1.0f, 0.0f);
    addFloat(kPhaseFreq,   "Phase Freq",     40.0f, 2000.0f, 1.0f,  0.42f, 250.0f);
    addFloat(kLowPhaseDeg, "Low Phase",     -180.0f, 180.0f, 0.5f,  1.0f, 0.0f);
    addFloat(kLowXoverHz,  "Low Xover",      60.0f, 400.0f,  1.0f,  0.5f, 160.0f);
    addFloat(kMix,         "Mix",            0.0f,  100.0f,  0.1f,  1.0f, 100.0f);
    addFloat(kTrimDb,      "Trim",          -12.0f, 12.0f,   0.1f,  1.0f, 0.0f);
    addBool(kAutoTrack,    "Auto Track",     false);
    addBool(kPdcMode,      "PDC Mode",       false);
    addChoice(kDetectMode, "Detect Mode",    juce::StringArray { "GCC-PHAT", "BROADBAND" }, 0);
    addFloat(kFocusHpf,    "Focus HPF",     20.0f,  500.0f,  1.0f,  0.45f, 20.0f);
    addFloat(kFocusLpf,    "Focus LPF",    200.0f, 20000.0f, 1.0f,  0.35f, 20000.0f);
    addChoice(kMonitorMode,"Monitor Mode",   juce::StringArray { "TARGET", "SUM (R+T)", "REF", "DIFF" }, 0);

    return { layout.begin(), layout.end() };
}
} // namespace NAlign::params

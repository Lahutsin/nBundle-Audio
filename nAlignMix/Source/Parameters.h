#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NAlignMix::params
{
inline constexpr const char* kPower       = "power";       // PDC-matched track bypass
inline constexpr const char* kGroup       = "group";       // 0..7 = Group A..H
inline constexpr const char* kAlignMode   = "alignMode";   // 0=TIME ONLY, 1=TIME + PHASE, 2=SPECTRAL
inline constexpr const char* kPdcMode     = "pdcMode";     // true=PDC +/-25ms, false=ZERO LAT (positive only)
inline constexpr const char* kDelayMs     = "delayMs";     // -25.0 .. +25.0 ms
inline constexpr const char* kFineSamples = "fineSamples"; // -50.0 .. +50.0 samples
inline constexpr const char* kInvert      = "invert";      // 180 deg polarity invert
inline constexpr const char* kPhaseDeg    = "phaseDeg";    // 0 .. 360 deg all-pass rotation
inline constexpr const char* kPhaseFreq   = "phaseFreq";   // 40 .. 2000 Hz all-pass center freq
inline constexpr const char* kSpectralAmt = "spectralAmt"; // 0 .. 100 % spectral phase match depth
inline constexpr const char* kFocusHpf    = "focusHpf";    // 20 .. 500 Hz detector HPF
inline constexpr const char* kFocusLpf    = "focusLpf";    // 500 .. 18000 Hz detector LPF
inline constexpr const char* kMix         = "mix";         // 0 .. 100 %
inline constexpr const char* kTrimDb      = "trimDb";      // -12 .. +12 dB

inline constexpr int kGroupCount = 8;
inline constexpr std::array<const char*, kGroupCount> kGroupNames {
    "GROUP A", "GROUP B", "GROUP C", "GROUP D", "GROUP E", "GROUP F", "GROUP G", "GROUP H"
};

inline constexpr int kAlignModeCount = 3;
inline constexpr std::array<const char*, kAlignModeCount> kAlignModeNames {
    "TIME ONLY", "TIME + PHASE", "SPECTRAL"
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
    addChoice(kGroup, "Group",
              juce::StringArray { "GROUP A", "GROUP B", "GROUP C", "GROUP D", "GROUP E", "GROUP F", "GROUP G", "GROUP H" }, 0);
    addChoice(kAlignMode, "Align Mode",
              juce::StringArray { "TIME ONLY", "TIME + PHASE", "SPECTRAL" }, 1);
    addBool(kPdcMode,      "PDC +/-25ms",    true);
    addFloat(kDelayMs,     "Delay",         -25.0f,  25.0f,   0.01f, 1.0f,    0.0f);
    addFloat(kFineSamples, "Fine Samples",  -50.0f,  50.0f,   0.05f, 1.0f,    0.0f);
    addBool(kInvert,       "Polarity 180",   false);
    addFloat(kPhaseDeg,    "Phase Rotation",  0.0f, 360.0f,   0.5f,  1.0f,    0.0f);
    addFloat(kPhaseFreq,   "Phase Freq",     40.0f, 2000.0f,  1.0f,  0.42f, 220.0f);
    addFloat(kSpectralAmt, "Spectral Amt",    0.0f, 100.0f,   0.5f,  1.0f,   75.0f);
    addFloat(kFocusHpf,    "Focus HPF",      20.0f,  500.0f,  1.0f,  0.45f,  40.0f);
    addFloat(kFocusLpf,    "Focus LPF",     500.0f, 18000.0f, 10.0f, 0.40f, 8000.0f);
    addFloat(kMix,         "Mix",             0.0f,  100.0f,  0.1f,  1.0f,  100.0f);
    addFloat(kTrimDb,      "Trim",          -12.0f,   12.0f,  0.1f,  1.0f,    0.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NAlignMix::params

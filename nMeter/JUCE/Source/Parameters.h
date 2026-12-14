#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

namespace NMeter::params
{
inline constexpr const char* power        = "power";
inline constexpr const char* tonalTarget  = "tonalTarget";
inline constexpr const char* fftSlope     = "fftSlope";
inline constexpr const char* fftSpeed     = "fftSpeed";
inline constexpr const char* peakHold     = "peakHold";
inline constexpr const char* targetLufs   = "targetLufs";
inline constexpr const char* auditionBand = "auditionBand";
inline constexpr const char* refAb        = "refAb";
inline constexpr const char* refPlay      = "refPlay";
inline constexpr const char* refLoop      = "refLoop";
inline constexpr const char* refMatch     = "refMatch";
inline constexpr const char* refGain      = "refGain";
inline constexpr const char* showRefSpec  = "showRefSpec";
inline constexpr const char* tpCeiling    = "tpCeiling";
inline constexpr const char* displayMode  = "displayMode";
inline constexpr const char* refSync      = "refSync";
inline constexpr const char* showMsSpec   = "showMsSpec";

inline constexpr int kTonalTargetCount = 5;
inline constexpr std::array<const char*, kTonalTargetCount> kTonalTargetNames {
    "MODERN", "MASTER", "CLUB", "WARM", "OFF"
};

inline constexpr int kSlopeCount = 3;
inline constexpr std::array<const char*, kSlopeCount> kSlopeNames {
    "0 dB/oct", "3.0 dB/oct", "4.5 dB/oct"
};

inline constexpr int kSpeedCount = 3;
inline constexpr std::array<const char*, kSpeedCount> kSpeedNames {
    "Fast", "Medium", "Slow"
};

inline constexpr int kAuditionBandCount = 6;
inline constexpr std::array<const char*, kAuditionBandCount> kAuditionBandNames {
    "FULL", "LOW", "MID", "HIGH", "MONO", "SIDE"
};

inline constexpr int kTpCeilingCount = 3;
inline constexpr std::array<const char*, kTpCeilingCount> kTpCeilingNames {
    "-1.0 dBTP", "-2.0 dBTP", "-0.3 dBTP"
};
inline constexpr std::array<float, kTpCeilingCount> kTpCeilingValues {
    -1.0f, -2.0f, -0.3f
};

inline constexpr int kDisplayModeCount = 2;
inline constexpr std::array<const char*, kDisplayModeCount> kDisplayModeNames {
    "SPECTRUM", "HISTORY"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { power, 1 }, "Power", true));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { tonalTarget, 1 }, "Tonal Target",
        juce::StringArray { "MODERN", "MASTER", "CLUB", "WARM", "OFF" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { fftSlope, 1 }, "Spectrum Slope",
        juce::StringArray { "0 dB/oct", "3.0 dB/oct", "4.5 dB/oct" }, 2));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { fftSpeed, 1 }, "Spectrum Speed",
        juce::StringArray { "Fast", "Medium", "Slow" }, 1));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { peakHold, 1 }, "Peak Hold", true));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { targetLufs, 1 }, "Target LUFS",
        juce::NormalisableRange<float>(-24.0f, -6.0f, 0.1f), -14.0f));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { auditionBand, 1 }, "Audition Band",
        juce::StringArray { "FULL", "LOW", "MID", "HIGH", "MONO", "SIDE" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { refAb, 1 }, "Reference A/B", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { refPlay, 1 }, "Reference Play", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { refLoop, 1 }, "Reference Loop", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { refMatch, 1 }, "Loudness Match", true));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { refGain, 1 }, "Reference Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { showRefSpec, 1 }, "Show Ref Spectrum", true));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { tpCeiling, 1 }, "True Peak Ceiling",
        juce::StringArray { "-1.0 dBTP", "-2.0 dBTP", "-0.3 dBTP" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { displayMode, 1 }, "Display Mode",
        juce::StringArray { "SPECTRUM", "HISTORY" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { refSync, 1 }, "Reference DAW Sync", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { showMsSpec, 1 }, "M/S Spectrum Overlay", false));

    return { p.begin(), p.end() };
}
} // namespace NMeter::params

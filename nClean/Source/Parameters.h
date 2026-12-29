#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NClean::params
{
inline constexpr const char* kPower            = "power";
inline constexpr const char* kListenMode       = "listenMode";
inline constexpr const char* kMix              = "mix";
inline constexpr const char* kOutTrimDb        = "outTrimDb";

// Stage 1: De-Hum & Subsonic Rumble HPF
inline constexpr const char* kRumbleHz         = "rumbleHz";
inline constexpr const char* kDeHumMode        = "deHumMode";
inline constexpr const char* kDeHumAmount      = "deHumAmount";
inline constexpr const char* kDeHumHarmonics   = "deHumHarmonics";

// Stage 2: Zero-Latency Transient De-Click, De-Clip & De-Plosive
inline constexpr const char* kDeClickAmount    = "deClickAmount";
inline constexpr const char* kDeClickSens      = "deClickSens";
inline constexpr const char* kDeClipAmount     = "deClipAmount";
inline constexpr const char* kDeClipThresh     = "deClipThresh";
inline constexpr const char* kDePlosiveAmount  = "dePlosiveAmount";

// Stage 3: Dual-Engine Spectral STFT Restoration
inline constexpr const char* kDenoiseMode      = "denoiseMode";
inline constexpr const char* kLearnNoise       = "learnNoise";
inline constexpr const char* kDenoiseReduction = "denoiseReduction";
inline constexpr const char* kDenoiseThresh    = "denoiseThresh";
inline constexpr const char* kSmoothness       = "smoothness";
inline constexpr const char* kDereverbAmount   = "dereverbAmount";
inline constexpr const char* kDereverbTailMs   = "dereverbTailMs";
inline constexpr const char* kDereverbFocus    = "dereverbFocus";
inline constexpr const char* kVoiceFocus       = "voiceFocus";

inline constexpr int kListenModeCount = 4;
inline constexpr std::array<const char*, kListenModeCount> kListenModeNames {
    "CLEAN", "DIFF", "NOISE", "BYP"
};

inline constexpr int kDeHumModeCount = 3;
inline constexpr std::array<const char*, kDeHumModeCount> kDeHumModeNames {
    "OFF", "50 Hz", "60 Hz"
};

inline constexpr int kDenoiseModeCount = 3;
inline constexpr std::array<const char*, kDenoiseModeCount> kDenoiseModeNames {
    "ADAPTIVE", "LEARNED", "NEURAL"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.reserve(22);

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kPower, 1), "Power", true));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kListenMode, 1), "Listen Mode",
        juce::StringArray { "CLEAN", "DIFF", "NOISE ONLY", "BYPASS" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kMix, 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kOutTrimDb, 1), "Output Trim",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    // Stage 1: Rumble HPF (< 20 Hz = OFF, 20..180 Hz = 24 dB/oct Butterworth HPF)
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kRumbleHz, 1), "Rumble HPF",
        juce::NormalisableRange<float>(0.0f, 180.0f, 1.0f, 0.65f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kDeHumMode, 1), "De-Hum Mode",
        juce::StringArray { "OFF", "50 Hz", "60 Hz" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDeHumAmount, 1), "De-Hum Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 75.0f));

    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID(kDeHumHarmonics, 1), "De-Hum Harmonics",
        1, 8, 5));

    // Stage 2: Zero-Latency De-Click, De-Clip & De-Plosive
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDeClickAmount, 1), "De-Click Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDeClickSens, 1), "De-Click Sensitivity",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 55.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDeClipAmount, 1), "De-Clip Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDeClipThresh, 1), "De-Clip Threshold",
        juce::NormalisableRange<float>(-12.0f, 0.0f, 0.1f), -0.3f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDePlosiveAmount, 1), "De-Plosive Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    // Stage 3: Spectral De-Noise & De-Reverb
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kDenoiseMode, 1), "De-Noise Mode",
        juce::StringArray { "ADAPTIVE", "LEARNED", "NEURAL" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kLearnNoise, 1), "Learn Noise", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDenoiseReduction, 1), "De-Noise Reduction",
        juce::NormalisableRange<float>(0.0f, 36.0f, 0.1f, 0.85f), 12.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDenoiseThresh, 1), "De-Noise Threshold",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kSmoothness, 1), "Smoothness",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 50.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDereverbAmount, 1), "De-Reverb Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDereverbTailMs, 1), "De-Reverb Tail",
        juce::NormalisableRange<float>(100.0f, 1500.0f, 1.0f, 0.55f), 450.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDereverbFocus, 1), "De-Reverb Focus",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 50.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kVoiceFocus, 1), "Voice / HF Protect",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 35.0f));

    return { p.begin(), p.end() };
}
} // namespace NClean::params

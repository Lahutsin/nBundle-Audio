#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NLimit::params
{
inline constexpr const char* limitIn      = "limitIn";
inline constexpr const char* algorithm    = "algorithm";
inline constexpr const char* inputGain    = "inputGain";
inline constexpr const char* ceiling      = "ceiling";
inline constexpr const char* lookahead    = "lookahead";
inline constexpr const char* attack       = "attack";
inline constexpr const char* release      = "release";
inline constexpr const char* autoRelease  = "autoRelease";
inline constexpr const char* channelLink   = "channelLink";
inline constexpr const char* transientLink = "transientLink";
inline constexpr const char* punch         = "punch";
inline constexpr const char* truePeak      = "truePeak";
inline constexpr const char* dither        = "dither";
inline constexpr const char* ditherShape   = "ditherShape";
inline constexpr const char* lufsTarget    = "lufsTarget";
inline constexpr const char* unity         = "unity";
inline constexpr const char* delta         = "delta";
inline constexpr const char* oversampling  = "oversampling";

inline constexpr int kAlgoCount = 5;
inline constexpr std::array<const char*, kAlgoCount> kAlgoNames {
    "TRANSPARENT", "PUNCH", "MODERN", "AGGRESSIVE", "SAFE"
};

inline constexpr int kDitherCount = 3;
inline constexpr std::array<const char*, kDitherCount> kDitherNames {
    "OFF", "16-BIT", "24-BIT"
};

inline constexpr int kDitherShapeCount = 3;
inline constexpr std::array<const char*, kDitherShapeCount> kDitherShapeNames {
    "FLAT", "MILD", "AGGR"
};

inline constexpr int kLufsTargetCount = 5;
inline constexpr std::array<const char*, kLufsTargetCount> kLufsTargetNames {
    "OFF", "-14", "-16", "-9", "-23"
};
inline constexpr std::array<float, kLufsTargetCount> kLufsTargetValues {
    0.0f, -14.0f, -16.0f, -9.0f, -23.0f
};

inline constexpr int kOsCount = 4;
inline constexpr std::array<const char*, kOsCount> kOsNames {
    "1x", "2x", "4x", "8x"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using APF = juce::AudioParameterFloat;
    using APB = juce::AudioParameterBool;
    using APC = juce::AudioParameterChoice;
    using NR  = juce::NormalisableRange<float>;

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<APB>(juce::ParameterID(limitIn, 1), "Power", true));

    p.push_back(std::make_unique<APC>(
        juce::ParameterID(algorithm, 1), "Algorithm",
        juce::StringArray { "TRANSPARENT", "PUNCH", "MODERN", "AGGRESSIVE", "SAFE" }, 0));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(inputGain, 1), "Input Gain",
        NR(0.0f, 24.0f, 0.05f, 1.0f), 0.0f));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(ceiling, 1), "Ceiling",
        NR(-6.0f, 0.0f, 0.01f, 1.0f), -1.0f));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(lookahead, 1), "Lookahead",
        NR(0.5f, 10.0f, 0.05f, 0.65f), 2.0f));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(attack, 1), "Attack",
        NR(0.1f, 50.0f, 0.05f, 0.45f), 1.0f));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(release, 1), "Release",
        NR(10.0f, 1000.0f, 0.5f, 0.45f), 120.0f));

    p.push_back(std::make_unique<APB>(juce::ParameterID(autoRelease, 1), "Auto Release", true));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(channelLink, 1), "Release Link",
        NR(0.0f, 100.0f, 1.0f, 1.0f), 100.0f));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(transientLink, 1), "Transient Link",
        NR(0.0f, 100.0f, 1.0f, 1.0f), 100.0f));

    p.push_back(std::make_unique<APF>(
        juce::ParameterID(punch, 1), "Punch",
        NR(0.0f, 100.0f, 1.0f, 1.0f), 25.0f));

    p.push_back(std::make_unique<APB>(juce::ParameterID(truePeak, 1), "True Peak ISP", true));

    p.push_back(std::make_unique<APC>(
        juce::ParameterID(dither, 1), "Dither",
        juce::StringArray { "OFF", "16-BIT", "24-BIT" }, 0));

    p.push_back(std::make_unique<APC>(
        juce::ParameterID(ditherShape, 1), "Dither Shape",
        juce::StringArray { "FLAT", "MILD", "AGGRESSIVE" }, 0));

    p.push_back(std::make_unique<APC>(
        juce::ParameterID(lufsTarget, 1), "LUFS Target",
        juce::StringArray { "OFF", "-14 LUFS", "-16 LUFS", "-9 LUFS", "-23 LUFS" }, 0));

    p.push_back(std::make_unique<APB>(juce::ParameterID(unity, 1), "Unity Monitor", false));
    p.push_back(std::make_unique<APB>(juce::ParameterID(delta, 1), "Delta", false));

    p.push_back(std::make_unique<APC>(
        juce::ParameterID(oversampling, 1), "Oversampling",
        juce::StringArray { "1x", "2x", "4x", "8x" }, 2));

    return { p.begin(), p.end() };
}
} // namespace NLimit::params

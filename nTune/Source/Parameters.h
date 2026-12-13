#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NTune::params
{
inline constexpr const char* kPower       = "power";
inline constexpr const char* kKey         = "key";
inline constexpr const char* kScale       = "scale";
inline constexpr const char* kRetuneSpeed = "retuneSpeed";
inline constexpr const char* kHumanize    = "humanize";
inline constexpr const char* kVibrato     = "vibrato";
inline constexpr const char* kFormant     = "formant";
inline constexpr const char* kDetune      = "detune";
inline constexpr const char* kMix         = "mix";
inline constexpr const char* kOutput      = "output";
inline constexpr const char* kUnvoicedBypass = "unvoicedBypass";
inline constexpr const char* kScaleMask   = "scaleMask";

inline constexpr int kKeyCount = 12;
inline constexpr std::array<const char*, kKeyCount> kKeyNames {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

inline constexpr int kScaleCount  = 7;
inline constexpr int kScaleCustom = 5;
inline constexpr int kScaleBypass = 6;
inline constexpr std::array<const char*, kScaleCount> kScaleNames {
    "Chromatic", "Major", "Minor", "Dorian", "Pentatonic", "Custom", "Bypass/Monitor"
};
inline constexpr std::array<const char*, kScaleCount> kScaleShortNames {
    "CHROM", "MAJOR", "MINOR", "DORIAN", "PENTA", "CUSTOM", "BYPASS"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto pctFmt = [](float v, int) { return juce::String(static_cast<int>(std::round(v))) + "%"; };
    auto msFmt  = [](float v, int) { return juce::String(v, v < 10.0f ? 1 : 0) + " ms"; };
    auto stFmt  = [](float v, int)
    {
        return (v > 0.05f ? "+" : "") + juce::String(v, 1) + " st";
    };
    auto ctFmt  = [](float v, int)
    {
        return (v > 0.5f ? "+" : "") + juce::String(static_cast<int>(std::round(v))) + " ct";
    };
    auto dbFmt  = [](float v, int)
    {
        return (v > 0.05f ? "+" : "") + juce::String(v, 1) + " dB";
    };

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kPower, 1), "Power", true));

    juce::StringArray keyChoices;
    for (const auto* n : kKeyNames) keyChoices.add(n);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kKey, 1), "Key", keyChoices, 0));

    juce::StringArray scaleChoices;
    for (const auto* n : kScaleNames) scaleChoices.add(n);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kScale, 1), "Scale", scaleChoices, 1));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kRetuneSpeed, 1), "Retune Speed",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f, 0.7f), 25.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kHumanize, 1), "Humanize",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 20.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kVibrato, 1), "Vibrato",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 50.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kFormant, 1), "Formant Shift",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(stFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDetune, 1), "Detune",
        juce::NormalisableRange<float>(-50.0f, 50.0f, 0.5f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(ctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kMix, 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kOutput, 1), "Output",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(dbFmt)));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kUnvoicedBypass, 1), "Unvoiced Bypass", true));

    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID(kScaleMask, 1), "Scale Mask", 0, 4095, 4095));

    return { p.begin(), p.end() };
}
} // namespace NTune::params

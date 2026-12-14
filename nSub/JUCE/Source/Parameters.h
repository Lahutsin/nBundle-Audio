#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace NSub::params
{
inline constexpr const char* bypass     = "bypass";
inline constexpr const char* xoverFreq  = "xover_freq";
inline constexpr const char* subLevel   = "sub_level";
inline constexpr const char* subLp      = "sub_lp";
inline constexpr const char* subPhase   = "sub_phase";
inline constexpr const char* subMode    = "sub_mode";
inline constexpr const char* harmonics  = "harmonics";
inline constexpr const char* oddEven    = "odd_even";
inline constexpr const char* harmShape  = "harm_shape";
inline constexpr const char* harmCutoff = "harm_cutoff";
inline constexpr const char* punch      = "punch";
inline constexpr const char* subTight   = "sub_tight";
inline constexpr const char* subLimit   = "sub_limit";
inline constexpr const char* origBass   = "orig_bass";
inline constexpr const char* subMono    = "sub_mono";
inline constexpr const char* hpfOn      = "hpf_on";
inline constexpr const char* hpfFreq    = "hpf_freq";
inline constexpr const char* soloLow    = "solo_low";
inline constexpr const char* autoGain   = "auto_gain";
inline constexpr const char* delta      = "delta";
inline constexpr const char* mix        = "mix";
inline constexpr const char* output     = "output";

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.reserve(22);

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(bypass, 1), "Bypass", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(xoverFreq, 1), "Crossover Freq",
        juce::NormalisableRange<float>(35.0f, 140.0f, 0.1f, 0.55f), 80.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(subLevel, 1), "Sub Level",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 40.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(subLp, 1), "Sub Lowpass",
        juce::NormalisableRange<float>(35.0f, 110.0f, 0.1f, 0.6f), 72.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(subPhase, 1), "Sub Phase",
        juce::NormalisableRange<float>(0.0f, 360.0f, 1.0f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(subMode, 1), "Sub Mode",
        juce::StringArray { "DIVIDER", "PLL SYNTH", "RESONATOR" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(harmonics, 1), "Harmonics",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 45.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(oddEven, 1), "Odd / Even",
        juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f), -20.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(harmShape, 1), "Harmonic Tilt",
        juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(harmCutoff, 1), "Harmonic Ceiling",
        juce::NormalisableRange<float>(120.0f, 450.0f, 1.0f, 0.55f), 280.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(punch, 1), "Punch / Tightness",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 30.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(subTight, 1), "Sub Tight",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(subLimit, 1), "Sub Limiter",
        juce::NormalisableRange<float>(-12.0f, 0.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(origBass, 1), "Orig Bass",
        juce::NormalisableRange<float>(-12.0f, 0.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(subMono, 1), "Sub Mono", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(hpfOn, 1), "Sub-Sonic HPF", true));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(hpfFreq, 1), "HPF Freq",
        juce::NormalisableRange<float>(18.0f, 45.0f, 0.1f), 28.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(soloLow, 1), "Solo Low", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(autoGain, 1), "Auto-Gain", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(delta, 1), "Delta", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(mix, 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(output, 1), "Output",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    return { p.begin(), p.end() };
}
} // namespace NSub::params

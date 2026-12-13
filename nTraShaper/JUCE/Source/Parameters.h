#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NTraShaper::params
{
inline constexpr const char* power      = "power";
inline constexpr const char* mode       = "mode";       // 0 = Single, 1 = 3-Band
inline constexpr const char* lowXover   = "lowXover";   // 60 .. 600 Hz
inline constexpr const char* highXover  = "highXover";  // 1200 .. 8000 Hz
inline constexpr const char* speed      = "speed";      // 0 .. 100 %

// Per-band parameters (Band 0 = Low / Fullband, Band 1 = Mid, Band 2 = High)
inline constexpr const char* lowAttack   = "lowAttack";
inline constexpr const char* lowSustain  = "lowSustain";
inline constexpr const char* lowGain     = "lowGain";
inline constexpr const char* lowSolo     = "lowSolo";
inline constexpr const char* lowMute     = "lowMute";

inline constexpr const char* midAttack   = "midAttack";
inline constexpr const char* midSustain  = "midSustain";
inline constexpr const char* midGain     = "midGain";
inline constexpr const char* midSolo     = "midSolo";
inline constexpr const char* midMute     = "midMute";

inline constexpr const char* highAttack  = "highAttack";
inline constexpr const char* highSustain = "highSustain";
inline constexpr const char* highGain    = "highGain";
inline constexpr const char* highSolo    = "highSolo";
inline constexpr const char* highMute    = "highMute";

// Output stage
inline constexpr const char* lookahead  = "lookahead";
inline constexpr const char* softClip   = "softClip";
inline constexpr const char* autoGain   = "autoGain";
inline constexpr const char* delta      = "delta";
inline constexpr const char* mix        = "mix";        // 0 .. 100 %
inline constexpr const char* output     = "output";     // -12 .. +12 dB

inline constexpr int kNumBands = 3;
inline constexpr int kModeCount = 2;

inline constexpr std::array<const char*, kModeCount> kModeNames { "SINGLE", "3-BAND" };

inline constexpr std::array<const char*, kNumBands> kAttackIds  { lowAttack,  midAttack,  highAttack };
inline constexpr std::array<const char*, kNumBands> kSustainIds { lowSustain, midSustain, highSustain };
inline constexpr std::array<const char*, kNumBands> kGainIds    { lowGain,    midGain,    highGain };
inline constexpr std::array<const char*, kNumBands> kSoloIds    { lowSolo,    midSolo,    highSolo };
inline constexpr std::array<const char*, kNumBands> kMuteIds    { lowMute,    midMute,    highMute };

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.reserve(29);

    auto pctRange = juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f);
    auto uniPctRange = juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f);
    auto gainRange = juce::NormalisableRange<float>(-12.0f, 12.0f, 0.05f);

    auto lowXoverRange = juce::NormalisableRange<float>(60.0f, 600.0f, 0.5f, 0.45f);
    auto highXoverRange = juce::NormalisableRange<float>(1200.0f, 8000.0f, 1.0f, 0.45f);

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(power, 1), "Power", true));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(mode, 1), "Mode",
        juce::StringArray { "Single", "3-Band" }, 1));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(lowXover, 1), "Low Xover", lowXoverRange, 180.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(highXover, 1), "High Xover", highXoverRange, 3200.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(speed, 1), "Speed", uniPctRange, 55.0f));

    const std::array<const char*, kNumBands> bandPrefix { "Low ", "Mid ", "High " };
    for (int b = 0; b < kNumBands; ++b)
    {
        const juce::String pre(bandPrefix[static_cast<size_t>(b)]);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(kAttackIds[static_cast<size_t>(b)], 1), pre + "Attack", pctRange, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(kSustainIds[static_cast<size_t>(b)], 1), pre + "Sustain", pctRange, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(kGainIds[static_cast<size_t>(b)], 1), pre + "Gain", gainRange, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(kSoloIds[static_cast<size_t>(b)], 1), pre + "Solo", false));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(kMuteIds[static_cast<size_t>(b)], 1), pre + "Mute", false));
    }

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(lookahead, 1), "Lookahead", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(softClip, 1), "Soft Clip", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(autoGain, 1), "Auto-Gain", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(delta, 1), "Delta", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(mix, 1), "Mix", uniPctRange, 100.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(output, 1), "Output", gainRange, 0.0f));

    return { p.begin(), p.end() };
}
} // namespace NTraShaper::params

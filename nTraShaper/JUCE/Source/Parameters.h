#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NTraShaper::params
{
inline constexpr const char* power        = "power";
inline constexpr const char* mode         = "mode";         // 0 = Single, 1 = 3-Band
inline constexpr const char* channelMode  = "channelMode";  // 0 = Stereo, 1 = M-S, 2 = Dual-Mono
inline constexpr const char* lowXover     = "lowXover";     // 60 .. 600 Hz
inline constexpr const char* highXover    = "highXover";    // 1200 .. 8000 Hz
inline constexpr const char* speed        = "speed";        // 0 .. 100 % (Attack Speed)
inline constexpr const char* sustainSpeed = "sustainSpeed"; // 0 .. 100 % (Sustain Speed)

// Detection / Sidechain
inline constexpr const char* extSc        = "extSc";        // External sidechain toggle
inline constexpr const char* scHpf        = "scHpf";        // 20 .. 1000 Hz (20 Hz = off)
inline constexpr const char* scLpf        = "scLpf";        // 1000 .. 20000 Hz (20 kHz = off)

// Per-band parameters (Band 0 = Low / Fullband, Band 1 = Mid, Band 2 = High)
inline constexpr const char* lowAttack   = "lowAttack";
inline constexpr const char* lowSustain  = "lowSustain";
inline constexpr const char* lowGain     = "lowGain";
inline constexpr const char* lowSolo     = "lowSolo";
inline constexpr const char* lowMute     = "lowMute";
inline constexpr const char* lowShape    = "lowShape";    // 0 = Tight, 1 = Norm, 2 = Loose

inline constexpr const char* midAttack   = "midAttack";
inline constexpr const char* midSustain  = "midSustain";
inline constexpr const char* midGain     = "midGain";
inline constexpr const char* midSolo     = "midSolo";
inline constexpr const char* midMute     = "midMute";
inline constexpr const char* midShape    = "midShape";

inline constexpr const char* highAttack  = "highAttack";
inline constexpr const char* highSustain = "highSustain";
inline constexpr const char* highGain    = "highGain";
inline constexpr const char* highSolo    = "highSolo";
inline constexpr const char* highMute    = "highMute";
inline constexpr const char* highShape   = "highShape";

// Dynamic spectral tone tilt (pivot ~1.2 kHz)
inline constexpr const char* attTilt     = "attTilt";     // -6 .. +6 dB
inline constexpr const char* susTilt     = "susTilt";     // -6 .. +6 dB

// Output stage
inline constexpr const char* lookahead   = "lookahead";
inline constexpr const char* softClip    = "softClip";
inline constexpr const char* clipCeiling = "clipCeiling"; // -12 .. 0 dBFS
inline constexpr const char* autoGain    = "autoGain";
inline constexpr const char* delta       = "delta";
inline constexpr const char* mix         = "mix";         // 0 .. 100 %
inline constexpr const char* output      = "output";      // -12 .. +12 dB

inline constexpr int kNumBands = 3;
inline constexpr int kModeCount = 2;
inline constexpr int kChannelModeCount = 3;
inline constexpr int kShapeCount = 3;

inline constexpr std::array<const char*, kModeCount> kModeNames { "SINGLE", "3-BAND" };
inline constexpr std::array<const char*, kChannelModeCount> kChannelModeNames { "STEREO", "M-S", "DUAL" };
inline constexpr std::array<const char*, kShapeCount> kShapeShortNames { "T", "N", "L" };
inline constexpr std::array<const char*, kShapeCount> kShapeNames { "TIGHT", "NORM", "LOOSE" };
inline constexpr std::array<double, kShapeCount> kShapeScales { 0.6, 1.0, 1.6 };

inline constexpr std::array<const char*, kNumBands> kAttackIds  { lowAttack,  midAttack,  highAttack };
inline constexpr std::array<const char*, kNumBands> kSustainIds { lowSustain, midSustain, highSustain };
inline constexpr std::array<const char*, kNumBands> kGainIds    { lowGain,    midGain,    highGain };
inline constexpr std::array<const char*, kNumBands> kSoloIds    { lowSolo,    midSolo,    highSolo };
inline constexpr std::array<const char*, kNumBands> kMuteIds    { lowMute,    midMute,    highMute };
inline constexpr std::array<const char*, kNumBands> kShapeIds   { lowShape,   midShape,   highShape };

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.reserve(42);

    auto pctRange = juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f);
    auto uniPctRange = juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f);
    auto gainRange = juce::NormalisableRange<float>(-12.0f, 12.0f, 0.05f);
    auto tiltRange = juce::NormalisableRange<float>(-6.0f, 6.0f, 0.1f);
    auto clipCeilRange = juce::NormalisableRange<float>(-12.0f, 0.0f, 0.1f);

    auto lowXoverRange = juce::NormalisableRange<float>(60.0f, 600.0f, 0.5f, 0.45f);
    auto highXoverRange = juce::NormalisableRange<float>(1200.0f, 8000.0f, 1.0f, 0.45f);
    auto scHpfRange = juce::NormalisableRange<float>(20.0f, 1000.0f, 0.5f, 0.40f);
    auto scLpfRange = juce::NormalisableRange<float>(1000.0f, 20000.0f, 1.0f, 0.40f);

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(power, 1), "Power", true));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(mode, 1), "Mode",
        juce::StringArray { "Single", "3-Band" }, 1));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(channelMode, 1), "Channel Mode",
        juce::StringArray { "Stereo", "M-S", "Dual-Mono" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(lowXover, 1), "Low Xover", lowXoverRange, 180.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(highXover, 1), "High Xover", highXoverRange, 3200.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(speed, 1), "Speed", uniPctRange, 55.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(sustainSpeed, 1), "Sustain Speed", uniPctRange, 55.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(extSc, 1), "Ext Sidechain", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(scHpf, 1), "SC HPF", scHpfRange, 20.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(scLpf, 1), "SC LPF", scLpfRange, 20000.0f));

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
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(kShapeIds[static_cast<size_t>(b)], 1), pre + "Shape",
            juce::StringArray { "Tight", "Norm", "Loose" }, 1));
    }

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(attTilt, 1), "Attack Tilt", tiltRange, 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(susTilt, 1), "Sustain Tilt", tiltRange, 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(lookahead, 1), "Lookahead", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(softClip, 1), "Soft Clip", true));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(clipCeiling, 1), "Clip Ceiling", clipCeilRange, -0.3f));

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

#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NDeEss::params
{
inline constexpr const char* bypass    = "bypass";
inline constexpr const char* mode      = "mode";
inline constexpr const char* freq      = "freq";
inline constexpr const char* width     = "width";
inline constexpr const char* threshold = "threshold";
inline constexpr const char* range     = "range";
inline constexpr const char* sharpness = "sharpness";
inline constexpr const char* attack    = "attack";
inline constexpr const char* release   = "release";
inline constexpr const char* lookahead = "lookahead";
inline constexpr const char* relative  = "relative";
inline constexpr const char* delta     = "delta";
inline constexpr const char* mix         = "mix";
inline constexpr const char* output      = "output";
inline constexpr const char* channelMode = "channelMode";
inline constexpr const char* scListen    = "scListen";
inline constexpr const char* extSc       = "extSc";
inline constexpr const char* sensLow     = "sensLow";
inline constexpr const char* sensMid     = "sensMid";
inline constexpr const char* sensHigh    = "sensHigh";

inline constexpr double kSensFreqLowHz  = 1500.0;
inline constexpr double kSensFreqMidHz  = 5000.0;
inline constexpr double kSensFreqHighHz = 11000.0;

enum ModeIndex : int
{
    kVocal     = 0,
    kResonance = 1,
    kWideband  = 2,
    kSplit     = 3,
    kMaster    = 4,
    kSpectral  = 5,
    kModeCount = 6
};

enum ChannelModeIndex : int
{
    kChStereo   = 0,
    kChMid      = 1,
    kChSide     = 2,
    kChDualMono = 3,
    kChCount    = 4
};

inline constexpr std::array<const char*, kModeCount> kModeNames {
    "VOCAL", "RESONANCE", "WIDEBAND", "SPLIT", "MASTER", "SPECTRAL"
};

inline constexpr std::array<const char*, kModeCount> kModeShortNames {
    "VOCAL", "RESON", "WIDE", "SPLIT", "MASTR", "SPECTR"
};

inline constexpr std::array<const char*, kChCount> kChannelModeNames {
    "STEREO", "MID", "SIDE", "DUAL-MONO"
};

inline constexpr std::array<const char*, kChCount> kChannelModeShortNames {
    "STEREO", "MID", "SIDE", "DUAL"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using P = juce::AudioParameterFloat;
    using B = juce::AudioParameterBool;
    using C = juce::AudioParameterChoice;
    using R = juce::NormalisableRange<float>;
    using PID = juce::ParameterID;

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<B>(PID(bypass, 1), "Bypass", false));

    juce::StringArray modeChoices;
    for (auto* m : kModeNames)
        modeChoices.add(m);
    p.push_back(std::make_unique<C>(PID(mode, 1), "Mode", modeChoices, kVocal));

    p.push_back(std::make_unique<P>(PID(freq, 1), "Frequency", R(1500.0f, 14000.0f, 1.0f, 0.42f), 6500.0f));
    p.push_back(std::make_unique<P>(PID(width, 1), "Width / Q", R(0.4f, 6.0f, 0.01f, 0.50f), 1.6f));
    p.push_back(std::make_unique<P>(PID(threshold, 1), "Threshold", R(-48.0f, 0.0f, 0.1f, 1.0f), -20.0f));
    p.push_back(std::make_unique<P>(PID(range, 1), "Max Range", R(0.0f, 24.0f, 0.1f, 1.0f), 12.0f));
    p.push_back(std::make_unique<P>(PID(sharpness, 1), "Sharpness", R(0.0f, 100.0f, 0.5f, 1.0f), 55.0f));

    p.push_back(std::make_unique<P>(PID(attack, 1), "Attack", R(0.1f, 20.0f, 0.05f, 0.42f), 1.5f));
    p.push_back(std::make_unique<P>(PID(release, 1), "Release", R(10.0f, 300.0f, 0.5f, 0.48f), 65.0f));
    p.push_back(std::make_unique<P>(PID(lookahead, 1), "Lookahead", R(0.0f, 5.0f, 0.05f, 1.0f), 1.5f));

    p.push_back(std::make_unique<B>(PID(relative, 1), "Relative / Auto Threshold", true));
    p.push_back(std::make_unique<B>(PID(delta, 1), "Listen / Delta", false));

    p.push_back(std::make_unique<P>(PID(mix, 1), "Mix", R(0.0f, 100.0f, 0.5f, 1.0f), 100.0f));
    p.push_back(std::make_unique<P>(PID(output, 1), "Output", R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));

    juce::StringArray chChoices;
    for (auto* c : kChannelModeNames)
        chChoices.add(c);
    p.push_back(std::make_unique<C>(PID(channelMode, 1), "Channel Mode", chChoices, kChStereo));
    p.push_back(std::make_unique<B>(PID(scListen, 1), "SC Listen", false));
    p.push_back(std::make_unique<B>(PID(extSc, 1), "External Sidechain", false));

    p.push_back(std::make_unique<P>(PID(sensLow, 1),  "Sensitivity Low-Mid",  R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));
    p.push_back(std::make_unique<P>(PID(sensMid, 1),  "Sensitivity Presence", R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));
    p.push_back(std::make_unique<P>(PID(sensHigh, 1), "Sensitivity Air",      R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));

    return { p.begin(), p.end() };
}
} // namespace NDeEss::params

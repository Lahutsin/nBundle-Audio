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

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<B>(bypass, "Bypass", false));

    juce::StringArray modeChoices;
    for (auto* m : kModeNames)
        modeChoices.add(m);
    p.push_back(std::make_unique<C>(mode, "Mode", modeChoices, kVocal));

    p.push_back(std::make_unique<P>(freq, "Frequency", R(1500.0f, 14000.0f, 1.0f, 0.42f), 6500.0f));
    p.push_back(std::make_unique<P>(width, "Width / Q", R(0.4f, 6.0f, 0.01f, 0.50f), 1.6f));
    p.push_back(std::make_unique<P>(threshold, "Threshold", R(-48.0f, 0.0f, 0.1f, 1.0f), -20.0f));
    p.push_back(std::make_unique<P>(range, "Max Range", R(0.0f, 24.0f, 0.1f, 1.0f), 12.0f));
    p.push_back(std::make_unique<P>(sharpness, "Sharpness", R(0.0f, 100.0f, 0.5f, 1.0f), 55.0f));

    p.push_back(std::make_unique<P>(attack, "Attack", R(0.1f, 20.0f, 0.05f, 0.42f), 1.5f));
    p.push_back(std::make_unique<P>(release, "Release", R(10.0f, 300.0f, 0.5f, 0.48f), 65.0f));
    p.push_back(std::make_unique<P>(lookahead, "Lookahead", R(0.0f, 5.0f, 0.05f, 1.0f), 1.5f));

    p.push_back(std::make_unique<B>(relative, "Relative / Auto Threshold", true));
    p.push_back(std::make_unique<B>(delta, "Listen / Delta", false));

    p.push_back(std::make_unique<P>(mix, "Mix", R(0.0f, 100.0f, 0.5f, 1.0f), 100.0f));
    p.push_back(std::make_unique<P>(output, "Output", R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));

    juce::StringArray chChoices;
    for (auto* c : kChannelModeNames)
        chChoices.add(c);
    p.push_back(std::make_unique<C>(channelMode, "Channel Mode", chChoices, kChStereo));
    p.push_back(std::make_unique<B>(scListen, "SC Listen", false));
    p.push_back(std::make_unique<B>(extSc, "External Sidechain", false));

    p.push_back(std::make_unique<P>(sensLow,  "Sensitivity Low-Mid",  R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));
    p.push_back(std::make_unique<P>(sensMid,  "Sensitivity Presence", R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));
    p.push_back(std::make_unique<P>(sensHigh, "Sensitivity Air",      R(-12.0f, 12.0f, 0.1f, 1.0f), 0.0f));

    return { p.begin(), p.end() };
}
} // namespace NDeEss::params

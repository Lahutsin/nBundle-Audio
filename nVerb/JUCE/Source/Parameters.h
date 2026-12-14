#pragma once

#include <array>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NVerb::params
{
inline constexpr const char* power        = "power";
inline constexpr const char* mode         = "mode";
inline constexpr const char* decay        = "decay";
inline constexpr const char* preDelay     = "preDelay";
inline constexpr const char* preDelaySync = "preDelaySync";
inline constexpr const char* size         = "size";
inline constexpr const char* diffusion    = "diffusion";
inline constexpr const char* dampFreq     = "dampFreq";
inline constexpr const char* modRate      = "modRate";
inline constexpr const char* modDepth     = "modDepth";
inline constexpr const char* hpfFreq      = "hpfFreq";
inline constexpr const char* lpfFreq      = "lpfFreq";
inline constexpr const char* lowShelfDb   = "lowShelfDb";
inline constexpr const char* highShelfDb  = "highShelfDb";
inline constexpr const char* duckAmount   = "duckAmount";
inline constexpr const char* duckRelease  = "duckRelease";
inline constexpr const char* width        = "width";
inline constexpr const char* mix          = "mix";
inline constexpr const char* freeze       = "freeze";
inline constexpr const char* killDry      = "killDry";
inline constexpr const char* extSc        = "extSc";
inline constexpr const char* mixLock      = "mixLock";
inline constexpr const char* outputGain   = "outputGain";
inline constexpr const char* erLevel      = "erLevel";
inline constexpr const char* bassMult     = "bassMult";
inline constexpr const char* highMult     = "highMult";

inline constexpr int kModeCount = 8;
inline constexpr std::array<const char*, kModeCount> kModeNames {
    "PLATE", "HALL", "ROOM", "CHAMBER", "SHIMMER", "NONLIN", "SPRING", "BLACKHOLE"
};

enum ModeIndex
{
    kPlate     = 0,
    kHall      = 1,
    kRoom      = 2,
    kChamber   = 3,
    kShimmer   = 4,
    kNonlin    = 5,
    kSpring    = 6,
    kBlackhole = 7
};

// Map 0..250 ms pre-delay knob onto the first 9 musical divisions of nbundle::dsp::kSyncDivNames (1/32 .. 1/4)
inline constexpr int kPreDelaySyncDivCount = 9;

inline int preDelayMsToSyncIndex(float preDelayMs) noexcept
{
    const float norm = juce::jlimit(0.0f, 1.0f, preDelayMs / 250.0f);
    return juce::jlimit(0, kPreDelaySyncDivCount - 1,
                        static_cast<int>(std::round(norm * static_cast<float>(kPreDelaySyncDivCount - 1))));
}

inline const char* preDelaySyncLabel(float preDelayMs) noexcept
{
    return nbundle::dsp::kSyncDivNames[static_cast<size_t>(preDelayMsToSyncIndex(preDelayMs))];
}

inline float resolvePreDelayMs(float rawMs, bool synced, double bpm) noexcept
{
    if (!synced)
        return juce::jlimit(0.0f, 250.0f, rawMs);
    const int idx = preDelayMsToSyncIndex(rawMs);
    const double ms = nbundle::dsp::syncDivisionToMs(idx, bpm);
    return static_cast<float>(juce::jlimit(0.0, 250.0, ms));
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto makeLog = [](float mn, float mx, float mid) {
        juce::NormalisableRange<float> r(mn, mx, 0.001f);
        r.setSkewForCentre(mid);
        return r;
    };

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { power, 1 }, "Power", true));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { mode, 1 }, "Reverb Mode",
        juce::StringArray { "PLATE", "HALL", "ROOM", "CHAMBER", "SHIMMER", "NONLIN", "SPRING", "BLACKHOLE" }, kHall));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { decay, 1 }, "Decay",
        makeLog(0.2f, 20.0f, 2.5f), 2.4f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { preDelay, 1 }, "Pre-Delay",
        juce::NormalisableRange<float>(0.0f, 250.0f, 0.1f, 0.65f), 22.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { preDelaySync, 1 }, "Pre-Delay Sync", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { size, 1 }, "Size",
        juce::NormalisableRange<float>(20.0f, 150.0f, 0.5f), 100.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { diffusion, 1 }, "Diffusion",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 78.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { dampFreq, 1 }, "Damping Freq",
        makeLog(1000.0f, 20000.0f, 5500.0f), 6800.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { modRate, 1 }, "Mod Rate",
        makeLog(0.1f, 5.0f, 0.8f), 0.75f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { modDepth, 1 }, "Mod Depth",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 32.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hpfFreq, 1 }, "Tail HPF",
        makeLog(20.0f, 800.0f, 120.0f), 85.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lpfFreq, 1 }, "Tail LPF",
        makeLog(1000.0f, 20000.0f, 6500.0f), 12500.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lowShelfDb, 1 }, "Tail Low Shelf",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { highShelfDb, 1 }, "Tail High Shelf",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { duckAmount, 1 }, "Ducking",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { duckRelease, 1 }, "Duck Release",
        makeLog(20.0f, 500.0f, 160.0f), 180.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { width, 1 }, "Stereo Width",
        juce::NormalisableRange<float>(0.0f, 200.0f, 0.5f), 100.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { mix, 1 }, "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 32.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { freeze, 1 }, "Freeze", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { killDry, 1 }, "Kill Dry", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { extSc, 1 }, "Ext Sidechain", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { mixLock, 1 }, "Mix Lock", false));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { outputGain, 1 }, "Output Gain",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { erLevel, 1 }, "ER Level",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 50.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { bassMult, 1 }, "Bass Decay Mult",
        makeLog(0.5f, 2.0f, 1.0f), 1.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { highMult, 1 }, "High Decay Mult",
        makeLog(0.25f, 1.5f, 1.0f), 1.0f));

    return { p.begin(), p.end() };
}
} // namespace NVerb::params

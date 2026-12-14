#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NDouble::params
{
inline constexpr const char* kPower         = "power";
inline constexpr const char* kVoices        = "voices";
inline constexpr const char* kHarmonyMode   = "harmonyMode";
inline constexpr const char* kHarmKey       = "harmKey";
inline constexpr const char* kHarmScale     = "harmScale";
inline constexpr const char* kDetune        = "detune";
inline constexpr const char* kDelaySpread   = "delaySpread";
inline constexpr const char* kPreDelay      = "preDelay";
inline constexpr const char* kPreSync       = "preSync";
inline constexpr const char* kPreSyncDiv    = "preSyncDiv";
inline constexpr const char* kModulation    = "modulation";
inline constexpr const char* kFormantSpread = "formantSpread";
inline constexpr const char* kFormantLock   = "formantLock";
inline constexpr const char* kWidth         = "width";
inline constexpr const char* kLowMonoFreq   = "lowMonoFreq";
inline constexpr const char* kHpf           = "hpf";
inline constexpr const char* kLpf           = "lpf";
inline constexpr const char* kDuck          = "duck";
inline constexpr const char* kSibGuard      = "sibGuard";
inline constexpr const char* kMix           = "mix";
inline constexpr const char* kKillDry       = "killDry";
inline constexpr const char* kOutput        = "output";

inline constexpr std::array<const char*, 4> kVoicePan {
    "voice1Pan", "voice2Pan", "voice3Pan", "voice4Pan"
};
inline constexpr std::array<const char*, 4> kVoiceTrim {
    "voice1Trim", "voice2Trim", "voice3Trim", "voice4Trim"
};

inline constexpr int kVoiceModeCount = 2;
inline constexpr std::array<const char*, kVoiceModeCount> kVoiceModeNames {
    "2 VOICES", "4 VOICES"
};

inline constexpr int kHarmonyModeCount = 10;
inline constexpr std::array<const char*, kHarmonyModeCount> kHarmonyModeNames {
    "UNISON", "+12 ST", "-12 ST", "OCT +/-", "+7 ST",
    "3RD UP", "3RD DN", "3RD +/-", "6TH UP", "5TH/3RD"
};

inline constexpr int kHarmKeyCount = 12;
inline constexpr std::array<const char*, kHarmKeyCount> kHarmKeyNames {
    "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
};

inline constexpr int kHarmScaleCount = 5;
inline constexpr std::array<const char*, kHarmScaleCount> kHarmScaleNames {
    "Major", "Minor", "Dorian", "Mixolydian", "Pentatonic"
};

inline constexpr int kPreSyncDivCount = 7;
inline constexpr std::array<const char*, kPreSyncDivCount> kPreSyncDivNames {
    "1/64", "1/32", "1/16", "1/16T", "1/8", "1/8D", "1/4"
};

inline double syncDivBeats(int index) noexcept
{
    static constexpr std::array<double, kPreSyncDivCount> kBeats {
        0.0625, 0.125, 0.25, 1.0 / 6.0, 0.5, 0.75, 1.0
    };
    const int idx = (index < 0) ? 0 : (index >= kPreSyncDivCount ? kPreSyncDivCount - 1 : index);
    return kBeats[static_cast<size_t>(idx)];
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kPower, 1), "Power", true));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kVoices, 1), "Voices",
        juce::StringArray { "2 VOICES", "4 VOICES" }, 1));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kHarmonyMode, 1), "Harmony Mode",
        juce::StringArray {
            "UNISON", "+12 ST", "-12 ST", "OCT +/-", "+7 ST",
            "3RD UP", "3RD DN", "3RD +/-", "6TH UP", "5TH/3RD"
        }, 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kHarmKey, 1), "Harmony Key",
        juce::StringArray { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kHarmScale, 1), "Harmony Scale",
        juce::StringArray { "Major", "Minor", "Dorian", "Mixolydian", "Pentatonic" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDetune, 1), "Detune",
        juce::NormalisableRange<float>(0.0f, 50.0f, 0.1f, 0.85f), 14.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDelaySpread, 1), "Delay / Spread",
        juce::NormalisableRange<float>(0.0f, 40.0f, 0.1f, 0.85f), 16.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kPreDelay, 1), "Pre-Delay",
        juce::NormalisableRange<float>(0.0f, 80.0f, 0.5f, 0.85f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kPreSync, 1), "Pre-Delay Sync", false));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kPreSyncDiv, 1), "Pre-Delay Sync Div",
        juce::StringArray { "1/64", "1/32", "1/16", "1/16T", "1/8", "1/8D", "1/4" }, 2));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kModulation, 1), "Modulation",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 28.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kFormantSpread, 1), "Formant Spread",
        juce::NormalisableRange<float>(-100.0f, 100.0f, 0.5f), 25.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kFormantLock, 1), "Vocal Lock", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kWidth, 1), "Width",
        juce::NormalisableRange<float>(0.0f, 200.0f, 0.5f), 120.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kLowMonoFreq, 1), "Low Mono",
        juce::NormalisableRange<float>(20.0f, 250.0f, 1.0f, 0.6f), 20.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kHpf, 1), "Wet HPF",
        juce::NormalisableRange<float>(20.0f, 600.0f, 1.0f, 0.45f), 120.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kLpf, 1), "Wet LPF",
        juce::NormalisableRange<float>(2000.0f, 20000.0f, 10.0f, 0.4f), 14000.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kDuck, 1), "Duck",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kSibGuard, 1), "Sibilance Guard",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kMix, 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 42.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kKillDry, 1), "Kill Dry", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kOutput, 1), "Output",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    for (size_t v = 0; v < 4; ++v)
    {
        const juce::String vNum(static_cast<int>(v + 1));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(kVoicePan[v], 1), "Voice " + vNum + " Pan",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(kVoiceTrim[v], 1), "Voice " + vNum + " Trim",
            juce::NormalisableRange<float>(-12.0f, 6.0f, 0.1f), 0.0f));
    }

    return { params.begin(), params.end() };
}
} // namespace NDouble::params

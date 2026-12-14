#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NMod::params
{
inline constexpr const char* power    = "power";
inline constexpr const char* mode     = "mode";
inline constexpr const char* sync     = "sync";
inline constexpr const char* rate     = "rate";
inline constexpr const char* syncDiv  = "syncDiv";
inline constexpr const char* depth    = "depth";
inline constexpr const char* feedback = "feedback";
inline constexpr const char* envMod       = "envMod";
inline constexpr const char* envInvert    = "envInvert";
inline constexpr const char* extSc        = "extSc";
inline constexpr const char* tzf          = "tzf";
inline constexpr const char* barberpole   = "barberpole";
inline constexpr const char* voices       = "voices";
inline constexpr const char* lfoShape     = "lfoShape";
inline constexpr const char* centerFreq   = "centerFreq";
inline constexpr const char* harmonicTrem = "harmonicTrem";
inline constexpr const char* spread       = "spread";
inline constexpr const char* warmth   = "warmth";
inline constexpr const char* hpf      = "hpf";
inline constexpr const char* width    = "width";
inline constexpr const char* mix      = "mix";
inline constexpr const char* output   = "output";

inline constexpr int kModeChorus    = 0;
inline constexpr int kModeDimension = 1;
inline constexpr int kModeFlanger   = 2;
inline constexpr int kModePhaser    = 3;
inline constexpr int kModeTremolo   = 4;
inline constexpr int kModeCount     = 5;

inline constexpr std::array<const char*, kModeCount> kModeNames {
    "CHORUS", "DIMENSION", "FLANGER", "PHASER", "TREMOLO"
};

inline constexpr std::array<const char*, kModeCount> kModeShortNames {
    "CHORUS", "DIMEN", "FLANGE", "PHASER", "TREM"
};

inline constexpr int kVoicesCount = 4;
inline constexpr std::array<int, kVoicesCount> kVoiceCounts { 2, 4, 6, 8 };
inline constexpr std::array<int, kVoicesCount> kPhaserStages { 4, 6, 8, 12 };

inline constexpr std::array<const char*, kVoicesCount> kVoiceLabels {
    "2", "4", "6", "8"
};

inline constexpr std::array<const char*, kVoicesCount> kStageLabels {
    "4", "6", "8", "12"
};

inline constexpr int kLfoSine       = 0;
inline constexpr int kLfoTriangle   = 1;
inline constexpr int kLfoDrift      = 2;
inline constexpr int kLfoShapeCount = 3;

inline constexpr std::array<const char*, kLfoShapeCount> kLfoShapeNames {
    "SINE", "TRI", "DRIFT"
};

inline constexpr int kBarberpoleOff   = 0;
inline constexpr int kBarberpoleUp    = 1;
inline constexpr int kBarberpoleDown  = 2;
inline constexpr int kBarberpoleCount = 3;

inline constexpr std::array<const char*, kBarberpoleCount> kBarberpoleNames {
    "OFF", "UP", "DOWN"
};

inline constexpr std::array<const char*, kBarberpoleCount> kBarberpoleShortNames {
    "BP: OFF", "BP: UP", "BP: DN"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(power, 1), "Power", true));

    juce::StringArray modeChoices;
    for (const auto* n : kModeNames)
        modeChoices.add(n);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(mode, 1), "Mode", modeChoices, kModeChorus));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(sync, 1), "Tempo Sync", false));

    auto rateRange = juce::NormalisableRange<float>(0.05f, 12.0f, 0.01f);
    rateRange.setSkewForCentre(1.2f);
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(rate, 1), "Rate", rateRange, 0.55f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    juce::StringArray divChoices;
    for (const auto* d : nbundle::dsp::kSyncDivNames)
        divChoices.add(d);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(syncDiv, 1), "Sync Division", divChoices, 8)); // 1/4

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(depth, 1), "Depth",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 62.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(feedback, 1), "Feedback",
        juce::NormalisableRange<float>(-95.0f, 95.0f, 0.1f), 14.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(envMod, 1), "Env Follow",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(tzf, 1), "Through-Zero", true));

    juce::StringArray voiceChoices;
    for (const auto* v : kVoiceLabels)
        voiceChoices.add(v);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(voices, 1), "Voices / Stages", voiceChoices, 1)); // 4 voices / 6 stages

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(spread, 1), "Spread",
        juce::NormalisableRange<float>(0.0f, 180.0f, 0.5f), 110.0f,
        juce::AudioParameterFloatAttributes().withLabel("deg")));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(warmth, 1), "Warmth",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 42.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    auto hpfRange = juce::NormalisableRange<float>(20.0f, 600.0f, 1.0f);
    hpfRange.setSkewForCentre(120.0f);
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(hpf, 1), "HPF", hpfRange, 95.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(width, 1), "Width",
        juce::NormalisableRange<float>(0.0f, 200.0f, 0.5f), 120.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(mix, 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(output, 1), "Output",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    juce::StringArray lfoShapeChoices;
    for (const auto* s : kLfoShapeNames)
        lfoShapeChoices.add(s);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(lfoShape, 1), "LFO Shape", lfoShapeChoices, kLfoSine));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(centerFreq, 1), "Manual / Center Freq",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(harmonicTrem, 1), "Harmonic Tremolo", false));

    juce::StringArray barberpoleChoices;
    for (const auto* b : kBarberpoleNames)
        barberpoleChoices.add(b);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(barberpole, 1), "Barberpole Phaser", barberpoleChoices, kBarberpoleOff));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(extSc, 1), "External Sidechain", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(envInvert, 1), "Env Duck", false));

    return { p.begin(), p.end() };
}
} // namespace NMod::params

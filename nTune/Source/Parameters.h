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
inline constexpr const char* kLiveMode    = "liveMode";
inline constexpr const char* kVoiceRange  = "voiceRange";
inline constexpr const char* kMidiTarget  = "midiTarget";
inline constexpr const char* kRefPitch    = "refPitch";
inline constexpr const char* kAmount      = "amount";
inline constexpr const char* kTolerance   = "tolerance";
inline constexpr const char* kNoteTransition = "noteTransition";
inline constexpr const char* kGraphMode      = "graphMode";
inline constexpr const char* kGraphCapture   = "graphCapture";
inline constexpr const char* kJustIntonation = "justIntonation";
inline constexpr const char* kHarmonyMode    = "harmonyMode";
inline constexpr const char* kHarmonyMix     = "harmonyMix";
inline constexpr const char* kHarmonySpread  = "harmonySpread";
inline constexpr const char* kHarmonyVoice1  = "harmonyVoice1";
inline constexpr const char* kHarmonyVoice2  = "harmonyVoice2";

inline constexpr int kVoiceRangeCount = 4;
inline constexpr std::array<const char*, kVoiceRangeCount> kVoiceRangeNames {
    "All", "Soprano", "Alto/Tenor", "Low Male"
};
inline constexpr std::array<const char*, kVoiceRangeCount> kVoiceRangeShortNames {
    "ALL", "SOPRANO", "ALTO/TENOR", "LOW MALE"
};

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

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kLiveMode, 1), "Live Mode", false));

    juce::StringArray voiceRangeChoices;
    for (const auto* n : kVoiceRangeNames) voiceRangeChoices.add(n);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kVoiceRange, 1), "Voice Range", voiceRangeChoices, 0));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kMidiTarget, 1), "MIDI Target", false));

    auto hzFmt = [](float v, int) { return juce::String(v, 1) + " Hz"; };
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kRefPitch, 1), "A4 Reference",
        juce::NormalisableRange<float>(415.0f, 466.0f, 0.1f), 440.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(hzFmt)));

    auto tolCtFmt = [](float v, int)
    {
        return juce::String(static_cast<int>(std::round(v))) + " ct";
    };

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kAmount, 1), "Correction Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kTolerance, 1), "Tolerance",
        juce::NormalisableRange<float>(0.0f, 50.0f, 0.5f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(tolCtFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kNoteTransition, 1), "Note Transition",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f, 0.7f), 10.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));

    // Graph Mode (Melodyne / Auto-Tune Pro offline & timeline note-blob editing)
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kGraphMode, 1), "Graph Mode", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kGraphCapture, 1), "Graph Capture", false));

    // Just Intonation & 4-Voice Poly Harmony APVTS Controls
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID(kJustIntonation, 1), "Just Intonation", false));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID(kHarmonyMode, 1), "Harmony Mode",
        juce::StringArray { "OFF", "INTERVALS", "MIDI CHORD" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kHarmonyMix, 1), "Harmony Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kHarmonySpread, 1), "Harmony Spread",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 75.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kHarmonyVoice1, 1), "Harmony Voice 1",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 1.0f), 4.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(stFmt)));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID(kHarmonyVoice2, 1), "Harmony Voice 2",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 1.0f), 7.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(stFmt)));

    return { p.begin(), p.end() };
}
} // namespace NTune::params

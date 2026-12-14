#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NGate::params
{
inline constexpr const char* kPower      = "power";
inline constexpr const char* kMode       = "mode";
inline constexpr const char* kThreshold  = "threshold";
inline constexpr const char* kHysteresis = "hysteresis";
inline constexpr const char* kRange      = "range";
inline constexpr const char* kAttack     = "attack";
inline constexpr const char* kHold       = "hold";
inline constexpr const char* kRelease    = "release";
inline constexpr const char* kLookahead  = "lookahead";
inline constexpr const char* kScHpf      = "scHpf";
inline constexpr const char* kScLpf      = "scLpf";
inline constexpr const char* kScListen   = "scListen";
inline constexpr const char* kExtSc      = "extSc";
inline constexpr const char* kDelta      = "delta";
inline constexpr const char* kDynClose   = "dynClose";
inline constexpr const char* kMix        = "mix";
inline constexpr const char* kOutput     = "output";
inline constexpr const char* kRatio      = "ratio";
inline constexpr const char* kKnee       = "knee";
inline constexpr const char* kScSlope    = "scSlope";
inline constexpr const char* kStereoMode = "stereoMode";
inline constexpr const char* kMidiTrigger = "midiTrigger";
inline constexpr const char* kMidiOut    = "midiOut";
inline constexpr const char* kMidiNote   = "midiNote";
inline constexpr const char* kTrigMode   = "trigMode";
inline constexpr const char* kSplitGate  = "splitGate";
inline constexpr const char* kSplitFreq  = "splitFreq";

inline constexpr int kModeCount = 4;
inline constexpr int kStereoModeCount = 3;
inline constexpr int kTrigModeCount = 2;

enum Mode
{
    kGate = 0,
    kExpander = 1,
    kUpwardExp = 2,
    kDuckGate = 3
};

enum StereoMode
{
    kLinked = 0,
    kDualMono = 1,
    kMidSide = 2
};

enum TrigMode
{
    kTrigLevel = 0,
    kTrigTransient = 1
};

inline const std::array<const char*, kModeCount> kModeNames {
    "GATE", "EXPANDER", "UPWARD EXP", "DUCK GATE"
};

inline const std::array<const char*, kStereoModeCount> kStereoModeNames {
    "LINKED", "DUAL-MONO", "M-S"
};

inline const std::array<const char*, kTrigModeCount> kTrigModeNames {
    "LEVEL", "TRANSIENT"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    auto addBool = [&](const char* id, const char* name, bool defVal)
    {
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defVal));
    };

    auto addChoice = [&](const char* id, const char* name, const juce::StringArray& choices, int defIdx)
    {
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defIdx));
    };

    auto addFloat = [&](const char* id, const char* name, float minV, float maxV, float step, float skew, float defV)
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name, range, defV));
    };

    addBool(kPower, "Power", true);
    {
        juce::StringArray modeChoices;
        for (auto* s : kModeNames)
            modeChoices.add(s);
        addChoice(kMode, "Mode", modeChoices, kGate);
    }

    addFloat(kThreshold,  "Threshold",  -80.0f, 0.0f,     0.1f,  1.0f,  -36.0f);
    addFloat(kHysteresis, "Hysteresis",   0.0f, 18.0f,    0.1f,  1.0f,    4.0f);
    addFloat(kRange,      "Range",      -80.0f, 18.0f,    0.1f,  1.0f,  -60.0f);
    addFloat(kAttack,     "Attack",       0.05f, 100.0f,  0.01f, 0.40f,   1.5f);
    addFloat(kHold,       "Hold",         0.0f, 1000.0f,  0.1f,  0.45f,  80.0f);
    addFloat(kRelease,    "Release",      5.0f, 2000.0f,  0.1f,  0.45f, 180.0f);
    addFloat(kLookahead,  "Lookahead",    0.0f, 10.0f,    0.05f, 1.0f,    2.0f);
    addFloat(kScHpf,      "SC HPF",      20.0f, 2000.0f,  1.0f,  0.40f,  60.0f);
    addFloat(kScLpf,      "SC LPF",     500.0f, 20000.0f, 1.0f,  0.40f, 16000.0f);
    addBool(kScListen,    "SC Listen",  false);
    addBool(kExtSc,       "Ext SC",     false);
    addBool(kDelta,       "Delta",      false);
    addFloat(kDynClose,   "Dyn Close",    0.0f, 100.0f,   0.1f,  1.0f,    0.0f);
    addFloat(kMix,        "Mix",          0.0f, 100.0f,   0.1f,  1.0f,  100.0f);
    addFloat(kOutput,     "Output",     -12.0f, 12.0f,    0.1f,  1.0f,    0.0f);

    addFloat(kRatio,      "Ratio",        1.2f, 10.0f,    0.1f,  0.60f,   3.0f);
    addFloat(kKnee,       "Knee",         0.0f, 18.0f,    0.1f,  1.0f,    0.0f);
    addChoice(kScSlope,   "SC Slope",     juce::StringArray { "12 dB/oct", "24 dB/oct" }, 1);
    {
        juce::StringArray stereoChoices;
        for (auto* s : kStereoModeNames)
            stereoChoices.add(s);
        addChoice(kStereoMode, "Stereo Mode", stereoChoices, kLinked);
    }
    addBool(kMidiTrigger, "MIDI Trigger", false);
    addBool(kMidiOut,     "MIDI Out",     false);
    layout.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { kMidiNote, 1 }, "MIDI Note", 0, 127, 36));

    {
        juce::StringArray trigChoices;
        for (auto* s : kTrigModeNames)
            trigChoices.add(s);
        addChoice(kTrigMode, "Trigger Mode", trigChoices, kTrigLevel);
    }
    addBool(kSplitGate,   "Split-Band Gate", false);
    addFloat(kSplitFreq,  "Split Freq",  150.0f, 4000.0f, 1.0f, 0.40f, 800.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NGate::params

#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NVerDel::params
{
inline constexpr const char* kPower           = "power";
inline constexpr const char* kRouting         = "routing";
inline constexpr const char* kColorMode       = "colorMode";

// Reverb Engine
inline constexpr const char* kRevMode         = "revMode";
inline constexpr const char* kRevDecay        = "revDecay";
inline constexpr const char* kRevPreDelay     = "revPreDelay";
inline constexpr const char* kRevPreSync      = "revPreSync";
inline constexpr const char* kRevPreSyncDiv   = "revPreSyncDiv";
inline constexpr const char* kRevSize         = "revSize";
inline constexpr const char* kRevDiffusion    = "revDiffusion";
inline constexpr const char* kRevModRate      = "revModRate";
inline constexpr const char* kRevModDepth     = "revModDepth";
inline constexpr const char* kRevHpf          = "revHpf";
inline constexpr const char* kRevLpf          = "revLpf";
inline constexpr const char* kRevShimmer      = "revShimmer";
inline constexpr const char* kRevShimmerPitch = "revShimmerPitch";
inline constexpr const char* kRevLevel        = "revLevel";
inline constexpr const char* kFreeze          = "freeze";

// Echo Engine
inline constexpr const char* kEchoMode        = "echoMode";
inline constexpr const char* kEchoDelay       = "echoDelay";
inline constexpr const char* kEchoSync        = "echoSync";
inline constexpr const char* kEchoSyncDiv     = "echoSyncDiv";
inline constexpr const char* kEchoSyncDivR    = "echoSyncDivR";
inline constexpr const char* kEchoPingPong    = "echoPingPong";
inline constexpr const char* kEchoOffset      = "echoOffset";
inline constexpr const char* kEchoFeedback    = "echoFeedback";
inline constexpr const char* kEchoSpread      = "echoSpread";
inline constexpr const char* kEchoDriveDetune = "echoDriveDetune";
inline constexpr const char* kEchoHpf         = "echoHpf";
inline constexpr const char* kEchoLpf         = "echoLpf";
inline constexpr const char* kEchoTimeMode    = "echoTimeMode";
inline constexpr const char* kEchoPitch       = "echoPitch";
inline constexpr const char* kEchoPattern     = "echoPattern";
inline constexpr const char* kEchoLevel       = "echoLevel";
inline constexpr const char* kEchoFreeze      = "echoFreeze";

// Global Master
inline constexpr const char* kCrossSend       = "crossSend";
inline constexpr const char* kMix             = "mix";
inline constexpr const char* kMixLock         = "mixLock";
inline constexpr const char* kKillDry         = "killDry";
inline constexpr const char* kWidth           = "width";
inline constexpr const char* kDuck            = "duck";
inline constexpr const char* kDuckTarget      = "duckTarget";
inline constexpr const char* kDuckRelease     = "duckRelease";
inline constexpr const char* kDuckHpf         = "duckHpf";
inline constexpr const char* kDuckLpf         = "duckLpf";
inline constexpr const char* kExtSc           = "extSc";
inline constexpr const char* kOutput          = "output";

inline constexpr int kRevModeCount     = 8;
inline constexpr int kEchoModeCount    = 12;
inline constexpr int kColorModeCount   = 4;
inline constexpr int kEchoPitchCount   = 5;
inline constexpr int kEchoPatternCount = 4;

inline const std::array<const char*, kRevModeCount> kRevModeNames {
    "ROOM", "CHAMBER", "PLATE", "HALL", "CATHEDRAL", "SPACE", "FROZEN", "NONLIN"
};

inline const std::array<const char*, kEchoModeCount> kEchoModeNames {
    "MODERN", "TAPE", "DIGITAL", "ANALOG",
    "LOFI", "DETUNE", "REVERSE", "REV OCT UP",
    "REV OCT DN", "REV UP/DN", "SPARKLE", "SWARM"
};

inline const std::array<const char*, kEchoModeCount> kEchoModeShortNames {
    "MODERN", "TAPE", "DIGITAL", "ANALOG",
    "LOFI", "DETUNE", "REVERSE", "REV OCT+",
    "REV OCT-", "REV +/-", "SPARKLE", "SWARM"
};

inline const std::array<const char*, kColorModeCount> kColorModeNames {
    "BRIGHT", "NEUTRAL", "DARK", "STUDIO"
};

inline const std::array<const char*, 3> kRoutingNames {
    "ECHO > REV", "REV > ECHO", "PARALLEL"
};

inline const std::array<const char*, 5> kShimmerPitchNames {
    "-12 st", "-7 st", "+5 st", "+7 st", "+12 st"
};

inline const std::array<const char*, 3> kDuckTargetNames {
    "BOTH", "REV", "ECHO"
};

inline const std::array<const char*, 2> kEchoTimeModeNames {
    "GLIDE", "FADE"
};

inline const std::array<const char*, kEchoPitchCount> kEchoPitchNames {
    "OFF", "+12 ST", "-12 ST", "+7 ST", "-7 ST"
};

inline const std::array<const char*, kEchoPatternCount> kEchoPatternNames {
    "STRAIGHT", "GOLDEN", "TRIPLET", "CASCADE"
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
    addChoice(kRouting, "Routing", juce::StringArray { "ECHO > REV", "REV > ECHO", "PARALLEL" }, 0);
    addChoice(kColorMode, "Color Mode", juce::StringArray { "BRIGHT", "NEUTRAL", "DARK", "STUDIO" }, 1);

    // Reverb
    {
        juce::StringArray revChoices;
        for (auto* s : kRevModeNames)
            revChoices.add(s);
        addChoice(kRevMode, "Reverb Mode", revChoices, 3); // HALL
    }
    addFloat(kRevDecay,    "Decay",       0.1f,    20.0f,    0.01f, 0.45f, 2.8f);
    addFloat(kRevPreDelay, "Pre-Delay",   0.0f,    250.0f,   0.1f,  0.60f, 18.0f);
    addBool(kRevPreSync,   "Pre-Delay Sync", false);
    {
        juce::StringArray syncChoices;
        for (auto* s : nbundle::dsp::kSyncDivNames)
            syncChoices.add(s);
        addChoice(kRevPreSyncDiv, "Pre-Delay Div", syncChoices, 0); // 1/32
    }
    addFloat(kRevSize,      "Size",        20.0f,   150.0f,   0.1f,  1.0f,  100.0f);
    addFloat(kRevDiffusion, "Diffusion",   0.0f,    100.0f,   0.1f,  1.0f,  75.0f);
    addFloat(kRevModRate,   "Mod Rate",    0.05f,   5.0f,     0.01f, 0.55f, 0.45f);
    addFloat(kRevModDepth,  "Mod Depth",   0.0f,    100.0f,   0.1f,  1.0f,  28.0f);
    addFloat(kRevHpf,       "Reverb HPF",  20.0f,   800.0f,   1.0f,  0.40f, 80.0f);
    addFloat(kRevLpf,       "Reverb LPF",  1000.0f, 20000.0f, 1.0f,  0.40f, 12000.0f);
    addFloat(kRevShimmer,   "Shimmer",     0.0f,    100.0f,   0.1f,  1.0f,  0.0f);
    {
        juce::StringArray pitchChoices;
        for (auto* s : kShimmerPitchNames)
            pitchChoices.add(s);
        addChoice(kRevShimmerPitch, "Shimmer Pitch", pitchChoices, 4); // +12 st
    }
    addFloat(kRevLevel,     "Reverb Level",0.0f,    100.0f,   0.1f,  1.0f,  75.0f);
    addBool(kFreeze, "Freeze", false);

    // Echo
    {
        juce::StringArray echoChoices;
        for (auto* s : kEchoModeNames)
            echoChoices.add(s);
        addChoice(kEchoMode, "Echo Mode", echoChoices, 0); // MODERN
    }
    addFloat(kEchoDelay, "Delay", 1.0f, 2000.0f, 0.1f, 0.45f, 375.0f);
    addBool(kEchoSync, "Echo Sync", false);
    {
        juce::StringArray syncChoices;
        for (auto* s : nbundle::dsp::kSyncDivNames)
            syncChoices.add(s);
        addChoice(kEchoSyncDiv, "Sync Division", syncChoices, 8); // 1/4
        juce::StringArray syncChoicesR;
        syncChoicesR.add("LINK L");
        for (auto* s : nbundle::dsp::kSyncDivNames)
            syncChoicesR.add(s);
        addChoice(kEchoSyncDivR, "Sync Division R", syncChoicesR, 0); // LINK L
    }
    addBool(kEchoPingPong,     "Ping-Pong",      false);
    addFloat(kEchoOffset,      "L/R Offset",     -30.0f, 30.0f, 0.1f, 1.0f, 0.0f);
    addFloat(kEchoFeedback,    "Feedback",       0.0f, 100.0f, 0.1f, 1.0f, 38.0f);
    addFloat(kEchoSpread,      "Spread",         0.0f, 100.0f, 0.1f, 1.0f, 30.0f);
    addFloat(kEchoDriveDetune, "Drive / Detune", 0.0f, 100.0f, 0.1f, 1.0f, 20.0f);
    addFloat(kEchoHpf,         "Echo HPF",       20.0f, 2000.0f, 1.0f, 0.40f, 20.0f);
    addFloat(kEchoLpf,         "Echo LPF",       500.0f, 20000.0f, 1.0f, 0.40f, 20000.0f);
    addChoice(kEchoTimeMode,   "Echo Time Mode", juce::StringArray { "GLIDE", "FADE" }, 0);
    {
        juce::StringArray echoPitchChoices;
        for (auto* s : kEchoPitchNames)
            echoPitchChoices.add(s);
        addChoice(kEchoPitch, "Echo Pitch", echoPitchChoices, 0); // OFF
    }
    {
        juce::StringArray echoPatternChoices;
        for (auto* s : kEchoPatternNames)
            echoPatternChoices.add(s);
        addChoice(kEchoPattern, "Echo Pattern", echoPatternChoices, 0); // STRAIGHT
    }
    addFloat(kEchoLevel,       "Echo Level",     0.0f, 100.0f, 0.1f, 1.0f, 65.0f);
    addBool(kEchoFreeze,       "Echo Freeze",    false);

    // Master
    addFloat(kCrossSend,   "Cross-Send",   0.0f,    100.0f,  0.1f, 1.0f,  100.0f);
    addFloat(kMix,         "Mix",          0.0f,    100.0f,  0.1f, 1.0f,  42.0f);
    addBool(kMixLock,      "Mix Lock",     false);
    addBool(kKillDry,      "Kill Dry",     false);
    addFloat(kWidth,       "Width",        -100.0f, 200.0f,  0.1f, 1.0f,  100.0f);
    addFloat(kDuck,        "Duck",         0.0f,    100.0f,  0.1f, 1.0f,  15.0f);
    addChoice(kDuckTarget, "Duck Target",  juce::StringArray { "BOTH", "REV", "ECHO" }, 0);
    addFloat(kDuckRelease, "Duck Release", 20.0f,   500.0f,  1.0f, 0.55f, 140.0f);
    addFloat(kDuckHpf,     "Duck HPF",     20.0f,   1000.0f, 1.0f, 0.40f, 20.0f);
    addFloat(kDuckLpf,     "Duck LPF",     1000.0f, 20000.0f, 1.0f, 0.40f, 20000.0f);
    addBool(kExtSc,        "Ext Sidechain",false);
    addFloat(kOutput,      "Output",       -12.0f,  12.0f,   0.1f, 1.0f,  0.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NVerDel::params

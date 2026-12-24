#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NFilter::params
{
inline constexpr const char* kPower       = "power";
inline constexpr const char* kMixLock     = "mix_lock";

// Filter Core
inline constexpr const char* kFilterMode    = "filter_mode";
inline constexpr const char* kFilterRouting = "filter_routing";
inline constexpr const char* kFilterBMode   = "filter_b_mode";
inline constexpr const char* kFilterBMorph  = "filter_b_morph";
inline constexpr const char* kCutoff        = "cutoff";
inline constexpr const char* kResonance     = "resonance";
inline constexpr const char* kDrive         = "drive";
inline constexpr const char* kDrivePos      = "drive_pos";
inline constexpr const char* kSpread        = "spread";
inline constexpr const char* kMix           = "mix";
inline constexpr const char* kOutput        = "output";

// LFO
inline constexpr const char* kLfoShape    = "lfo_shape";
inline constexpr const char* kLfoSync     = "lfo_sync";
inline constexpr const char* kLfoRate     = "lfo_rate";
inline constexpr const char* kLfoSyncDiv  = "lfo_sync_div";
inline constexpr const char* kLfoDepth    = "lfo_depth";
inline constexpr const char* kLfoStereo   = "lfo_stereo";

// Envelope Follower
inline constexpr const char* kEnvDepth    = "env_depth";
inline constexpr const char* kEnvAttack   = "env_attack";
inline constexpr const char* kEnvRelease  = "env_release";

// 8-Step Sequencer & Transient Trigger Reset
inline constexpr const char* kStepDepth   = "step_depth";
inline constexpr const char* kStepSync    = "step_sync";
inline constexpr const char* kStepRate    = "step_rate";
inline constexpr const char* kStepSyncDiv = "step_sync_div";
inline constexpr const char* kStepSmooth  = "step_smooth";
inline constexpr const char* kStepLength  = "step_length";
inline constexpr const char* kTrigReset   = "trig_reset";
inline constexpr const char* kTrigThresh  = "trig_thresh";

// Sidechain & MIDI
inline constexpr const char* kExtSc       = "ext_sc";
inline constexpr const char* kMidiTrack   = "midi_track";
inline constexpr const char* kMidiVel     = "midi_vel";
inline constexpr const char* kMidiRetrig  = "midi_retrig";
inline constexpr const char* kMidiEnv     = "midi_env";

inline constexpr std::array<const char*, 8> kStepIds {{
    "step_0", "step_1", "step_2", "step_3", "step_4", "step_5", "step_6", "step_7"
}};

inline constexpr int kFilterModeCount = 7;
inline constexpr std::array<const char*, kFilterModeCount> kFilterModeNames {{
    "LP 24dB", "LP 12dB", "HP 24dB", "BP 12dB", "NOTCH", "COMB", "FORMANT"
}};
inline constexpr std::array<const char*, kFilterModeCount> kFilterModeShortNames {{
    "LP 24", "LP 12", "HP 24", "BP 12", "NOTCH", "COMB", "FORMANT"
}};
inline constexpr std::array<const char*, kFilterModeCount> kFilterBModeNames {{
    "LP 24dB", "LP 12dB", "HP 24dB", "BP 12dB", "NOTCH", "COMB", "FORMANT"
}};

inline constexpr int kDrivePosCount = 3;
inline constexpr std::array<const char*, kDrivePosCount> kDrivePosNames {{
    "PRE", "POST", "BOTH"
}};

inline constexpr int kFilterRoutingCount = 3;
inline constexpr std::array<const char*, kFilterRoutingCount> kFilterRoutingNames {{
    "SINGLE", "SERIAL", "PARALLEL"
}};

inline constexpr int kLfoShapeCount = 5;
inline constexpr std::array<const char*, kLfoShapeCount> kLfoShapeNames {{
    "Sine", "Tri", "Saw", "Square", "S&H"
}};

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto normRange = [](float minV, float maxV, float step, float skew = 1.0f)
    {
        juce::NormalisableRange<float> r(minV, maxV, step);
        r.skew = skew;
        return r;
    };

    auto makeChoices = [](const auto& arr)
    {
        juce::StringArray sa;
        for (const auto* s : arr)
            sa.add(s);
        return sa;
    };

    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kPower, 1), "Power", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kMixLock, 1), "Mix Lock", false));

    // Filter Core
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kFilterMode, 1), "Filter Mode", makeChoices(kFilterModeNames), 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kFilterRouting, 1), "Filter Routing", makeChoices(kFilterRoutingNames), 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kFilterBMode, 1), "Filter B Mode", makeChoices(kFilterBModeNames), 2));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kFilterBMorph, 1), "Filter B Morph", normRange(-36.0f, 36.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kCutoff, 1), "Cutoff", normRange(20.0f, 20000.0f, 0.1f, 0.28f), 1200.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kResonance, 1), "Resonance", normRange(0.0f, 100.0f, 0.1f), 25.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kDrive, 1), "Drive", normRange(0.0f, 100.0f, 0.1f), 12.0f));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kDrivePos, 1), "Drive Routing", makeChoices(kDrivePosNames), 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kSpread, 1), "Spread", normRange(-100.0f, 100.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMix, 1), "Mix", normRange(0.0f, 100.0f, 0.1f), 100.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kOutput, 1), "Output", normRange(-12.0f, 12.0f, 0.1f), 0.0f));

    // LFO
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kLfoShape, 1), "LFO Shape", makeChoices(kLfoShapeNames), 0));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kLfoSync, 1), "LFO Sync", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kLfoRate, 1), "LFO Rate", normRange(0.05f, 20.0f, 0.01f, 0.38f), 1.2f));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kLfoSyncDiv, 1), "LFO Sync Div", makeChoices(nbundle::dsp::kSyncDivNames), 5));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kLfoDepth, 1), "LFO Depth", normRange(-100.0f, 100.0f, 0.1f), 30.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kLfoStereo, 1), "LFO Stereo Phase", normRange(0.0f, 180.0f, 0.5f), 0.0f));

    // Envelope Follower
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEnvDepth, 1), "Env Depth", normRange(-100.0f, 100.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEnvAttack, 1), "Env Attack", normRange(1.0f, 100.0f, 0.1f, 0.45f), 10.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEnvRelease, 1), "Env Release", normRange(10.0f, 1000.0f, 0.5f, 0.45f), 150.0f));

    // 8-Step Sequencer & Transient Trigger Reset
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kStepDepth, 1), "Step Depth", normRange(-100.0f, 100.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kStepSync, 1), "Step Sync", true));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kStepRate, 1), "Step Rate", normRange(0.25f, 20.0f, 0.01f, 0.40f), 4.0f));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kStepSyncDiv, 1), "Step Sync Div", makeChoices(nbundle::dsp::kSyncDivNames), 2));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kStepSmooth, 1), "Step Smooth", normRange(0.0f, 100.0f, 0.1f), 10.0f));
    p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID(kStepLength, 1), "Step Length", 2, 8, 8));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kTrigReset, 1), "Trigger Reset", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kTrigThresh, 1), "Trigger Threshold", normRange(-48.0f, 0.0f, 0.5f), -18.0f));

    // Sidechain & MIDI
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kExtSc, 1), "Ext Sidechain", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMidiTrack, 1), "MIDI Track", normRange(0.0f, 100.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMidiVel, 1), "MIDI Velocity", normRange(0.0f, 100.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kMidiRetrig, 1), "MIDI Retrig", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kMidiEnv, 1), "MIDI Env", false));

    constexpr std::array<float, 8> kDefaultSteps {{ 0.85f, 0.35f, 0.65f, 0.20f, 0.95f, 0.45f, 0.70f, 0.30f }};
    for (int i = 0; i < 8; ++i)
    {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(kStepIds[static_cast<size_t>(i)], 1),
            "Step " + juce::String(i + 1),
            normRange(0.0f, 1.0f, 0.01f),
            kDefaultSteps[static_cast<size_t>(i)]));
    }

    return { p.begin(), p.end() };
}
} // namespace NFilter::params

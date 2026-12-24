#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

namespace NVerDel::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    int routing;          // 0=ECHO>REV, 1=REV>ECHO, 2=PARALLEL
    int colorMode;        // 0=BRIGHT, 1=NEUTRAL, 2=DARK, 3=STUDIO
    int revMode;          // 0..7
    float revDecay;
    float revPreDelay;
    float revSize;
    float revModRate;
    float revModDepth;
    float revHpf;
    float revLpf;
    float revLevel;
    bool freeze;
    int echoMode;         // 0..11
    float echoDelay;
    bool echoSync;
    int echoSyncDiv;
    float echoFeedback;
    float echoSpread;
    float echoDriveDetune;
    float echoLevel;
    float mix;
    float width;
    float duck;
    float output;
    int echoPitch { 0 };       // 0=OFF, 1=+12 ST, 2=-12 ST, 3=+7 ST, 4=-7 ST
    int echoPattern { 0 };     // 0=STRAIGHT, 1=GOLDEN, 2=TRIPLET, 3=CASCADE
    float duckHpf { 20.0f };
    float duckLpf { 20000.0f };
};

inline constexpr std::array<PresetSpec, 18> kFactoryPresets {{
    // Ambient & Space (4)
    {
        "Future Cathedral", "Ambient & Space",
        0, 1, 4, 6.8f, 32.0f, 128.0f, 0.38f, 45.0f, 90.0f, 11500.0f, 82.0f, false,
        0, 420.0f, false, 8, 44.0f, 72.0f, 22.0f, 62.0f, 48.0f, 135.0f, 18.0f, 0.0f
    },
    {
        "Orbit Swarm", "Ambient & Space",
        0, 0, 5, 8.5f, 45.0f, 140.0f, 0.25f, 60.0f, 110.0f, 14000.0f, 85.0f, false,
        11, 510.0f, true, 9, 56.0f, 88.0f, 35.0f, 70.0f, 52.0f, 150.0f, 22.0f, 0.0f
    },
    {
        "Frozen Glass Pad", "Ambient & Space",
        1, 0, 6, 16.0f, 15.0f, 135.0f, 0.18f, 55.0f, 140.0f, 15000.0f, 90.0f, false,
        5, 340.0f, false, 8, 48.0f, 80.0f, 42.0f, 55.0f, 55.0f, 145.0f, 10.0f, 0.0f
    },
    {
        "Deep Horizon", "Ambient & Space",
        0, 2, 5, 11.2f, 55.0f, 145.0f, 0.30f, 48.0f, 65.0f, 6800.0f, 84.0f, false,
        3, 625.0f, false, 10, 52.0f, 65.0f, 28.0f, 60.0f, 46.0f, 130.0f, 20.0f, 0.0f
    },

    // Vocals & Plates (3)
    {
        "Lead Vox Ducking Plate", "Vocals & Plates",
        0, 3, 2, 2.2f, 24.0f, 95.0f, 0.55f, 25.0f, 160.0f, 10500.0f, 78.0f, false,
        0, 285.0f, true, 8, 28.0f, 38.0f, 12.0f, 52.0f, 36.0f, 115.0f, 48.0f, 0.0f
    },
    {
        "Studio Air Chamber", "Vocals & Plates",
        0, 0, 1, 1.7f, 16.0f, 85.0f, 0.48f, 22.0f, 130.0f, 13500.0f, 74.0f, false,
        0, 195.0f, true, 5, 22.0f, 25.0f, 10.0f, 45.0f, 32.0f, 110.0f, 35.0f, 0.0f
    },
    {
        "Lush Pop Hall", "Vocals & Plates",
        0, 1, 3, 2.9f, 28.0f, 105.0f, 0.42f, 34.0f, 120.0f, 11800.0f, 80.0f, false,
        5, 375.0f, true, 8, 32.0f, 55.0f, 24.0f, 54.0f, 38.0f, 125.0f, 42.0f, 0.0f
    },

    // Tape & Vintage (3)
    {
        "Dub Tape Echo", "Tape & Vintage",
        0, 2, 1, 2.4f, 12.0f, 90.0f, 0.65f, 32.0f, 100.0f, 7200.0f, 65.0f, false,
        1, 333.0f, true, 6, 58.0f, 28.0f, 55.0f, 82.0f, 44.0f, 105.0f, 18.0f, 0.0f
    },
    {
        "BBD Warm Room", "Tape & Vintage",
        0, 2, 0, 1.1f, 8.0f, 72.0f, 0.35f, 18.0f, 85.0f, 5800.0f, 68.0f, false,
        3, 240.0f, false, 5, 42.0f, 20.0f, 40.0f, 74.0f, 38.0f, 95.0f, 12.0f, 0.0f
    },
    {
        "Cassette LoFi Memory", "Tape & Vintage",
        1, 2, 3, 3.6f, 20.0f, 98.0f, 0.90f, 52.0f, 180.0f, 4900.0f, 72.0f, false,
        4, 410.0f, false, 8, 46.0f, 45.0f, 65.0f, 68.0f, 45.0f, 90.0f, 15.0f, 0.0f
    },

    // Reverse & Pitch (3)
    {
        "Shimmer Sparkle Hall", "Reverse & Pitch",
        0, 0, 3, 5.4f, 30.0f, 122.0f, 0.40f, 42.0f, 120.0f, 14500.0f, 84.0f, false,
        10, 460.0f, true, 8, 52.0f, 68.0f, 30.0f, 72.0f, 48.0f, 140.0f, 20.0f, 0.0f
    },
    {
        "Reverse Crystal Wash", "Reverse & Pitch",
        0, 1, 5, 4.8f, 22.0f, 118.0f, 0.35f, 38.0f, 100.0f, 13000.0f, 76.0f, false,
        7, 500.0f, true, 8, 44.0f, 60.0f, 25.0f, 78.0f, 46.0f, 130.0f, 24.0f, 0.0f
    },
    {
        "Dual Octave Mirrors", "Reverse & Pitch",
        1, 3, 2, 3.8f, 18.0f, 110.0f, 0.50f, 36.0f, 130.0f, 12500.0f, 74.0f, false,
        9, 440.0f, false, 8, 48.0f, 75.0f, 28.0f, 76.0f, 47.0f, 145.0f, 16.0f, 0.0f
    },

    // Rhythmic & Drums (3)
    {
        "80s Gated NonLin", "Rhythmic & Drums",
        1, 3, 7, 0.9f, 5.0f, 82.0f, 0.25f, 12.0f, 95.0f, 11000.0f, 88.0f, false,
        2, 160.0f, true, 2, 18.0f, 15.0f, 32.0f, 40.0f, 38.0f, 120.0f, 8.0f, 0.0f
    },
    {
        "Dotted 8th Pulse", "Rhythmic & Drums",
        0, 0, 0, 1.3f, 10.0f, 76.0f, 0.40f, 18.0f, 140.0f, 12000.0f, 58.0f, false,
        2, 375.0f, true, 6, 45.0f, 32.0f, 22.0f, 80.0f, 40.0f, 115.0f, 28.0f, 0.0f
    },
    {
        "Tight Snare Chamber", "Rhythmic & Drums",
        0, 3, 1, 1.4f, 14.0f, 68.0f, 0.30f, 15.0f, 150.0f, 9800.0f, 80.0f, false,
        0, 125.0f, false, 2, 14.0f, 12.0f, 15.0f, 42.0f, 30.0f, 105.0f, 10.0f, 0.0f
    },

    // Flagship Showcase Presets (2)
    {
        "Crystal Pitch Echo", "Reverse & Pitch",
        0, 0, 5, 5.6f, 28.0f, 126.0f, 0.35f, 40.0f, 140.0f, 14000.0f, 74.0f, false,
        0, 375.0f, true, 6, 56.0f, 68.0f, 18.0f, 78.0f, 46.0f, 140.0f, 20.0f, 0.0f,
        1, 1, 20.0f, 20000.0f
    },
    {
        "Vocal Mid-Ducked Space", "Vocals & Plates",
        0, 3, 2, 3.2f, 26.0f, 108.0f, 0.45f, 28.0f, 150.0f, 11500.0f, 82.0f, false,
        0, 320.0f, true, 8, 36.0f, 48.0f, 14.0f, 58.0f, 40.0f, 125.0f, 65.0f, 0.0f,
        0, 3, 300.0f, 5000.0f
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index, bool respectMixLock = true)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];
    const bool mixLocked = respectMixLock && nbundle::dsp::loadBool(apvts, params::kMixLock, false);

    nbundle::dsp::setParamPlain(apvts, params::kPower, 1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRouting, static_cast<float>(p.routing));
    nbundle::dsp::setParamPlain(apvts, params::kColorMode, static_cast<float>(p.colorMode));

    nbundle::dsp::setParamPlain(apvts, params::kRevMode, static_cast<float>(p.revMode));
    nbundle::dsp::setParamPlain(apvts, params::kRevDecay, p.revDecay);
    nbundle::dsp::setParamPlain(apvts, params::kRevPreDelay, p.revPreDelay);
    nbundle::dsp::setParamPlain(apvts, params::kRevPreSync, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRevPreSyncDiv, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRevSize, p.revSize);
    nbundle::dsp::setParamPlain(apvts, params::kRevDiffusion, 75.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRevModRate, p.revModRate);
    nbundle::dsp::setParamPlain(apvts, params::kRevModDepth, p.revModDepth);
    nbundle::dsp::setParamPlain(apvts, params::kRevHpf, p.revHpf);
    nbundle::dsp::setParamPlain(apvts, params::kRevLpf, p.revLpf);
    nbundle::dsp::setParamPlain(apvts, params::kRevShimmer, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRevShimmerPitch, 4.0f);
    nbundle::dsp::setParamPlain(apvts, params::kRevLevel, p.revLevel);
    nbundle::dsp::setParamPlain(apvts, params::kFreeze, p.freeze ? 1.0f : 0.0f);

    nbundle::dsp::setParamPlain(apvts, params::kEchoMode, static_cast<float>(p.echoMode));
    nbundle::dsp::setParamPlain(apvts, params::kEchoDelay, p.echoDelay);
    nbundle::dsp::setParamPlain(apvts, params::kEchoSync, p.echoSync ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoSyncDiv, static_cast<float>(p.echoSyncDiv));
    nbundle::dsp::setParamPlain(apvts, params::kEchoSyncDivR, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoPingPong, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoOffset, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoFeedback, p.echoFeedback);
    nbundle::dsp::setParamPlain(apvts, params::kEchoSpread, p.echoSpread);
    nbundle::dsp::setParamPlain(apvts, params::kEchoDriveDetune, p.echoDriveDetune);
    nbundle::dsp::setParamPlain(apvts, params::kEchoHpf, 20.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoLpf, 20000.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoTimeMode, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kEchoPitch, static_cast<float>(p.echoPitch));
    nbundle::dsp::setParamPlain(apvts, params::kEchoPattern, static_cast<float>(p.echoPattern));
    nbundle::dsp::setParamPlain(apvts, params::kEchoLevel, p.echoLevel);
    nbundle::dsp::setParamPlain(apvts, params::kEchoFreeze, 0.0f);

    if (!mixLocked)
        nbundle::dsp::setParamPlain(apvts, params::kMix, p.mix);

    nbundle::dsp::setParamPlain(apvts, params::kCrossSend, 100.0f);
    nbundle::dsp::setParamPlain(apvts, params::kWidth, p.width);
    nbundle::dsp::setParamPlain(apvts, params::kDuck, p.duck);
    nbundle::dsp::setParamPlain(apvts, params::kDuckTarget, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDuckRelease, 140.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDuckHpf, p.duckHpf);
    nbundle::dsp::setParamPlain(apvts, params::kDuckLpf, p.duckLpf);
    nbundle::dsp::setParamPlain(apvts, params::kOutput, p.output);
}
} // namespace NVerDel::presets

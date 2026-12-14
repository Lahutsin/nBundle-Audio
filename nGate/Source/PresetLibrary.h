#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NGate::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    int mode;            // 0=GATE, 1=EXPANDER, 2=UPWARD EXP, 3=DUCK GATE
    float threshold;     // -80..0 dB
    float hysteresis;    // 0..18 dB
    float range;         // -80..+18 dB
    float attack;        // 0.05..100 ms
    float hold;          // 0..1000 ms
    float release;       // 5..2000 ms
    float lookahead;     // 0..10 ms
    float scHpf;         // 20..2000 Hz
    float scLpf;         // 500..20000 Hz
    bool extSc;
    float mix;           // 0..100 %
    float output;        // -12..+12 dB
    int trigMode { 0 };  // 0=LEVEL, 1=TRANSIENT
    bool splitGate { false };
    float splitFreq { 800.0f }; // 150..4000 Hz
};

inline constexpr std::array<PresetSpec, 16> kFactoryPresets {{
    // Drums & Percussion (5)
    {
        "Tight Kick Gate", "Drums & Percussion",
        0, -24.0f, 5.0f, -72.0f, 0.15f, 45.0f, 95.0f, 2.5f, 40.0f, 250.0f, false, 100.0f, 0.0f
    },
    {
        "Snare Bleed Remover", "Drums & Percussion",
        0, -28.0f, 6.0f, -54.0f, 0.10f, 35.0f, 115.0f, 3.0f, 140.0f, 5500.0f, false, 100.0f, 0.0f
    },
    {
        "Tom Sustain Sculptor", "Drums & Percussion",
        0, -32.0f, 5.5f, -60.0f, 0.25f, 110.0f, 260.0f, 2.5f, 65.0f, 4000.0f, false, 100.0f, 0.0f
    },
    {
        "Hi-Hat Choke", "Drums & Percussion",
        0, -26.0f, 4.0f, -48.0f, 0.10f, 18.0f, 55.0f, 1.5f, 950.0f, 18000.0f, false, 100.0f, 0.0f
    },
    {
        "Drum Room Upward Punch", "Drums & Percussion",
        2, -18.0f, 3.0f, 12.0f, 1.2f, 40.0f, 220.0f, 2.0f, 70.0f, 12000.0f, false, 85.0f, -1.5f
    },

    // Vocals & Voice (3)
    {
        "Natural Vocal Gate", "Vocals & Voice",
        1, -42.0f, 4.5f, -24.0f, 2.5f, 120.0f, 240.0f, 3.5f, 120.0f, 9500.0f, false, 100.0f, 0.0f
    },
    {
        "Broadcast Voiceover", "Vocals & Voice",
        0, -44.0f, 6.0f, -38.0f, 1.5f, 160.0f, 280.0f, 4.0f, 100.0f, 8000.0f, false, 100.0f, 0.5f
    },
    {
        "Whisper & Breath Lift", "Vocals & Voice",
        2, -26.0f, 2.5f, 9.0f, 4.0f, 65.0f, 260.0f, 2.0f, 150.0f, 14000.0f, false, 70.0f, -1.0f
    },

    // Guitars & Bass (3)
    {
        "Guitar Amp Hum Killer", "Guitars & Bass",
        0, -38.0f, 5.0f, -76.0f, 0.5f, 85.0f, 140.0f, 2.0f, 110.0f, 6500.0f, false, 100.0f, 0.0f
    },
    {
        "Djent Tight Palm Mute", "Guitars & Bass",
        0, -24.0f, 3.5f, -80.0f, 0.08f, 12.0f, 45.0f, 2.5f, 180.0f, 4500.0f, false, 100.0f, 0.0f
    },
    {
        "Bass DI Noise Floor", "Guitars & Bass",
        1, -40.0f, 4.0f, -45.0f, 1.8f, 95.0f, 210.0f, 2.5f, 40.0f, 1800.0f, false, 100.0f, 0.0f
    },

    // Sidechain & Creative (3)
    {
        "Sidechain Rhythmic Gate", "Sidechain & Creative",
        3, -22.0f, 4.0f, -42.0f, 0.5f, 25.0f, 130.0f, 1.5f, 35.0f, 16000.0f, true, 100.0f, 0.0f
    },
    {
        "Acoustic Room Lift", "Sidechain & Creative",
        2, -22.0f, 3.0f, 10.5f, 5.0f, 80.0f, 340.0f, 1.5f, 85.0f, 15000.0f, false, 75.0f, -1.0f
    },
    {
        "Gentle Downward Expander", "Sidechain & Creative",
        1, -36.0f, 3.0f, -18.0f, 3.0f, 90.0f, 260.0f, 2.0f, 60.0f, 14000.0f, false, 100.0f, 0.0f
    },

    // Flagship Drum Showcase (appended for 100% preset index compatibility)
    {
        "Ghost-Note Snare", "Drums & Percussion",
        0, -36.0f, 4.0f, -48.0f, 0.10f, 45.0f, 120.0f, 2.5f, 140.0f, 6500.0f, false, 100.0f, 0.0f,
        1, false, 800.0f
    },
    {
        "Split-Band Tom", "Drums & Percussion",
        0, -30.0f, 5.0f, -56.0f, 0.20f, 70.0f, 320.0f, 2.5f, 60.0f, 4500.0f, false, 100.0f, 0.0f,
        0, true, 650.0f
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index, bool /*preserveMix*/ = false)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,      1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMode,       static_cast<float>(p.mode));
    nbundle::dsp::setParamPlain(apvts, params::kThreshold,  p.threshold);
    nbundle::dsp::setParamPlain(apvts, params::kHysteresis, p.hysteresis);
    nbundle::dsp::setParamPlain(apvts, params::kRange,      p.range);
    nbundle::dsp::setParamPlain(apvts, params::kAttack,     p.attack);
    nbundle::dsp::setParamPlain(apvts, params::kHold,       p.hold);
    nbundle::dsp::setParamPlain(apvts, params::kRelease,    p.release);
    nbundle::dsp::setParamPlain(apvts, params::kLookahead,  p.lookahead);
    nbundle::dsp::setParamPlain(apvts, params::kScHpf,      p.scHpf);
    nbundle::dsp::setParamPlain(apvts, params::kScLpf,      p.scLpf);
    nbundle::dsp::setParamPlain(apvts, params::kScListen,   0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kExtSc,      p.extSc ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDelta,      0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kDynClose,   0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMix,        p.mix);
    nbundle::dsp::setParamPlain(apvts, params::kOutput,     p.output);
    nbundle::dsp::setParamPlain(apvts, params::kRatio,      3.0f);
    nbundle::dsp::setParamPlain(apvts, params::kKnee,       0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kScSlope,    1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kStereoMode, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMidiTrigger, 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMidiOut,    0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMidiNote,   36.0f);
    nbundle::dsp::setParamPlain(apvts, params::kTrigMode,   static_cast<float>(p.trigMode));
    nbundle::dsp::setParamPlain(apvts, params::kSplitGate,  p.splitGate ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kSplitFreq,  p.splitFreq);
}
} // namespace NGate::presets

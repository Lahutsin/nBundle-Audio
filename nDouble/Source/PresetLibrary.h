#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NDouble::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    int voices;           // 0 = 2 VOICES, 1 = 4 VOICES
    float detune;         // 0..50 cents
    float delaySpread;    // 0..40 ms
    float modulation;     // 0..100 %
    float formantSpread;  // -100..+100 %
    float width;          // 0..200 %
    float hpf;            // 20..600 Hz
    float lpf;            // 2000..20000 Hz
    float mix;            // 0..100 %
    bool killDry;
    float output;         // -12..+12 dB
    int harmonyMode { 0 };
    int harmKey { 0 };
    int harmScale { 0 };
    bool formantLock { false };
    float lowMonoFreq { 20.0f };
};

inline constexpr std::array<PresetSpec, 16> kFactoryPresets {{
    // name, category, voices, detune, delay, mod, formant, width, hpf, lpf, mix, killDry, output
    { "Wide Pop Chorus Vox",    "Vocals",    1, 14.0f, 16.0f, 28.0f,  25.0f, 125.0f, 130.0f, 14500.0f, 42.0f, false,  0.0f },
    { "Tight 80s MicroShift",   "Vocals",    0,  9.5f, 11.0f, 12.0f,   0.0f, 110.0f, 150.0f, 12000.0f, 38.0f, false,  0.0f },
    { "4-Voice Thickener",      "Vocals",    1, 18.0f, 22.0f, 35.0f,  40.0f, 135.0f, 110.0f, 13500.0f, 48.0f, false,  0.0f },
    { "Intimate Lead Air",      "Vocals",    0,  6.5f,  7.5f, 18.0f,  30.0f, 100.0f, 240.0f, 17500.0f, 30.0f, false,  0.0f },
    { "Modern R&B Hook",        "Vocals",    1, 12.0f, 14.0f, 24.0f, -35.0f, 130.0f, 140.0f, 15000.0f, 44.0f, false,  0.0f },
    { "Backing Vox Ensemble",   "Vocals",    1, 24.0f, 28.0f, 48.0f,  55.0f, 155.0f, 180.0f, 11500.0f, 65.0f, false, -0.5f },
    { "Whisper Double",         "Vocals",    0,  8.0f, 18.0f, 40.0f,  65.0f, 140.0f, 320.0f, 18000.0f, 36.0f, false,  0.0f },
    { "Acoustic Guitar Doubler","Instruments",0, 11.0f, 13.0f, 20.0f,  15.0f, 120.0f, 100.0f, 15500.0f, 40.0f, false,  0.0f },
    { "Wide Stereo Keys",       "Instruments",1, 15.0f, 19.0f, 32.0f, -20.0f, 145.0f,  80.0f, 16000.0f, 45.0f, false,  0.0f },
    { "Clean Bass Widener",     "Instruments",0,  7.0f,  9.0f, 10.0f,   0.0f, 115.0f, 280.0f,  7500.0f, 32.0f, false,  0.0f },
    { "Lush Synth Pad Stack",   "Synths",    1, 22.0f, 26.0f, 55.0f,  35.0f, 165.0f,  70.0f, 16500.0f, 52.0f, false, -0.5f },
    { "Analog Detune Wash",     "Synths",    1, 32.0f, 30.0f, 70.0f, -45.0f, 175.0f,  90.0f,  9500.0f, 58.0f, false, -0.5f },
    { "100% Wet Send Bus",      "Utility",   1, 16.0f, 18.0f, 30.0f,  25.0f, 125.0f, 160.0f, 14000.0f,100.0f, true,   0.0f },
    { "Extreme Slap Detune",    "Creative",  1, 42.0f, 36.0f, 65.0f,  80.0f, 185.0f, 120.0f, 12500.0f, 55.0f, false, -0.5f },
    { "Pop 3rd Harmony Stack",  "Vocals",    1, 10.0f, 16.0f, 22.0f,  45.0f, 130.0f, 110.0f, 14500.0f, 46.0f, false,  0.0f, 5, 0, 0, true, 130.0f },
    { "Gospel Triad Choir",     "Vocals",    1, 12.0f, 20.0f, 28.0f,  60.0f, 145.0f, 100.0f, 13500.0f, 52.0f, false, -0.5f, 9, 0, 0, true, 150.0f }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& state, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(state, params::kPower, 1.0f);
    nbundle::dsp::setParamPlain(state, params::kVoices, static_cast<float>(p.voices));
    nbundle::dsp::setParamPlain(state, params::kHarmonyMode, static_cast<float>(p.harmonyMode));
    nbundle::dsp::setParamPlain(state, params::kHarmKey, static_cast<float>(p.harmKey));
    nbundle::dsp::setParamPlain(state, params::kHarmScale, static_cast<float>(p.harmScale));
    nbundle::dsp::setParamPlain(state, params::kDetune, p.detune);
    nbundle::dsp::setParamPlain(state, params::kDelaySpread, p.delaySpread);
    nbundle::dsp::setParamPlain(state, params::kPreDelay, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kPreSync, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kPreSyncDiv, 2.0f);
    nbundle::dsp::setParamPlain(state, params::kModulation, p.modulation);
    nbundle::dsp::setParamPlain(state, params::kFormantSpread, p.formantSpread);
    nbundle::dsp::setParamPlain(state, params::kFormantLock, p.formantLock ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(state, params::kWidth, p.width);
    nbundle::dsp::setParamPlain(state, params::kLowMonoFreq, p.lowMonoFreq);
    nbundle::dsp::setParamPlain(state, params::kHpf, p.hpf);
    nbundle::dsp::setParamPlain(state, params::kLpf, p.lpf);
    nbundle::dsp::setParamPlain(state, params::kDuck, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kSibGuard, 0.0f);
    nbundle::dsp::setParamPlain(state, params::kMix, p.mix);
    nbundle::dsp::setParamPlain(state, params::kKillDry, p.killDry ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(state, params::kOutput, p.output);
    for (size_t v = 0; v < 4; ++v)
    {
        nbundle::dsp::setParamPlain(state, params::kVoicePan[v], 0.0f);
        nbundle::dsp::setParamPlain(state, params::kVoiceTrim[v], 0.0f);
    }
}
} // namespace NDouble::presets

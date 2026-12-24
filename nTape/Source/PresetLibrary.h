#pragma once

#include <array>
#include <algorithm>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NTape::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    float magnitude;
    float inputDb;
    float outputDb;
    float mix;
    bool  autoGain;

    // Noise
    bool  noiseOn;
    int   noiseType;
    float noiseLevel;
    float noiseFollow;
    float noiseTone;

    // Wobble
    bool  wobbleOn;
    float wowDepth;
    float wowRate;
    float flutterDepth;
    float flutterRate;
    float wobbleStereo;

    // Distort
    bool  satOn;
    int   satModel;
    float satDrive;
    float satBias;
    float satFocus;

    // Digital
    bool  digitalOn;
    float bitDepth;
    float srReduce;
    float crushSmooth;

    // Magnetic
    bool  magOn;
    float wear;
    float dropouts;
    float stereoWear;

    // Space & Tone
    bool  spaceOn;
    float spaceDecay;
    float spaceMix;
    float toneHpf;
    float toneLpf;
    float width;
};

inline constexpr std::array<FactoryPreset, 16> kFactoryPresets {{
    // 1. Vinyl 1 (Classic Lo-Fi)
    { "Vinyl 1 (Classic Lo-Fi)", "Lo-Fi",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  0, 38.0f, 70.0f, -15.0f,
      true,  36.0f, 0.55f, 20.0f, 8.5f, 35.0f,
      true,  2, 34.0f, 16.0f, 45.0f,
      false, 12.0f, 24000.0f, 30.0f,
      true,  28.0f, 14.0f, 40.0f,
      true,  0.75f, 16.0f, 65.0f, 11800.0f, 102.0f },

    // 2. Vinyl 2 (Dusty Crate)
    { "Vinyl 2 (Dusty Crate)", "Lo-Fi",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  0, 56.0f, 55.0f, -28.0f,
      true,  48.0f, 0.48f, 28.0f, 10.5f, 50.0f,
      true,  1, 46.0f, 22.0f, 55.0f,
      true,  11.0f, 22000.0f, 45.0f,
      true,  42.0f, 26.0f, 55.0f,
      true,  0.90f, 18.0f, 95.0f, 8200.0f, 92.0f },

    // 3. VHS Dream
    { "VHS Dream", "Retro Video",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  3, 42.0f, 60.0f, -20.0f,
      true,  58.0f, 0.72f, 42.0f, 12.0f, 68.0f,
      true,  1, 42.0f, 18.0f, 38.0f,
      false, 12.0f, 20000.0f, 40.0f,
      true,  55.0f, 38.0f, 75.0f,
      true,  1.45f, 28.0f, 75.0f, 7600.0f, 118.0f },

    // 4. Cassette Warmth
    { "Cassette Warmth", "Tape",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  1, 30.0f, 75.0f, -10.0f,
      true,  30.0f, 0.80f, 26.0f, 11.0f, 42.0f,
      true,  1, 48.0f, 14.0f, 52.0f,
      false, 14.0f, 28000.0f, 35.0f,
      true,  32.0f, 16.0f, 48.0f,
      false, 0.60f, 10.0f, 50.0f, 10800.0f, 98.0f },

    // 5. Reel 15 IPS Master
    { "Reel 15 IPS Master", "Mastering",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  2, 12.0f, 85.0f, 10.0f,
      true,  8.0f,  0.42f, 6.0f,  7.5f, 18.0f,
      true,  0, 28.0f, 8.0f,  60.0f,
      false, 16.0f, 48000.0f, 20.0f,
      true,  10.0f, 0.0f,  20.0f,
      false, 0.45f, 0.0f,  24.0f, 18500.0f, 104.0f },

    // 6. Reel 7.5 IPS Glue
    { "Reel 7.5 IPS Glue", "Mix Bus",
      100.0f, 0.5f, 0.0f, 100.0f, true,
      true,  2, 20.0f, 80.0f, -8.0f,
      true,  16.0f, 0.52f, 12.0f, 8.8f, 28.0f,
      true,  0, 44.0f, 15.0f, 50.0f,
      false, 16.0f, 44100.0f, 25.0f,
      true,  22.0f, 8.0f,  35.0f,
      false, 0.55f, 8.0f,  32.0f, 14800.0f, 102.0f },

    // 7. SP-1200 Crunch
    { "SP-1200 Crunch", "Sampler",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  0, 24.0f, 80.0f, 5.0f,
      false, 10.0f, 0.50f, 8.0f,  9.0f, 20.0f,
      true,  3, 52.0f, 18.0f, 62.0f,
      true,  10.5f, 12500.0f, 38.0f,
      false, 15.0f, 5.0f,  25.0f,
      false, 0.45f, 0.0f,  45.0f, 10200.0f, 94.0f },

    // 8. Broken Tape Dropouts
    { "Broken Tape Dropouts", "Creative",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  1, 46.0f, 45.0f, -15.0f,
      true,  72.0f, 0.95f, 55.0f, 14.5f, 82.0f,
      true,  1, 58.0f, 28.0f, 42.0f,
      false, 12.0f, 24000.0f, 30.0f,
      true,  78.0f, 82.0f, 90.0f,
      true,  1.20f, 24.0f, 80.0f, 7200.0f, 112.0f },

    // 9. Lo-Fi Piano Keys
    { "Lo-Fi Piano Keys", "Keys",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  0, 32.0f, 72.0f, -18.0f,
      true,  44.0f, 0.62f, 24.0f, 9.2f, 55.0f,
      true,  2, 30.0f, 14.0f, 48.0f,
      false, 12.0f, 26000.0f, 30.0f,
      true,  30.0f, 18.0f, 55.0f,
      true,  1.35f, 26.0f, 110.0f, 9600.0f, 116.0f },

    // 10. Dusty Boom-Bap Drums
    { "Dusty Boom-Bap Drums", "Drums",
      100.0f, 1.0f, 0.0f, 100.0f, true,
      true,  0, 30.0f, 90.0f, -5.0f,
      false, 12.0f, 0.50f, 10.0f, 9.0f, 20.0f,
      true,  3, 60.0f, 24.0f, 58.0f,
      true,  11.5f, 16500.0f, 28.0f,
      true,  24.0f, 10.0f, 30.0f,
      true,  0.52f, 14.0f, 38.0f, 11200.0f, 96.0f },

    // 11. Indie Guitar Wobble
    { "Indie Guitar Wobble", "Guitars",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  1, 22.0f, 75.0f, 8.0f,
      true,  52.0f, 0.90f, 34.0f, 11.5f, 65.0f,
      true,  2, 42.0f, 20.0f, 55.0f,
      false, 14.0f, 28000.0f, 30.0f,
      true,  28.0f, 16.0f, 50.0f,
      true,  1.55f, 32.0f, 120.0f, 10500.0f, 124.0f },

    // 12. Bedroom Vocal Radio
    { "Bedroom Vocal Radio", "Vocals",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  4, 34.0f, 85.0f, 18.0f,
      true,  18.0f, 0.68f, 14.0f, 9.0f, 22.0f,
      true,  4, 48.0f, 26.0f, 70.0f,
      true,  10.0f, 14000.0f, 45.0f,
      true,  20.0f, 12.0f, 25.0f,
      true,  0.65f, 18.0f, 380.0f, 4200.0f, 76.0f },

    // 13. 80s Synth Drift
    { "80s Synth Drift", "Synths",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  2, 18.0f, 65.0f, 12.0f,
      true,  42.0f, 0.46f, 26.0f, 8.2f, 78.0f,
      true,  0, 38.0f, 12.0f, 52.0f,
      false, 14.0f, 32000.0f, 25.0f,
      true,  26.0f, 12.0f, 65.0f,
      true,  1.85f, 30.0f, 55.0f, 12800.0f, 132.0f },

    // 14. Warm Analog Bus
    { "Warm Analog Bus", "Mix Bus",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      true,  2, 14.0f, 88.0f, -5.0f,
      true,  12.0f, 0.40f, 8.0f,  7.2f, 24.0f,
      true,  2, 32.0f, 12.0f, 58.0f,
      false, 16.0f, 48000.0f, 20.0f,
      true,  14.0f, 0.0f,  25.0f,
      false, 0.50f, 0.0f,  28.0f, 16800.0f, 106.0f },

    // 15. Subtle Mastering Sheen
    { "Subtle Mastering Sheen", "Mastering",
      60.0f,  0.0f, 0.0f, 100.0f, true,
      false, 2, 8.0f,  90.0f, 15.0f,
      false, 5.0f,  0.35f, 4.0f,  6.5f, 15.0f,
      true,  0, 22.0f, 6.0f,  65.0f,
      false, 24.0f, 48000.0f, 10.0f,
      false, 6.0f,  0.0f,  15.0f,
      false, 0.40f, 0.0f,  20.0f, 19800.0f, 103.0f },

    // 16. Init Clean
    { "Init Clean", "Utility",
      100.0f, 0.0f, 0.0f, 100.0f, true,
      false, 0, 25.0f, 70.0f, 0.0f,
      false, 25.0f, 0.65f, 15.0f, 9.5f, 35.0f,
      false, 0, 25.0f, 0.0f,  45.0f,
      false, 16.0f, 48000.0f, 25.0f,
      false, 20.0f, 15.0f, 40.0f,
      false, 0.75f, 15.0f, 20.0f, 20000.0f, 100.0f }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    using namespace nbundle::dsp;
    setParamPlain(apvts, params::kPower,        1.0f);
    setParamPlain(apvts, params::kMagnitude,    p.magnitude);
    setParamPlain(apvts, params::kInputDb,      p.inputDb);
    setParamPlain(apvts, params::kOutputDb,     p.outputDb);
    setParamPlain(apvts, params::kMix,          p.mix);
    setParamPlain(apvts, params::kAutoGain,     p.autoGain ? 1.0f : 0.0f);

    setParamPlain(apvts, params::kNoiseOn,      p.noiseOn ? 1.0f : 0.0f);
    setParamPlain(apvts, params::kNoiseType,    static_cast<float>(p.noiseType));
    setParamPlain(apvts, params::kNoiseLevel,   p.noiseLevel);
    setParamPlain(apvts, params::kNoiseFollow,  p.noiseFollow);
    setParamPlain(apvts, params::kNoiseTone,    p.noiseTone);

    setParamPlain(apvts, params::kWobbleOn,     p.wobbleOn ? 1.0f : 0.0f);
    setParamPlain(apvts, params::kWowDepth,     p.wowDepth);
    setParamPlain(apvts, params::kWowRate,      p.wowRate);
    setParamPlain(apvts, params::kFlutterDepth, p.flutterDepth);
    setParamPlain(apvts, params::kFlutterRate,  p.flutterRate);
    setParamPlain(apvts, params::kWobbleStereo, p.wobbleStereo);

    setParamPlain(apvts, params::kSatOn,        p.satOn ? 1.0f : 0.0f);
    setParamPlain(apvts, params::kSatModel,     static_cast<float>(p.satModel));
    setParamPlain(apvts, params::kSatDrive,     p.satDrive);
    setParamPlain(apvts, params::kSatBias,      p.satBias);
    setParamPlain(apvts, params::kSatFocus,     p.satFocus);

    setParamPlain(apvts, params::kDigitalOn,    p.digitalOn ? 1.0f : 0.0f);
    setParamPlain(apvts, params::kBitDepth,     p.bitDepth);
    setParamPlain(apvts, params::kSrReduce,     p.srReduce);
    setParamPlain(apvts, params::kCrushSmooth,  p.crushSmooth);

    setParamPlain(apvts, params::kMagOn,        p.magOn ? 1.0f : 0.0f);
    setParamPlain(apvts, params::kWear,         p.wear);
    setParamPlain(apvts, params::kDropouts,     p.dropouts);
    setParamPlain(apvts, params::kStereoWear,   p.stereoWear);

    setParamPlain(apvts, params::kSpaceOn,      p.spaceOn ? 1.0f : 0.0f);
    setParamPlain(apvts, params::kSpaceDecay,   p.spaceDecay);
    setParamPlain(apvts, params::kSpaceMix,     p.spaceMix);
    setParamPlain(apvts, params::kToneHpf,      p.toneHpf);
    setParamPlain(apvts, params::kToneLpf,      p.toneLpf);
    setParamPlain(apvts, params::kWidth,        p.width);
}
} // namespace NTape::presets

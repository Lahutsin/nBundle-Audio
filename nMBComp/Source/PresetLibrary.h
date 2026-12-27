#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NMBComp::presets
{
struct BandSpec
{
    float thresh;   // -60..0 dB
    float ratio;    // 1..20
    float knee;     // 0..18 dB
    float range;    // 0..36 dB
    float upThresh; // -60..-6 dB
    float upAmount; // 0..100 %
    float attack;   // 0.1..150 ms
    float release;  // 10..1500 ms
    float makeup;   // -12..+18 dB
    int mode { 0 }; // 0=ST, 1=MID, 2=SIDE
    bool bypass { false };
    nbundle::tube::Settings tube {};
};

struct PresetSpec
{
    const char* name;
    const char* category;
    int phaseMode;    // 0=MIN, 1=LIN
    float xover1;
    float xover2;
    float xover3;
    float ott;        // 0..100 %
    bool autoRel;
    float lookahead;  // 0..10 ms
    float stereoLink; // 0..100 %
    float mix;        // 0..100 %
    bool autoGain;
    float inGain;
    float outGain;
    std::array<BandSpec, params::kNumBands> bands;
};

inline constexpr int kInitPresetIndex = 15;

inline constexpr std::array<PresetSpec, 19> kFactoryPresets {{
    // 0: Mastering Glue
    {
        "Mastering Glue", "Mastering",
        0, 130.0f, 950.0f, 5200.0f, 0.0f, true, 1.5f, 100.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -16.0f, 2.2f,  6.0f,  6.0f, -42.0f,  0.0f, 22.0f, 180.0f,  0.5f, 0, false },
            { -18.0f, 2.0f,  8.0f,  5.0f, -42.0f,  0.0f, 14.0f, 140.0f,  0.3f, 0, false },
            { -19.0f, 2.2f,  7.0f,  5.5f, -42.0f,  0.0f,  8.0f, 110.0f,  0.4f, 0, false },
            { -20.0f, 2.0f,  6.0f,  5.0f, -42.0f,  0.0f,  4.0f,  80.0f,  0.6f, 0, false }
        }}
    },
    // 1: Transparent Control
    {
        "Transparent Control", "Mastering",
        1, 120.0f, 1000.0f, 6000.0f, 0.0f, true, 2.5f, 100.0f, 100.0f, true, 0.0f, 0.0f,
        {{
            { -14.0f, 1.8f, 10.0f,  4.5f, -46.0f,  0.0f, 25.0f, 220.0f,  0.0f, 0, false },
            { -15.0f, 1.7f, 10.0f,  4.0f, -46.0f,  0.0f, 18.0f, 170.0f,  0.0f, 0, false },
            { -16.0f, 1.8f, 10.0f,  4.0f, -46.0f,  0.0f, 10.0f, 130.0f,  0.0f, 0, false },
            { -17.0f, 1.8f,  9.0f,  4.0f, -46.0f,  0.0f,  6.0f,  95.0f,  0.0f, 0, false }
        }}
    },
    // 2: OTT Punch 50%
    {
        "OTT Punch 50%", "OTT & Creative",
        0, 125.0f, 1100.0f, 4800.0f, 50.0f, true, 1.0f, 95.0f, 65.0f, false, 0.0f, 0.0f,
        {{
            { -22.0f, 4.5f,  4.0f, 18.0f, -32.0f, 45.0f, 12.0f, 140.0f,  1.5f, 0, false },
            { -23.0f, 4.5f,  4.0f, 18.0f, -30.0f, 50.0f,  8.0f, 110.0f,  1.0f, 0, false },
            { -24.0f, 5.0f,  4.0f, 18.0f, -28.0f, 55.0f,  5.0f,  85.0f,  1.5f, 0, false },
            { -24.0f, 5.0f,  4.0f, 18.0f, -26.0f, 60.0f,  2.5f,  65.0f,  2.5f, 0, false }
        }}
    },
    // 3: OTT Aggressive 100%
    {
        "OTT Aggressive 100%", "OTT & Creative",
        0, 115.0f, 1050.0f, 4500.0f, 100.0f, false, 1.5f, 90.0f, 100.0f, false, 0.0f, -1.5f,
        {{
            { -26.0f, 8.5f,  3.0f, 24.0f, -24.0f, 90.0f,  8.0f, 110.0f,  2.0f, 0, false },
            { -27.0f, 8.5f,  3.0f, 24.0f, -22.0f, 95.0f,  5.0f,  85.0f,  1.5f, 0, false },
            { -28.0f, 9.0f,  3.0f, 24.0f, -20.0f, 95.0f,  3.0f,  70.0f,  2.5f, 0, false },
            { -28.0f, 10.0f, 3.0f, 24.0f, -18.0f, 100.0f, 1.5f,  55.0f,  3.5f, 0, false }
        }}
    },
    // 4: Vocal De-Mud & Air
    {
        "Vocal De-Mud & Air", "Vocals",
        0, 180.0f, 1200.0f, 6200.0f, 0.0f, true, 2.0f, 100.0f, 100.0f, false, 0.0f, 0.5f,
        {{
            { -24.0f, 3.8f,  6.0f, 12.0f, -44.0f,  0.0f, 10.0f, 120.0f, -1.5f, 0, false },
            { -20.0f, 2.6f,  7.0f,  8.0f, -42.0f, 12.0f,  8.0f, 110.0f,  0.5f, 0, false },
            { -21.0f, 3.2f,  5.0f,  9.0f, -38.0f, 18.0f,  4.0f,  80.0f,  1.0f, 0, false },
            { -25.0f, 4.0f,  4.0f, 10.0f, -34.0f, 32.0f,  1.5f,  55.0f,  2.2f, 0, false }
        }}
    },
    // 5: Drum Bus Smack
    {
        "Drum Bus Smack", "Drums & Bass",
        0, 140.0f, 900.0f, 5000.0f, 15.0f, true, 0.5f, 100.0f, 85.0f, false, 0.0f, 0.0f,
        {{
            { -18.0f, 4.0f,  4.0f, 14.0f, -38.0f, 15.0f, 28.0f, 110.0f,  2.0f, 0, false },
            { -19.0f, 3.5f,  5.0f, 12.0f, -38.0f, 10.0f, 18.0f,  95.0f,  1.2f, 0, false },
            { -20.0f, 3.8f,  5.0f, 12.0f, -36.0f, 20.0f, 12.0f,  80.0f,  1.8f, 0, false },
            { -22.0f, 3.2f,  6.0f, 10.0f, -34.0f, 25.0f,  4.0f,  65.0f,  1.5f, 0, false }
        }}
    },
    // 6: Bass Tight Sub
    {
        "Bass Tight Sub", "Drums & Bass",
        0, 110.0f, 700.0f, 3200.0f, 0.0f, true, 2.0f, 100.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -22.0f, 5.5f,  4.0f, 16.0f, -42.0f, 15.0f, 12.0f, 130.0f,  2.5f, 1, false },
            { -18.0f, 3.0f,  6.0f, 10.0f, -40.0f, 10.0f, 10.0f, 110.0f,  0.5f, 0, false },
            { -19.0f, 2.8f,  6.0f,  8.0f, -38.0f, 18.0f,  6.0f,  90.0f,  1.0f, 0, false },
            { -16.0f, 2.0f,  8.0f,  6.0f, -44.0f,  0.0f,  4.0f,  75.0f,  0.0f, 0, false }
        }}
    },
    // 7: Acoustic Guitar Tame
    {
        "Acoustic Guitar Tame", "Instruments",
        0, 190.0f, 1150.0f, 4800.0f, 0.0f, true, 1.5f, 80.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -23.0f, 3.5f,  6.0f, 10.0f, -46.0f,  0.0f, 14.0f, 160.0f, -1.0f, 0, false },
            { -20.0f, 2.4f,  8.0f,  7.0f, -42.0f, 10.0f, 10.0f, 130.0f,  0.5f, 0, false },
            { -22.0f, 3.2f,  6.0f,  9.0f, -40.0f, 14.0f,  3.5f,  85.0f,  0.0f, 0, false },
            { -21.0f, 2.8f,  6.0f,  8.0f, -36.0f, 22.0f,  2.0f,  70.0f,  1.2f, 0, false }
        }}
    },
    // 8: Broadcast Leveler
    {
        "Broadcast Leveler", "Mastering",
        0, 150.0f, 1000.0f, 5000.0f, 20.0f, true, 3.0f, 100.0f, 100.0f, true, 0.0f, 0.0f,
        {{
            { -22.0f, 4.0f,  8.0f, 14.0f, -36.0f, 30.0f, 15.0f, 240.0f,  1.0f, 0, false },
            { -22.0f, 4.2f,  8.0f, 14.0f, -34.0f, 35.0f, 10.0f, 200.0f,  1.2f, 0, false },
            { -23.0f, 4.2f,  8.0f, 14.0f, -34.0f, 35.0f,  6.0f, 160.0f,  1.2f, 0, false },
            { -24.0f, 4.5f,  6.0f, 14.0f, -36.0f, 25.0f,  3.0f, 120.0f,  0.8f, 0, false }
        }}
    },
    // 9: De-Harsh Mix Bus
    {
        "De-Harsh Mix Bus", "Mix Bus",
        0, 140.0f, 1600.0f, 6500.0f, 0.0f, true, 2.0f, 90.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -14.0f, 1.5f,  8.0f,  4.0f, -48.0f,  0.0f, 20.0f, 180.0f,  0.0f, 0, true  },
            { -16.0f, 1.8f,  8.0f,  5.0f, -48.0f,  0.0f, 14.0f, 140.0f,  0.0f, 0, false },
            { -22.0f, 4.2f,  6.0f, 10.0f, -48.0f,  0.0f,  2.5f,  75.0f, -0.5f, 0, false },
            { -24.0f, 3.8f,  6.0f,  9.0f, -48.0f,  0.0f,  1.5f,  60.0f,  0.0f, 0, false }
        }}
    },
    // 10: Parallel Crush
    {
        "Parallel Crush", "OTT & Creative",
        0, 140.0f, 950.0f, 4800.0f, 35.0f, false, 1.0f, 100.0f, 40.0f, false, 0.0f, 0.0f,
        {{
            { -28.0f, 10.0f, 3.0f, 26.0f, -30.0f, 40.0f,  5.0f,  90.0f,  4.0f, 0, false },
            { -28.0f, 10.0f, 3.0f, 26.0f, -30.0f, 40.0f,  3.0f,  75.0f,  3.5f, 0, false },
            { -28.0f, 12.0f, 3.0f, 26.0f, -28.0f, 45.0f,  2.0f,  65.0f,  4.0f, 0, false },
            { -28.0f, 12.0f, 3.0f, 26.0f, -26.0f, 50.0f,  1.0f,  50.0f,  4.5f, 0, false }
        }}
    },
    // 11: EDM Master
    {
        "EDM Master", "Mastering",
        1, 115.0f, 950.0f, 5200.0f, 30.0f, true, 2.0f, 100.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -18.0f, 3.8f,  4.0f, 12.0f, -34.0f, 25.0f, 14.0f, 110.0f,  1.5f, 1, false },
            { -19.0f, 3.2f,  5.0f, 10.0f, -32.0f, 30.0f,  8.0f,  90.0f,  1.0f, 0, false },
            { -20.0f, 3.5f,  5.0f, 10.0f, -30.0f, 35.0f,  4.0f,  75.0f,  1.5f, 0, false },
            { -21.0f, 3.8f,  4.0f, 10.0f, -28.0f, 40.0f,  2.0f,  60.0f,  2.0f, 0, false }
        }}
    },
    // 12: M/S Wide Master
    {
        "M/S Wide Master", "Mastering",
        1, 130.0f, 900.0f, 5500.0f, 0.0f, true, 2.0f, 100.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -17.0f, 2.8f,  6.0f,  8.0f, -44.0f,  0.0f, 20.0f, 170.0f,  0.6f, 1, false },
            { -18.0f, 2.2f,  7.0f,  6.0f, -44.0f,  0.0f, 14.0f, 140.0f,  0.3f, 1, false },
            { -20.0f, 2.4f,  7.0f,  7.0f, -36.0f, 20.0f,  8.0f, 110.0f,  1.4f, 2, false },
            { -22.0f, 2.5f,  6.0f,  7.0f, -34.0f, 28.0f,  4.0f,  85.0f,  2.0f, 2, false }
        }}
    },
    // 13: Warm Tape Glue
    {
        "Warm Tape Glue", "Mix Bus",
        0, 150.0f, 850.0f, 4500.0f, 0.0f, true, 1.0f, 85.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -17.0f, 2.5f, 10.0f,  7.0f, -42.0f, 10.0f, 24.0f, 210.0f,  1.2f, 0, false },
            { -18.0f, 2.4f, 10.0f,  6.5f, -42.0f,  8.0f, 16.0f, 170.0f,  0.6f, 0, false },
            { -20.0f, 2.8f,  8.0f,  8.0f, -44.0f,  0.0f,  7.0f, 120.0f, -0.3f, 0, false },
            { -22.0f, 3.2f,  8.0f,  9.0f, -44.0f,  0.0f,  3.0f,  90.0f, -0.8f, 0, false }
        }}
    },
    // 14: Snare/Hi-Hat Control
    {
        "Snare/Hi-Hat Control", "Drums & Bass",
        0, 160.0f, 1200.0f, 6000.0f, 0.0f, false, 1.5f, 90.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            { -15.0f, 2.0f,  6.0f,  6.0f, -48.0f,  0.0f, 20.0f, 140.0f,  0.5f, 0, false },
            { -20.0f, 3.5f,  5.0f, 12.0f, -46.0f,  0.0f, 16.0f, 100.0f,  1.5f, 0, false },
            { -22.0f, 4.0f,  4.0f, 12.0f, -44.0f,  0.0f,  6.0f,  75.0f,  0.8f, 0, false },
            { -24.0f, 5.0f,  4.0f, 14.0f, -44.0f,  0.0f,  0.8f,  50.0f, -1.2f, 0, false }
        }}
    },
    // 15: Init Clean
    {
        "Init Clean", "Utility",
        0, 140.0f, 1000.0f, 5500.0f, 0.0f, true, 0.0f, 100.0f, 100.0f, false, 0.0f, 0.0f,
        {{
            {   0.0f, 1.0f,  6.0f, 18.0f, -48.0f,  0.0f, 15.0f, 160.0f,  0.0f, 0, false },
            {   0.0f, 1.0f,  6.0f, 18.0f, -48.0f,  0.0f, 10.0f, 120.0f,  0.0f, 0, false },
            {   0.0f, 1.0f,  6.0f, 18.0f, -48.0f,  0.0f,  6.0f,  90.0f,  0.0f, 0, false },
            {   0.0f, 1.0f,  6.0f, 18.0f, -48.0f,  0.0f,  3.0f,  60.0f,  0.0f, 0, false }
        }}
    },
    {
        "Vari-Mu Glue", "Tube",
        1, 110, 900, 5800, 0, true, 1, 100, 100, false, 0, 0,
        {{
            { -16, 1.6f, 8, 3, -42, 0, 26, 175, 0, 0, false },
            { -20, 2, 9, 4, -42, 0, 18, 160, 0, 0, false, { nbundle::tube::variMu, nbundle::tube::stock, 35, 2, -35, 35, 25 } },
            { -22, 2, 8, 4, -42, 0, 12, 120, 0, 0, false, { nbundle::tube::variMu, nbundle::tube::modern, 26, 2, -20, 15, 15 } },
            { -22, 1.6f, 7, 3, -42, 0, 5, 90, 0, 0, false }
        }}
    },
    {
        "Clean Sub / Warm Bass", "Tube",
        0, 95, 650, 5200, 0, true, 0, 100, 100, false, 0, 0,
        {{
            { 0, 1, 6, 0, -48, 0, 18, 180, 0, 0, false },
            { -18, 2.5f, 7, 6, -42, 0, 16, 140, 0, 0, false, { nbundle::tube::colour, nbundle::tube::vintage, 55, 0, -60, 50, 40 } },
            { 0, 1, 6, 0, -48, 0, 8, 95, 0, 0, false },
            { 0, 1, 6, 0, -48, 0, 4, 60, 0, 0, false }
        }}
    },
    {
        "Midrange Line Amp", "Tube",
        0, 150, 1100, 4800, 0, true, 0, 100, 100, false, 0, 0,
        {{
            { 0, 1, 6, 0, -48, 0, 16, 150, 0, 0, false },
            { -18, 2, 6, 8, -42, 0, 10, 120, 0, 1, false, { nbundle::tube::line, nbundle::tube::vintage, 52, 1, -50, 52, 35 } },
            { -20, 2, 6, 8, -42, 0, 8, 95, 0, 1, false, { nbundle::tube::line, nbundle::tube::stock, 42, 1, 20, 20, 20 } },
            { 0, 1, 6, 0, -48, 0, 4, 60, 0, 0, false }
        }}
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    nbundle::dsp::setParamPlain(apvts, params::kPower,      1.0f);
    nbundle::dsp::setParamPlain(apvts, params::kPhaseMode,  static_cast<float>(p.phaseMode));
    nbundle::dsp::setParamPlain(apvts, params::kXover1,     p.xover1);
    nbundle::dsp::setParamPlain(apvts, params::kXover2,     p.xover2);
    nbundle::dsp::setParamPlain(apvts, params::kXover3,     p.xover3);
    nbundle::dsp::setParamPlain(apvts, params::kOtt,        p.ott);
    nbundle::dsp::setParamPlain(apvts, params::kAutoRel,    p.autoRel ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kLookahead,  p.lookahead);
    nbundle::dsp::setParamPlain(apvts, params::kStereoLink, p.stereoLink);
    nbundle::dsp::setParamPlain(apvts, params::kExtSc,      0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kMix,        p.mix);
    nbundle::dsp::setParamPlain(apvts, params::kAutoGain,   p.autoGain ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(apvts, params::kInGain,     p.inGain);
    nbundle::dsp::setParamPlain(apvts, params::kOutGain,    p.outGain);
    nbundle::dsp::setParamPlain(apvts, params::kDelta,      0.0f);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        const auto& ids = params::kBandIds[static_cast<size_t>(b)];
        const auto& bs  = p.bands[static_cast<size_t>(b)];
        nbundle::tube::forEach(params::kTube[static_cast<size_t>(b)], bs.tube, true,
                               [&](const char* id, float value) { nbundle::dsp::setParamPlain(apvts, id, value); });
        nbundle::dsp::setParamPlain(apvts, ids.thresh,   bs.thresh);
        nbundle::dsp::setParamPlain(apvts, ids.ratio,    bs.ratio);
        nbundle::dsp::setParamPlain(apvts, ids.knee,     bs.knee);
        nbundle::dsp::setParamPlain(apvts, ids.range,    bs.range);
        nbundle::dsp::setParamPlain(apvts, ids.upThresh, bs.upThresh);
        nbundle::dsp::setParamPlain(apvts, ids.upAmount, bs.upAmount);
        nbundle::dsp::setParamPlain(apvts, ids.attack,   bs.attack);
        nbundle::dsp::setParamPlain(apvts, ids.release,  bs.release);
        nbundle::dsp::setParamPlain(apvts, ids.makeup,   bs.makeup);
        nbundle::dsp::setParamPlain(apvts, ids.solo,     0.0f);
        nbundle::dsp::setParamPlain(apvts, ids.bypass,   bs.bypass ? 1.0f : 0.0f);
        nbundle::dsp::setParamPlain(apvts, ids.mode,     static_cast<float>(bs.mode));
    }
}
} // namespace NMBComp::presets

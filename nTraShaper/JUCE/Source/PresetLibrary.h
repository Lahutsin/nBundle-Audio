#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NTraShaper::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int mode; // 0 = Single, 1 = 3-Band
    float lowXover;
    float highXover;
    float speed;

    float lowAttack,  lowSustain,  lowGain;
    float midAttack,  midSustain,  midGain;
    float highAttack, highSustain, highGain;

    bool softClip;
    bool autoGain;
    float mix;
    float output;

    // Flagship tone tilt & per-band timing character (0=Tight, 1=Norm, 2=Loose)
    float attTilt { 0.0f };
    float susTilt { 0.0f };
    int lowShape  { 1 };
    int midShape  { 1 };
    int highShape { 1 };
};

inline constexpr std::array<FactoryPreset, 14> kFactoryPresets {{
    // 0. Default showcase preset — punchy 3-band drums
    { "Punchy 3-Band Drums", "Drum Bus",
      1, 180.0f, 3200.0f, 58.0f,
      48.0f, -18.0f,  0.5f,
      58.0f, -26.0f,  0.0f,
      42.0f,  16.0f,  0.6f,
      true, false, 100.0f, 0.0f,
      1.6f, -0.8f, 2, 1, 0 },

    // 1. Drums & Snare
    { "Snare Crack & Snap", "Drums & Snare",
      1, 220.0f, 3800.0f, 68.0f,
      20.0f, -25.0f,  0.8f,
      65.0f, -15.0f,  1.2f,
      55.0f,  10.0f,  0.5f,
      true, false, 100.0f, 0.0f,
      2.4f, -1.2f, 1, 0, 0 },

    // 2. Drums & Snare
    { "Tight Dry Snare", "Drums & Snare",
      1, 200.0f, 3500.0f, 72.0f,
      35.0f, -55.0f,  0.0f,
      45.0f, -65.0f,  0.5f,
      30.0f, -45.0f, -0.5f,
      true, true, 100.0f, 0.0f,
      1.2f, -0.5f, 0, 0, 0 },

    // 3. Drums & Snare
    { "Roomy Snare Bloom", "Drums & Snare",
      1, 190.0f, 3000.0f, 40.0f,
      15.0f,  30.0f,  0.5f,
      25.0f,  55.0f,  0.0f,
      10.0f,  45.0f,  0.4f,
      true, true, 88.0f, 0.0f,
      0.8f, -1.8f, 2, 2, 1 },

    // 4. Kick & Bass
    { "Sub Kick Click & Thump", "Kick & Bass",
      1, 140.0f, 2600.0f, 62.0f,
      40.0f, -22.0f,  1.5f,
      15.0f, -40.0f, -1.0f,
      72.0f, -15.0f,  1.0f,
      true, false, 100.0f, 0.0f,
      1.8f, -1.5f, 2, 1, 0 },

    // 5. Kick & Bass
    { "Tight Bass Pluck", "Kick & Bass",
      1, 160.0f, 2400.0f, 60.0f,
      25.0f, -32.0f,  0.5f,
      48.0f, -20.0f,  0.8f,
      35.0f, -10.0f,  0.0f,
      true, true, 100.0f, 0.0f,
      1.0f, -0.6f, 1, 0, 0 },

    // 6. Kick & Bass
    { "808 Sustain Extender", "Kick & Bass",
      1, 130.0f, 2200.0f, 32.0f,
      18.0f,  68.0f,  1.0f,
      10.0f,  20.0f,  0.0f,
      25.0f, -15.0f, -0.5f,
      true, true, 100.0f, 0.0f,
      0.5f, -2.0f, 2, 1, 1 },

    // 7. Drum Bus
    { "Glue & Smack Bus", "Drum Bus",
      1, 160.0f, 3600.0f, 52.0f,
      32.0f, -12.0f,  0.4f,
      38.0f, -18.0f,  0.0f,
      26.0f,  18.0f,  0.3f,
      true, true, 80.0f, 0.0f,
      1.0f, -0.5f, 2, 1, 0 },

    // 8. Drum Bus
    { "Overhead De-Harsh", "Drum Bus",
      1, 250.0f, 4200.0f, 48.0f,
      10.0f,  10.0f,  0.0f,
     -15.0f,  15.0f,  0.0f,
     -48.0f,  22.0f, -0.8f,
      false, true, 100.0f, 0.0f,
     -2.0f,  0.5f, 1, 1, 0 },

    // 9. Guitars & Plucks
    { "Acoustic Guitar Sparkle", "Guitars & Plucks",
      1, 240.0f, 3400.0f, 64.0f,
     -10.0f, -15.0f, -0.6f,
      22.0f,  18.0f,  0.0f,
      52.0f,  24.0f,  1.0f,
      false, true, 90.0f, 0.0f,
      2.0f,  0.4f, 1, 1, 0 },

    // 10. Guitars & Plucks
    { "Funk Guitar Tightener", "Guitars & Plucks",
      0, 200.0f, 3200.0f, 75.0f,
      55.0f, -48.0f,  0.0f,
       0.0f,   0.0f,  0.0f,
       0.0f,   0.0f,  0.0f,
      true, true, 100.0f, 0.0f,
      1.5f,  0.0f, 0, 1, 1 },

    // 11. Mix & Room
    { "Room Ambience Killer", "Mix & Room",
      1, 200.0f, 3000.0f, 50.0f,
      12.0f, -62.0f,  0.0f,
      18.0f, -72.0f,  0.0f,
      10.0f, -58.0f,  0.0f,
      false, true, 100.0f, 0.0f,
      0.0f,  0.0f, 1, 1, 1 },

    // 12. Mix & Room
    { "Room Tail Enhancer", "Mix & Room",
      0, 200.0f, 3200.0f, 35.0f,
     -15.0f,  65.0f,  0.0f,
       0.0f,   0.0f,  0.0f,
       0.0f,   0.0f,  0.0f,
      true, true, 85.0f, 0.0f,
      0.0f, -1.5f, 2, 1, 1 },

    // 13. Mix & Room
    { "Init Neutral", "Mix & Room",
      1, 180.0f, 3200.0f, 50.0f,
       0.0f,   0.0f,  0.0f,
       0.0f,   0.0f,  0.0f,
       0.0f,   0.0f,  0.0f,
      false, false, 100.0f, 0.0f,
      0.0f,  0.0f, 1, 1, 1 }
}};

inline void applyFactoryPreset(juce::AudioProcessorValueTreeState& state, int index)
{
    const int safeIdx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(safeIdx)];

    nbundle::dsp::setParamPlain(state, params::power,        1.0f);
    nbundle::dsp::setParamPlain(state, params::mode,         static_cast<float>(p.mode));
    nbundle::dsp::setParamPlain(state, params::channelMode,  0.0f);
    nbundle::dsp::setParamPlain(state, params::lowXover,     p.lowXover);
    nbundle::dsp::setParamPlain(state, params::highXover,    p.highXover);
    nbundle::dsp::setParamPlain(state, params::speed,        p.speed);
    nbundle::dsp::setParamPlain(state, params::sustainSpeed, p.speed);
    nbundle::dsp::setParamPlain(state, params::extSc,        0.0f);
    nbundle::dsp::setParamPlain(state, params::scHpf,        20.0f);
    nbundle::dsp::setParamPlain(state, params::scLpf,        20000.0f);

    nbundle::dsp::setParamPlain(state, params::lowAttack,   p.lowAttack);
    nbundle::dsp::setParamPlain(state, params::lowSustain,  p.lowSustain);
    nbundle::dsp::setParamPlain(state, params::lowGain,     p.lowGain);
    nbundle::dsp::setParamPlain(state, params::lowSolo,     0.0f);
    nbundle::dsp::setParamPlain(state, params::lowMute,     0.0f);
    nbundle::dsp::setParamPlain(state, params::lowShape,    static_cast<float>(p.lowShape));

    nbundle::dsp::setParamPlain(state, params::midAttack,   p.midAttack);
    nbundle::dsp::setParamPlain(state, params::midSustain,  p.midSustain);
    nbundle::dsp::setParamPlain(state, params::midGain,     p.midGain);
    nbundle::dsp::setParamPlain(state, params::midSolo,     0.0f);
    nbundle::dsp::setParamPlain(state, params::midMute,     0.0f);
    nbundle::dsp::setParamPlain(state, params::midShape,    static_cast<float>(p.midShape));

    nbundle::dsp::setParamPlain(state, params::highAttack,  p.highAttack);
    nbundle::dsp::setParamPlain(state, params::highSustain, p.highSustain);
    nbundle::dsp::setParamPlain(state, params::highGain,    p.highGain);
    nbundle::dsp::setParamPlain(state, params::highSolo,    0.0f);
    nbundle::dsp::setParamPlain(state, params::highMute,    0.0f);
    nbundle::dsp::setParamPlain(state, params::highShape,   static_cast<float>(p.highShape));

    nbundle::dsp::setParamPlain(state, params::attTilt,     p.attTilt);
    nbundle::dsp::setParamPlain(state, params::susTilt,     p.susTilt);

    nbundle::dsp::setParamPlain(state, params::softClip,    p.softClip ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(state, params::clipCeiling, -0.3f);
    nbundle::dsp::setParamPlain(state, params::autoGain,    p.autoGain ? 1.0f : 0.0f);
    nbundle::dsp::setParamPlain(state, params::delta,       0.0f);
    nbundle::dsp::setParamPlain(state, params::mix,         p.mix);
    nbundle::dsp::setParamPlain(state, params::output,      p.output);
}
} // namespace NTraShaper::presets

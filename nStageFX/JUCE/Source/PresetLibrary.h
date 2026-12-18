#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NStageFX::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int macroMode;
    float macroAmount;
    float macroSub1;
    float macroSub2;
    bool macroFreeze;
    int rampBars;
    int rampCurve;
    bool rampAutoDrop;
    bool rampPadRoll;
    int bandMode;
    float bandLow;
    float bandMid;
    float bandHigh;
    float bandSub;
    int padSlot;
    float padPos;
    float padPitch;
    float padDecay;
    float padTone;
    float padLevel;
    int padRouting;
    int exitMode;
    float exitTime;
    float fxDuck;
    int fxDuckMode;
    bool monoSub;
    float buildWidth;
    float mix;
};

inline constexpr std::array<FactoryPreset, 18> kFactoryPresets {{
    // 0: Init / Ready to Perform
    { "Stage Ready (Init)",     "Performance",  params::MacroSpiralUp,    0.0f, 50.0f, 50.0f, false, 1, params::CurveExp,    true,  true,  params::BandCutAdd,     0.0f,   0.0f,   0.0f, 50.0f, params::SlotSnare,  58.0f,  0.0f, 100.0f,   0.0f, 80.0f, params::PadPreFx,  params::ExitVinylBrake, 50.0f, 20.0f, params::DuckPump14, true,  35.0f, 100.0f },
    // 1..6: Auto-Build & Build-Up Presets
    { "Festival 8-Bar Drop",    "Auto-Build",   params::MacroNoise,      48.0f, 65.0f, 70.0f, false, 2, params::CurveExp,    true,  true,  params::BandCutAdd,   -35.0f,   0.0f,  15.0f, 50.0f, params::SlotSnare,  72.0f,  3.0f,  68.0f,  25.0f, 85.0f, params::PadPreFx,  params::ExitVinylBrake, 45.0f, 55.0f, params::DuckPump14, true,  75.0f, 100.0f },
    { "Spiral Lift-Off",        "Build-Up",     params::MacroSpiralUp,   58.0f, 55.0f, 68.0f, false, 1, params::CurveExp,    true,  true,  params::BandCutAdd,   -24.0f,   6.0f,  16.0f, 50.0f, params::SlotClap,   70.0f,  2.0f,  72.0f,  15.0f, 78.0f, params::PadPreFx,  params::ExitEchoOut,    55.0f, 45.0f, params::DuckPump14, true,  65.0f, 100.0f },
    { "Euphoric Reverb Rise",   "Build-Up",     params::MacroReverbUp,   64.0f, 72.0f, 60.0f, false, 2, params::CurveSCurve, true,  true,  params::BandCutAdd,   -40.0f,   8.0f,  22.0f, 50.0f, params::SlotSnare,  76.0f,  4.0f,  58.0f,  30.0f, 76.0f, params::PadPreFx,  params::ExitVinylBrake, 55.0f, 62.0f, params::DuckPump14, true,  85.0f, 100.0f },
    { "Band-Pass Dub Swell",    "Build-Up",     params::MacroBpfEcho,    54.0f, 45.0f, 75.0f, false, 1, params::CurveLin,    true,  false, params::BandGateDrive,  0.0f,  28.0f,  18.0f, 60.0f, params::SlotHiHat,  68.0f,  0.0f,  65.0f,  20.0f, 72.0f, params::PadPostFx, params::ExitEchoOut,    60.0f, 40.0f, params::DuckAudio,  true,  50.0f, 100.0f },
    { "Tension Echo Stack",     "Build-Up",     params::MacroEcho,       52.0f, 40.0f, 62.0f, false, 0, params::CurveExp,    true,  true,  params::BandCutAdd,   -18.0f,   0.0f,   0.0f, 50.0f, params::SlotKick,   55.0f,  0.0f,  85.0f, -15.0f, 82.0f, params::PadPostFx, params::ExitBackspin,   45.0f, 50.0f, params::DuckPump14, true,  45.0f, 100.0f },
    { "Techno 4-Bar Snare Rig", "Auto-Build",   params::MacroHpfEcho,    32.0f, 50.0f, 66.0f, false, 1, params::CurveExp,    true,  true,  params::BandGateDrive, 20.0f,  15.0f,  25.0f, 65.0f, params::SlotSnare,  82.0f,  1.5f,  45.0f,  35.0f, 88.0f, params::PadPreFx,  params::ExitVinylBrake, 35.0f, 68.0f, params::DuckPump14, true,  60.0f, 100.0f },
    // 7..12: Break-Down & Freeze Presets
    { "High-Pass Wash Out",     "Break-Down",   params::MacroHpfEcho,    60.0f, 55.0f, 64.0f, false, 1, params::CurveSCurve, false, false, params::BandCutAdd,   -60.0f,   0.0f,   0.0f, 50.0f, params::SlotClap,   40.0f, -2.0f,  80.0f,   0.0f, 75.0f, params::PadPreFx,  params::ExitEchoOut,    65.0f, 35.0f, params::DuckAudio,  true,  70.0f, 100.0f },
    { "Underwater Sub Drop",    "Break-Down",   params::MacroLpfEcho,    62.0f, 50.0f, 66.0f, false, 1, params::CurveLin,    true,  false, params::BandCutAdd,    20.0f, -25.0f, -65.0f, 50.0f, params::SlotKick,   38.0f, -4.0f,  90.0f, -45.0f, 80.0f, params::PadPostFx, params::ExitVinylBrake, 65.0f, 25.0f, params::DuckAudio,  true,  40.0f, 100.0f },
    { "Bitcrush Meltdown",      "Break-Down",   params::MacroCrushEcho,  56.0f, 48.0f, 74.0f, false, 0, params::CurveExp,    true,  true,  params::BandGateDrive, 25.0f,  40.0f,  30.0f, 70.0f, params::SlotSnare,  62.0f, -5.0f,  55.0f, -25.0f, 78.0f, params::PadPreFx,  params::ExitBackspin,   40.0f, 30.0f, params::DuckPump14, true,  55.0f, 100.0f },
    { "Gravity Spiral Dive",    "Break-Down",   params::MacroSpiralDown, 60.0f, 62.0f, 70.0f, false, 2, params::CurveSCurve, true,  false, params::BandCutAdd,     0.0f, -15.0f, -30.0f, 50.0f, params::SlotInRoll, 65.0f, -3.0f, 100.0f,   0.0f, 85.0f, params::PadPreFx,  params::ExitVinylBrake, 70.0f, 40.0f, params::DuckPump14, true,  80.0f, 100.0f },
    { "Dark Abyss Reverb",      "Break-Down",   params::MacroReverbDown, 65.0f, 75.0f, 65.0f, false, 2, params::CurveSCurve, false, false, params::BandCutAdd,    15.0f, -10.0f, -35.0f, 50.0f, params::SlotInRoll, 45.0f, -6.0f, 100.0f, -30.0f, 80.0f, params::PadPreFx,  params::ExitEchoOut,    72.0f, 48.0f, params::DuckAudio,  true,  90.0f, 100.0f },
    { "Frozen Horizon Drone",   "Freeze",       params::MacroReverbUp,   74.0f, 85.0f, 45.0f, true,  2, params::CurveLin,    false, false, params::BandCutAdd,   -30.0f,  10.0f,  15.0f, 50.0f, params::SlotHiHat,  74.0f,  0.0f,  45.0f,  35.0f, 74.0f, params::PadPostFx, params::ExitEchoOut,    68.0f, 58.0f, params::DuckPump14, true,  95.0f, 100.0f },
    // 13..17: Rhythm, Isolator & Sidechain Presets
    { "Bass Kill & High Spark", "Isolator",     params::MacroEcho,        0.0f, 50.0f, 50.0f, false, 1, params::CurveExp,    true,  true,  params::BandCutAdd,  -100.0f,  10.0f,  35.0f, 50.0f, params::SlotHiHat,  70.0f,  0.0f,  55.0f,  30.0f, 75.0f, params::PadPostFx, params::ExitVinylBrake, 50.0f, 20.0f, params::DuckPump14, true,  35.0f, 100.0f },
    { "Mid-Band Stutter Chop",  "Rhythm",       params::MacroBpfEcho,    22.0f, 50.0f, 55.0f, false, 1, params::CurveExp,    true,  true,  params::BandChopRoll,   0.0f, -65.0f,  45.0f, 55.0f, params::SlotClap,   55.0f,  0.0f,  60.0f,  15.0f, 78.0f, params::PadPostFx, params::ExitEchoOut,    50.0f, 52.0f, params::DuckPump14, true,  50.0f, 100.0f },
    { "High-Hat Beat Roll",     "Rhythm",       params::MacroEcho,       18.0f, 38.0f, 50.0f, false, 1, params::CurveExp,    true,  true,  params::BandChopRoll,   0.0f,   0.0f,  68.0f, 60.0f, params::SlotHiHat,  84.0f,  2.0f,  40.0f,  40.0f, 80.0f, params::PadPreFx,  params::ExitBackspin,   50.0f, 45.0f, params::DuckPump14, true,  45.0f, 100.0f },
    { "Tight Gate & Warm Low",  "Dynamics",     params::MacroCrushEcho,   0.0f, 50.0f, 50.0f, false, 1, params::CurveLin,    true,  false, params::BandGateDrive, 55.0f, -45.0f, -35.0f, 55.0f, params::SlotKick,   40.0f,  0.0f,  75.0f, -20.0f, 85.0f, params::PadPostFx, params::ExitVinylBrake, 50.0f, 30.0f, params::DuckAudio,  true,  25.0f, 100.0f },
    { "Sidechain Club Pump",    "Transitions",  params::MacroSpiralUp,   45.0f, 52.0f, 62.0f, false, 1, params::CurveExp,    true,  true,  params::BandCutAdd,   -25.0f,   0.0f,  15.0f, 50.0f, params::SlotInRoll, 75.0f,  0.0f,  80.0f,  10.0f, 90.0f, params::PadPreFx,  params::ExitBackspin,   60.0f, 78.0f, params::DuckExtSc,  true,  70.0f, 100.0f }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& state, int index, bool notifyHost)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& p = kFactoryPresets[static_cast<size_t>(idx)];

    auto setP = [&](const char* id, float val)
    {
        if (auto* param = state.getParameter(id))
        {
            const float norm = param->convertTo0to1(val);
            if (notifyHost)
                param->setValueNotifyingHost(norm);
            else
                param->setValue(norm);
        }
    };

    setP(params::kPower, 1.0f);
    setP(params::kMacroOn, 1.0f);
    setP(params::kMacroMode, static_cast<float>(p.macroMode));
    setP(params::kMacroAmount, p.macroAmount);
    setP(params::kMacroSub1, p.macroSub1);
    setP(params::kMacroSub2, p.macroSub2);
    setP(params::kMacroFreeze, p.macroFreeze ? 1.0f : 0.0f);

    setP(params::kRampTrigger, 0.0f);
    setP(params::kRampBars, static_cast<float>(p.rampBars));
    setP(params::kRampCurve, static_cast<float>(p.rampCurve));
    setP(params::kRampAutoDrop, p.rampAutoDrop ? 1.0f : 0.0f);
    setP(params::kRampPadRoll, p.rampPadRoll ? 1.0f : 0.0f);

    setP(params::kBandOn, 1.0f);
    setP(params::kBandMode, static_cast<float>(p.bandMode));
    setP(params::kBandLow, p.bandLow);
    setP(params::kBandMid, p.bandMid);
    setP(params::kBandHigh, p.bandHigh);
    setP(params::kBandSub, p.bandSub);

    setP(params::kPadSlot, static_cast<float>(p.padSlot));
    setP(params::kPadActive, 0.0f);
    setP(params::kPadPos, p.padPos);
    setP(params::kPadPitch, p.padPitch);
    setP(params::kPadDecay, p.padDecay);
    setP(params::kPadTone, p.padTone);
    setP(params::kPadLevel, p.padLevel);
    setP(params::kPadRouting, static_cast<float>(p.padRouting));
    setP(params::kPadHold, 0.0f);
    setP(params::kPadOverdub, 0.0f);
    setP(params::kPadReverse, 0.0f);

    setP(params::kExitMode, static_cast<float>(p.exitMode));
    setP(params::kExitTrigger, 0.0f);
    setP(params::kExitTime, p.exitTime);

    setP(params::kFxDuck, p.fxDuck);
    setP(params::kFxDuckMode, static_cast<float>(p.fxDuckMode));
    setP(params::kMonoSub, p.monoSub ? 1.0f : 0.0f);
    setP(params::kBuildWidth, p.buildWidth);
    setP(params::kMix, p.mix);
}
} // namespace NStageFX::presets

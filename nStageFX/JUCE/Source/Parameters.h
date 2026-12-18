#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NStageFX::params
{
// Global & Utility
inline constexpr const char* kPower         = "power";
inline constexpr const char* kQuantize      = "quantize";
inline constexpr const char* kBpmSync       = "bpmSync";
inline constexpr const char* kManualBpm     = "manualBpm";
inline constexpr const char* kInputGain     = "inputGain";
inline constexpr const char* kOutputGain    = "outputGain";
inline constexpr const char* kMix           = "mix";
inline constexpr const char* kMonoSub       = "monoSub";
inline constexpr const char* kBuildWidth    = "buildWidth";
inline constexpr const char* kFxDuck        = "fxDuck";
inline constexpr const char* kFxDuckMode    = "fxDuckMode";

// Section 1: Macro FX (Build-Up & Break-Down + Freeze + Auto-Build Ramp)
inline constexpr const char* kMacroOn       = "macroOn";
inline constexpr const char* kMacroMode     = "macroMode";
inline constexpr const char* kMacroAmount   = "macroAmount";
inline constexpr const char* kMacroSub1     = "macroSub1";
inline constexpr const char* kMacroSub2     = "macroSub2";
inline constexpr const char* kMacroFreeze   = "macroFreeze";
inline constexpr const char* kRampTrigger   = "rampTrigger";
inline constexpr const char* kRampBars      = "rampBars";
inline constexpr const char* kRampCurve     = "rampCurve";
inline constexpr const char* kRampAutoDrop  = "rampAutoDrop";
inline constexpr const char* kRampPadRoll   = "rampPadRoll";

// Section 2: Band FX (3-Band Isolator / Rhythmic Processor)
inline constexpr const char* kBandOn        = "bandOn";
inline constexpr const char* kBandMode      = "bandMode";
inline constexpr const char* kBandLow       = "bandLow";
inline constexpr const char* kBandMid       = "bandMid";
inline constexpr const char* kBandHigh      = "bandHigh";
inline constexpr const char* kBandSub       = "bandSub";

// Section 3: Pad Roll (Touch Strip Sampler, Beat Roll, Shaper & Overdub)
inline constexpr const char* kPadSlot       = "padSlot";
inline constexpr const char* kPadActive     = "padActive";
inline constexpr const char* kPadPos        = "padPos";
inline constexpr const char* kPadPitch      = "padPitch";
inline constexpr const char* kPadDecay      = "padDecay";
inline constexpr const char* kPadTone       = "padTone";
inline constexpr const char* kPadLevel      = "padLevel";
inline constexpr const char* kPadRouting    = "padRouting";
inline constexpr const char* kPadHold       = "padHold";
inline constexpr const char* kPadOverdub    = "padOverdub";
inline constexpr const char* kPadReverse    = "padReverse";

// Section 4: Exit FX (Bail-Out Transition Lever)
inline constexpr const char* kExitMode      = "exitMode";
inline constexpr const char* kExitTrigger   = "exitTrigger";
inline constexpr const char* kExitTime      = "exitTime";
inline constexpr const char* kExitAutoReset = "exitAutoReset";

inline constexpr int kMacroModeCount  = 10;
inline constexpr int kBandModeCount   = 3;
inline constexpr int kPadSlotCount    = 5;
inline constexpr int kExitModeCount   = 3;
inline constexpr int kPadDivCount     = 6;
inline constexpr int kRampBarsCount   = 4;
inline constexpr int kRampCurveCount  = 3;
inline constexpr int kDuckModeCount   = 3;
inline constexpr int kPadRoutingCount = 2;

enum MacroMode : int
{
    // Build-Up (0..4)
    MacroNoise      = 0,
    MacroEcho       = 1,
    MacroBpfEcho    = 2,
    MacroSpiralUp   = 3,
    MacroReverbUp   = 4,
    // Break-Down (5..9)
    MacroHpfEcho    = 5,
    MacroLpfEcho    = 6,
    MacroCrushEcho  = 7,
    MacroSpiralDown = 8,
    MacroReverbDown = 9
};

enum BandMode : int
{
    BandCutAdd    = 0,
    BandChopRoll  = 1,
    BandGateDrive = 2
};

enum PadSlot : int
{
    SlotKick   = 0,
    SlotSnare  = 1,
    SlotClap   = 2,
    SlotHiHat  = 3,
    SlotInRoll = 4
};

enum ExitMode : int
{
    ExitVinylBrake = 0,
    ExitBackspin   = 1,
    ExitEchoOut    = 2
};

enum DuckMode : int
{
    DuckPump14 = 0,
    DuckAudio  = 1,
    DuckExtSc  = 2
};

enum PadRouting : int
{
    PadPreFx  = 0,
    PadPostFx = 1
};

enum RampCurve : int
{
    CurveLin    = 0,
    CurveExp    = 1,
    CurveSCurve = 2
};

inline const std::array<const char*, kMacroModeCount> kMacroModeNames {
    "NOISE", "ECHO", "BPF ECHO", "SPIRAL UP", "REVERB UP",
    "HPF ECHO", "LPF ECHO", "CRUSH ECHO", "SPIRAL DN", "REVERB DN"
};

inline const std::array<const char*, kBandModeCount> kBandModeNames {
    "CUT / ADD", "CHOP / ROLL", "GATE / DRIVE"
};

inline const std::array<const char*, kPadSlotCount> kPadSlotNames {
    "KICK", "SNARE", "CLAP", "HI-HAT", "IN ROLL"
};

inline const std::array<const char*, kExitModeCount> kExitModeNames {
    "VINYL BRAKE", "BACKSPIN", "ECHO OUT"
};

inline const std::array<const char*, kPadDivCount> kPadDivNames {
    "1/1", "1/2", "1/4", "1/8", "1/16", "1/32"
};

inline const std::array<const char*, kRampBarsCount> kRampBarsNames {
    "2B", "4B", "8B", "16B"
};

inline constexpr std::array<double, kRampBarsCount> kRampBarsBeats {
    8.0, 16.0, 32.0, 64.0
};

inline const std::array<const char*, kRampCurveCount> kRampCurveNames {
    "LIN", "EXP", "S-CRV"
};

inline const std::array<const char*, kDuckModeCount> kDuckModeNames {
    "1/4 PUMP", "AUDIO", "EXT SC"
};

inline const std::array<const char*, kPadRoutingCount> kPadRoutingNames {
    "PRE FX", "POST FX"
};

// Beat lengths in quarter notes corresponding to 1/1 .. 1/32
inline constexpr std::array<double, kPadDivCount> kPadDivBeats {
    4.0, 2.0, 1.0, 0.5, 0.25, 0.125
};

inline int padPosToDivIndex(float posPct) noexcept
{
    const float norm = std::clamp(posPct * 0.01f, 0.0f, 0.9999f);
    return std::clamp(static_cast<int>(norm * static_cast<float>(kPadDivCount)), 0, kPadDivCount - 1);
}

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

    // Global & Dynamics
    addBool(kPower,      "Power",       true);
    addBool(kQuantize,   "Quantize",    true);
    addBool(kBpmSync,    "Host BPM",    true);
    addFloat(kManualBpm, "Manual BPM",  60.0f,  200.0f, 0.1f, 1.0f, 128.0f);
    addFloat(kInputGain, "Input Gain", -18.0f,   18.0f, 0.1f, 1.0f,   0.0f);
    addFloat(kOutputGain,"Output Gain",-18.0f,   18.0f, 0.1f, 1.0f,   0.0f);
    addFloat(kMix,       "Mix",          0.0f,  100.0f, 0.1f, 1.0f, 100.0f);
    addBool(kMonoSub,    "Mono Sub",    true);
    addFloat(kBuildWidth,"Build Width",  0.0f,  100.0f, 0.1f, 1.0f,  35.0f);
    addFloat(kFxDuck,    "FX Duck",      0.0f,  100.0f, 0.1f, 1.0f,  25.0f);
    addChoice(kFxDuckMode, "FX Duck Mode", juce::StringArray { "1/4 PUMP", "AUDIO", "EXT SC" }, DuckPump14);

    // Macro FX + Auto-Build Ramp
    addBool(kMacroOn, "Macro FX On", true);
    {
        juce::StringArray choices;
        for (auto* s : kMacroModeNames)
            choices.add(s);
        addChoice(kMacroMode, "Macro FX Mode", choices, MacroSpiralUp);
    }
    addFloat(kMacroAmount, "Macro Amount", 0.0f, 100.0f, 0.1f, 1.0f,  0.0f);
    addFloat(kMacroSub1,   "Macro Sub 1",  0.0f, 100.0f, 0.1f, 1.0f, 50.0f);
    addFloat(kMacroSub2,   "Macro Sub 2",  0.0f, 100.0f, 0.1f, 1.0f, 50.0f);
    addBool(kMacroFreeze,  "Macro Freeze", false);
    addBool(kRampTrigger,  "Auto Ramp",    false);
    addChoice(kRampBars,   "Ramp Bars",    juce::StringArray { "2B", "4B", "8B", "16B" }, 1);
    addChoice(kRampCurve,  "Ramp Curve",   juce::StringArray { "LIN", "EXP", "S-CRV" }, CurveExp);
    addBool(kRampAutoDrop, "Ramp Auto-Drop", true);
    addBool(kRampPadRoll,  "Ramp Pad Roll",  true);

    // Band FX
    addBool(kBandOn, "Band FX On", true);
    {
        juce::StringArray choices;
        for (auto* s : kBandModeNames)
            choices.add(s);
        addChoice(kBandMode, "Band FX Mode", choices, BandCutAdd);
    }
    addFloat(kBandLow,  "Band Low",  -100.0f, 100.0f, 0.1f, 1.0f,  0.0f);
    addFloat(kBandMid,  "Band Mid",  -100.0f, 100.0f, 0.1f, 1.0f,  0.0f);
    addFloat(kBandHigh, "Band High", -100.0f, 100.0f, 0.1f, 1.0f,  0.0f);
    addFloat(kBandSub,  "Band Sub",     0.0f, 100.0f, 0.1f, 1.0f, 50.0f);

    // Pad Roll & Shaper
    {
        juce::StringArray choices;
        for (auto* s : kPadSlotNames)
            choices.add(s);
        addChoice(kPadSlot, "Pad Source", choices, SlotSnare);
    }
    addBool(kPadActive,   "Pad Trigger", false);
    addFloat(kPadPos,     "Pad Roll Pos",  0.0f, 100.0f, 0.1f, 1.0f,  55.0f);
    addFloat(kPadPitch,   "Pad Pitch",   -12.0f,  12.0f, 0.1f, 1.0f,   0.0f);
    addFloat(kPadDecay,   "Pad Decay",    10.0f, 100.0f, 0.1f, 1.0f, 100.0f);
    addFloat(kPadTone,    "Pad Tone",   -100.0f, 100.0f, 0.1f, 1.0f,   0.0f);
    addFloat(kPadLevel,   "Pad Level",     0.0f, 100.0f, 0.1f, 1.0f,  80.0f);
    addChoice(kPadRouting,"Pad Routing",  juce::StringArray { "PRE FX", "POST FX" }, PadPreFx);
    addBool(kPadHold,     "Pad Hold",    false);
    addBool(kPadOverdub,  "Pad Overdub", false);
    addBool(kPadReverse,  "Pad Reverse", false);

    // Exit FX
    {
        juce::StringArray choices;
        for (auto* s : kExitModeNames)
            choices.add(s);
        addChoice(kExitMode, "Exit FX Mode", choices, ExitVinylBrake);
    }
    addBool(kExitTrigger,   "Exit Lever",      false);
    addFloat(kExitTime,     "Exit Time",       0.0f, 100.0f, 0.1f, 1.0f, 50.0f);
    addBool(kExitAutoReset, "Exit Auto-Reset", true);

    return { layout.begin(), layout.end() };
}
} // namespace NStageFX::params

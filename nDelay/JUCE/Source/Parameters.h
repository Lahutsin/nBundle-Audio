#pragma once

#include <array>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NDelay::params
{
// Global & Header
inline constexpr const char* power      = "power";
inline constexpr const char* mode       = "mode";
inline constexpr const char* pingPong   = "pingPong";
inline constexpr const char* sync       = "sync";
inline constexpr const char* link       = "link";
inline constexpr const char* freeze     = "freeze";
inline constexpr const char* timeMode   = "timeMode";
inline constexpr const char* tapPattern = "tapPattern";
inline constexpr const char* pitchFb    = "pitchFb";
inline constexpr const char* msMode     = "msMode";
inline constexpr const char* liveRev    = "liveRev";
inline constexpr const char* sendShape  = "sendShape";
inline constexpr const char* throwMode  = "throwMode";
inline constexpr const char* throwHold  = "throwHold";
inline constexpr const char* tapeBrake  = "tapeBrake";

// Timing, Clock & Offset
inline constexpr const char* timeL       = "timeL";
inline constexpr const char* timeR       = "timeR";
inline constexpr const char* divL        = "divL";
inline constexpr const char* divR        = "divR";
inline constexpr const char* offset      = "offset";
inline constexpr const char* multiply    = "multiply";
inline constexpr const char* delayAdjust = "delayAdjust";
inline constexpr const char* primeSteps  = "primeSteps";
inline constexpr const char* tapWarp     = "tapWarp";

// Feedback, Routing & Tone
inline constexpr const char* routingAlgo   = "routingAlgo";
inline constexpr const char* feedback      = "feedback";
inline constexpr const char* fbR           = "fbR";
inline constexpr const char* fbLink        = "fbLink";
inline constexpr const char* crossFb       = "crossFb";
inline constexpr const char* drive         = "drive";
inline constexpr const char* hpf           = "hpf";
inline constexpr const char* lpf           = "lpf";
inline constexpr const char* filterQ       = "filterQ";
inline constexpr const char* diffusion     = "diffusion";
inline constexpr const char* cleanFirstTap = "cleanFirstTap";
inline constexpr const char* phaseInv      = "phaseInv";

// Modulation (VCO) & Ducking / Aux
inline constexpr const char* modRate   = "modRate";
inline constexpr const char* modDepth  = "modDepth";
inline constexpr const char* modShape  = "modShape";
inline constexpr const char* modSync   = "modSync";
inline constexpr const char* modDiv    = "modDiv";
inline constexpr const char* duck      = "duck";
inline constexpr const char* duckThr   = "duckThr";
inline constexpr const char* duckRel   = "duckRel";
inline constexpr const char* extSc     = "extSc";
inline constexpr const char* extScMode = "extScMode";
inline constexpr const char* envToLpf  = "envToLpf";

// Output, Tap Mixer & Bypass
inline constexpr const char* width      = "width";
inline constexpr const char* mix        = "mix";
inline constexpr const char* output     = "output";
inline constexpr const char* killDry    = "killDry";
inline constexpr const char* mixLock    = "mixLock";
inline constexpr const char* panL       = "panL";
inline constexpr const char* panR       = "panR";
inline constexpr const char* muteL      = "muteL";
inline constexpr const char* muteR      = "muteR";
inline constexpr const char* bypassKeep = "bypassKeep";

// Looper & One-Shot Sampler
inline constexpr const char* loopMute      = "loopMute";
inline constexpr const char* loopRev       = "loopRev";
inline constexpr const char* loopPitch     = "loopPitch";
inline constexpr const char* loopTune      = "loopTune";
inline constexpr const char* loopSnap      = "loopSnap";
inline constexpr const char* loopTrimStart = "loopTrimStart";
inline constexpr const char* loopTrimEnd   = "loopTrimEnd";
inline constexpr const char* loopCutRel    = "loopCutRel";
inline constexpr const char* trigSolo      = "trigSolo";
inline constexpr const char* trigFx        = "trigFx";
inline constexpr const char* trigGain      = "trigGain";
inline constexpr const char* gridLock      = "gridLock";
inline constexpr const char* gridDiv       = "gridDiv";

enum TimeMode
{
    kTimeModeRepitch = 0,
    kTimeModeFade    = 1,
    kTimeModeCount   = 2
};

inline constexpr std::array<const char*, kTimeModeCount> kTimeModeNames {{
    "REPITCH", "FADE"
}};

enum MultiplyMode
{
    kMult1X    = 0,
    kMult2X    = 1,
    kMult4X    = 2,
    kMult8X    = 3,
    kMultCount = 4
};

inline constexpr std::array<const char*, kMultCount> kMultiplyNames {{
    "1X", "2X", "4X", "8X"
}};

inline constexpr std::array<float, kMultCount> kMultiplyFactors {{
    1.0f, 2.0f, 4.0f, 8.0f
}};

inline constexpr std::array<float, kMultCount> kMultiplyBandwidthHz {{
    19950.0f, 6000.0f, 3000.0f, 1500.0f
}};

enum RoutingAlgo
{
    kAlgoParallel = 0,
    kAlgoClassic  = 1,
    kAlgoReverb   = 2,
    kAlgoSeries   = 3,
    kAlgoPingPong = 4,
    kAlgoCrissX   = 5,
    kAlgoCount    = 6
};

inline constexpr std::array<const char*, kAlgoCount> kRoutingAlgoNames {{
    "PARALLEL", "CLASSIC", "REVERB", "SERIES", "PING-PONG", "CRISS-X"
}};

enum PhaseInvMode
{
    kPhaseNorm  = 0,
    kPhaseInvIn = 1,
    kPhaseInvL  = 2,
    kPhaseInvR  = 3,
    kPhaseCount = 4
};

inline constexpr std::array<const char*, kPhaseCount> kPhaseInvNames {{
    "PHASE: 0", "INV IN", "INV L", "INV R"
}};

enum ModShape
{
    kModSine   = 0,
    kModTri    = 1,
    kModRamp   = 2,
    kModSquare = 3,
    kModCount  = 4
};

inline constexpr std::array<const char*, kModCount> kModShapeNames {{
    "SINE", "TRI", "RAMP", "SQR"
}};

enum ExtScMode
{
    kExtScDuck  = 0,
    kExtScAuxIn = 1,
    kExtScCount = 2
};

inline constexpr std::array<const char*, kExtScCount> kExtScModeNames {{
    "SC: DUCK", "SC: AUX"
}};

enum GridDivMode
{
    kGridQuarter   = 0,
    kGridEighth    = 1,
    kGridSixteenth = 2,
    kGridEighthT   = 3,
    kGridCount     = 4
};

inline constexpr std::array<const char*, kGridCount> kGridDivNames {{
    "1/4", "1/8", "1/16", "1/8T"
}};

inline constexpr std::array<double, kGridCount> kGridDivBeats {{
    1.0, 0.5, 0.25, 1.0 / 3.0
}};

// 65 prime-number millisecond steps (1..1999 ms) so L/R repeats avoid regular comb stacking
inline constexpr std::array<float, 65> kPrimeDelayStepsMs {{
    1.0f, 2.0f, 3.0f, 5.0f, 7.0f, 11.0f, 13.0f, 17.0f, 19.0f, 23.0f,
    29.0f, 31.0f, 37.0f, 41.0f, 43.0f, 47.0f, 53.0f, 59.0f, 61.0f, 67.0f,
    71.0f, 73.0f, 79.0f, 83.0f, 89.0f, 97.0f, 101.0f, 107.0f, 113.0f, 127.0f,
    131.0f, 139.0f, 149.0f, 157.0f, 167.0f, 179.0f, 191.0f, 199.0f, 211.0f, 227.0f,
    241.0f, 251.0f, 277.0f, 307.0f, 337.0f, 373.0f, 409.0f, 449.0f, 499.0f, 547.0f,
    599.0f, 653.0f, 709.0f, 769.0f, 829.0f, 907.0f, 997.0f, 1097.0f, 1201.0f, 1307.0f,
    1427.0f, 1549.0f, 1699.0f, 1847.0f, 1999.0f
}};

inline float snapToPrimeMs(float ms) noexcept
{
    float best = kPrimeDelayStepsMs[0];
    float bestErr = std::abs(ms - best);
    for (float p : kPrimeDelayStepsMs)
    {
        const float err = std::abs(ms - p);
        if (err < bestErr)
        {
            bestErr = err;
            best = p;
        }
    }
    return best;
}

inline bool isPrimeMs(float ms) noexcept
{
    const int n = static_cast<int>(std::lround(ms));
    if (std::abs(ms - static_cast<float>(n)) > 0.25f || n < 2)
        return false;
    for (int d = 2; d * d <= n; ++d)
        if (n % d == 0)
            return false;
    return true;
}

enum TapPattern
{
    kTapPatternSingle  = 0,
    kTapPattern3Tap    = 1,
    kTapPattern4Tap    = 2,
    kTapPatternGolden  = 3,
    kTapPatternCascade = 4,
    kTapPatternCount   = 5
};

inline constexpr std::array<const char*, kTapPatternCount> kTapPatternNames {{
    "SINGLE", "3-TAP", "4-TAP", "GOLDEN", "CASCADE"
}};

struct TapDef
{
    float ratio { 1.0f };
    float gain  { 1.0f };
    float pan   { 0.0f }; // -1.0 = Hard L, 0.0 = Center, +1.0 = Hard R
};

struct TapPatternSpec
{
    int count { 1 };
    float normGain { 1.0f };
    std::array<TapDef, 5> taps {};
};

inline const TapPatternSpec& getTapPatternSpec(int patternIdx) noexcept
{
    static constexpr std::array<TapPatternSpec, kTapPatternCount> kSpecs {{
        // SINGLE (unused by multi-tap loop; fallback unity)
        { 1, 1.0f, {{ { 1.0f, 1.0f, 0.0f } }} },
        // 3-TAP: synced dotted / triplet stereo spread
        { 3, 0.68f, {{
            { 0.375f,  0.85f, -0.75f },
            { 0.6667f, 0.78f,  0.75f },
            { 1.000f,  0.92f,  0.00f }
        }} },
        // 4-TAP: classic rhythmic stereo bounce
        { 4, 0.64f, {{
            { 0.250f, 0.88f, -0.85f },
            { 0.500f, 0.76f,  0.85f },
            { 0.750f, 0.68f, -0.45f },
            { 1.000f, 0.82f,  0.45f }
        }} },
        // GOLDEN: non-repeating golden-ratio diffuse cluster
        { 5, 0.60f, {{
            { 0.236f, 0.82f, -0.80f },
            { 0.382f, 0.78f,  0.65f },
            { 0.618f, 0.74f, -0.35f },
            { 0.786f, 0.68f,  0.85f },
            { 1.000f, 0.64f,  0.00f }
        }} },
        // CASCADE: accelerating stereo pan sweep
        { 5, 0.60f, {{
            { 0.360f, 0.92f, -0.90f },
            { 0.620f, 0.82f, -0.45f },
            { 0.800f, 0.74f,  0.00f },
            { 0.920f, 0.66f,  0.45f },
            { 1.000f, 0.58f,  0.90f }
        }} }
    }};
    return kSpecs[static_cast<size_t>(juce::jlimit(0, kTapPatternCount - 1, patternIdx))];
}

enum SendShapeMode
{
    kSendFull  = 0,
    kSendTrans = 1,
    kSendBody  = 2,
    kSendCount = 3
};

inline constexpr std::array<const char*, kSendCount> kSendShapeNames {{
    "IN: FULL", "IN: TRANS", "IN: BODY"
}};

enum PitchFbMode
{
    kPitchFbOff      = 0,
    kPitchFbOctUp    = 1,
    kPitchFbOctDown  = 2,
    kPitchFbFifthUp  = 3,
    kPitchFbDetune   = 4,
    kPitchFbFreqUp   = 5,
    kPitchFbFreqDown = 6,
    kPitchFbFreqWide = 7,
    kPitchFbCount    = 8
};

inline constexpr std::array<const char*, kPitchFbCount> kPitchFbNames {{
    "OFF", "+12 ST", "-12 ST", "+7 ST", "DETUNE", "FREQ +Hz", "FREQ -Hz", "FREQ WIDE"
}};

enum DelayMode
{
    kModeTape     = 0,
    kModeBbd      = 1,
    kModeDigital  = 2,
    kModePingPong = 3,
    kModeDual     = 4,
    kModeCount    = 5
};

inline constexpr std::array<const char*, kModeCount> kModeNames {{
    "TAPE", "BBD", "DIGITAL", "PING-PONG", "DUAL"
}};

inline constexpr std::array<const char*, kModeCount> kModeDescriptions {{
    "Warm ADAA tape saturation, HF rolloff & wow/flutter",
    "Dark bucket-brigade rolloff & lush chorus shimmer",
    "Crystal-clear studio stereo delay with exact timing",
    "True L -> R -> L alternating stereo ping-pong echo",
    "Independent dual-line stereo delay with offset swing"
}};

inline constexpr int kNoteDivCount = static_cast<int>(nbundle::dsp::kSyncDivNames.size());

inline float divisionToMs(int divIndex, double bpm) noexcept
{
    const double ms = nbundle::dsp::syncDivisionToMs(divIndex, bpm);
    return static_cast<float>(juce::jlimit(1.0, 2000.0, ms));
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto makeChoice = [](const char* id, const char* name, const juce::StringArray& items, int defIdx)
    {
        return std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(id, 1), name, items, defIdx);
    };

    auto makeBool = [](const char* id, const char* name, bool defVal)
    {
        return std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(id, 1), name, defVal);
    };

    auto makeFloat = [](const char* id, const char* name, float minV, float maxV, float step,
                        float skew, float defV, const juce::String& suffix = {})
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        return std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(id, 1), name, range, defV,
            juce::AudioParameterFloatAttributes().withLabel(suffix));
    };

    auto toStringArray = [](const auto& arr)
    {
        juce::StringArray out;
        for (auto* s : arr)
            out.add(s);
        return out;
    };

    // Global & Header
    p.push_back(makeBool(power,      "Power",          true));
    p.push_back(makeChoice(mode,     "Delay Mode",     toStringArray(kModeNames),        kModeTape));
    p.push_back(makeBool(pingPong,   "Ping-Pong",      false));
    p.push_back(makeBool(sync,       "Tempo Sync",     false));
    p.push_back(makeBool(link,       "Link L/R",       true));
    p.push_back(makeBool(freeze,     "Freeze",         false));
    p.push_back(makeChoice(timeMode, "Time Mode",      toStringArray(kTimeModeNames),    kTimeModeRepitch));
    p.push_back(makeChoice(tapPattern, "Tap Pattern",  toStringArray(kTapPatternNames),  kTapPatternSingle));
    p.push_back(makeChoice(pitchFb,  "Pitch Feedback", toStringArray(kPitchFbNames),     kPitchFbOff));
    p.push_back(makeBool(msMode,     "Mid / Side",     false));
    p.push_back(makeBool(liveRev,    "Live Reverse",   false));
    p.push_back(makeChoice(sendShape,"Send Shape",     toStringArray(kSendShapeNames),   kSendFull));
    p.push_back(makeBool(throwMode,  "Throw Gate Mode",false));
    p.push_back(makeBool(throwHold,  "Throw Trigger",  false));
    p.push_back(makeBool(tapeBrake,  "Tape Brake",     false));

    // Timing, Clock & Offset
    p.push_back(makeFloat(timeL,       "Time L",         1.0f,  2000.0f, 0.1f,   0.45f, 375.0f, "ms"));
    p.push_back(makeFloat(timeR,       "Time R",         1.0f,  2000.0f, 0.1f,   0.45f, 375.0f, "ms"));
    p.push_back(makeChoice(divL,       "Division L",     toStringArray(nbundle::dsp::kSyncDivNames), 8)); // 1/4
    p.push_back(makeChoice(divR,       "Division R",     toStringArray(nbundle::dsp::kSyncDivNames), 6)); // 1/8D
    p.push_back(makeFloat(offset,      "Offset / Swing", -20.0f, 20.0f,  0.1f,   1.0f,  0.0f,   "%"));
    p.push_back(makeChoice(multiply,   "Delay Multiply", toStringArray(kMultiplyNames),  kMult1X));
    p.push_back(makeFloat(delayAdjust, "Delay Adjust",   0.50f,  1.50f,  0.005f, 1.0f,  1.0f,   "x"));
    p.push_back(makeBool(primeSteps,   "Prime Steps",    false));
    p.push_back(makeFloat(tapWarp,     "Tap Warp",       -100.0f, 100.0f, 0.5f,  1.0f,  0.0f,   "%"));

    // Feedback, Routing & Tone
    p.push_back(makeChoice(routingAlgo, "Routing Algorithm", toStringArray(kRoutingAlgoNames), kAlgoParallel));
    p.push_back(makeFloat(feedback,     "Feedback",          0.0f,   110.0f,   0.1f, 1.0f,  42.0f,   "%"));
    p.push_back(makeFloat(fbR,          "Feedback R",        0.0f,   110.0f,   0.1f, 1.0f,  42.0f,   "%"));
    p.push_back(makeBool(fbLink,        "Link Feedback L/R", true));
    p.push_back(makeFloat(crossFb,      "Cross Feedback",    0.0f,   100.0f,   0.1f, 1.0f,  0.0f,    "%"));
    p.push_back(makeFloat(drive,        "Drive / Sat",       0.0f,   100.0f,   0.1f, 1.0f,  18.0f,   "%"));
    p.push_back(makeFloat(hpf,          "Feedback HPF",      20.0f,  2000.0f,  1.0f, 0.32f, 120.0f,  "Hz"));
    p.push_back(makeFloat(lpf,          "Feedback LPF",      500.0f, 20000.0f, 1.0f, 0.35f, 8500.0f, "Hz"));
    p.push_back(makeFloat(filterQ,      "Filter Resonance",  0.50f,  4.50f,    0.01f,0.60f, 0.71f,   "Q"));
    p.push_back(makeFloat(diffusion,    "Diffusion",         0.0f,   100.0f,   0.1f, 1.0f,  0.0f,    "%"));
    p.push_back(makeBool(cleanFirstTap, "Clean First Tap",   false));
    p.push_back(makeChoice(phaseInv,    "Phase Invert",      toStringArray(kPhaseInvNames), kPhaseNorm));

    // Modulation (VCO) & Ducking / Aux
    p.push_back(makeFloat(modRate,    "Mod Rate",           0.05f,  256.0f,  0.01f, 0.24f, 0.65f,  "Hz"));
    p.push_back(makeFloat(modDepth,   "Mod Depth",          0.0f,   100.0f,  0.1f,  1.0f,  16.0f,  "%"));
    p.push_back(makeChoice(modShape,  "Mod Shape",          toStringArray(kModShapeNames), kModSine));
    p.push_back(makeBool(modSync,     "Mod Sync",           false));
    p.push_back(makeChoice(modDiv,    "Mod Division",       toStringArray(nbundle::dsp::kSyncDivNames), 8));
    p.push_back(makeFloat(duck,       "Duck Amount",        0.0f,   100.0f,  0.1f,  1.0f,  22.0f,  "%"));
    p.push_back(makeFloat(duckThr,    "Duck Threshold",     -48.0f, 0.0f,    0.1f,  1.0f,  -24.0f, "dB"));
    p.push_back(makeFloat(duckRel,    "Duck Release",       20.0f,  500.0f,  1.0f,  0.50f, 180.0f, "ms"));
    p.push_back(makeBool(extSc,       "External Sidechain", false));
    p.push_back(makeChoice(extScMode, "Sidechain Mode",     toStringArray(kExtScModeNames), kExtScDuck));
    p.push_back(makeFloat(envToLpf,   "Env -> Filter",      -100.0f, 100.0f, 0.5f, 1.0f, 0.0f, "%"));

    // Output, Tap Mixer & Bypass
    p.push_back(makeFloat(width,      "Stereo Width",    0.0f,    200.0f, 0.1f, 1.0f,  100.0f,  "%"));
    p.push_back(makeFloat(mix,        "Mix",             0.0f,    100.0f, 0.1f, 1.0f,  32.0f,   "%"));
    p.push_back(makeFloat(output,     "Output",          -12.0f,  12.0f,  0.1f, 1.0f,  0.0f,    "dB"));
    p.push_back(makeBool(killDry,     "Kill Dry",        false));
    p.push_back(makeBool(mixLock,     "Mix Lock",        false));
    p.push_back(makeFloat(panL,       "Tap L Pan",       -100.0f, 100.0f, 1.0f, 1.0f,  -100.0f, "%"));
    p.push_back(makeFloat(panR,       "Tap R Pan",       -100.0f, 100.0f, 1.0f, 1.0f,  100.0f,  "%"));
    p.push_back(makeBool(muteL,       "Tap L Mute",      false));
    p.push_back(makeBool(muteR,       "Tap R Mute",      false));
    p.push_back(makeBool(bypassKeep,  "Bypass Keep Tail", false));

    // Looper & One-Shot Sampler
    p.push_back(makeBool(loopMute,      "Loop Mute / Overdub", false));
    p.push_back(makeBool(loopRev,       "Loop Reverse",        false));
    p.push_back(makeFloat(loopPitch,    "Loop Pitch",          -12.0f,  12.0f,  0.01f, 1.0f, 0.0f, "st"));
    p.push_back(makeFloat(loopTune,     "Loop Fine Tune",      -100.0f, 100.0f, 1.0f,  1.0f, 0.0f, "ct"));
    p.push_back(makeBool(loopSnap,      "Loop Pitch Snap",     false));
    p.push_back(makeFloat(loopTrimStart,"Loop Trim Start",     0.0f,    0.95f,  0.001f,1.0f, 0.0f));
    p.push_back(makeFloat(loopTrimEnd,  "Loop Trim End",       0.05f,   1.0f,   0.001f,1.0f, 1.0f));
    p.push_back(makeBool(loopCutRel,    "Loop Cut on Release", false));
    p.push_back(makeBool(trigSolo,      "Trig Pad Solo",       false));
    p.push_back(makeBool(trigFx,        "Trig Pad FX Send",    false));
    p.push_back(makeFloat(trigGain,     "Trig Pad Gain",       -12.0f,  12.0f,  0.1f,  1.0f, 0.0f, "dB"));
    p.push_back(makeBool(gridLock,      "Grid Lock",           false));
    p.push_back(makeChoice(gridDiv,     "Grid Subdivision",    toStringArray(kGridDivNames), kGridSixteenth));

    return { p.begin(), p.end() };
}
} // namespace NDelay::params

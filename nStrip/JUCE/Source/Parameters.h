#pragma once

#include <array>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NStrip::params
{
// ============================================================================
// Global & Routing Parameters
// ============================================================================
static constexpr auto stripIn       = "stripIn";
static constexpr auto oversampling  = "oversampling";
static constexpr auto msMode        = "msMode";
static constexpr auto stereoWidth   = "stereoWidth";
static constexpr auto eqPreDyn      = "eqPreDyn";
static constexpr auto filtToSc      = "filtToSc";
static constexpr auto eqToSc        = "eqToSc";
static constexpr auto extSc         = "extSc";
static constexpr auto scListen      = "scListen";
static constexpr auto analogMode    = "analogMode";
static constexpr auto delta         = "delta";
static constexpr auto softClip      = "softClip";
static constexpr auto autoGain      = "autoGain";
static constexpr auto globalMix     = "globalMix";
static constexpr auto outputGain    = "outputGain";
static constexpr auto outDrive      = "outDrive";

// ============================================================================
// Module 1: Multi-Console Preamp Stage (Flagship 1:1 VINT-76 + Expanded Stages)
// ============================================================================
static constexpr auto preIn         = "preIn";
static constexpr auto preMicLine    = "preMicLine";     // false = MIC, true = LINE
static constexpr auto preModel      = "preModel";       // 0=VINT-76, 1=WIDE-90, 2=CLASS-A, 3=USA-OP, 4=CLEAN
static constexpr auto preGain       = "preGain";        // -20 .. +60 dB
static constexpr auto preDrive      = "preDrive";       // 0 .. 100 %
static constexpr auto preHarmMorph  = "preHarmMorph";   // -100% (Even/H2 Warm) .. 0% (Natural) .. +100% (Odd/H3 Grit)
static constexpr auto preImpedance  = "preImpedance";   // 0=300R, 1=1.2k, 2=5k, 3=10k
static constexpr auto preAutoTrim   = "preAutoTrim";    // Level-compensated saturation
static constexpr auto prePad        = "prePad";         // -20 dB input pad
static constexpr auto prePhase      = "prePhase";       // Polarity invert

// ============================================================================
// Module 2: Input Filters (HPF & LPF)
// ============================================================================
static constexpr auto hpfEnable     = "hpfEnable";
static constexpr auto hpfFreq       = "hpfFreq";
static constexpr auto hpfSlope      = "hpfSlope";       // 0=6, 1=12, 2=18, 3=24 dB/oct
static constexpr auto lpfEnable     = "lpfEnable";
static constexpr auto lpfFreq       = "lpfFreq";
static constexpr auto lpfSlope      = "lpfSlope";

// ============================================================================
// Module 3: Dynamics - Compressor (FB-VCA / FF-BUS / DIODE / OPT-SM)
// ============================================================================
static constexpr auto compIn        = "compIn";
static constexpr auto compMode      = "compMode";       // 0=FB-VCA, 1=FF-BUS, 2=DIODE, 3=OPT-SM
static constexpr auto compDetRms    = "compDetRms";     // false = PEAK, true = RMS
static constexpr auto compScTilt    = "compScTilt";     // 0=FLAT, 1=MED, 2=DEEP (LF-weighted punch sidechain)
static constexpr auto compThresh    = "compThresh";     // -40 .. +10 dB
static constexpr auto compRatio     = "compRatio";      // 1.2 .. 20.0
static constexpr auto compAttack    = "compAttack";     // 0.1 .. 100 ms
static constexpr auto compFastAtk   = "compFastAtk";    // Classic fast console snap (0.35 ms)
static constexpr auto compRelease   = "compRelease";    // 40 .. 4000 ms
static constexpr auto compAutoRel   = "compAutoRel";    // Dual-stage program-dependent release
static constexpr auto compKnee      = "compKnee";       // 0 .. 12 dB
static constexpr auto compMakeup    = "compMakeup";     // 0 .. +24 dB
static constexpr auto compMix       = "compMix";        // 0 .. 100 % parallel compression
static constexpr auto compScHpf     = "compScHpf";      // 20 .. 300 Hz internal SC HPF

// ============================================================================
// Module 4: Dynamics - Gate / Expander
// ============================================================================
static constexpr auto gateIn         = "gateIn";
static constexpr auto gateExpMode    = "gateExpMode";    // false = GATE, true = EXPANDER
static constexpr auto gateExpRatio   = "gateExpRatio";   // 0=2:1, 1=4:1
static constexpr auto gateInvert     = "gateInvert";     // Ducking / Inverse gate
static constexpr auto gateThresh     = "gateThresh";     // -60 .. 0 dB
static constexpr auto gateRange      = "gateRange";      // 0 .. 40 dB
static constexpr auto gateAttack     = "gateAttack";     // 0.05 .. 50 ms
static constexpr auto gateHold       = "gateHold";       // 0 .. 500 ms
static constexpr auto gateRelease    = "gateRelease";    // 10 .. 4000 ms
static constexpr auto gateHysteresis = "gateHysteresis"; // 0 .. 12 dB (default 3 dB)
static constexpr auto gateLookahead  = "gateLookahead";  // 0 .. 5 ms (default 0 ms)

// ============================================================================
// Module 5: 4-Band Console Equalizer + Passive Air Shelf
// ============================================================================
static constexpr auto eqIn          = "eqIn";
static constexpr auto eqVoicing     = "eqVoicing";      // 0=VINT-76, 1=WIDE-90, 2=CLASS-A, 3=USA-PQ, 4=CLEAN
static constexpr auto eqScale       = "eqScale";        // 0 .. 200 % global EQ depth scaler
static constexpr auto eqAir         = "eqAir";          // 0 .. +12 dB silky 18 kHz passive air band

static constexpr auto lfEnable      = "lfEnable";
static constexpr auto lfBell        = "lfBell";
static constexpr auto lfPlacement   = "lfPlacement";    // 0=ST, 1=M, 2=S
static constexpr auto lfGain        = "lfGain";
static constexpr auto lfFreq        = "lfFreq";
static constexpr auto lfDynThresh   = "lfDynThresh";
static constexpr auto lfDynRange    = "lfDynRange";

static constexpr auto lmfEnable     = "lmfEnable";
static constexpr auto lmfPlacement  = "lmfPlacement";   // 0=ST, 1=M, 2=S
static constexpr auto lmfGain       = "lmfGain";
static constexpr auto lmfFreq       = "lmfFreq";
static constexpr auto lmfQ          = "lmfQ";
static constexpr auto lmfDynThresh  = "lmfDynThresh";
static constexpr auto lmfDynRange   = "lmfDynRange";

static constexpr auto hmfEnable     = "hmfEnable";
static constexpr auto hmfPlacement  = "hmfPlacement";   // 0=ST, 1=M, 2=S
static constexpr auto hmfGain       = "hmfGain";
static constexpr auto hmfFreq       = "hmfFreq";
static constexpr auto hmfQ          = "hmfQ";
static constexpr auto hmfDynThresh  = "hmfDynThresh";
static constexpr auto hmfDynRange   = "hmfDynRange";

static constexpr auto hfEnable      = "hfEnable";
static constexpr auto hfBell        = "hfBell";
static constexpr auto hfPlacement   = "hfPlacement";    // 0=ST, 1=M, 2=S
static constexpr auto hfGain        = "hfGain";
static constexpr auto hfFreq        = "hfFreq";
static constexpr auto hfDynThresh   = "hfDynThresh";
static constexpr auto hfDynRange    = "hfDynRange";

// ============================================================================
// Enumerations & Display Tables (100% Original Engineering Nomenclature)
// ============================================================================
enum PreampModel
{
    preVint76 = 0,    // 1976 Nickel Xfmr + Discrete Asymmetric Stage (Flagship 1:1)
    preWide90,        // 1990s Wideband DC-Coupled + Variable H2/H3 Harmonic Stage
    preClassA,        // Single-Ended Class-A + Heavy Iron Core Xfmr
    preUsaOp,         // American Discrete Op-Amp + Output Steel Xfmr
    preClean          // Transparent Linear Studio Preamp
};

static constexpr int kPreModelCount = 5;
inline constexpr std::array<const char*, kPreModelCount> kPreModelNames {
    "VINT-76", "WIDE-90", "CLASS-A", "USA-OP", "CLEAN"
};
inline constexpr std::array<const char*, kPreModelCount> kPreModelDescriptions {
    "1976 NICKEL XFMR + DISCRETE STAGE",
    "WIDEBAND DC-COUPLED + H2/H3 MORPH",
    "SINGLE-ENDED CLASS-A IRON XFMR",
    "AMERICAN DISCRETE OP-AMP + XFMR",
    "TRANSPARENT LINEAR STUDIO PRE"
};

static constexpr int kImpedanceCount = 4;
inline constexpr std::array<const char*, kImpedanceCount> kImpedanceNames {
    "300 R", "1.2 k", "5.0 k", "10 k"
};

enum CompMode
{
    compVintFb = 0,   // Classic Feedback-VCA Console Punch
    compBusFf,        // Tight Feed-Forward Bus Glue
    compDiode,        // Vintage Class-A Diode-Bridge Glue
    compOptSm         // Smooth Optical-Style Leveling
};

static constexpr int kCompModeCount = 4;
inline constexpr std::array<const char*, kCompModeCount> kCompModeNames {
    "FB-VCA", "FF-BUS", "DIODE", "OPT-SM"
};

static constexpr int kScTiltCount = 3;
inline constexpr std::array<const char*, kScTiltCount> kScTiltNames {
    "SC: FLT", "SC: MED", "SC: LOW"
};

enum EqVoicing
{
    eqVint76 = 0,     // Vintage Resonant-Shoulder Musical Console EQ
    eqWide90,         // Ultra-Wideband Modern Console EQ
    eqClassA,         // Class-A Inductor Warm Musical EQ
    eqUsaPq,          // American Gain-Dependent Proportional-Q EQ
    eqClean           // Pure Analog-Matched Cramping-Free EQ
};

static constexpr int kEqVoicingCount = 5;
inline constexpr std::array<const char*, kEqVoicingCount> kEqVoicingNames {
    "VINT-76", "WIDE-90", "CLASS-A", "USA-PQ", "CLEAN"
};

static constexpr int kOversamplingCount = 4;
inline constexpr std::array<const char*, kOversamplingCount> kOversamplingNames {
    "1x", "2x", "4x", "8x"
};

static constexpr int kSlopeCount = 4;
inline constexpr std::array<const char*, kSlopeCount> kSlopeNames {
    "6 dB", "12 dB", "18 dB", "24 dB"
};

enum EqPlacement
{
    eqPlaceStereo = 0,
    eqPlaceMid    = 1,
    eqPlaceSide   = 2
};

static constexpr int kEqPlacementCount = 3;
inline constexpr std::array<const char*, kEqPlacementCount> kEqPlacementNames {
    "ST", "M", "S"
};

static constexpr int kExpRatioCount = 2;
inline constexpr std::array<const char*, kExpRatioCount> kExpRatioNames {
    "2:1", "4:1"
};

static constexpr int bandCount = 4;

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto makeChoice = [](const char* id, const char* name, auto const& names, int defIdx) {
        juce::StringArray arr;
        for (const auto* s : names)
            arr.add(s);
        return std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { id, 1 }, name, arr, defIdx);
    };

    // Global & Routing
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { stripIn, 1 }, "Strip In", true));
    p.push_back(makeChoice(oversampling, "Oversampling", kOversamplingNames, 1));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { msMode, 1 }, "M/S Mode", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { stereoWidth, 1 }, "Stereo Width",
        juce::NormalisableRange<float>(0.0f, 200.0f, 0.5f), 100.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { eqPreDyn, 1 }, "EQ Pre-Dyn", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { filtToSc, 1 }, "Filters to SC", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { eqToSc, 1 }, "EQ to SC", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { extSc, 1 }, "External SC", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { scListen, 1 }, "SC Listen", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { analogMode, 1 }, "Analog Console", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { delta, 1 }, "Delta Audition", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { softClip, 1 }, "Soft Clip", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { autoGain, 1 }, "Auto Gain", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { globalMix, 1 }, "Global Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { outputGain, 1 }, "Output Fader",
        juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { outDrive, 1 }, "Bus Output Drive",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 12.0f));

    // Module 1: Preamp
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { preIn, 1 }, "Preamp In", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { preMicLine, 1 }, "Line Mode", false));
    p.push_back(makeChoice(preModel, "Preamp Model", kPreModelNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { preGain, 1 }, "Preamp Gain",
        juce::NormalisableRange<float>(-20.0f, 60.0f, 0.1f, 0.75f), 12.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { preDrive, 1 }, "Preamp Drive",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 25.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { preHarmMorph, 1 }, "Harmonic Morph H2-H3",
        juce::NormalisableRange<float>(-100.0f, 100.0f, 1.0f), 0.0f));
    p.push_back(makeChoice(preImpedance, "Input Impedance", kImpedanceNames, 1));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { preAutoTrim, 1 }, "Preamp Auto Trim", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { prePad, 1 }, "-20 dB Pad", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { prePhase, 1 }, "Phase Invert", false));

    // Module 2: Input Filters
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { hpfEnable, 1 }, "HPF Enable", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hpfFreq, 1 }, "HPF Freq",
        juce::NormalisableRange<float>(16.0f, 350.0f, 0.5f, 0.40f), 30.0f));
    p.push_back(makeChoice(hpfSlope, "HPF Slope", kSlopeNames, 2));

    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { lpfEnable, 1 }, "LPF Enable", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lpfFreq, 1 }, "LPF Freq",
        juce::NormalisableRange<float>(3000.0f, 30000.0f, 10.0f, 0.45f), 20000.0f));
    p.push_back(makeChoice(lpfSlope, "LPF Slope", kSlopeNames, 1));

    // Module 3: Compressor
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { compIn, 1 }, "Comp In", false));
    p.push_back(makeChoice(compMode, "Comp Mode", kCompModeNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { compDetRms, 1 }, "Comp RMS Detector", false));
    p.push_back(makeChoice(compScTilt, "Comp SC Tilt", kScTiltNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compThresh, 1 }, "Comp Threshold",
        juce::NormalisableRange<float>(-40.0f, 10.0f, 0.1f), -14.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compRatio, 1 }, "Comp Ratio",
        juce::NormalisableRange<float>(1.2f, 20.0f, 0.1f, 0.45f), 4.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compAttack, 1 }, "Comp Attack",
        juce::NormalisableRange<float>(0.1f, 100.0f, 0.05f, 0.35f), 10.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { compFastAtk, 1 }, "Comp Fast Attack", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compRelease, 1 }, "Comp Release",
        juce::NormalisableRange<float>(40.0f, 4000.0f, 1.0f, 0.35f), 200.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { compAutoRel, 1 }, "Comp Auto Release", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compKnee, 1 }, "Comp Knee",
        juce::NormalisableRange<float>(0.0f, 12.0f, 0.1f), 3.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compMakeup, 1 }, "Comp Makeup",
        juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compMix, 1 }, "Comp Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compScHpf, 1 }, "Comp SC HPF",
        juce::NormalisableRange<float>(20.0f, 300.0f, 1.0f, 0.45f), 20.0f));

    // Module 4: Gate / Expander
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { gateIn, 1 }, "Gate In", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { gateExpMode, 1 }, "Expander Mode", true));
    p.push_back(makeChoice(gateExpRatio, "Expander Ratio", kExpRatioNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { gateInvert, 1 }, "Gate Invert", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateThresh, 1 }, "Gate Threshold",
        juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -42.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateRange, 1 }, "Gate Range",
        juce::NormalisableRange<float>(0.0f, 40.0f, 0.1f), 20.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateAttack, 1 }, "Gate Attack",
        juce::NormalisableRange<float>(0.05f, 50.0f, 0.05f, 0.35f), 0.5f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateHold, 1 }, "Gate Hold",
        juce::NormalisableRange<float>(0.0f, 500.0f, 1.0f, 0.45f), 40.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateRelease, 1 }, "Gate Release",
        juce::NormalisableRange<float>(10.0f, 4000.0f, 1.0f, 0.35f), 250.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateHysteresis, 1 }, "Gate Hysteresis",
        juce::NormalisableRange<float>(0.0f, 12.0f, 0.1f), 3.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gateLookahead, 1 }, "Gate Lookahead",
        juce::NormalisableRange<float>(0.0f, 5.0f, 0.1f), 0.0f));

    // Module 5: 4-Band Console EQ + Passive Air Shelf
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { eqIn, 1 }, "EQ In", true));
    p.push_back(makeChoice(eqVoicing, "EQ Voicing", kEqVoicingNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { eqScale, 1 }, "EQ Scale",
        juce::NormalisableRange<float>(0.0f, 200.0f, 0.5f), 100.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { eqAir, 1 }, "Passive Air Shelf",
        juce::NormalisableRange<float>(0.0f, 12.0f, 0.1f), 0.0f));

    // LF Band
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { lfEnable, 1 }, "LF Enable", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { lfBell, 1 }, "LF Bell", false));
    p.push_back(makeChoice(lfPlacement, "LF Placement", kEqPlacementNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lfGain, 1 }, "LF Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lfFreq, 1 }, "LF Freq",
        juce::NormalisableRange<float>(30.0f, 450.0f, 0.5f, 0.45f), 80.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lfDynThresh, 1 }, "LF Dyn Thresh",
        juce::NormalisableRange<float>(-48.0f, 0.0f, 0.5f), -18.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lfDynRange, 1 }, "LF Dyn Range",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    // LMF Band
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { lmfEnable, 1 }, "LMF Enable", true));
    p.push_back(makeChoice(lmfPlacement, "LMF Placement", kEqPlacementNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lmfGain, 1 }, "LMF Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lmfFreq, 1 }, "LMF Freq",
        juce::NormalisableRange<float>(200.0f, 2500.0f, 1.0f, 0.45f), 500.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lmfQ, 1 }, "LMF Q",
        juce::NormalisableRange<float>(0.40f, 4.00f, 0.01f, 0.50f), 1.00f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lmfDynThresh, 1 }, "LMF Dyn Thresh",
        juce::NormalisableRange<float>(-48.0f, 0.0f, 0.5f), -18.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lmfDynRange, 1 }, "LMF Dyn Range",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    // HMF Band
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { hmfEnable, 1 }, "HMF Enable", true));
    p.push_back(makeChoice(hmfPlacement, "HMF Placement", kEqPlacementNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hmfGain, 1 }, "HMF Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hmfFreq, 1 }, "HMF Freq",
        juce::NormalisableRange<float>(600.0f, 7000.0f, 1.0f, 0.45f), 2500.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hmfQ, 1 }, "HMF Q",
        juce::NormalisableRange<float>(0.40f, 4.00f, 0.01f, 0.50f), 1.00f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hmfDynThresh, 1 }, "HMF Dyn Thresh",
        juce::NormalisableRange<float>(-48.0f, 0.0f, 0.5f), -18.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hmfDynRange, 1 }, "HMF Dyn Range",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    // HF Band
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { hfEnable, 1 }, "HF Enable", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { hfBell, 1 }, "HF Bell", false));
    p.push_back(makeChoice(hfPlacement, "HF Placement", kEqPlacementNames, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hfGain, 1 }, "HF Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hfFreq, 1 }, "HF Freq",
        juce::NormalisableRange<float>(1500.0f, 22000.0f, 5.0f, 0.45f), 8000.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hfDynThresh, 1 }, "HF Dyn Thresh",
        juce::NormalisableRange<float>(-48.0f, 0.0f, 0.5f), -18.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { hfDynRange, 1 }, "HF Dyn Range",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

    return { p.begin(), p.end() };
}
} // namespace NStrip::params

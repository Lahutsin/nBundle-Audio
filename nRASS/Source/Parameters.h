#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NRass::params
{
inline constexpr const char* kPower       = "power";
inline constexpr const char* kViewMode    = "viewMode";    // 0=TRANSFER FN, 1=RTA+SPECTRO, 2=LIVE IR/ETC, 3=SPL+LEQ, 4=MIX SPECTRUM
inline constexpr const char* kRouteMode   = "routeMode";   // 0=L=REF/R=MEAS, 1=EXT SC=REF, 2=LINK TX, 3=LINK RX
inline constexpr const char* kLinkBus     = "linkBus";     // 0=BUS A, 1=BUS B, 2=BUS C, 3=BUS D
inline constexpr const char* kRefDelayMs  = "refDelayMs";  // -50.0 .. +200.0 ms
inline constexpr const char* kFineSamples = "fineSamples"; // -50.0 .. +50.0 samples
inline constexpr const char* kInvertMeas  = "invertMeas";  // 180 deg polarity on Meas
inline constexpr const char* kDelayTrack  = "delayTrack";  // continuous background delay tracking
inline constexpr const char* kAutoNorm    = "autoNorm";    // normalize TF broadband gain offset around 1 kHz to 0 dB

inline constexpr const char* kSmoothOct   = "smoothOct";   // 0=1/48, 1=1/24, 2=1/12, 3=1/6, 4=1/3 oct
inline constexpr const char* kAvgMode     = "avgMode";     // 0=COMPLEX (VEC), 1=POLAR (MAG)
inline constexpr const char* kCohWeight   = "cohWeight";   // coherence-weighted averaging
inline constexpr const char* kAvgTimeSec  = "avgTimeSec";  // 0.15 .. 16.0 s
inline constexpr const char* kCohBlankPct = "cohBlankPct"; // 0 .. 90 % coherence blanking threshold
inline constexpr const char* kMagRangeDb  = "magRangeDb";  // 0=+/-18 dB, 1=+/-36 dB
inline constexpr const char* kRtaTilt     = "rtaTilt";     // -3.0 .. +6.0 dB/oct visual slope (4.5 = mastering flat in MIX SPECTRUM, 0.0 = flat pink RTA)

inline constexpr const char* kGenMode     = "genMode";     // 0=OFF, 1=PINK, 2=WHITE, 3=SINE, 4=SWEEP
inline constexpr const char* kGenToRef    = "genToRef";    // feed internal generator to OUT and internal REF
inline constexpr const char* kGenLevelDb  = "genLevelDb";  // -48.0 .. 0.0 dBFS
inline constexpr const char* kGenFreqHz   = "genFreqHz";   // 20.0 .. 20000.0 Hz
inline constexpr const char* kSplWeight   = "splWeight";   // 0=A-WT, 1=C-WT, 2=Z-FLAT
inline constexpr const char* kSplCalDb    = "splCalDb";    // 70.0 .. 140.0 dB SPL @ 0 dBFS

inline constexpr int kViewModeCount = 5;
inline const std::array<const char*, kViewModeCount> kViewModeNames {
    "TRANSFER FN", "RTA + SPECTRO", "LIVE IR / ETC", "SPL + LEQ", "MIX SPECTRUM"
};

inline constexpr int kRouteModeCount = 4;
inline const std::array<const char*, kRouteModeCount> kRouteModeNames {
    "L/R SPLIT", "EXT SC", "LINK TX", "LINK RX"
};

inline constexpr int kLinkBusCount = 4;
inline const std::array<const char*, kLinkBusCount> kLinkBusNames {
    "BUS A", "BUS B", "BUS C", "BUS D"
};

inline constexpr int kSmoothOctCount = 5;
inline const std::array<const char*, kSmoothOctCount> kSmoothOctNames {
    "1/48", "1/24", "1/12", "1/6", "1/3"
};

inline constexpr int kGenModeCount = 5;
inline const std::array<const char*, kGenModeCount> kGenModeNames {
    "OFF", "PINK", "WHITE", "SINE", "SWEEP"
};

inline constexpr int kSplWeightCount = 3;
inline const std::array<const char*, kSplWeightCount> kSplWeightNames {
    "A-WT", "C-WT", "Z-FLAT"
};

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

    addBool(kPower, "Power", true);
    addChoice(kViewMode,  "View Mode",  juce::StringArray { "TRANSFER FN", "RTA + SPECTRO", "LIVE IR / ETC", "SPL + LEQ", "MIX SPECTRUM" }, 4);
    addChoice(kRouteMode, "Routing",    juce::StringArray { "L=REF / R=MEAS", "EXT SC = REF", "LINK TX", "LINK RX" }, 0);
    addChoice(kLinkBus,   "Link Bus",   juce::StringArray { "BUS A", "BUS B", "BUS C", "BUS D" }, 0);

    addFloat(kRefDelayMs,  "Ref Delay",    -50.0f, 200.0f,  0.01f, 1.0f, 0.0f);
    addFloat(kFineSamples, "Fine Samples", -50.0f,  50.0f,  0.05f, 1.0f, 0.0f);
    addBool(kInvertMeas,   "Invert Meas",  false);
    addBool(kDelayTrack,   "Delay Track",  false);
    addBool(kAutoNorm,     "Auto Norm",    false);

    addChoice(kSmoothOct,  "Octave Res",   juce::StringArray { "1/48 Oct", "1/24 Oct", "1/12 Oct", "1/6 Oct", "1/3 Oct" }, 0);
    addChoice(kAvgMode,    "Avg Mode",     juce::StringArray { "COMPLEX (VEC)", "POLAR (MAG)" }, 0);
    addBool(kCohWeight,    "Coh Weight",   true);
    addFloat(kAvgTimeSec,  "Avg Time",      0.15f,  16.0f,  0.05f, 0.45f, 1.50f);
    addFloat(kCohBlankPct, "Coh Blanking",  0.0f,   90.0f,  1.0f,  1.0f, 25.0f);
    addChoice(kMagRangeDb, "Mag Scale",    juce::StringArray { "+/-18 dB", "+/-36 dB" }, 0);
    addFloat(kRtaTilt,     "RTA Tilt",     -3.0f,    6.0f,  0.1f,  1.0f, 4.5f);

    addChoice(kGenMode,    "Generator",    juce::StringArray { "OFF", "PINK", "WHITE", "SINE", "SWEEP" }, 0);
    addBool(kGenToRef,     "Gen To Out+Ref", true);
    addFloat(kGenLevelDb,  "Gen Level",   -48.0f,    0.0f,  0.1f,  1.0f, -18.0f);
    addFloat(kGenFreqHz,   "Gen Freq",     20.0f, 20000.0f, 1.0f,  0.30f, 1000.0f);
    addChoice(kSplWeight,  "SPL Weight",   juce::StringArray { "A-WT", "C-WT", "Z-FLAT" }, 2);
    addFloat(kSplCalDb,    "SPL Cal",      70.0f,  140.0f,  0.5f,  1.0f, 105.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NRass::params

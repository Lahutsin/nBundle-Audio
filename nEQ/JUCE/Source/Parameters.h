#pragma once

#include <array>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NEQ::params
{
// Global parameters
static constexpr auto eqIn = "eqIn";
static constexpr auto msMode = "msMode";
static constexpr auto linkChannels = "linkChannels";
static constexpr auto eqModel = "eqModel";
static constexpr auto phaseMode = "phaseMode";
static constexpr auto oversampling = "oversampling";
static constexpr auto drive = "drive";
static constexpr auto stereoWidth = "stereoWidth";
static constexpr auto inputGain = "inputGain";
static constexpr auto outputGain = "outputGain";
static constexpr auto autoGain = "autoGain";
static constexpr auto delta = "delta";
static constexpr auto softClip = "softClip";
static constexpr auto soloBand = "soloBand";
static constexpr auto extSc = "extSc";
static constexpr auto linPhaseRes = "linPhaseRes";
static constexpr auto spectralDynDepth = "spectralDynDepth";
static constexpr auto spectralDynThresh = "spectralDynThresh";
static constexpr auto spectralDynLowHz = "spectralDynLowHz";
static constexpr auto spectralDynHighHz = "spectralDynHighHz";

// Per-path parameter base IDs (Path 0 = base, Path 1 = base + "B")
static constexpr auto blackModeBase = "blackMode";

static constexpr auto hpfEnableBase = "hpfEnable";
static constexpr auto hpfFreqBase = "hpfFreq";
static constexpr auto hpfSlopeBase = "hpfSlope";

static constexpr auto lpfEnableBase = "lpfEnable";
static constexpr auto lpfFreqBase = "lpfFreq";
static constexpr auto lpfSlopeBase = "lpfSlope";

static constexpr auto hfGainBase = "hfGain";
static constexpr auto hfFreqBase = "hfFreq";
static constexpr auto hfQBase = "hfQ";
static constexpr auto hfBellBase = "hfBell";
static constexpr auto hfEnableBase = "hfEnable";
static constexpr auto hfDynThreshBase = "hfDynThresh";
static constexpr auto hfDynRangeBase = "hfDynRange";
static constexpr auto hfPlaceBase = "hfPlace";

static constexpr auto hmfGainBase = "hmfGain";
static constexpr auto hmfFreqBase = "hmfFreq";
static constexpr auto hmfQBase = "hmfQ";
static constexpr auto hmfEnableBase = "hmfEnable";
static constexpr auto hmfDynThreshBase = "hmfDynThresh";
static constexpr auto hmfDynRangeBase = "hmfDynRange";
static constexpr auto hmfPlaceBase = "hmfPlace";

static constexpr auto lmfGainBase = "lmfGain";
static constexpr auto lmfFreqBase = "lmfFreq";
static constexpr auto lmfQBase = "lmfQ";
static constexpr auto lmfEnableBase = "lmfEnable";
static constexpr auto lmfDynThreshBase = "lmfDynThresh";
static constexpr auto lmfDynRangeBase = "lmfDynRange";
static constexpr auto lmfPlaceBase = "lmfPlace";

static constexpr auto lfGainBase = "lfGain";
static constexpr auto lfFreqBase = "lfFreq";
static constexpr auto lfQBase = "lfQ";
static constexpr auto lfBellBase = "lfBell";
static constexpr auto lfEnableBase = "lfEnable";
static constexpr auto lfDynThreshBase = "lfDynThresh";
static constexpr auto lfDynRangeBase = "lfDynRange";
static constexpr auto lfPlaceBase = "lfPlace";

static constexpr int pathCount = 2;
static constexpr int bandCount = 4; // 0: LF, 1: LMF, 2: HMF, 3: HF
static constexpr int kEqModelCount = 6;
static constexpr int kEqModelDefault = 0;

enum EqModel
{
    modelClean = 0,
    modelBriE,
    modelBriG,
    modelUsa,
    modelClassA,
    modelAir
};

inline constexpr std::array<const char*, kEqModelCount> kEqModelNames {
    "CLEAN", "BRI-E", "BRI-G", "USA", "CL-A", "AIR"
};

inline constexpr std::array<const char*, kEqModelCount> kEqModelDescriptions {
    "MASTERING PRECISION EQ",
    "BRITISH E-SERIES CONSOLE",
    "BRITISH G-SERIES BLACK",
    "AMERICAN PROPORTIONAL-Q",
    "CLASS-A INDUCTOR WARMTH",
    "PASSIVE TUBE AIR BAND"
};

enum PhaseMode
{
    phaseMinimum = 0,
    phaseNatural,
    phaseLinear
};

static constexpr int kPhaseModeCount = 3;
inline constexpr std::array<const char*, kPhaseModeCount> kPhaseModeNames { "MIN", "NAT", "LIN" };

static constexpr int kOversamplingCount = 4;
inline constexpr std::array<const char*, kOversamplingCount> kOversamplingNames { "1x", "2x", "4x", "8x" };

static constexpr int kSlopeCount = 4;
inline constexpr std::array<const char*, kSlopeCount> kSlopeNames { "6 dB", "12 dB", "18 dB", "24 dB" };

static constexpr int kSoloBandCount = 5;
inline constexpr std::array<const char*, kSoloBandCount> kSoloBandNames { "OFF", "LF", "LMF", "HMF", "HF" };

enum LinPhaseRes
{
    linResLow = 0,  // FFT 2048, 1025 taps
    linResMed = 1,  // FFT 4096, 2049 taps
    linResHigh = 2  // FFT 8192, 4097 taps
};

static constexpr int kLinPhaseResCount = 3;
inline constexpr std::array<const char*, kLinPhaseResCount> kLinPhaseResNames { "LOW", "MED", "HIGH" };

enum BandPlacement
{
    placeStereo = 0,
    placeMid = 1,
    placeSide = 2
};

static constexpr int kBandPlacementCount = 3;
inline constexpr std::array<const char*, kBandPlacementCount> kBandPlacementNames { "ST", "M", "S" };

struct PathParameterIds
{
    juce::String blackMode;
    juce::String hpfEnable;
    juce::String hpfFreq;
    juce::String hpfSlope;
    juce::String lpfEnable;
    juce::String lpfFreq;
    juce::String lpfSlope;

    juce::String hfGain;
    juce::String hfFreq;
    juce::String hfQ;
    juce::String hfBell;
    juce::String hfEnable;
    juce::String hfDynThresh;
    juce::String hfDynRange;
    juce::String hfPlace;

    juce::String hmfGain;
    juce::String hmfFreq;
    juce::String hmfQ;
    juce::String hmfEnable;
    juce::String hmfDynThresh;
    juce::String hmfDynRange;
    juce::String hmfPlace;

    juce::String lmfGain;
    juce::String lmfFreq;
    juce::String lmfQ;
    juce::String lmfEnable;
    juce::String lmfDynThresh;
    juce::String lmfDynRange;
    juce::String lmfPlace;

    juce::String lfGain;
    juce::String lfFreq;
    juce::String lfQ;
    juce::String lfBell;
    juce::String lfEnable;
    juce::String lfDynThresh;
    juce::String lfDynRange;
    juce::String lfPlace;
};

inline juce::String parameterIdForPath(int pathIndex, const char* baseId)
{
    return pathIndex == 0 ? juce::String(baseId) : juce::String(baseId) + "B";
}

inline PathParameterIds idsForPath(int pathIndex)
{
    return {
        parameterIdForPath(pathIndex, blackModeBase),
        parameterIdForPath(pathIndex, hpfEnableBase),
        parameterIdForPath(pathIndex, hpfFreqBase),
        parameterIdForPath(pathIndex, hpfSlopeBase),
        parameterIdForPath(pathIndex, lpfEnableBase),
        parameterIdForPath(pathIndex, lpfFreqBase),
        parameterIdForPath(pathIndex, lpfSlopeBase),

        parameterIdForPath(pathIndex, hfGainBase),
        parameterIdForPath(pathIndex, hfFreqBase),
        parameterIdForPath(pathIndex, hfQBase),
        parameterIdForPath(pathIndex, hfBellBase),
        parameterIdForPath(pathIndex, hfEnableBase),
        parameterIdForPath(pathIndex, hfDynThreshBase),
        parameterIdForPath(pathIndex, hfDynRangeBase),
        parameterIdForPath(pathIndex, hfPlaceBase),

        parameterIdForPath(pathIndex, hmfGainBase),
        parameterIdForPath(pathIndex, hmfFreqBase),
        parameterIdForPath(pathIndex, hmfQBase),
        parameterIdForPath(pathIndex, hmfEnableBase),
        parameterIdForPath(pathIndex, hmfDynThreshBase),
        parameterIdForPath(pathIndex, hmfDynRangeBase),
        parameterIdForPath(pathIndex, hmfPlaceBase),

        parameterIdForPath(pathIndex, lmfGainBase),
        parameterIdForPath(pathIndex, lmfFreqBase),
        parameterIdForPath(pathIndex, lmfQBase),
        parameterIdForPath(pathIndex, lmfEnableBase),
        parameterIdForPath(pathIndex, lmfDynThreshBase),
        parameterIdForPath(pathIndex, lmfDynRangeBase),
        parameterIdForPath(pathIndex, lmfPlaceBase),

        parameterIdForPath(pathIndex, lfGainBase),
        parameterIdForPath(pathIndex, lfFreqBase),
        parameterIdForPath(pathIndex, lfQBase),
        parameterIdForPath(pathIndex, lfBellBase),
        parameterIdForPath(pathIndex, lfEnableBase),
        parameterIdForPath(pathIndex, lfDynThreshBase),
        parameterIdForPath(pathIndex, lfDynRangeBase),
        parameterIdForPath(pathIndex, lfPlaceBase)
    };
}

inline juce::NormalisableRange<float> makeLogRange(float minVal, float maxVal, float step = 0.0f)
{
    const float logMin = std::log(minVal);
    const float logMax = std::log(maxVal);
    return {
        minVal,
        maxVal,
        [logMin, logMax, step](float, float, float proportion)
        {
            const float v = std::exp(logMin + juce::jlimit(0.0f, 1.0f, proportion) * (logMax - logMin));
            return step > 0.0f ? std::round(v / step) * step : v;
        },
        [logMin, logMax](float, float, float value)
        {
            const float clamped = juce::jlimit(std::exp(logMin), std::exp(logMax), value);
            return juce::jlimit(0.0f, 1.0f, (std::log(clamped) - logMin) / (logMax - logMin));
        }
    };
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;

    std::vector<std::unique_ptr<RangedAudioParameter>> parameters;

    const auto gainRange = NormalisableRange<float>{ -15.0f, 15.0f, 0.05f };
    const auto ioGainRange = NormalisableRange<float>{ -18.0f, 18.0f, 0.05f };
    const auto dynThreshRange = NormalisableRange<float>{ -48.0f, 0.0f, 0.1f };
    const auto dynRangeRange = NormalisableRange<float>{ -12.0f, 12.0f, 0.1f };

    const auto hpfFreqRange = makeLogRange(10.0f, 350.0f);
    const auto lpfFreqRange = makeLogRange(4000.0f, 30000.0f);
    const auto lfFreqRange = makeLogRange(20.0f, 500.0f);
    const auto lmfFreqRange = makeLogRange(150.0f, 2500.0f);
    const auto hmfFreqRange = makeLogRange(500.0f, 8000.0f);
    const auto hfFreqRange = makeLogRange(1500.0f, 22000.0f);
    const auto qRange = makeLogRange(0.2f, 10.0f);
    const auto shelfQRange = makeLogRange(0.4f, 4.0f);

    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ eqIn, 1 }, "Power", true));
    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ msMode, 1 }, "M/S Mode", false));
    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ linkChannels, 1 }, "Link Channels", true));
    parameters.emplace_back(std::make_unique<AudioParameterChoice>(
        ParameterID{ eqModel, 1 }, "EQ Topology",
        StringArray{ "CLEAN", "BRI-E", "BRI-G", "USA", "CL-A", "AIR" }, kEqModelDefault));
    parameters.emplace_back(std::make_unique<AudioParameterChoice>(
        ParameterID{ phaseMode, 1 }, "Phase Mode",
        StringArray{ "MIN", "NAT", "LIN" }, 0));
    parameters.emplace_back(std::make_unique<AudioParameterChoice>(
        ParameterID{ oversampling, 1 }, "Oversampling",
        StringArray{ "1x", "2x", "4x", "8x" }, 1));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ drive, 1 }, "Drive", NormalisableRange<float>{ 0.0f, 100.0f, 0.5f }, 0.0f,
        AudioParameterFloatAttributes{}.withLabel("%")));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ stereoWidth, 1 }, "Stereo Width", NormalisableRange<float>{ 0.0f, 200.0f, 0.5f }, 100.0f,
        AudioParameterFloatAttributes{}.withLabel("%")));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ inputGain, 1 }, "Input Gain", ioGainRange, 0.0f,
        AudioParameterFloatAttributes{}.withLabel("dB")));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ outputGain, 1 }, "Output Gain", ioGainRange, 0.0f,
        AudioParameterFloatAttributes{}.withLabel("dB")));
    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ autoGain, 1 }, "Auto Gain", false));
    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ delta, 1 }, "Delta Listen", false));
    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ softClip, 1 }, "Soft Clip", false));
    parameters.emplace_back(std::make_unique<AudioParameterChoice>(
        ParameterID{ soloBand, 1 }, "Solo Band",
        StringArray{ "OFF", "LF", "LMF", "HMF", "HF" }, 0));
    parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ extSc, 1 }, "External Sidechain", false));
    parameters.emplace_back(std::make_unique<AudioParameterChoice>(
        ParameterID{ linPhaseRes, 1 }, "Linear Phase Resolution",
        StringArray{ "LOW", "MED", "HIGH" }, linResMed));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ spectralDynDepth, 1 }, "Spectral Dyn Depth",
        NormalisableRange<float>{ 0.0f, 18.0f, 0.1f }, 0.0f,
        AudioParameterFloatAttributes{}.withLabel("dB")));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ spectralDynThresh, 1 }, "Spectral Dyn Thresh",
        NormalisableRange<float>{ -36.0f, 0.0f, 0.1f }, -18.0f,
        AudioParameterFloatAttributes{}.withLabel("dB")));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ spectralDynLowHz, 1 }, "Spectral Dyn Low Hz",
        makeLogRange(60.0f, 8000.0f), 250.0f,
        AudioParameterFloatAttributes{}.withLabel("Hz")));
    parameters.emplace_back(std::make_unique<AudioParameterFloat>(
        ParameterID{ spectralDynHighHz, 1 }, "Spectral Dyn High Hz",
        makeLogRange(400.0f, 18000.0f), 8000.0f,
        AudioParameterFloatAttributes{}.withLabel("Hz")));

    const StringArray slopeChoices{ "6 dB", "12 dB", "18 dB", "24 dB" };
    const StringArray placeChoices{ "ST", "M", "S" };

    for (int pathIndex = 0; pathIndex < pathCount; ++pathIndex)
    {
        const auto ids = idsForPath(pathIndex);
        const auto pathName = pathIndex == 0 ? juce::String("Path A") : juce::String("Path B");

        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.blackMode, 1 }, pathName + " BLK", false));

        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.hpfEnable, 1 }, pathName + " HPF Enable", false));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hpfFreq, 1 }, pathName + " HPF Frequency", hpfFreqRange, 25.0f, AudioParameterFloatAttributes{}.withLabel("Hz")));
        parameters.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ ids.hpfSlope, 1 }, pathName + " HPF Slope", slopeChoices, 1));

        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.lpfEnable, 1 }, pathName + " LPF Enable", false));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lpfFreq, 1 }, pathName + " LPF Frequency", lpfFreqRange, 22000.0f, AudioParameterFloatAttributes{}.withLabel("Hz")));
        parameters.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ ids.lpfSlope, 1 }, pathName + " LPF Slope", slopeChoices, 1));

        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lfGain, 1 }, pathName + " LF Gain", gainRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lfFreq, 1 }, pathName + " LF Frequency", lfFreqRange, 80.0f, AudioParameterFloatAttributes{}.withLabel("Hz")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lfQ, 1 }, pathName + " LF Q", shelfQRange, 0.85f));
        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.lfBell, 1 }, pathName + " LF Bell", false));
        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.lfEnable, 1 }, pathName + " LF Enable", true));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lfDynThresh, 1 }, pathName + " LF Dyn Thresh", dynThreshRange, -18.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lfDynRange, 1 }, pathName + " LF Dyn Range", dynRangeRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ ids.lfPlace, 1 }, pathName + " LF Placement", placeChoices, placeStereo));

        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lmfGain, 1 }, pathName + " LMF Gain", gainRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lmfFreq, 1 }, pathName + " LMF Frequency", lmfFreqRange, 450.0f, AudioParameterFloatAttributes{}.withLabel("Hz")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lmfQ, 1 }, pathName + " LMF Q", qRange, 1.0f));
        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.lmfEnable, 1 }, pathName + " LMF Enable", true));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lmfDynThresh, 1 }, pathName + " LMF Dyn Thresh", dynThreshRange, -18.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.lmfDynRange, 1 }, pathName + " LMF Dyn Range", dynRangeRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ ids.lmfPlace, 1 }, pathName + " LMF Placement", placeChoices, placeStereo));

        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hmfGain, 1 }, pathName + " HMF Gain", gainRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hmfFreq, 1 }, pathName + " HMF Frequency", hmfFreqRange, 2400.0f, AudioParameterFloatAttributes{}.withLabel("Hz")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hmfQ, 1 }, pathName + " HMF Q", qRange, 1.0f));
        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.hmfEnable, 1 }, pathName + " HMF Enable", true));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hmfDynThresh, 1 }, pathName + " HMF Dyn Thresh", dynThreshRange, -18.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hmfDynRange, 1 }, pathName + " HMF Dyn Range", dynRangeRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ ids.hmfPlace, 1 }, pathName + " HMF Placement", placeChoices, placeStereo));

        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hfGain, 1 }, pathName + " HF Gain", gainRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hfFreq, 1 }, pathName + " HF Frequency", hfFreqRange, 8000.0f, AudioParameterFloatAttributes{}.withLabel("Hz")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hfQ, 1 }, pathName + " HF Q", shelfQRange, 0.90f));
        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.hfBell, 1 }, pathName + " HF Bell", false));
        parameters.emplace_back(std::make_unique<AudioParameterBool>(ParameterID{ ids.hfEnable, 1 }, pathName + " HF Enable", true));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hfDynThresh, 1 }, pathName + " HF Dyn Thresh", dynThreshRange, -18.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ ids.hfDynRange, 1 }, pathName + " HF Dyn Range", dynRangeRange, 0.0f, AudioParameterFloatAttributes{}.withLabel("dB")));
        parameters.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ ids.hfPlace, 1 }, pathName + " HF Placement", placeChoices, placeStereo));
    }

    return { parameters.begin(), parameters.end() };
}
} // namespace NEQ::params

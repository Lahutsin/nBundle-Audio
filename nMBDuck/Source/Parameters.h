#pragma once

#include <array>
#include <cmath>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NMBDuck::params
{
inline constexpr int kNumBands = 3;
inline constexpr int kNumBanks = 8;

// Global & Master
inline constexpr const char* kPower          = "power";
inline constexpr const char* kTriggerMode    = "triggerMode";
inline constexpr const char* kGlobalRate     = "globalRate";
inline constexpr const char* kFadeMs         = "fadeMs";
inline constexpr const char* kMix            = "mix";
inline constexpr const char* kOutputDb       = "outputDb";
inline constexpr const char* kDelta          = "delta";
inline constexpr const char* kBassMono       = "bassMono";
inline constexpr const char* kBassMonoFreq   = "bassMonoFreq";
inline constexpr const char* kXoverLowHz     = "xoverLowHz";
inline constexpr const char* kXoverHighHz    = "xoverHighHz";
inline constexpr const char* kCurveBank      = "curveBank";
inline constexpr const char* kMidiBankSwitch = "midiBankSwitch";

// Sidechain / Audio Trigger / Dynamic Env Follow
inline constexpr const char* kScThreshold    = "scThreshold";
inline constexpr const char* kScHoldMs       = "scHoldMs";
inline constexpr const char* kScLookaheadMs  = "scLookaheadMs";
inline constexpr const char* kScGainDb       = "scGainDb";
inline constexpr const char* kScFilter       = "scFilter";
inline constexpr const char* kScFreqHz       = "scFreqHz";
inline constexpr const char* kScQ            = "scQ";
inline constexpr const char* kScListen       = "scListen";
inline constexpr const char* kEnvReleaseMs   = "envReleaseMs";

// Per-Band IDs (0 = LOW, 1 = MID, 2 = HIGH)
inline constexpr std::array<const char*, kNumBands> kBandNames       { "LOW", "MID", "HIGH" };
inline constexpr std::array<const char*, kNumBands> kBandDepth       { "b0_depth",    "b1_depth",    "b2_depth" };
inline constexpr std::array<const char*, kNumBands> kBandRateLink    { "b0_rateLink", "b1_rateLink", "b2_rateLink" };
inline constexpr std::array<const char*, kNumBands> kBandRate        { "b0_rate",     "b1_rate",     "b2_rate" };
inline constexpr std::array<const char*, kNumBands> kBandOffset      { "b0_offset",   "b1_offset",   "b2_offset" };
inline constexpr std::array<const char*, kNumBands> kBandSmooth      { "b0_smooth",   "b1_smooth",   "b2_smooth" };
inline constexpr std::array<const char*, kNumBands> kBandGainDb      { "b0_gainDb",   "b1_gainDb",   "b2_gainDb" };
inline constexpr std::array<const char*, kNumBands> kBandChMode      { "b0_chMode",   "b1_chMode",   "b2_chMode" };
inline constexpr std::array<const char*, kNumBands> kBandBypass      { "b0_bypass",   "b1_bypass",   "b2_bypass" };
inline constexpr std::array<const char*, kNumBands> kBandSolo        { "b0_solo",     "b1_solo",     "b2_solo" };

enum class TriggerMode { sync = 0, midi = 1, audio = 2, envFollow = 3 };
enum class ScFilterType { off = 0, lowPass = 1, bandPass = 2, highPass = 3 };
enum class ChannelMode { stereo = 0, mid = 1, side = 2 };

inline constexpr int kTriggerModeCount = 4;
inline constexpr std::array<const char*, kTriggerModeCount> kTriggerModeNames {
    "SYNC", "MIDI", "AUDIO", "ENV"
};

inline constexpr int kScFilterCount = 4;
inline constexpr std::array<const char*, kScFilterCount> kScFilterNames {
    "OFF", "LPF", "BPF", "HPF"
};

inline constexpr int kChannelModeCount = 3;
inline constexpr std::array<const char*, kChannelModeCount> kChannelModeNames {
    "ST", "MID", "SIDE"
};

struct RateInfo
{
    const char* name;
    double quarterNotes;
};

inline constexpr std::array<RateInfo, 17> kRates {{
    { "4/1", 16.0 }, { "2/1", 8.0 }, { "1/1", 4.0 }, { "1/2D", 3.0 }, { "1/2", 2.0 }, { "1/2T", 4.0 / 3.0 },
    { "1/4D", 1.5 }, { "1/4", 1.0 }, { "1/4T", 2.0 / 3.0 }, { "1/8D", 0.75 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 },
    { "1/16D", 0.375 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 }, { "1/32", 0.125 }, { "1/32T", 1.0 / 12.0 }
}};

inline constexpr int kDefaultRateIndex = 7; // 1/4

inline double rateQuarterNotes(int index) noexcept
{
    const int idx = std::clamp(index, 0, static_cast<int>(kRates.size()) - 1);
    return kRates[static_cast<size_t>(idx)].quarterNotes;
}

inline juce::StringArray rateNames()
{
    juce::StringArray names;
    for (const auto& r : kRates)
        names.add(r.name);
    return names;
}

inline juce::NormalisableRange<float> logFreqRange(float minHz, float maxHz)
{
    return { minHz, maxHz,
             [](float start, float end, float p) { return start * std::pow(end / start, p); },
             [](float start, float end, float v) { return std::log(std::max(start, v) / start) / std::log(end / start); },
             [](float, float, float v) { return std::round(v); } };
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    p.reserve(56);

    auto pctFmt = [](float v, int)
    {
        if (std::abs(v) < 0.05f) v = 0.0f;
        return String(static_cast<int>(std::round(v))) + "%";
    };
    auto msFmt  = [](float v, int)
    {
        if (std::abs(v) < 0.05f) v = 0.0f;
        return String(v, v < 10.0f ? 1 : 0) + " ms";
    };
    auto dbFmt  = [](float v, int)
    {
        if (std::abs(v) < 0.05f) return String("0.0 dB");
        return (v > 0.05f ? "+" : "") + String(v, 1) + " dB";
    };
    auto hzFmt  = [](float v, int) { return v >= 1000.0f ? (String(v * 0.001f, 2) + " kHz") : (String(static_cast<int>(std::round(v))) + " Hz"); };

    p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kPower, 1), "Power", true));
    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID(kTriggerMode, 1), "Trigger Mode",
        StringArray { "Sync", "MIDI", "Audio", "Env Follow" }, 0));
    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID(kGlobalRate, 1), "Global Rate",
        rateNames(), kDefaultRateIndex));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kFadeMs, 1), "Cycle Fade",
        NormalisableRange<float>(0.0f, 50.0f, 0.1f, 0.55f), 8.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kMix, 1), "Mix",
        NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kOutputDb, 1), "Output Gain",
        NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(dbFmt)));
    p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kDelta, 1), "Delta", false));
    p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kBassMono, 1), "Bass Mono", false));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kBassMonoFreq, 1), "Bass Mono Freq",
        logFreqRange(20.0f, 500.0f), 120.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(hzFmt)));

    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kXoverLowHz, 1), "Low Crossover",
        logFreqRange(40.0f, 1000.0f), 180.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(hzFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kXoverHighHz, 1), "High Crossover",
        logFreqRange(600.0f, 12000.0f), 2500.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(hzFmt)));

    p.push_back(std::make_unique<AudioParameterInt>(ParameterID(kCurveBank, 1), "Curve Bank", 0, kNumBanks - 1, 0));
    p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kMidiBankSwitch, 1), "MIDI Bank Switch", false));

    // Sidechain / Audio Trigger / Env Follow
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kScThreshold, 1), "SC Threshold",
        NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -18.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(dbFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kScHoldMs, 1), "SC Hold",
        NormalisableRange<float>(5.0f, 500.0f, 1.0f, 0.5f), 60.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kScLookaheadMs, 1), "SC Lookahead",
        NormalisableRange<float>(0.0f, 15.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kScGainDb, 1), "SC Gain",
        NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(dbFmt)));
    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID(kScFilter, 1), "SC Filter",
        StringArray { "Off", "Low Pass", "Band Pass", "High Pass" }, 0));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kScFreqHz, 1), "SC Freq",
        logFreqRange(20.0f, 20000.0f), 150.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(hzFmt)));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kScQ, 1), "SC Q",
        NormalisableRange<float>(0.3f, 10.0f, 0.01f, 0.5f), 0.71f));
    p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kScListen, 1), "SC Listen", false));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kEnvReleaseMs, 1), "Env Release",
        NormalisableRange<float>(10.0f, 500.0f, 1.0f, 0.5f), 85.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));

    // 3 Bands: LOW (default 100%), MID (default 65%), HIGH (default 0%)
    constexpr std::array<float, kNumBands> kDefaultDepths { 100.0f, 65.0f, 0.0f };
    const StringArray rates = rateNames();

    for (int b = 0; b < kNumBands; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        const String prefix = String(kBandNames[bs]) + " ";

        p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kBandDepth[bs], 1), prefix + "Depth",
            NormalisableRange<float>(0.0f, 100.0f, 0.1f), kDefaultDepths[bs],
            AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

        p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kBandRateLink[bs], 1), prefix + "Rate Link", true));

        p.push_back(std::make_unique<AudioParameterChoice>(ParameterID(kBandRate[bs], 1), prefix + "Rate",
            rates, kDefaultRateIndex));

        p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kBandOffset[bs], 1), prefix + "Offset",
            NormalisableRange<float>(-50.0f, 50.0f, 0.1f), 0.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));

        p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kBandSmooth[bs], 1), prefix + "Smooth",
            NormalisableRange<float>(0.0f, 20.0f, 0.05f, 0.5f), 1.5f,
            AudioParameterFloatAttributes().withStringFromValueFunction(msFmt)));

        p.push_back(std::make_unique<AudioParameterFloat>(ParameterID(kBandGainDb[bs], 1), prefix + "Gain",
            NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction(dbFmt)));

        p.push_back(std::make_unique<AudioParameterChoice>(ParameterID(kBandChMode[bs], 1), prefix + "Channel",
            StringArray { "Stereo", "Mid", "Side" }, 0));

        p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kBandBypass[bs], 1), prefix + "Bypass", false));
        p.push_back(std::make_unique<AudioParameterBool>(ParameterID(kBandSolo[bs], 1), prefix + "Solo", false));
    }

    return { p.begin(), p.end() };
}
} // namespace NMBDuck::params

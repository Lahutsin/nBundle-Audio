#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "DuckCurve.h"

namespace NMBDuck
{
inline constexpr int kNumBands = params::kNumBands;
inline constexpr int kNumBanks = params::kNumBanks;
inline constexpr int kScopePoints = 256;

struct TransportInfo
{
    bool isPlaying { false };
    bool hasPpq { false };
    double ppqPosition { 0.0 };
    double bpm { 120.0 };
};

struct MeterSnapshot
{
    float inPeakDbL { -60.0f };
    float inPeakDbR { -60.0f };
    float outPeakDbL { -60.0f };
    float outPeakDbR { -60.0f };
    float scPeakDb { -60.0f };
    int activeBank { 0 };
    int latencySamples { 0 };
    std::array<float, kNumBands> bandPhase {};
    std::array<float, kNumBands> bandGain {};
    std::array<float, kNumBands> bandGrDb {};
    std::array<float, kScopePoints> wavePre {};
    std::array<float, kScopePoints> wavePost {};
    std::array<float, kScopePoints> waveSc {};
};

class DspProcessor
{
public:
    static constexpr double kFallbackBpm = 120.0;
    static constexpr double kMaxLookaheadMs = 15.0;
    static constexpr int kMidiBankBaseNote = 36; // C1..G1

    DspProcessor();

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& main,
                 const juce::AudioBuffer<float>* sidechain,
                 const juce::MidiBuffer& midi,
                 const TransportInfo& transport,
                 int numInputChannels) noexcept;

    // Wait-free curve LUT publishing (safe to call from UI / message thread)
    void publishBankBandLut(int bankIndex, int bandIndex, const DuckCurve::Lut& lut) noexcept;
    void publishBandLut(int bandIndex, const DuckCurve::Lut& lut) noexcept;

    int getLatencySamples() const noexcept { return reportedLatencySamples.load(std::memory_order_relaxed); }
    int getActiveBank() const noexcept { return activeBankAtomic.load(std::memory_order_relaxed); }
    MeterSnapshot getMeterSnapshot() const noexcept;

private:
    struct BankLutSnapshot
    {
        std::array<std::array<DuckCurve::Lut, kNumBands>, kNumBanks> luts {};
    };

    void updateFilters(float xoverLowHz, float xoverHighHz,
                       int scFilterType, float scFreqHz, float scQ,
                       float bassMonoFreqHz) noexcept;

    double sr { 48000.0 };
    bool paramsBound { false };

    // Cached atomic parameters (zero string lookup on audio thread)
    nbundle::dsp::CachedParam pPower, pTriggerMode, pGlobalRate, pFadeMs, pMix, pOutputDb;
    nbundle::dsp::CachedParam pDelta, pBassMono, pBassMonoFreq, pXoverLowHz, pXoverHighHz;
    nbundle::dsp::CachedParam pCurveBank, pMidiBankSwitch;
    nbundle::dsp::CachedParam pScThreshold, pScHoldMs, pScLookaheadMs, pScGainDb;
    nbundle::dsp::CachedParam pScFilter, pScFreqHz, pScQ, pScListen, pEnvReleaseMs;

    std::array<nbundle::dsp::CachedParam, kNumBands> pBandDepth;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandRateLink;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandRate;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandOffset;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandSmooth;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandGainDb;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandChMode;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandBypass;
    std::array<nbundle::dsp::CachedParam, kNumBands> pBandSolo;

    // Wait-free double-buffered curve LUTs (3 bands x 8 banks)
    std::array<BankLutSnapshot, 2> lutSlots {};
    std::atomic<int> activeLutSlot { 0 };
    mutable juce::SpinLock lutWriteLock;

    // 3-Band TPT SVF LR4 Crossovers (main L/R + sidechain L/R for ENV FOLLOW)
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> mainXover {};
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> scXover {};
    float lastXoverLow { -1.0f };
    float lastXoverHigh { -1.0f };

    // Bass Mono LR4 side HPF + matched Mid allpass
    nbundle::dsp::TptSvf64 bassMonoHp1, bassMonoHp2, bassMonoAp;
    float lastBassMonoHz { -1.0f };

    // Sidechain trigger filter
    nbundle::dsp::TptSvf64 scFilterSvf;
    int lastScFilterType { -1 };
    float lastScFreq { -1.0f };
    float lastScQ { -1.0f };

    // Lookahead delay buffer (supports up to 15 ms PDC at up to 192 kHz)
    std::array<std::vector<float>, 2> lookaheadBuf;
    int lookaheadBufSize { 1 };
    int maxLookaheadSamples { 0 };
    int lookaheadWriteIdx { 0 };
    std::atomic<int> reportedLatencySamples { 0 };

    // Timing & per-band envelope state
    double freeQn { 0.0 };
    std::array<double, kNumBands> bandOneShotPos { 2.0, 2.0, 2.0 };
    std::array<float, kNumBands> lastBandPhase {};
    std::array<float, kNumBands> smoothedBandGain { 1.0f, 1.0f, 1.0f };
    std::array<float, kNumBands> lastCurveVal { 1.0f, 1.0f, 1.0f };
    std::array<float, kNumBands> transitionFrom { 1.0f, 1.0f, 1.0f };
    std::array<double, kNumBands> samplesSinceCycleStart { 1.0e9, 1.0e9, 1.0e9 };
    std::array<double, kNumBands> scBandEnv {};
    std::array<double, kNumBands> bandMakeupSmooth { 1.0, 1.0, 1.0 };
    std::array<double, kNumBands> bandSoloWeight { 1.0, 1.0, 1.0 };

    // Trigger detector state (AUDIO mode)
    double triggerEnv { 0.0 };
    double triggerEnvRel { 0.001 };
    bool triggerArmed { true };
    int samplesSinceTrigger { 1 << 29 };

    // MIDI Bank switcher
    int activeBank { 0 };
    int lastParamBank { 0 };
    std::atomic<int> activeBankAtomic { 0 };

    // Smooth master ramps
    double powerSmooth { 1.0 };
    double mixSmooth { 1.0 };
    double outGainSmooth { 1.0 };
    double deltaSmooth { 0.0 };
    double scListenSmooth { 0.0 };
    double bassMonoSmooth { 0.0 };
    double paramAlpha { 0.002 };

    // Waveform scope ring (downsampled for OLED display)
    std::array<float, kScopePoints> scopePre {};
    std::array<float, kScopePoints> scopePost {};
    std::array<float, kScopePoints> scopeSc {};
    int scopeWritePos { 0 };
    int scopeDecimCounter { 0 };
    int scopeDecimStep { 64 };
    float scopePeakPre { 0.0f }, scopePeakPost { 0.0f }, scopePeakSc { 0.0f };

    mutable juce::SpinLock telemetryLock;
    MeterSnapshot telemetry {};
};
} // namespace NMBDuck

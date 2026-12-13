#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NTraShaper
{
struct ScopeFrame
{
    float inPeak  { 0.0f };
    float outPeak { 0.0f };
    float attDb   { 0.0f };
    float susDb   { 0.0f };
    float totalDb { 0.0f };
};

struct MeterSnapshot
{
    float inDbL  { -60.0f };
    float inDbR  { -60.0f };
    float outDbL { -60.0f };
    float outDbR { -60.0f };
    float gainModDb { 0.0f };
    float autoGainDb { 0.0f };
    std::array<float, params::kNumBands> bandGainDb { 0.0f, 0.0f, 0.0f };
    bool clipActive { false };
    bool isMultiband { true };
    bool lookaheadActive { true };
    int latencySamples { 0 };
    float lowXoverHz { 180.0f };
    float highXoverHz { 3200.0f };
};

class Processor
{
public:
    static constexpr int kScopeSize = 256;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state);

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }
    int computeLatencySamples(bool lookaheadOn) const noexcept { return lookaheadOn ? lookaheadSamples : 0; }

    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyScopeHistory(ScopeFrame* dest, int count) const noexcept;

private:
    struct BandDetector
    {
        double envFast { 0.0 };
        double envMed  { 0.0 };
        double envSlow { 0.0 };
        double smoothAttDb { 0.0 };
        double smoothSusDb { 0.0 };
        double lastTotalDb { 0.0 };

        void reset() noexcept
        {
            envFast = envMed = envSlow = 0.0;
            smoothAttDb = smoothSusDb = lastTotalDb = 0.0;
        }
    };

    struct EnvCoeffs
    {
        double fastAtt { 0.0 }, fastRel { 0.0 };
        double medAtt  { 0.0 }, medRel  { 0.0 };
        double slowAtt { 0.0 }, slowRel { 0.0 };
    };

    EnvCoeffs computeEnvCoeffs(double speed01, int bandIndex, bool multiband) const noexcept;
    double processBandDetector(BandDetector& det, const EnvCoeffs& c,
                               double absL, double absR,
                               double attackPct, double sustainPct,
                               double& outAttDb, double& outSusDb) noexcept;

    double sr { 48000.0 };
    double smoothGainAttCoeff { 0.0 };
    double smoothGainRelCoeff { 0.0 };
    double kwRmsCoeff { 0.0 };
    double autoGainSmoothCoeff { 0.0 };

    // Crossover & detectors
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> xover;
    std::array<BandDetector, params::kNumBands> bandDet;
    BandDetector fullbandDet;

    // 1.5 ms Lookahead delay ring (dry L/R + 3 bands L/R)
    static constexpr int kDelayChannels = 8;
    std::vector<double> delayRing;
    int delayCap { 0 };
    int delayMask { 0 };
    int delayWritePos { 0 };
    int lookaheadSamples { 72 };
    std::atomic<int> currentLatencySamples { 72 };
    std::atomic<bool> meterLookaheadActive { true };

    // Output stage DSP
    std::array<nbundle::dsp::AdaaTanh, 2> softClipper;
    std::array<nbundle::dsp::DcBlocker, 2> dcBlocker;
    std::array<nbundle::dsp::KWeightFilter, 2> kwIn;
    std::array<nbundle::dsp::KWeightFilter, 2> kwOut;

    double kwInMs { 1.0e-7 };
    double kwOutMs { 1.0e-7 };
    double currentAutoGainLin { 1.0 };

    // Smoothed parameters
    juce::SmoothedValue<double> powerSmooth;
    juce::SmoothedValue<double> modeBlendSmooth; // 0 = Single, 1 = 3-Band
    juce::SmoothedValue<double> lowXoverSmooth;
    juce::SmoothedValue<double> highXoverSmooth;
    juce::SmoothedValue<double> speedSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> attackSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> sustainSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> bandGainSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> bandActiveSmooth;
    juce::SmoothedValue<double> mixSmooth;
    juce::SmoothedValue<double> outputSmooth;
    juce::SmoothedValue<double> deltaSmooth;
    juce::SmoothedValue<double> softClipSmooth;
    juce::SmoothedValue<double> autoGainSmooth;

    double lastLowXoverHz { -1.0 };
    double lastHighXoverHz { -1.0 };
    bool firstBlock { true };

    // Lock-free scrolling scope ring buffer
    std::array<ScopeFrame, kScopeSize> scopeRing {};
    std::atomic<uint32_t> scopeWritePos { 0 };
    int scopeHopSamples { 160 };
    int scopeSampleCounter { 0 };
    float accumInPeak { 0.0f };
    float accumOutPeak { 0.0f };
    float accumAttDb { 0.0f };
    float accumSusDb { 0.0f };
    float accumTotalDb { 0.0f };

    // Atomic meters
    std::atomic<float> meterInDbL  { -60.0f };
    std::atomic<float> meterInDbR  { -60.0f };
    std::atomic<float> meterOutDbL { -60.0f };
    std::atomic<float> meterOutDbR { -60.0f };
    std::atomic<float> meterGainModDb { 0.0f };
    std::atomic<float> meterAutoGainDb { 0.0f };
    std::array<std::atomic<float>, params::kNumBands> meterBandGainDb {};
    std::atomic<bool> meterClipActive { false };
    std::atomic<bool> meterIsMultiband { true };
    std::atomic<float> meterLowXoverHz { 180.0f };
    std::atomic<float> meterHighXoverHz { 3200.0f };
};
} // namespace NTraShaper

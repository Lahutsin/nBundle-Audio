#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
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
    int channelMode { 0 };
    bool extScActive { false };
    float scHpfHz { 20.0f };
    float scLpfHz { 20000.0f };
    float clipCeilingDb { -0.3f };
};

class Processor
{
public:
    static constexpr int kScopeSize = 256;

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr);

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }
    int computeLatencySamples(bool lookaheadOn, bool softClipOn = false) const noexcept
    {
        return (lookaheadOn ? lookaheadSamples : 0) + (softClipOn ? clipOsLatencySamples : 0);
    }

    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyScopeHistory(ScopeFrame* dest, int count) const noexcept;

private:
    // 1st-order TPT spectral tilt filter (pivot ~1.2 kHz), bit-exact unity passthrough at 0 dB
    struct TiltFilter1P
    {
        double g { 0.0 };
        double s { 0.0 };

        void prepare(double sampleRate, double pivotHz = 1200.0) noexcept
        {
            const double fs = std::max(8000.0, sampleRate);
            const double fc = std::clamp(pivotHz, 100.0, fs * 0.45);
            const double wd = std::tan(nbundle::dsp::kPi * fc / fs);
            g = wd / (1.0 + wd);
            s = 0.0;
        }

        void reset() noexcept { s = 0.0; }

        inline double process(double x, double tiltDb) noexcept
        {
            const double v = (x - s) * g;
            const double lp = v + s;
            s = lp + v;
            if (std::abs(tiltDb) < 1.0e-5)
                return x;
            const double hp = x - lp;
            const double halfGain = nbundle::dsp::dbToLin(0.5 * tiltDb);
            const double invHalfGain = 1.0 / halfGain;
            return lp * invHalfGain + hp * halfGain;
        }
    };

    struct BandDetector
    {
        double envFast { 0.0 };
        double envMed  { 0.0 };
        double envSlow { 0.0 };
        double smoothAttDb  { 0.0 };
        double smoothSusDb  { 0.0 };
        double smoothAttEnv { 0.0 };
        double smoothSusEnv { 0.0 };
        double lastTotalDb  { 0.0 };

        void reset() noexcept
        {
            envFast = envMed = envSlow = 0.0;
            smoothAttDb = smoothSusDb = smoothAttEnv = smoothSusEnv = lastTotalDb = 0.0;
        }
    };

    struct EnvCoeffs
    {
        double fastAtt { 0.0 }, fastRel { 0.0 };
        double medAtt  { 0.0 }, medRel  { 0.0 };
        double slowAtt { 0.0 }, slowRel { 0.0 };
        double susGainRel { 0.0 };
    };

    EnvCoeffs computeEnvCoeffs(double attSpeed01, double susSpeed01, int bandIndex, bool multiband, double shapeScale = 1.0) const noexcept;
    double processBandDetector(BandDetector& det, const EnvCoeffs& c,
                               double level,
                               double attackPct, double sustainPct,
                               double& outAttDb, double& outSusDb,
                               double& outAttEnv, double& outSusEnv) noexcept;

    struct ParamCache
    {
        nbundle::dsp::CachedParam power, mode, channelMode, lowXover, highXover;
        nbundle::dsp::CachedParam speed, sustainSpeed, extSc, scHpf, scLpf;
        nbundle::dsp::CachedParam lookahead, softClip, clipCeiling, autoGain, delta;
        nbundle::dsp::CachedParam mix, output, attTilt, susTilt;
        std::array<nbundle::dsp::CachedParam, params::kNumBands> attack, sustain, gain, solo, mute, shape;
    };

    ParamCache pCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

    double sr { 48000.0 };
    double smoothGainAttCoeff { 0.0 };
    double smoothGainRelCoeff { 0.0 };
    double kwRmsCoeff { 0.0 };
    double autoGainSmoothCoeff { 0.0 };

    // Crossover, focus filters (24 dB/oct cascaded TPT SVF) & detectors (2 channels for Stereo / M-S / Dual-Mono)
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> xover;
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> detXover;
    std::array<nbundle::dsp::TptSvf64, 2> scHpfFilterA;
    std::array<nbundle::dsp::TptSvf64, 2> scHpfFilterB;
    std::array<nbundle::dsp::TptSvf64, 2> scLpfFilterA;
    std::array<nbundle::dsp::TptSvf64, 2> scLpfFilterB;
    std::array<std::array<BandDetector, params::kNumBands>, 2> bandDet;
    std::array<BandDetector, 2> fullbandDet;
    EnvCoeffs fbCoeffs {};
    std::array<EnvCoeffs, params::kNumBands> mbCoeffs {};

    // 1.5 ms Lookahead delay ring (dry L/R + 3 bands L/R)
    static constexpr int kDelayChannels = 8;
    std::vector<double> delayRing;
    int delayCap { 0 };
    int delayMask { 0 };
    int delayWritePos { 0 };
    int lookaheadSamples { 72 };
    std::atomic<int> currentLatencySamples { 72 };
    std::atomic<bool> meterLookaheadActive { true };

    // Output stage DSP (Dynamic Tilt + 2x Oversampled ADAA1 Soft Clipper)
    static constexpr int kOsChunkSize = 512;
    std::array<TiltFilter1P, 2> tiltFilter;
    juce::dsp::Oversampling<double> clipOversampler {
        2, 1, juce::dsp::Oversampling<double>::filterHalfBandPolyphaseIIR, true
    };
    juce::AudioBuffer<double> clipOsBuffer;
    int clipOsLatencySamples { 0 };
    double clipOsLatencyExact { 0.0 };
    bool clipOsActiveLastChunk { false };
    static constexpr int kDryOsDelayCap = 32;
    static constexpr int kDryOsDelayMask = kDryOsDelayCap - 1;
    std::array<std::array<double, kDryOsDelayCap>, 2> dryOsDelayBuf {};
    int dryOsDelayWritePos { 0 };
    double clipGuardGain { 1.0 };
    double clipGuardRelCoeff { 0.001 };
    std::array<std::array<double, kOsChunkSize>, 2> stageChunk {};
    std::array<std::array<double, kOsChunkSize>, 2> dryChunk {};
    std::array<double, kOsChunkSize> pwrChunk {};
    std::array<double, kOsChunkSize> clipBlendChunk {};
    std::array<double, kOsChunkSize> clipCeilChunk {};
    std::array<double, kOsChunkSize> visAttChunk {};
    std::array<double, kOsChunkSize> visSusChunk {};

    std::array<nbundle::dsp::AdaaTanh, 2> softClipper;
    std::array<nbundle::dsp::DcBlocker, 2> dcBlocker;
    std::array<nbundle::dsp::KWeightFilter, 2> kwIn;
    std::array<nbundle::dsp::KWeightFilter, 2> kwOut;

    double kwInMs { 1.0e-7 };
    double kwOutMs { 1.0e-7 };
    double currentAutoGainLin { 1.0 };

    // Smoothed parameters
    juce::SmoothedValue<double> powerSmooth;
    juce::SmoothedValue<double> modeBlendSmooth;      // 0 = Single, 1 = 3-Band
    juce::SmoothedValue<double> msBlendSmooth;        // 0 = L/R, 1 = M-S
    juce::SmoothedValue<double> linkBlendSmooth;      // 1 = Stereo linked, 0 = unlinked
    juce::SmoothedValue<double> lookaheadBlendSmooth; // 0 = zero-latency tap, 1 = lookahead tap
    juce::SmoothedValue<double> lowXoverSmooth;
    juce::SmoothedValue<double> highXoverSmooth;
    juce::SmoothedValue<double> speedSmooth;
    juce::SmoothedValue<double> sustainSpeedSmooth;
    juce::SmoothedValue<double> extScBlendSmooth;
    juce::SmoothedValue<double> scHpfSmooth;
    juce::SmoothedValue<double> scLpfSmooth;
    juce::SmoothedValue<double> scHpfActiveSmooth;
    juce::SmoothedValue<double> scLpfActiveSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> attackSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> sustainSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> bandGainSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> bandActiveSmooth;
    std::array<juce::SmoothedValue<double>, params::kNumBands> shapeScaleSmooth;
    juce::SmoothedValue<double> attTiltSmooth;
    juce::SmoothedValue<double> susTiltSmooth;
    juce::SmoothedValue<double> mixSmooth;
    juce::SmoothedValue<double> outputSmooth;
    juce::SmoothedValue<double> deltaSmooth;
    juce::SmoothedValue<double> softClipSmooth;
    juce::SmoothedValue<double> clipCeilingSmooth;
    juce::SmoothedValue<double> autoGainSmooth;

    double lastLowXoverHz { -1.0 };
    double lastHighXoverHz { -1.0 };
    double lastSpeedVal { -1.0 };
    double lastSusSpeedVal { -1.0 };
    std::array<double, params::kNumBands> lastShapeScale { -1.0, -1.0, -1.0 };
    double lastScHpfHz { -1.0 };
    double lastScLpfHz { -1.0 };
    bool firstBlock { true };

    // Lock-free SPSC scrolling scope ring buffer (std::atomic<int> with acquire/release)
    std::array<ScopeFrame, kScopeSize> scopeRing {};
    std::atomic<int> scopeWritePos { 0 };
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
    std::atomic<int> meterChannelMode { 0 };
    std::atomic<bool> meterExtScActive { false };
    std::atomic<float> meterScHpfHz { 20.0f };
    std::atomic<float> meterScLpfHz { 20000.0f };
    std::atomic<float> meterClipCeilingDb { -0.3f };
};
} // namespace NTraShaper

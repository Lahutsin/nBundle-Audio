#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NLimit
{
struct HistoryFrame
{
    float inPeakDb  { -60.0f };
    float outPeakDb { -60.0f };
    float grDb      { 0.0f }; // <= 0.0f
};

struct MeterSnapshot
{
    float inPeakDbL    { -60.0f };
    float inPeakDbR    { -60.0f };
    float outPeakDbL   { -60.0f };
    float outPeakDbR   { -60.0f };
    float truePeakDbL  { -60.0f };
    float truePeakDbR  { -60.0f };
    float maxTruePeakL { -60.0f };
    float maxTruePeakR { -60.0f };
    float grDb         { 0.0f }; // <= 0.0f
    float maxGrDb      { 0.0f }; // <= 0.0f
    float lufsMomentary  { -70.0f };
    float lufsShortTerm  { -70.0f };
    float lufsIntegrated { -70.0f };
    float dynamicRangeDb { 0.0f };
    float unityTrimDb    { 0.0f };
    int   latencySamples { 0 };
    int   effectiveOs    { 4 };
};

class Processor
{
public:
    static constexpr int kHistorySize = 256;

    Processor() = default;

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void resetMeters() noexcept;
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state);

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }
    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyHistory(std::array<HistoryFrame, kHistorySize>& dest) const noexcept;

    // Stage 6 Pro DSP Controls: ADAA1 Pre-Clip Transient Shaper & Target LUFS Calibration
    void setPreClipAmt(float amt) noexcept { preClipAmt.store(std::clamp(amt, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getPreClipAmt() const noexcept { return preClipAmt.load(std::memory_order_relaxed); }
    void setTargetLufs(float lufs) noexcept { targetLufs.store(std::clamp(lufs, -24.0f, -4.0f), std::memory_order_relaxed); }
    float getTargetLufs() const noexcept { return targetLufs.load(std::memory_order_relaxed); }
    void setAutoTargetLoudness(bool on) noexcept { autoTargetLoudness.store(on, std::memory_order_relaxed); }
    bool isAutoTargetLoudness() const noexcept { return autoTargetLoudness.load(std::memory_order_relaxed); }
    float computeSuggestedGainDb() const noexcept
    {
        const float curI = atomLufsI.load(std::memory_order_relaxed);
        if (curI <= -69.0f) return 0.0f;
        return std::clamp(targetLufs.load(std::memory_order_relaxed) - curI, -18.0f, 18.0f);
    }

private:
    struct Biquad
    {
        double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 }, a1 { 0.0 }, a2 { 0.0 };
        double z1 { 0.0 }, z2 { 0.0 };
        void reset() noexcept { z1 = 0.0; z2 = 0.0; }
        inline double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct MonoEntry
    {
        uint64_t index { 0 };
        float value { 0.0f };
    };

    // Fixed-capacity circular monotonic max deque (zero heap allocation in audio thread)
    struct MonoMaxQueue
    {
        std::vector<MonoEntry> buf;
        size_t mask { 0 };
        size_t head { 0 };
        size_t tail { 0 };

        void allocate(size_t minCap)
        {
            size_t cap = 64;
            while (cap < minCap) cap <<= 1;
            buf.assign(cap, {});
            mask = cap - 1;
            head = tail = 0;
        }
        void reset() noexcept { head = tail = 0; }
        inline void push(uint64_t idx, float val, uint64_t windowLen) noexcept
        {
            while (tail != head)
            {
                const size_t last = (tail - 1) & mask;
                if (buf[last].value <= val)
                    tail = last;
                else
                    break;
            }
            buf[tail] = { idx, val };
            tail = (tail + 1) & mask;

            while (tail != head && buf[head].index + windowLen < idx)
                head = (head + 1) & mask;
        }
        inline float maxVal() const noexcept
        {
            return (tail != head) ? buf[head].value : 0.0f;
        }
    };

    void setupKWeightingFilters(double sr);
    void setupNoiseShapingCoeffs(double sr) noexcept;
    void resetLimiterState();
    void performResetMeters() noexcept;
    void processChunk(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, int numCh);
    void pushLufsFrame(float energySum) noexcept;
    float nextTpdf(int ch, float lsb) noexcept;
    float applyDitherSample(int ch, float x, float lsb, float invLsb, int shapeMode, float gate) noexcept;

    struct ParamCache
    {
        nbundle::dsp::CachedParam limitIn, algorithm, inputGain, ceiling, lookahead;
        nbundle::dsp::CachedParam attack, release, autoRelease, channelLink, transientLink;
        nbundle::dsp::CachedParam punch, truePeak, dither, ditherShape, unity, delta, oversampling;
    };

    ParamCache pCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

    double sampleRate { 48000.0 };
    int maxBlockSize { 512 };

    // Pre-allocated working buffers (zero heap allocation in audio thread)
    juce::AudioBuffer<float> stereoWork;
    std::vector<float> ceilWork;

    // Subtle 5 Hz DC blocker pre-limiter
    std::array<nbundle::dsp::DcBlocker, 2> dcBlocker;

    // Oversamplers (linear-phase FIR)
    std::unique_ptr<juce::dsp::Oversampling<float>> os2x;
    std::unique_ptr<juce::dsp::Oversampling<float>> os4x;
    std::unique_ptr<juce::dsp::Oversampling<float>> os8x;
    int lastEffectiveOsIdx { -1 };

    // Lookahead delay & monotonic peak queue in oversampled domain
    std::array<std::vector<float>, 2> osDelayBuf;
    size_t osDelayMask { 0 };
    size_t osDelayWrite { 0 };
    std::array<MonoMaxQueue, 2> peakQueue;
    uint64_t osSampleCounter { 0 };

    // Envelope state in oversampled domain
    std::array<float, 2> envDb { 0.0f, 0.0f };
    std::array<float, 2> slowEnvDb { 0.0f, 0.0f };
    std::array<int, 2> holdCounter { 0, 0 };
    size_t prevLookaheadOs { 0 };
    int lookaheadFadeRem { 0 };
    int lookaheadFadeTotal { 1 };

    // Dry latency-aligned delay buffer at base sample rate (for DELTA and UNITY)
    std::array<std::vector<float>, 2> dryDelayBuf;
    std::vector<float> dryGainDelayBuf;
    size_t dryDelayMask { 0 };
    size_t dryDelayWrite { 0 };

    // Smoothed parameters
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> ceilingSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> unityGainSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassSmooth;
    bool smoothersInit { false };

    // Post-downsample smooth micro-gain ISP safety catch & ITU-R BS.1770-4 True Peak meter
    std::array<nbundle::dsp::TruePeak4xFir, 2> ispCatchFir;
    std::array<nbundle::dsp::TruePeak4xFir, 2> tpMeterFir;
    float ispCatchGain { 1.0f };
    float ispReleaseCoeff { 0.0008f };

    // ITU-R BS.1770-4 K-weighting filters (dry for unity, wet for LUFS + unity)
    std::array<Biquad, 2> kStage1Wet, kStage2Wet;
    std::array<Biquad, 2> kStage1Dry, kStage2Dry;

    // LUFS 10 ms sub-frames: 40 = 400 ms momentary, 300 = 3000 ms short-term
    static constexpr int kShortTermSubFrames = 300;
    static constexpr int kMomentarySubFrames = 40;
    std::array<float, kShortTermSubFrames> lufsSubFrames {};
    int lufsSubFrameWrite { 0 };
    int lufsSamplesPerSubFrame { 480 };
    int lufsSubFrameSampleCount { 0 };
    double lufsSubFrameAccum { 0.0 };
    int lufsHopCounter { 0 };

    // Integrated LUFS histogram (-70.0 to +6.0 LUFS in 0.1 dB bins = 761 bins, storing linear power sum)
    static constexpr int kIntBins = 761;
    std::array<uint32_t, kIntBins> intHistogram {};
    std::array<double, kIntBins> intBinPower {};
    uint64_t intTotalBlocks { 0 };
    std::atomic<bool> resetMetersRequested { false };

    // Unity loudness trackers
    double dryLoudnessSq { 1.0e-8 };
    double wetLoudnessSq { 1.0e-8 };

    // TPDF PRNG, SR-adaptive F-weighted noise shaping error history & auto-blanking state
    std::array<uint32_t, 2> rngState { 0x12345678u, 0x9abcdef1u };
    std::array<std::array<float, 3>, 2> ditherErr {};
    std::array<float, 2> mildShapeCoeffs { 1.0f, -0.5f };
    std::array<float, 3> aggrShapeCoeffs { 1.623f, -0.982f, 0.109f };
    int ditherSilenceSamples { 0 };
    int ditherSilenceThreshold { 24000 };
    float ditherGate { 1.0f };
    float ditherGateStep { 0.004f };

    // Waveform + GR history ring buffer
    std::array<HistoryFrame, kHistorySize> historyRing {};
    std::atomic<int> historyWritePos { 0 };
    int histSamplesPerFrame { 768 };
    int histSampleCount { 0 };
    float histInPeak { 0.0f };
    float histOutPeak { 0.0f };
    float histMinGrDb { 0.0f };

    // Atomic meters
    std::atomic<float> atomInL { -60.0f };
    std::atomic<float> atomInR { -60.0f };
    std::atomic<float> atomOutL { -60.0f };
    std::atomic<float> atomOutR { -60.0f };
    std::atomic<float> atomTpL { -60.0f };
    std::atomic<float> atomTpR { -60.0f };
    std::atomic<float> atomMaxTpL { -60.0f };
    std::atomic<float> atomMaxTpR { -60.0f };
    std::atomic<float> atomGrDb { 0.0f };
    std::atomic<float> atomMaxGrDb { 0.0f };
    std::atomic<float> atomLufsM { -70.0f };
    std::atomic<float> atomLufsS { -70.0f };
    std::atomic<float> atomLufsI { -70.0f };
    std::atomic<float> atomDrDb { 0.0f };
    std::atomic<float> atomUnityDb { 0.0f };
    std::atomic<int>   currentLatencySamples { 0 };
    std::atomic<int>   atomEffectiveOs { 4 };

    // Stage 6 Pro DSP state: ADAA1 Pre-Clipper & Target LUFS Auto-Calibrate
    std::atomic<float> preClipAmt { 0.0f };
    std::atomic<float> targetLufs { -14.0f };
    std::atomic<bool>  autoTargetLoudness { false };
    std::array<nbundle::dsp::AdaaTanh, 2> preClipAdaa;
    float autoTargetGainLin { 1.0f };
};
} // namespace NLimit

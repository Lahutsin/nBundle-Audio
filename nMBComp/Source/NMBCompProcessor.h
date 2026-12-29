#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NMBComp
{
struct MeterSnapshot
{
    float inLDb { -60.0f };
    float inRDb { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    float maxGrDb { 0.0f };
    float autoGainDb { 0.0f };
    int latencySamples { 0 };
    std::array<float, params::kNumBands> bandDynGainDb { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, params::kNumBands> bandTotalGainDb { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, params::kNumBands> bandLevelDb { -60.0f, -60.0f, -60.0f, -60.0f };
};

// Phase-coherent 4-band Linkwitz-Riley 4th-order (24 dB/oct) crossover using TPT SVFs.
// Binary tree topology with exact 2nd-order SVF allpass phase alignment:
//   B0 + B1 + B2 + B3 == AP2(f1) * AP2(f2) * AP2(f3) * X
// Unity magnitude flat to < 0.0001 dB across DC..Nyquist, zero latency, modulation-safe.
struct LinkwitzRiley4Band
{
    nbundle::dsp::TptSvf64 lp2a, lp2b, hp2a, hp2b; // Mid split at f2
    nbundle::dsp::TptSvf64 ap3OnLow;               // AP2(f3) on L12
    nbundle::dsp::TptSvf64 ap1OnHigh;              // AP2(f1) on H34
    nbundle::dsp::TptSvf64 lp1a, lp1b, hp1a, hp1b; // Low split at f1
    nbundle::dsp::TptSvf64 lp3a, lp3b, hp3a, hp3b; // High split at f3

    double lastSr { 0.0 };
    double lastF1 { -1.0 }, lastF2 { -1.0 }, lastF3 { -1.0 };

    void reset() noexcept
    {
        lp2a.reset(); lp2b.reset(); hp2a.reset(); hp2b.reset();
        ap3OnLow.reset(); ap1OnHigh.reset();
        lp1a.reset(); lp1b.reset(); hp1a.reset(); hp1b.reset();
        lp3a.reset(); lp3b.reset(); hp3a.reset(); hp3b.reset();
    }

    void setCrossovers(double sr, double f1, double f2, double f3) noexcept
    {
        if (sr == lastSr
            && std::abs(f1 - lastF1) < 1.0e-3
            && std::abs(f2 - lastF2) < 1.0e-3
            && std::abs(f3 - lastF3) < 1.0e-3)
            return;

        lastSr = sr;
        lastF1 = f1;
        lastF2 = f2;
        lastF3 = f3;

        constexpr double kButterQ = 0.7071067811865475;
        lp2a.setLowpass(sr, f2, kButterQ);
        lp2b.setLowpass(sr, f2, kButterQ);
        hp2a.setHighpass(sr, f2, kButterQ);
        hp2b.setHighpass(sr, f2, kButterQ);

        ap3OnLow.setAllpass(sr, f3, kButterQ);
        ap1OnHigh.setAllpass(sr, f1, kButterQ);

        lp1a.setLowpass(sr, f1, kButterQ);
        lp1b.setLowpass(sr, f1, kButterQ);
        hp1a.setHighpass(sr, f1, kButterQ);
        hp1b.setHighpass(sr, f1, kButterQ);

        lp3a.setLowpass(sr, f3, kButterQ);
        lp3b.setLowpass(sr, f3, kButterQ);
        hp3a.setHighpass(sr, f3, kButterQ);
        hp3b.setHighpass(sr, f3, kButterQ);
    }

    inline void process(double x, double& b0, double& b1, double& b2, double& b3) noexcept
    {
        const double l12 = ap3OnLow.process(lp2b.process(lp2a.process(x)));
        const double h34 = ap1OnHigh.process(hp2b.process(hp2a.process(x)));

        b0 = lp1b.process(lp1a.process(l12));
        b1 = hp1b.process(hp1a.process(l12));
        b2 = lp3b.process(lp3a.process(h34));
        b3 = hp3b.process(hp3a.process(h34));
    }
};

// Dry-path phase-matching allpass cascade matching LinkwitzRiley4Band exactly:
//   AP2(f1) * AP2(f2) * AP2(f3)
struct DryPhaseMatcher
{
    nbundle::dsp::TptSvf64 ap1, ap2, ap3;
    double lastSr { 0.0 };
    double lastF1 { -1.0 }, lastF2 { -1.0 }, lastF3 { -1.0 };

    void reset() noexcept { ap1.reset(); ap2.reset(); ap3.reset(); }

    void setCrossovers(double sr, double f1, double f2, double f3) noexcept
    {
        if (sr == lastSr
            && std::abs(f1 - lastF1) < 1.0e-3
            && std::abs(f2 - lastF2) < 1.0e-3
            && std::abs(f3 - lastF3) < 1.0e-3)
            return;

        lastSr = sr;
        lastF1 = f1;
        lastF2 = f2;
        lastF3 = f3;

        constexpr double kButterQ = 0.7071067811865475;
        ap1.setAllpass(sr, f1, kButterQ);
        ap2.setAllpass(sr, f2, kButterQ);
        ap3.setAllpass(sr, f3, kButterQ);
    }

    inline double process(double x) noexcept
    {
        return ap3.process(ap2.process(ap1.process(x)));
    }
};

// Exact complementary 1025-tap (Type-I symmetric, 512-sample PDC) Linear-Phase 4-Band FIR crossover.
// B0 = L1, B1 = L2 - L1, B2 = L3 - L2, B3 = x[n - 512] - L3  ==>  sum == x[n - 512] bit-exact.
// Exploits folded symmetry + shared symmetric sample sums across all 3 lowpass kernels.
struct LinearPhase4Band
{
    static constexpr int kFirHalf = 512;
    static constexpr int kFirTaps = 2 * kFirHalf + 1; // 1025
    static constexpr int kRingSize = 2048;            // > 2 * kFirHalf + 1

    std::array<float, kFirHalf + 1> h1 {};
    std::array<float, kFirHalf + 1> h2 {};
    std::array<float, kFirHalf + 1> h3 {};

    // Double-written ring buffer eliminates branch/modulo in inner convolution loop.
    std::array<float, kRingSize * 2> ring {};
    int writePos { 0 };

    double lastSr { 0.0 };
    double lastF1 { -1.0 }, lastF2 { -1.0 }, lastF3 { -1.0 };

    void reset() noexcept
    {
        ring.fill(0.0f);
        writePos = 0;
    }

    static double besselI0(double x) noexcept
    {
        double sum = 1.0;
        double term = 1.0;
        const double halfX = 0.5 * x;
        for (int k = 1; k <= 24; ++k)
        {
            term *= (halfX / static_cast<double>(k));
            const double t2 = term * term;
            sum += t2;
            if (t2 < 1.0e-15 * sum)
                break;
        }
        return sum;
    }

    static void designLowpassHalf(std::array<float, kFirHalf + 1>& dst, double sr, double cutoffHz) noexcept
    {
        constexpr double kBeta = 5.8;
        const double invI0 = 1.0 / besselI0(kBeta);
        const double fcNorm = std::clamp(cutoffHz / std::max(8000.0, sr), 0.0002, 0.48);

        std::array<double, kFirHalf + 1> tmp {};
        tmp[0] = 2.0 * fcNorm;
        double sum = tmp[0];

        for (int k = 1; k <= kFirHalf; ++k)
        {
            const double ratio = static_cast<double>(k) / static_cast<double>(kFirHalf);
            const double arg = std::max(0.0, 1.0 - ratio * ratio);
            const double win = besselI0(kBeta * std::sqrt(arg)) * invI0;
            const double x = nbundle::dsp::kTwoPi * fcNorm * static_cast<double>(k);
            const double sinc = std::sin(x) / (nbundle::dsp::kPi * static_cast<double>(k));
            tmp[static_cast<size_t>(k)] = sinc * win;
            sum += 2.0 * tmp[static_cast<size_t>(k)];
        }

        const double invSum = (std::abs(sum) > 1.0e-12) ? (1.0 / sum) : 1.0;
        for (int k = 0; k <= kFirHalf; ++k)
            dst[static_cast<size_t>(k)] = static_cast<float>(tmp[static_cast<size_t>(k)] * invSum);
    }

    void setCrossovers(double sr, double f1, double f2, double f3) noexcept
    {
        if (sr == lastSr
            && std::abs(f1 - lastF1) < 0.25
            && std::abs(f2 - lastF2) < 0.25
            && std::abs(f3 - lastF3) < 0.25)
            return;

        lastSr = sr;
        lastF1 = f1;
        lastF2 = f2;
        lastF3 = f3;

        designLowpassHalf(h1, sr, f1);
        designLowpassHalf(h2, sr, f2);
        designLowpassHalf(h3, sr, f3);
    }

    inline void process(double x, double& b0, double& b1, double& b2, double& b3) noexcept
    {
        const float xf = static_cast<float>(x);
        ring[static_cast<size_t>(writePos)] = xf;
        ring[static_cast<size_t>(writePos + kRingSize)] = xf;

        // Center sample is kFirHalf samples behind writePos, guaranteed >= kFirHalf in second half of double-buffer
        const int centerIdx = writePos + kRingSize - kFirHalf;
        const float center = ring[static_cast<size_t>(centerIdx)];

        float l1_0 = h1[0] * center, l1_1 = 0.0f, l1_2 = 0.0f, l1_3 = 0.0f;
        float l2_0 = h2[0] * center, l2_1 = 0.0f, l2_2 = 0.0f, l2_3 = 0.0f;
        float l3_0 = h3[0] * center, l3_1 = 0.0f, l3_2 = 0.0f, l3_3 = 0.0f;

        const float* rBase = ring.data();
        const float* p1 = h1.data();
        const float* p2 = h2.data();
        const float* p3 = h3.data();

        // 4-way unrolled symmetric MAC: unlocks parallel FMA pipelines under strict IEEE-754
        for (int k = 1; k <= kFirHalf; k += 4)
        {
            const float s0 = rBase[centerIdx - (k + 0)] + rBase[centerIdx + (k + 0)];
            const float s1 = rBase[centerIdx - (k + 1)] + rBase[centerIdx + (k + 1)];
            const float s2 = rBase[centerIdx - (k + 2)] + rBase[centerIdx + (k + 2)];
            const float s3 = rBase[centerIdx - (k + 3)] + rBase[centerIdx + (k + 3)];

            l1_0 += p1[k + 0] * s0; l1_1 += p1[k + 1] * s1; l1_2 += p1[k + 2] * s2; l1_3 += p1[k + 3] * s3;
            l2_0 += p2[k + 0] * s0; l2_1 += p2[k + 1] * s1; l2_2 += p2[k + 2] * s2; l2_3 += p2[k + 3] * s3;
            l3_0 += p3[k + 0] * s0; l3_1 += p3[k + 1] * s1; l3_2 += p3[k + 2] * s2; l3_3 += p3[k + 3] * s3;
        }

        const float l1 = (l1_0 + l1_1) + (l1_2 + l1_3);
        const float l2 = (l2_0 + l2_1) + (l2_2 + l2_3);
        const float l3 = (l3_0 + l3_1) + (l3_2 + l3_3);

        if (++writePos >= kRingSize)
            writePos = 0;

        b0 = static_cast<double>(l1);
        b1 = static_cast<double>(l2 - l1);
        b2 = static_cast<double>(l3 - l2);
        b3 = static_cast<double>(center - l3);
    }
};

// Zero-drift O(1) 2-pass triangular / raised-cosine-like lookahead gain smoother (exact integer accumulator).
struct LookaheadGainSmoother
{
    static constexpr double kScale = 16777216.0; // 2^24
    static constexpr double kInvScale = 1.0 / kScale;

    std::vector<int64_t> buf1;
    std::vector<int64_t> buf2;
    int mask { 0 };
    int writeIdx { 0 };
    int winLen { 1 };
    int64_t sum1 { 0 };
    int64_t sum2 { 0 };

    void prepare(int maxSamples)
    {
        int cap = 16;
        while (cap < maxSamples + 4)
            cap <<= 1;
        buf1.assign(static_cast<size_t>(cap), 0);
        buf2.assign(static_cast<size_t>(cap), 0);
        mask = cap - 1;
        reset();
    }

    void reset() noexcept
    {
        std::fill(buf1.begin(), buf1.end(), int64_t { 0 });
        std::fill(buf2.begin(), buf2.end(), int64_t { 0 });
        writeIdx = 0;
        sum1 = 0;
        sum2 = 0;
    }

    void setWindowSamples(int newLen) noexcept
    {
        const int clamped = std::clamp(newLen, 1, std::max(1, mask - 1));
        if (clamped == winLen)
            return;
        winLen = clamped;
        // Recompute sums cleanly from ring history to avoid any discontinuity
        sum1 = 0;
        sum2 = 0;
        for (int k = 0; k < winLen; ++k)
        {
            const int idx = (writeIdx - 1 - k) & mask;
            sum1 += buf1[static_cast<size_t>(idx)];
            sum2 += buf2[static_cast<size_t>(idx)];
        }
    }

    inline double process(double dbVal) noexcept
    {
        if (winLen <= 1)
            return dbVal;

        const int64_t x1 = static_cast<int64_t>(std::llround(dbVal * kScale));
        const int oldIdx = (writeIdx - winLen) & mask;

        sum1 += x1 - buf1[static_cast<size_t>(oldIdx)];
        buf1[static_cast<size_t>(writeIdx)] = x1;
        const int64_t y1 = sum1 / winLen;

        sum2 += y1 - buf2[static_cast<size_t>(oldIdx)];
        buf2[static_cast<size_t>(writeIdx)] = y1;
        const int64_t y2 = sum2 / winLen;

        writeIdx = (writeIdx + 1) & mask;
        return static_cast<double>(y2) * kInvScale;
    }
};

struct DelayLine
{
    std::vector<double> buf;
    int mask { 0 };
    int writeIdx { 0 };

    void prepare(int maxSamples)
    {
        int cap = 16;
        while (cap < maxSamples + 4)
            cap <<= 1;
        buf.assign(static_cast<size_t>(cap), 0.0);
        mask = cap - 1;
        reset();
    }

    void reset() noexcept
    {
        std::fill(buf.begin(), buf.end(), 0.0);
        writeIdx = 0;
    }

    inline double pushAndRead(double x, int delaySamples) noexcept
    {
        buf[static_cast<size_t>(writeIdx)] = x;
        const int d = std::clamp(delaySamples, 0, mask);
        const int readIdx = (writeIdx - d) & mask;
        const double y = buf[static_cast<size_t>(readIdx)];
        writeIdx = (writeIdx + 1) & mask;
        return y;
    }
};

class Processor
{
public:
    static constexpr int kSpectrumSize = 2048;
    static constexpr int kLinearPhaseLatency = LinearPhase4Band::kFirHalf; // 512 samples
    static constexpr int kMaxInternalChunk = 512;

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 const juce::AudioBuffer<float>* externalSidechain = nullptr) noexcept;

    int computeLatencySamples() const noexcept;
    MeterSnapshot getMeterSnapshot() const noexcept;

    // Stage 6 Pro DSP Controls: Per-Band Parallel Mix, Per-Band Stereo Link Override, & SC Audition
    void setBandMix(int bandIdx, float mix01) noexcept
    {
        if (bandIdx >= 0 && bandIdx < params::kNumBands)
            bandMixOverride[static_cast<size_t>(bandIdx)].store(std::clamp(mix01, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    float getBandMix(int bandIdx) const noexcept
    {
        return (bandIdx >= 0 && bandIdx < params::kNumBands)
            ? bandMixOverride[static_cast<size_t>(bandIdx)].load(std::memory_order_relaxed) : 1.0f;
    }
    void setBandStereoLinkOverride(int bandIdx, float link01) noexcept
    {
        if (bandIdx >= 0 && bandIdx < params::kNumBands)
            bandLinkOverride[static_cast<size_t>(bandIdx)].store(link01 < 0.0f ? -1.0f : std::clamp(link01, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    void setScAuditionBand(int bandIdx) noexcept
    {
        scAuditionBand.store((bandIdx >= 0 && bandIdx < params::kNumBands) ? bandIdx : -1, std::memory_order_relaxed);
    }
    int getScAuditionBand() const noexcept { return scAuditionBand.load(std::memory_order_relaxed); }

    // Lock-free copy of latest 2048 pre/post mono samples for UI FFT spectrum analyzer
    void copySpectrumBuffers(std::array<float, kSpectrumSize>& preOut,
                             std::array<float, kSpectrumSize>& postOut) const noexcept;

    // Static transfer curve evaluation helper (also usable by UI for drawing band response)
    static double computeBandStaticGainDb(double levelDb,
                                          double threshDb,
                                          double ratio,
                                          double kneeDb,
                                          double rangeDb,
                                          double upThreshDb,
                                          double upAmountPct,
                                          double ottPct,
                                          bool tubeMu = false,
                                          double feedbackDb = 0.0,
                                          double tubeTran = 0.0) noexcept;

private:
    struct CachedBandParams
    {
        nbundle::dsp::CachedParam thresh, ratio, knee, range;
        nbundle::dsp::CachedParam upThresh, upAmount;
        nbundle::dsp::CachedParam attack, release, makeup;
        nbundle::dsp::CachedParam solo, bypass, mode;
        nbundle::tube::Controls tube;
    };

    struct BandDynState
    {
        // Per-channel (0 = L or Mid, 1 = R or Side)
        std::array<double, 2> rmsSq { 0.0, 0.0 };
        std::array<double, 2> fastPeak { 0.0, 0.0 };
        std::array<double, 2> envGainDb { 0.0, 0.0 };
        std::array<double, 2> slowGrDb { 0.0, 0.0 };
        std::array<LookaheadGainSmoother, 2> laSmoother;
        std::array<DelayLine, 2> bandDelay;
        nbundle::tube::Stage tube;
        std::array<nbundle::tube::Recovery, 2> recovery;
        juce::SmoothedValue<double> dynamicsMix;
        int lastRouting = -1;

        double smoothBypass { 0.0 }; // 0 = active, 1 = bypassed
        double smoothSoloGain { 1.0 };
        double smoothMakeupLin { 1.0 };

        void reset(double sampleRate) noexcept
        {
            tube.prepare(sampleRate);
            for (auto& r : recovery) r.prepare(sampleRate);
            dynamicsMix.reset(sampleRate, 0.015);
            lastRouting = -1;
            rmsSq.fill(0.0);
            fastPeak.fill(0.0);
            envGainDb.fill(0.0);
            slowGrDb.fill(0.0);
            for (auto& s : laSmoother) s.reset();
            for (auto& d : bandDelay) d.reset();
            smoothBypass = 0.0;
            smoothSoloGain = 1.0;
            smoothMakeupLin = 1.0;
        }
    };

    void processChunk(juce::AudioBuffer<float>& buffer,
                      int startSample,
                      int numSamples,
                      const juce::AudioBuffer<float>* externalSidechain) noexcept;

    double sampleRate { 48000.0 };
    int preparedBlockSize { 512 };
    bool paramsBound { false };

    // Cached parameters (zero string lookup on audio thread)
    nbundle::dsp::CachedParam pPower, pPhaseMode;
    nbundle::dsp::CachedParam pXover1, pXover2, pXover3;
    nbundle::dsp::CachedParam pOtt, pAutoRel, pLookahead, pStereoLink, pExtSc;
    nbundle::dsp::CachedParam pMix, pAutoGain, pInGain, pOutGain, pDelta;
    std::array<CachedBandParams, params::kNumBands> pBands;

    // Crossovers (2 channels main + 2 channels external sidechain)
    std::array<LinkwitzRiley4Band, 2> lrMain;
    std::array<LinkwitzRiley4Band, 2> lrSc;
    std::array<LinearPhase4Band, 2> linMain;
    std::array<LinearPhase4Band, 2> linSc;
    std::array<DryPhaseMatcher, 2> dryPhaseMatch;

    // Delay lines for dry reference (phase-matched / linear-phase aligned) and raw power-bypass reference
    std::array<DelayLine, 2> dryDelay;
    std::array<DelayLine, 2> rawBypassDelay;

    // Per-band dynamics state
    std::array<BandDynState, params::kNumBands> bandState;

    // BS.1770-4 K-Weighting filters for 1:1 Auto-Gain
    std::array<nbundle::dsp::KWeightFilter, 2> kwIn;
    std::array<nbundle::dsp::KWeightFilter, 2> kwWet;
    double kwInEnergy { 1.0e-6 };
    double kwWetEnergy { 1.0e-6 };
    double smoothAutoGainDb { 0.0 };
    double smoothAutoGainMix { 0.0 };

    // Smoothers
    double smoothInGain { 1.0 };
    double smoothOutGain { 1.0 };
    double smoothMix { 1.0 };
    double smoothDelta { 0.0 };
    double smoothPower { 1.0 };
    double smoothX1 { 140.0 }, smoothX2 { 1000.0 }, smoothX3 { 5500.0 };
    int lastPhaseMode { 0 };

    // Lock-free spectrum ring buffers
    std::array<float, kSpectrumSize> preSpecRing {};
    std::array<float, kSpectrumSize> postSpecRing {};
    std::atomic<int> specWritePos { 0 };

    // Lock-free atomic metering outputs
    std::atomic<float> meterInL { -60.0f }, meterInR { -60.0f };
    std::atomic<float> meterOutL { -60.0f }, meterOutR { -60.0f };
    std::atomic<float> meterMaxGr { 0.0f };
    std::atomic<float> meterAutoGain { 0.0f };
    std::atomic<int> meterLatency { 0 };
    std::array<std::atomic<float>, params::kNumBands> meterBandDynDb {};
    std::array<std::atomic<float>, params::kNumBands> meterBandTotalDb {};
    std::array<std::atomic<float>, params::kNumBands> meterBandLevelDb {};

    // Stage 6 Pro DSP per-band controls
    std::array<std::atomic<float>, params::kNumBands> bandMixOverride { 1.0f, 1.0f, 1.0f, 1.0f };
    std::array<std::atomic<float>, params::kNumBands> bandLinkOverride { -1.0f, -1.0f, -1.0f, -1.0f };
    std::atomic<int> scAuditionBand { -1 };
};
} // namespace NMBComp

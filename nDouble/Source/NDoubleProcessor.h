#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NDouble
{
struct VoiceTelemetry
{
    float pan { 0.0f };         // -1.0 (L) .. +1.0 (R)
    float cents { 0.0f };       // live modulated pitch offset in cents
    float delayMs { 0.0f };     // live delay in ms
    float formant { 0.0f };     // -1.0 .. +1.0
    float level { 0.0f };       // 0.0 .. 1.0 smoothed envelope
    float trimDb { 0.0f };      // -12.0 .. +6.0 dB per-voice stage trim
    bool active { true };
};

struct MeterSnapshot
{
    float inLDb { -72.0f };
    float inRDb { -72.0f };
    float outLDb { -72.0f };
    float outRDb { -72.0f };
    float correlation { 1.0f };
    float duckGrDb { 0.0f };
    float sibGrDb { 0.0f };
    float preDelayMs { 0.0f };
    int activeVoices { 4 };
    bool vocalLockActive { false };
    std::array<VoiceTelemetry, 4> voices {};
};

class Processor
{
public:
    static constexpr int kNumVoices = 4;
    static constexpr int kAllpassStages = 3;
    static constexpr int kScopePoints = 64;
    static constexpr std::array<double, kNumVoices> kVoicePanBase { -0.86, 0.86, -0.52, 0.52 };

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;
    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm = 120.0,
                 const juce::AudioBuffer<float>* sidechain = nullptr) noexcept;

    // Organic per-voice random-walk humanize drift (0..1: pitch +/-8 ct & timing +/-1.5 ms)
    void setHumanizeDrift(float amt01) noexcept { humanizeDriftAmt.store(std::clamp(amt01, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getHumanizeDrift() const noexcept     { return humanizeDriftAmt.load(std::memory_order_relaxed); }

    int getLatencySamples() const noexcept { return totalLatencySamples; }
    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<std::pair<float, float>, kScopePoints> getScopeHistory() const noexcept;

private:
    struct DelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writePos { 0 };

        void allocate(int minSamples)
        {
            int cap = 256;
            while (cap < minSamples + 16)
                cap <<= 1;
            buf.assign(static_cast<size_t>(cap), 0.0);
            mask = cap - 1;
            writePos = 0;
        }

        void clear() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0);
            writePos = 0;
        }

        inline void write(double x) noexcept
        {
            buf[static_cast<size_t>(writePos)] = x;
            writePos = (writePos + 1) & mask;
        }

        inline double readNearest(int delaySamples) const noexcept
        {
            const int d = std::clamp(delaySamples, 1, mask - 2);
            return buf[static_cast<size_t>((writePos - 1 - d) & mask)];
        }

        inline double readCubic(double delaySamples) const noexcept
        {
            const double d = std::clamp(delaySamples, 2.0, static_cast<double>(mask - 4));
            const int i0 = static_cast<int>(d);
            const double t = d - static_cast<double>(i0);
            const int p1 = (writePos - 1 - i0) & mask;
            const int p0 = (p1 + 1) & mask;
            const int p2 = (p1 - 1) & mask;
            const int p3 = (p1 - 2) & mask;

            const double y0 = buf[static_cast<size_t>(p0)];
            const double y1 = buf[static_cast<size_t>(p1)];
            const double y2 = buf[static_cast<size_t>(p2)];
            const double y3 = buf[static_cast<size_t>(p3)];

            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        }
    };

    struct AllpassStage
    {
        DelayLine dl;
        int length { 64 };
        double gain { 0.42 };

        inline double process(double x) noexcept
        {
            const double delayed = dl.readNearest(length);
            const double v = x + gain * delayed;
            dl.write(v);
            return delayed - gain * v;
        }
    };

    struct GranularPitchShifter
    {
        DelayLine dl;
        double phase { 0.0 };
        double windowSamples { 2048.0 };
        int maxSearchSamples { 160 };
        double baseDelay { 164.0 };
        double offsetA { 0.0 };
        double offsetB { 0.0 };
        double prevPA { 0.0 };
        double prevPB { 0.5 };

        void prepare(double sampleRate, double initialPhase)
        {
            windowSamples = std::max(512.0, std::round(0.042 * sampleRate));
            maxSearchSamples = std::clamp(static_cast<int>(std::round(0.0035 * sampleRate)), 48, 320);
            baseDelay = 4.0 + static_cast<double>(maxSearchSamples);
            dl.allocate(static_cast<int>(windowSamples) + 2 * maxSearchSamples + 256);
            reset(initialPhase);
        }

        int getLatencySamples() const noexcept
        {
            return static_cast<int>(std::lround(baseDelay + 0.5 * windowSamples));
        }

        void reset(double initialPhase) noexcept
        {
            dl.clear();
            phase = initialPhase;
            offsetA = 0.0;
            offsetB = 0.0;
            prevPA = phase;
            prevPB = phase + 0.5;
            if (prevPB >= 1.0)
                prevPB -= 1.0;
        }

        double findBestOffset(double nomDelay, double refDelay) const noexcept
        {
            constexpr int kCorrSamples = 64;
            constexpr int kCorrStride = 2;
            const int refStart = static_cast<int>(std::lround(refDelay));
            const int nomStart = static_cast<int>(std::lround(nomDelay));

            double refE = 0.0;
            for (int k = 0; k < kCorrSamples; k += kCorrStride)
            {
                const double r = dl.readNearest(refStart + k);
                refE += r * r;
            }
            if (refE < 1.0e-10)
                return 0.0;

            auto evalLag = [&](int delta) noexcept -> double
            {
                double dot = 0.0;
                double candE = 0.0;
                const int cBase = nomStart + delta;
                for (int k = 0; k < kCorrSamples; k += kCorrStride)
                {
                    const double r = dl.readNearest(refStart + k);
                    const double c = dl.readNearest(cBase + k);
                    dot += r * c;
                    candE += c * c;
                }
                return dot / std::sqrt(refE * candE + 1.0e-12);
            };

            // Coarse-to-fine WSOLA normalized cross-correlation search
            int bestDelta = 0;
            double bestScore = -2.0;
            for (int delta = -maxSearchSamples; delta <= maxSearchSamples; delta += 4)
            {
                const double s = evalLag(delta);
                if (s > bestScore)
                {
                    bestScore = s;
                    bestDelta = delta;
                }
            }

            const int lo = std::max(-maxSearchSamples, bestDelta - 3);
            const int hi = std::min(maxSearchSamples, bestDelta + 3);
            for (int delta = lo; delta <= hi; ++delta)
            {
                const double s = evalLag(delta);
                if (s > bestScore)
                {
                    bestScore = s;
                    bestDelta = delta;
                }
            }
            return static_cast<double>(bestDelta);
        }

        inline double process(double x, double ratio) noexcept
        {
            dl.write(x);

            const double phaseInc = (1.0 - ratio) / windowSamples;

            phase += phaseInc;
            phase -= std::floor(phase);

            const double pA = phase;
            double pB = phase + 0.5;
            if (pB >= 1.0)
                pB -= 1.0;

            // WSOLA cross-correlation grain splice at zero-window wrap points
            if (std::abs(phaseInc) > 1.0e-9)
            {
                if (std::abs(pA - prevPA) > 0.5)
                {
                    const double refB = baseDelay + pB * windowSamples + offsetB;
                    const double nomA = baseDelay + pA * windowSamples;
                    offsetA = findBestOffset(nomA, refB);
                }
                if (std::abs(pB - prevPB) > 0.5)
                {
                    const double refA = baseDelay + pA * windowSamples + offsetA;
                    const double nomB = baseDelay + pB * windowSamples;
                    offsetB = findBestOffset(nomB, refA);
                }
            }
            prevPA = pA;
            prevPB = pB;

            const double wA = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * pA));
            const double wB = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * pB));

            const double dA = baseDelay + pA * windowSamples + offsetA;
            const double dB = baseDelay + pB * windowSamples + offsetB;

            return wA * dl.readCubic(dA) + wB * dl.readCubic(dB);
        }
    };

    struct PsolaPitchShifter
    {
        static constexpr int kRingSize = 16384;
        static constexpr int kRingMask = kRingSize - 1;

        std::vector<float> inRing;
        std::vector<float> outRing;
        std::vector<float> winRing;
        int ringWritePos { 0 };
        int inLookback { 1536 };
        int outLookback { 768 };
        double totalSamples { 0.0 };
        double lastEpochSample { 0.0 };
        double synthCountdown { 0.0 };
        float gciPolarity { 1.0f };
        bool wasVoiced { false };
        nbundle::dsp::DcBlocker dcBlocker;

        int getLatencySamples() const noexcept { return inLookback + outLookback; }

        void prepare(double sampleRate)
        {
            inRing.assign(kRingSize, 0.0f);
            outRing.assign(kRingSize, 0.0f);
            winRing.assign(kRingSize, 0.0f);
            const double srScale = std::clamp(sampleRate / 48000.0, 0.5, 4.0);
            inLookback = std::clamp(static_cast<int>(std::round(1536.0 * srScale)), 768, 5120);
            outLookback = std::clamp(static_cast<int>(std::round(768.0 * srScale)), 384, 2560);
            dcBlocker.prepare(sampleRate, 15.0);
            reset();
        }

        void reset() noexcept
        {
            std::fill(inRing.begin(), inRing.end(), 0.0f);
            std::fill(outRing.begin(), outRing.end(), 0.0f);
            std::fill(winRing.begin(), winRing.end(), 0.0f);
            ringWritePos = 0;
            totalSamples = 0.0;
            lastEpochSample = 0.0;
            synthCountdown = 0.0;
            gciPolarity = 1.0f;
            wasVoiced = false;
            dcBlocker.reset();
        }

        double refineGciOffset(double candidateCenter, double pIn, double maxShift) const noexcept
        {
            const int searchRad = std::max(1, static_cast<int>(std::floor(std::min(0.45 * pIn, maxShift))));
            const int baseIdx = static_cast<int>(std::lround(candidateCenter));
            const float invRad = 1.0f / static_cast<float>(searchRad);

            int bestD = 0;
            float bestScore = -1.0e9f;
            float bestRaw = 0.0f;
            for (int d = -searchRad; d <= searchRad; ++d)
            {
                const int idx = (baseIdx + d) & kRingMask;
                const float v = inRing[static_cast<size_t>(idx)] * gciPolarity;
                const float normD = static_cast<float>(d) * invRad;
                const float score = v * (1.0f - 0.12f * normD * normD);
                if (score > bestScore)
                {
                    bestScore = score;
                    bestRaw = v;
                    bestD = d;
                }
            }

            if (bestRaw <= 1.0e-5f)
                return 0.0;

            double frac = 0.0;
            if (bestD > -searchRad && bestD < searchRad)
            {
                const double y0 = static_cast<double>(inRing[static_cast<size_t>((baseIdx + bestD - 1) & kRingMask)] * gciPolarity);
                const double y1 = static_cast<double>(inRing[static_cast<size_t>((baseIdx + bestD) & kRingMask)] * gciPolarity);
                const double y2 = static_cast<double>(inRing[static_cast<size_t>((baseIdx + bestD + 1) & kRingMask)] * gciPolarity);
                const double denom = 2.0 * (2.0 * y1 - y0 - y2);
                if (denom > 1.0e-9)
                    frac = std::clamp((y2 - y0) / denom, -0.5, 0.5);
            }

            const double offset = (static_cast<double>(baseIdx) - candidateCenter) + static_cast<double>(bestD) + frac;
            return std::clamp(offset, -maxShift, maxShift);
        }

        inline float readCubic(double pos) const noexcept
        {
            const double fl = std::floor(pos);
            const int i1 = static_cast<int>(fl) & kRingMask;
            const float t = static_cast<float>(pos - fl);

            const int i0 = (i1 - 1) & kRingMask;
            const int i2 = (i1 + 1) & kRingMask;
            const int i3 = (i1 + 2) & kRingMask;

            const float y0 = inRing[static_cast<size_t>(i0)];
            const float y1 = inRing[static_cast<size_t>(i1)];
            const float y2 = inRing[static_cast<size_t>(i2)];
            const float y3 = inRing[static_cast<size_t>(i3)];

            const float c0 = y1;
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        }

        inline void writePassive(double x) noexcept
        {
            inRing[static_cast<size_t>(ringWritePos)] = static_cast<float>(x);
            const int readOutIdx = (ringWritePos - outLookback) & kRingMask;
            outRing[static_cast<size_t>(readOutIdx)] = 0.0f;
            winRing[static_cast<size_t>(readOutIdx)] = 0.0f;
            ringWritePos = (ringWritePos + 1) & kRingMask;
            totalSamples += 1.0;
            lastEpochSample = std::max(0.0, totalSamples - static_cast<double>(inLookback));
            synthCountdown = 0.0;
        }

        inline double process(double x, double ratio, double formantRatio,
                              double detectedHz, bool isVoiced, double sampleRate) noexcept
        {
            inRing[static_cast<size_t>(ringWritePos)] = static_cast<float>(x);

            if (isVoiced && !wasVoiced)
            {
                const int scanLen = std::clamp(static_cast<int>(std::round(sampleRate / std::max(65.0, detectedHz))), 16, std::max(16, inLookback / 2));
                float maxPos = 0.0f, maxNeg = 0.0f;
                for (int k = 0; k < scanLen; ++k)
                {
                    const float s = inRing[static_cast<size_t>((ringWritePos - inLookback + k) & kRingMask)];
                    if (s > maxPos) maxPos = s;
                    if (-s > maxNeg) maxNeg = -s;
                }
                gciPolarity = (maxNeg > maxPos * 1.15f) ? -1.0f : 1.0f;
                lastEpochSample = std::max(0.0, totalSamples - static_cast<double>(inLookback));
            }
            wasVoiced = isVoiced;

            synthCountdown -= 1.0;
            while (synthCountdown <= 0.0)
            {
                const double pIn = isVoiced
                    ? std::clamp(sampleRate / std::max(65.0, detectedHz), sampleRate / 1000.0, sampleRate / 65.0)
                    : (sampleRate / 150.0);
                const double pOut = std::clamp(pIn / std::clamp(ratio, 0.45, 2.25), 16.0, static_cast<double>(outLookback - 16));

                const double nominalSample = totalSamples - static_cast<double>(inLookback);
                double analysisCenter = static_cast<double>(ringWritePos - inLookback);
                double epochShift = 0.0;
                if (isVoiced)
                {
                    const double diff = nominalSample - lastEpochSample;
                    const double periods = std::round(diff / pIn);
                    const double candidateEpoch = lastEpochSample + periods * pIn;
                    const double candidateCenter = static_cast<double>(ringWritePos - inLookback) + (candidateEpoch - nominalSample);
                    const double maxEpochShift = std::min(0.95 * pIn, static_cast<double>(inLookback) * 0.45);
                    const double gciDelta = refineGciOffset(candidateCenter, pIn, std::min(0.45 * pIn, maxEpochShift));

                    epochShift = std::clamp((candidateEpoch + gciDelta) - nominalSample, -maxEpochShift, maxEpochShift);
                    lastEpochSample = nominalSample + epochShift;
                    analysisCenter = static_cast<double>(ringWritePos - inLookback) + epochShift;
                }
                else
                {
                    lastEpochSample = nominalSample;
                }

                // Lock analysis grain half-width to pIn (never max(pIn, pOut)) so downward shifts never swallow
                // two consecutive glottal pulses into one grain.
                const double maxHalfWByIn = std::max(32.0, (static_cast<double>(inLookback) - std::abs(epochShift) - 8.0) / std::max(1.0, formantRatio));
                const double maxHalfW = std::min(static_cast<double>(outLookback - 16), maxHalfWByIn);
                const double halfW = std::clamp(pIn, 32.0, std::max(32.0, maxHalfW));
                const int halfWi = static_cast<int>(std::floor(halfW));

                const int outCenter = ringWritePos;
                const double dTheta = nbundle::dsp::kPi / halfW;
                const double twoCosD = 2.0 * std::cos(dTheta);
                double cPrev2 = std::cos(static_cast<double>(-halfWi - 2) * dTheta);
                double cPrev1 = std::cos(static_cast<double>(-halfWi - 1) * dTheta);

                for (int k = -halfWi; k <= halfWi; ++k)
                {
                    const double cCurr = twoCosD * cPrev1 - cPrev2;
                    cPrev2 = cPrev1;
                    cPrev1 = cCurr;

                    const float w = 0.5f * (1.0f + static_cast<float>(cCurr));
                    const double readPos = analysisCenter + static_cast<double>(k) * formantRatio;
                    const int outIdx = (outCenter + k) & kRingMask;

                    winRing[static_cast<size_t>(outIdx)] += w;
                    outRing[static_cast<size_t>(outIdx)] += w * readCubic(readPos);
                }

                synthCountdown += pOut;
            }

            const int readOutIdx = (ringWritePos - outLookback) & kRingMask;
            const float wNorm = 1.0f / std::max(0.25f, winRing[static_cast<size_t>(readOutIdx)]);
            const float wet = outRing[static_cast<size_t>(readOutIdx)] * wNorm;
            outRing[static_cast<size_t>(readOutIdx)] = 0.0f;
            winRing[static_cast<size_t>(readOutIdx)] = 0.0f;

            ringWritePos = (ringWritePos + 1) & kRingMask;
            totalSamples += 1.0;

            return dcBlocker.process(static_cast<double>(wet));
        }
    };

    struct VoiceEngine
    {
        DelayLine microDelay;
        GranularPitchShifter shifter;
        DelayLine granularAlignDelay;
        PsolaPitchShifter psola;
        std::array<AllpassStage, kAllpassStages> allpass;
        nbundle::dsp::Biquad64 formantLow;
        nbundle::dsp::Biquad64 formantHigh;
        double lfoPhase { 0.0 };
        double lfoRateHz { 0.25 };
        double cachedLfo { 0.0 };
        double smoothedDelaySamples { 48.0 };
        double smoothedCents { 0.0 };
        double smoothedPan { 0.0 };
        double smoothedTrimLin { 1.0 };
        double smoothedFormantSt { 0.0 };
        double cachedRatio { 1.0 };
        double cachedFormantRatio { 1.0 };
        double cachedPanCos { 0.70710678 };
        double cachedPanSin { 0.70710678 };
        double psolaBlend { 0.0 };
        double env { 0.0 };
    };

    void runYinDetection() noexcept;
    static void computeDiatonicCents(int harmonyMode, int harmKey, int harmScale,
                                     double detectedHz, int& lastMidiRef, double& outL, double& outR) noexcept;

    struct CachedParams
    {
        nbundle::dsp::CachedParam power, voices, harmonyMode, harmKey, harmScale;
        nbundle::dsp::CachedParam detune, delaySpread, preDelay, preSync, preSyncDiv;
        nbundle::dsp::CachedParam modulation, formantSpread, formantLock, width, lowMonoFreq;
        nbundle::dsp::CachedParam hpf, lpf, duck, sibGuard, mix, killDry, output;
        std::array<nbundle::dsp::CachedParam, kNumVoices> voicePan;
        std::array<nbundle::dsp::CachedParam, kNumVoices> voiceTrim;
    } cachedParams;
    bool paramsBound { false };

    double sr { 48000.0 };
    DelayLine preDelayLineL, preDelayLineR;
    DelayLine dryAlignL, dryAlignR;
    int totalLatencySamples { 2304 };
    int granularAlignSamples { 1124 };
    int controlCounter { 0 };
    double smoothedPreDelaySamples { 0.0 };
    double duckEnv { 0.0 };
    double smoothedDuckNorm { 0.0 };

    // Shared 2x-decimated YIN pitch tracker with 70 Hz HPF + anti-aliasing LPF
    static constexpr int kYinRingSize = 4096;
    static constexpr int kYinRingMask = kYinRingSize - 1;
    std::vector<float> yinInputBuf;
    std::vector<float> yinWorkBuf;
    std::vector<float> yinDiffBuf;
    std::vector<float> yinCmndfBuf;
    nbundle::dsp::Biquad64 yinPreHpf;
    nbundle::dsp::Biquad64 yinPreLpf;
    int yinWritePos { 0 };
    int yinHopSize { 256 };
    int yinHopCounter { 0 };
    int yinWindowSize { 384 };
    int yinMinTau { 20 };
    int yinMaxTau { 400 };
    double yinSr { 24000.0 };
    int yinDecimPhase { 0 };
    double detectedHz { 180.0 };
    bool isVoiced { false };
    double lastDiatonicCentsL { 400.0 };
    double lastDiatonicCentsR { 400.0 };
    int lastDiatonicMidi { -1 };
    int lastHarmonyMode { 0 };
    int lastHarmKey { 0 };
    int lastHarmScale { 0 };

    // Wet Sibilance Guard (5-10 kHz HF + ZCR consonant detector)
    nbundle::dsp::Biquad64 sibBandpass;
    double sibFullEnv { 0.0 };
    double sibHfEnv { 0.0 };
    double sibZcrEnv { 0.0 };
    double sibPrevMono { 0.0 };
    double sibDuckState { 0.0 };
    double smoothedSibGuardNorm { 0.0 };

    std::array<VoiceEngine, kNumVoices> voices;

    nbundle::dsp::Biquad64 wetHpfL, wetHpfR;
    nbundle::dsp::Biquad64 wetLpfL, wetLpfR;
    nbundle::dsp::Biquad64 lowMonoLp1L, lowMonoLp2L, lowMonoHp1L, lowMonoHp2L;
    nbundle::dsp::Biquad64 lowMonoLp1R, lowMonoLp2R, lowMonoHp1R, lowMonoHp2R;
    double cachedHpf { -1.0 };
    double cachedLpf { -1.0 };
    double cachedLowMonoFreq { -1.0 };
    double cachedFormant { -999.0 };
    double smoothedLowMonoBlend { 0.0 };

    double bypassMix { 1.0 };
    double smoothedFourVoiceBlend { 1.0 };
    double smoothedWidth { 1.2 };
    double smoothedMix { 0.42 };
    double smoothedOutGain { 1.0 };

    double corrNum { 0.0 };
    double corrDenL { 1.0e-6 };
    double corrDenR { 1.0e-6 };

    std::atomic<float> mInLDb { -72.0f };
    std::atomic<float> mInRDb { -72.0f };
    std::atomic<float> mOutLDb { -72.0f };
    std::atomic<float> mOutRDb { -72.0f };
    std::atomic<float> mCorrelation { 1.0f };
    std::atomic<float> mDuckGrDb { 0.0f };
    std::atomic<float> mSibGrDb { 0.0f };
    std::atomic<float> mPreDelayMs { 0.0f };
    std::atomic<int> mActiveVoices { 4 };
    std::atomic<bool> mVocalLockActive { false };

    struct AtomicVoiceTelemetry
    {
        std::atomic<float> pan { 0.0f };
        std::atomic<float> cents { 0.0f };
        std::atomic<float> delayMs { 0.0f };
        std::atomic<float> formant { 0.0f };
        std::atomic<float> level { 0.0f };
        std::atomic<float> trimDb { 0.0f };
        std::atomic<bool> active { true };
    };
    std::array<AtomicVoiceTelemetry, kNumVoices> mVoices;

    std::array<std::atomic<float>, kScopePoints> scopeL {};
    std::array<std::atomic<float>, kScopePoints> scopeR {};
    std::atomic<int> scopeWriteIdx { 0 };
    int scopeDecimCounter { 0 };

    // Per-voice organic random-walk humanize drift (pitch & micro-timing)
    std::atomic<float> humanizeDriftAmt { 0.0f };
    std::array<uint32_t, kNumVoices> driftRng { 0x13579BDFu, 0x2468ACE0u, 0x9E3779B9u, 0x85EBCA6Bu };
    std::array<double, kNumVoices> driftPitchState {};
    std::array<double, kNumVoices> driftDelayState {};
};
} // namespace NDouble

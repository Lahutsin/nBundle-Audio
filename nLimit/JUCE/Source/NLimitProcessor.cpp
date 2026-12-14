#include "NLimitProcessor.h"
#include <algorithm>
#include <cmath>

namespace NLimit
{
namespace
{
inline float getParam(juce::AudioProcessorValueTreeState& state, const char* id, float defVal) noexcept
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return defVal;
}

inline float linToDb(float x) noexcept
{
    return 20.0f * std::log10(std::max(1.0e-5f, x));
}

inline float dbToLin(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

// Smooth ceiling soft-clipper for PUNCH / MODERN / AGGRESSIVE modes
inline float shapeCeiling(float x, float ceilingLin, float kneeRatio) noexcept
{
    const float ax = std::abs(x);
    if (kneeRatio <= 0.001f)
        return juce::jlimit(-ceilingLin, ceilingLin, x);

    const float thresh = ceilingLin * (1.0f - kneeRatio);
    if (ax <= thresh)
        return x;

    const float excess = (ax - thresh) / std::max(1.0e-6f, ceilingLin - thresh);
    const float shaped = thresh + (ceilingLin - thresh) * std::tanh(excess);
    const float clamped = std::min(ceilingLin, shaped);
    return (x >= 0.0f) ? clamped : -clamped;
}

// 4-point cubic Lagrange fractional delay lookup
inline float readDelayFractional(const std::vector<float>& buf, size_t mask, size_t writePos, float delaySamples) noexcept
{
    const float d = std::max(1.0f, delaySamples);
    const int iDelay = static_cast<int>(std::floor(d));
    const float frac = d - static_cast<float>(iDelay);

    const float y0 = buf[(writePos - static_cast<size_t>(iDelay - 1)) & mask];
    const float y1 = buf[(writePos - static_cast<size_t>(iDelay))     & mask];
    const float y2 = buf[(writePos - static_cast<size_t>(iDelay + 1)) & mask];
    const float y3 = buf[(writePos - static_cast<size_t>(iDelay + 2)) & mask];

    // Catmull-Rom cubic interpolation
    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}
} // namespace

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    maxBlockSize = static_cast<int>(std::max<juce::uint32>(64, spec.maximumBlockSize));

    // Pre-allocate stereo working & smoothed ceiling buffers (zero RT heap allocation)
    stereoWork.setSize(2, maxBlockSize, false, true, true);
    ceilWork.assign(static_cast<size_t>(maxBlockSize), dbToLin(-1.0f));

    for (int ch = 0; ch < 2; ++ch)
        dcBlocker[ch].prepare(sampleRate, 5.0);

    using OS = juce::dsp::Oversampling<float>;
    os2x = std::make_unique<OS>(2, 1, OS::filterHalfBandFIREquiripple, true);
    os4x = std::make_unique<OS>(2, 2, OS::filterHalfBandFIREquiripple, true);
    os8x = std::make_unique<OS>(2, 3, OS::filterHalfBandFIREquiripple, true);
    os2x->initProcessing(static_cast<size_t>(maxBlockSize));
    os4x->initProcessing(static_cast<size_t>(maxBlockSize));
    os8x->initProcessing(static_cast<size_t>(maxBlockSize));

    // Allocate lookahead delay for up to 12 ms @ 8x oversampling
    const size_t minOsDelay = static_cast<size_t>(std::ceil(sampleRate * 0.012 * 8.0)) + 128;
    size_t osCap = 256;
    while (osCap < minOsDelay) osCap <<= 1;
    osDelayMask = osCap - 1;
    for (int ch = 0; ch < 2; ++ch)
    {
        osDelayBuf[ch].assign(osCap, 0.0f);
        peakQueue[ch].allocate(osCap);
    }

    // Allocate base-rate dry delay for up to 20 ms + max OS latency
    const size_t minDryDelay = static_cast<size_t>(std::ceil(sampleRate * 0.025)) + 512;
    size_t dryCap = 256;
    while (dryCap < minDryDelay) dryCap <<= 1;
    dryDelayMask = dryCap - 1;
    for (int ch = 0; ch < 2; ++ch)
        dryDelayBuf[ch].assign(dryCap, 0.0f);
    dryGainDelayBuf.assign(dryCap, 1.0f);

    inputGainSmooth.reset(sampleRate, 0.015);
    ceilingSmooth.reset(sampleRate, 0.015);
    unityGainSmooth.reset(sampleRate, 0.08);
    inputGainSmooth.setCurrentAndTargetValue(1.0f);
    ceilingSmooth.setCurrentAndTargetValue(dbToLin(-1.0f));
    unityGainSmooth.setCurrentAndTargetValue(1.0f);

    ispReleaseCoeff = 1.0f - static_cast<float>(std::exp(-1.0 / (0.025 * sampleRate)));
    ditherSilenceThreshold = std::max(1, static_cast<int>(std::round(0.5 * sampleRate))); // 500 ms
    ditherGateStep = 1.0f / std::max(1.0f, static_cast<float>(std::round(0.005 * sampleRate))); // 5 ms fade

    lufsSamplesPerSubFrame = std::max(64, static_cast<int>(std::round(sampleRate * 0.010))); // 10 ms
    histSamplesPerFrame    = std::max(128, static_cast<int>(std::round(sampleRate * 0.016))); // ~60 Hz scrolling

    setupKWeightingFilters(sampleRate);
    reset();
}

void Processor::setupKWeightingFilters(double sr)
{
    // ITU-R BS.1770-4 Stage 1: High-shelf pre-filter (+4 dB above ~1681.97 Hz, Q = 0.7071752369554196)
    const double db = 3.999843853973347;
    const double f0 = 1681.974450955533;
    const double Q1 = 0.7071752369554196;
    const double K1 = std::tan(juce::MathConstants<double>::pi * f0 / sr);
    const double Vh = std::pow(10.0, db / 20.0);
    const double Vb = std::pow(Vh, 0.4996667741545416);
    const double a0_1 = 1.0 + K1 / Q1 + K1 * K1;

    Biquad s1;
    s1.b0 = (Vh + Vb * K1 / Q1 + K1 * K1) / a0_1;
    s1.b1 = 2.0 * (K1 * K1 - Vh) / a0_1;
    s1.b2 = (Vh - Vb * K1 / Q1 + K1 * K1) / a0_1;
    s1.a1 = 2.0 * (K1 * K1 - 1.0) / a0_1;
    s1.a2 = (1.0 - K1 / Q1 + K1 * K1) / a0_1;

    // ITU-R BS.1770-4 Stage 2: RLB High-pass (38.13547 Hz, Q = 0.5003270373238773)
    const double f2 = 38.13547087602444;
    const double Q2 = 0.5003270373238773;
    const double K2 = std::tan(juce::MathConstants<double>::pi * f2 / sr);
    const double a0_2 = 1.0 + K2 / Q2 + K2 * K2;

    Biquad s2;
    s2.b0 = 1.0 / a0_2;
    s2.b1 = -2.0 / a0_2;
    s2.b2 = 1.0 / a0_2;
    s2.a1 = 2.0 * (K2 * K2 - 1.0) / a0_2;
    s2.a2 = (1.0 - K2 / Q2 + K2 * K2) / a0_2;

    for (int ch = 0; ch < 2; ++ch)
    {
        kStage1Wet[ch] = s1;
        kStage2Wet[ch] = s2;
        kStage1Dry[ch] = s1;
        kStage2Dry[ch] = s2;
    }
}

void Processor::resetLimiterState()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill(osDelayBuf[ch].begin(), osDelayBuf[ch].end(), 0.0f);
        peakQueue[ch].reset();
        envDb[ch] = 0.0f;
        slowEnvDb[ch] = 0.0f;
        ispCatchFir[ch].reset();
    }
    ispCatchGain = 1.0f;
    osDelayWrite = 0;
    osSampleCounter = 0;
}

void Processor::reset()
{
    if (os2x) os2x->reset();
    if (os4x) os4x->reset();
    if (os8x) os8x->reset();
    lastEffectiveOsIdx = -1;

    resetLimiterState();

    for (int ch = 0; ch < 2; ++ch)
    {
        dcBlocker[ch].reset();
        std::fill(dryDelayBuf[ch].begin(), dryDelayBuf[ch].end(), 0.0f);
        tpMeterFir[ch].reset();
        kStage1Wet[ch].reset();
        kStage2Wet[ch].reset();
        kStage1Dry[ch].reset();
        kStage2Dry[ch].reset();
        ditherErr[ch].fill(0.0f);
    }
    std::fill(dryGainDelayBuf.begin(), dryGainDelayBuf.end(), 1.0f);
    dryDelayWrite = 0;
    dryLoudnessSq = 1.0e-8;
    wetLoudnessSq = 1.0e-8;
    unityGainSmooth.setCurrentAndTargetValue(1.0f);
    ditherSilenceSamples = 0;
    ditherGate = 1.0f;

    historyRing.fill({});
    historyWritePos.store(0, std::memory_order_relaxed);
    histSampleCount = 0;
    histInPeak = 0.0f;
    histOutPeak = 0.0f;
    histMinGrDb = 0.0f;

    resetMeters();
}

void Processor::resetMeters()
{
    lufsSubFrames.fill(0.0f);
    lufsSubFrameWrite = 0;
    lufsSubFrameSampleCount = 0;
    lufsSubFrameAccum = 0.0;
    lufsHopCounter = 0;
    intHistogram.fill(0);
    intTotalBlocks = 0;

    atomInL.store(-60.0f, std::memory_order_relaxed);
    atomInR.store(-60.0f, std::memory_order_relaxed);
    atomOutL.store(-60.0f, std::memory_order_relaxed);
    atomOutR.store(-60.0f, std::memory_order_relaxed);
    atomTpL.store(-60.0f, std::memory_order_relaxed);
    atomTpR.store(-60.0f, std::memory_order_relaxed);
    atomMaxTpL.store(-60.0f, std::memory_order_relaxed);
    atomMaxTpR.store(-60.0f, std::memory_order_relaxed);
    atomGrDb.store(0.0f, std::memory_order_relaxed);
    atomMaxGrDb.store(0.0f, std::memory_order_relaxed);
    atomLufsM.store(-70.0f, std::memory_order_relaxed);
    atomLufsS.store(-70.0f, std::memory_order_relaxed);
    atomLufsI.store(-70.0f, std::memory_order_relaxed);
    atomDrDb.store(0.0f, std::memory_order_relaxed);
}

void Processor::pushLufsFrame(float energySum) noexcept
{
    lufsSubFrames[static_cast<size_t>(lufsSubFrameWrite)] = energySum;
    lufsSubFrameWrite = (lufsSubFrameWrite + 1) % kShortTermSubFrames;

    // Momentary (last 40 sub-frames = 400 ms)
    double mSum = 0.0;
    for (int k = 0; k < kMomentarySubFrames; ++k)
    {
        const int idx = (lufsSubFrameWrite - 1 - k + kShortTermSubFrames) % kShortTermSubFrames;
        mSum += lufsSubFrames[static_cast<size_t>(idx)];
    }
    const double mMean = mSum / static_cast<double>(kMomentarySubFrames);
    const float lufsM = (mMean > 1.0e-10) ? static_cast<float>(-0.691 + 10.0 * std::log10(mMean)) : -70.0f;
    atomLufsM.store(juce::jlimit(-70.0f, 6.0f, lufsM), std::memory_order_relaxed);

    // Short-Term (all 300 sub-frames = 3000 ms)
    double sSum = 0.0;
    for (float v : lufsSubFrames)
        sSum += v;
    const double sMean = sSum / static_cast<double>(kShortTermSubFrames);
    const float lufsS = (sMean > 1.0e-10) ? static_cast<float>(-0.691 + 10.0 * std::log10(sMean)) : -70.0f;
    atomLufsS.store(juce::jlimit(-70.0f, 6.0f, lufsS), std::memory_order_relaxed);

    // Every 100 ms (10 sub-frames), update Integrated LUFS gated histogram
    if (++lufsHopCounter >= 10)
    {
        lufsHopCounter = 0;
        if (lufsM > -70.0f)
        {
            const int bin = juce::jlimit(0, kIntBins - 1, static_cast<int>(std::round((lufsM + 70.0f) * 10.0f)));
            intHistogram[static_cast<size_t>(bin)]++;
            intTotalBlocks++;

            // Pass 1: absolute gate (-70 LUFS) mean
            double absEnergy = 0.0;
            uint64_t absCount = 0;
            for (int b = 0; b < kIntBins; ++b)
            {
                const uint32_t c = intHistogram[static_cast<size_t>(b)];
                if (c > 0)
                {
                    const double lufsVal = -70.0 + 0.1 * static_cast<double>(b);
                    absEnergy += static_cast<double>(c) * std::pow(10.0, (lufsVal + 0.691) * 0.1);
                    absCount += c;
                }
            }
            if (absCount > 0)
            {
                const double ungatedLufs = -0.691 + 10.0 * std::log10(absEnergy / static_cast<double>(absCount));
                const double relGate = ungatedLufs - 10.0;
                const int minBin = juce::jlimit(0, kIntBins - 1, static_cast<int>(std::ceil((relGate + 70.0) * 10.0)));

                double relEnergy = 0.0;
                uint64_t relCount = 0;
                for (int b = minBin; b < kIntBins; ++b)
                {
                    const uint32_t c = intHistogram[static_cast<size_t>(b)];
                    if (c > 0)
                    {
                        const double lufsVal = -70.0 + 0.1 * static_cast<double>(b);
                        relEnergy += static_cast<double>(c) * std::pow(10.0, (lufsVal + 0.691) * 0.1);
                        relCount += c;
                    }
                }
                if (relCount > 0)
                {
                    const float lufsI = static_cast<float>(-0.691 + 10.0 * std::log10(relEnergy / static_cast<double>(relCount)));
                    atomLufsI.store(juce::jlimit(-70.0f, 6.0f, lufsI), std::memory_order_relaxed);
                }
            }
        }
    }
}

float Processor::nextTpdf(int ch, float lsb) noexcept
{
    auto nextU = [&](uint32_t& s) noexcept -> float {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s & 0x00FFFFFFu) * (1.0f / 16777216.0f);
    };
    const float r1 = nextU(rngState[ch]);
    const float r2 = nextU(rngState[ch]);
    return (r1 - r2) * lsb;
}

float Processor::applyDitherSample(int ch, float x, float lsb, float invLsb, int shapeMode, float gate) noexcept
{
    if (gate <= 0.0f)
    {
        ditherErr[ch].fill(0.0f);
        return x;
    }

    auto& e = ditherErr[ch];
    float fb = 0.0f;
    if (shapeMode == 1) // MILD: 2nd-order gentle F-weighted shaper H_n(z) = 1 - z^-1 + 0.5 z^-2
    {
        fb = 1.0f * e[0] - 0.5f * e[1];
    }
    else if (shapeMode == 2) // AGGRESSIVE: 3rd-order Lipshitz/Wannamaker F-weighted shaper
    {
        fb = 1.623f * e[0] - 0.982f * e[1] + 0.109f * e[2];
    }

    const float shapedIn = x - fb;
    const float dithered = shapedIn + nextTpdf(ch, lsb);
    const float quantized = juce::jlimit(-1.0f, 1.0f, std::round(dithered * invLsb) * lsb);

    const float err = juce::jlimit(-4.0f * lsb, 4.0f * lsb, quantized - shapedIn);
    e[2] = e[1];
    e[1] = e[0];
    e[0] = (shapeMode > 0) ? err : 0.0f;

    return (gate >= 1.0f) ? quantized : (x + gate * (quantized - x));
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples == 0 || numCh == 0)
        return;

    const bool  powerOn         = getParam(state, params::limitIn, 1.0f) > 0.5f;
    const int   algoIdx         = juce::jlimit(0, params::kAlgoCount - 1, static_cast<int>(std::lround(getParam(state, params::algorithm, 0.0f))));
    const float inGainDb        = getParam(state, params::inputGain, 0.0f);
    const float ceilingDb       = getParam(state, params::ceiling, -1.0f);
    const float lookaheadMs     = getParam(state, params::lookahead, 2.0f);
    const float attackMs        = getParam(state, params::attack, 1.0f);
    const float releaseMs       = getParam(state, params::release, 120.0f);
    const bool  autoRel         = getParam(state, params::autoRelease, 1.0f) > 0.5f;
    const float relLinkNorm     = juce::jlimit(0.0f, 1.0f, getParam(state, params::channelLink, 100.0f) * 0.01f);
    const float transLinkNorm   = juce::jlimit(0.0f, 1.0f, getParam(state, params::transientLink, 100.0f) * 0.01f);
    const float punchNorm       = juce::jlimit(0.0f, 1.0f, getParam(state, params::punch, 25.0f) * 0.01f);
    const bool  truePeakOn      = getParam(state, params::truePeak, 1.0f) > 0.5f;
    const int   ditherMode      = juce::jlimit(0, params::kDitherCount - 1, static_cast<int>(std::lround(getParam(state, params::dither, 0.0f))));
    const int   ditherShapeMode = juce::jlimit(0, params::kDitherShapeCount - 1, static_cast<int>(std::lround(getParam(state, params::ditherShape, 0.0f))));
    const bool  unityOn         = getParam(state, params::unity, 0.0f) > 0.5f;
    const bool  deltaOn         = getParam(state, params::delta, 0.0f) > 0.5f;
    const int   userOsIdx       = juce::jlimit(0, params::kOsCount - 1, static_cast<int>(std::lround(getParam(state, params::oversampling, 2.0f))));

    // Safety fallback only if a host exceeds declared maximumBlockSize
    if (numSamples > stereoWork.getNumSamples())
        stereoWork.setSize(2, numSamples, false, false, true);
    if (static_cast<size_t>(numSamples) > ceilWork.size())
        ceilWork.resize(static_cast<size_t>(numSamples), dbToLin(ceilingDb));

    // When True Peak ISP is enabled, enforce at least 4x oversampling internally
    const int effectiveOsIdx = truePeakOn ? std::max(userOsIdx, 2) : userOsIdx;
    const int osFactor = 1 << effectiveOsIdx;
    atomEffectiveOs.store(osFactor, std::memory_order_relaxed);

    if (effectiveOsIdx != lastEffectiveOsIdx)
    {
        if (os2x) os2x->reset();
        if (os4x) os4x->reset();
        if (os8x) os8x->reset();
        resetLimiterState();
        lastEffectiveOsIdx = effectiveOsIdx;
    }

    juce::dsp::Oversampling<float>* activeOs = nullptr;
    if (effectiveOsIdx == 1) activeOs = os2x.get();
    else if (effectiveOsIdx == 2) activeOs = os4x.get();
    else if (effectiveOsIdx == 3) activeOs = os8x.get();

    const int lookaheadBase = std::max(1, static_cast<int>(std::round(lookaheadMs * 0.001 * sampleRate)));
    const float osLatencyBase = activeOs ? activeOs->getLatencyInSamples() : 0.0f;
    const float totalLatencyFloat = osLatencyBase + static_cast<float>(lookaheadBase);
    currentLatencySamples.store(static_cast<int>(std::lround(totalLatencyFloat)), std::memory_order_relaxed);

    // Measure raw input peaks and prepare pre-limiter buffers
    float blkInPeakL = 0.0f;
    float blkInPeakR = 0.0f;
    const float* inL = buffer.getReadPointer(0);
    const float* inR = (numCh > 1) ? buffer.getReadPointer(1) : inL;

    const size_t dryWriteStart = dryDelayWrite;

    if (!powerOn)
    {
        // True bypass (maintain latency alignment when bypassed for seamless A/B)
        for (int i = 0; i < numSamples; ++i)
        {
            const float xL = inL[i];
            const float xR = inR[i];
            blkInPeakL = std::max(blkInPeakL, std::abs(xL));
            blkInPeakR = std::max(blkInPeakR, std::abs(xR));
            dryDelayBuf[0][dryDelayWrite] = xL;
            dryDelayBuf[1][dryDelayWrite] = xR;
            dryGainDelayBuf[dryDelayWrite] = 1.0f;
            dryDelayWrite = (dryDelayWrite + 1) & dryDelayMask;
        }

        inputGainSmooth.setTargetValue(dbToLin(inGainDb));
        inputGainSmooth.skip(numSamples);
        ceilingSmooth.setTargetValue(dbToLin(ceilingDb));
        ceilingSmooth.skip(numSamples);

        float* outL = buffer.getWritePointer(0);
        float* outR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
        size_t wPos = dryWriteStart;
        for (int i = 0; i < numSamples; ++i)
        {
            const float dL = readDelayFractional(dryDelayBuf[0], dryDelayMask, wPos, totalLatencyFloat);
            const float dR = readDelayFractional(dryDelayBuf[1], dryDelayMask, wPos, totalLatencyFloat);
            outL[i] = dL;
            if (outR) outR[i] = dR;
            wPos = (wPos + 1) & dryDelayMask;
        }
        atomInL.store(linToDb(blkInPeakL), std::memory_order_relaxed);
        atomInR.store(linToDb(blkInPeakR), std::memory_order_relaxed);
        atomOutL.store(linToDb(blkInPeakL), std::memory_order_relaxed);
        atomOutR.store(linToDb(blkInPeakR), std::memory_order_relaxed);
        atomGrDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    // Apply subtle 5 Hz DC blocker, record dry + gain into latency-aligned buffers, and apply smoothed Input Gain
    inputGainSmooth.setTargetValue(dbToLin(inGainDb));
    ceilingSmooth.setTargetValue(dbToLin(ceilingDb));
    {
        float* wL = stereoWork.getWritePointer(0);
        float* wR = stereoWork.getWritePointer(1);
        for (int i = 0; i < numSamples; ++i)
        {
            const float rawL = inL[i];
            const float rawR = inR[i];
            blkInPeakL = std::max(blkInPeakL, std::abs(rawL));
            blkInPeakR = std::max(blkInPeakR, std::abs(rawR));

            const float cleanL = static_cast<float>(dcBlocker[0].process(static_cast<double>(rawL)));
            const float cleanR = static_cast<float>(dcBlocker[1].process(static_cast<double>(rawR)));

            const float g = inputGainSmooth.getNextValue();
            ceilWork[static_cast<size_t>(i)] = ceilingSmooth.getNextValue();

            dryDelayBuf[0][dryDelayWrite] = cleanL;
            dryDelayBuf[1][dryDelayWrite] = cleanR;
            dryGainDelayBuf[dryDelayWrite] = g;
            dryDelayWrite = (dryDelayWrite + 1) & dryDelayMask;

            wL[i] = cleanL * g;
            wR[i] = cleanR * g;
        }
    }

    // Algorithm characteristics
    float algoAtkScale   = 1.0f;
    float algoRelScale   = 1.0f;
    float algoKneeMax    = 0.0f;
    float algoFastRelMul = 0.25f;
    float algoSafetyDb   = truePeakOn ? -0.04f : -0.005f;

    switch (algoIdx)
    {
        case 0: // TRANSPARENT
            algoAtkScale   = 0.55f;
            algoRelScale   = 1.0f;
            algoKneeMax    = 0.03f * punchNorm;
            algoFastRelMul = 0.28f;
            break;
        case 1: // PUNCH
            algoAtkScale   = 1.0f;
            algoRelScale   = 0.78f;
            algoKneeMax    = 0.16f * (0.25f + 0.75f * punchNorm);
            algoFastRelMul = 0.20f;
            break;
        case 2: // MODERN
            algoAtkScale   = 0.70f;
            algoRelScale   = 0.85f;
            algoKneeMax    = 0.12f * (0.30f + 0.70f * punchNorm);
            algoFastRelMul = 0.22f;
            break;
        case 3: // AGGRESSIVE
            algoAtkScale   = 0.90f;
            algoRelScale   = 0.62f;
            algoKneeMax    = 0.22f * (0.35f + 0.65f * punchNorm);
            algoFastRelMul = 0.16f;
            break;
        case 4: // SAFE
        default:
            algoAtkScale   = 0.45f;
            algoRelScale   = 1.35f;
            algoKneeMax    = 0.0f;
            algoFastRelMul = 0.35f;
            algoSafetyDb   = truePeakOn ? -0.06f : -0.01f;
            break;
    }

    const double osRate = sampleRate * static_cast<double>(osFactor);
    const size_t lookaheadOs = static_cast<size_t>(lookaheadBase * osFactor);
    const float safetyLin = dbToLin(algoSafetyDb);

    // Attack time: bounded by lookahead so lookahead ramp completes before peak arrives
    const float effAtkMs = std::max(0.05f, std::min(lookaheadMs * algoAtkScale, attackMs));
    const float atkCoeff = static_cast<float>(std::exp(-1.0 / (std::max(0.04e-3, static_cast<double>(effAtkMs) * 0.001 * 0.35) * osRate)));

    const float baseRelMs = std::max(10.0f, releaseMs * algoRelScale);
    const float fastRelMs = std::max(8.0f, baseRelMs * algoFastRelMul);
    const float slowRelCoeff = static_cast<float>(std::exp(-1.0 / (static_cast<double>(baseRelMs) * 0.001 * osRate)));
    const float fastRelCoeff = static_cast<float>(std::exp(-1.0 / (static_cast<double>(fastRelMs) * 0.001 * osRate)));
    const float programCoeff = static_cast<float>(std::exp(-1.0 / (0.35 * osRate)));

    float blkMinGrDb = 0.0f;

    auto runLimiterCore = [&](juce::dsp::AudioBlock<float>& osBlock)
    {
        const size_t osSamples = osBlock.getNumSamples();
        float* ptrL = osBlock.getChannelPointer(0);
        float* ptrR = osBlock.getChannelPointer(1);

        for (size_t i = 0; i < osSamples; ++i)
        {
            const size_t baseIdx = std::min(static_cast<size_t>(numSamples - 1), i / static_cast<size_t>(osFactor));
            const float ceilTargetLin = ceilWork[baseIdx] * safetyLin;

            const float xL = ptrL[i];
            const float xR = ptrR[i];

            // Write incoming oversampled audio to lookahead delay line
            osDelayBuf[0][osDelayWrite] = xL;
            osDelayBuf[1][osDelayWrite] = xR;

            // Transient detection linking (separate from release link)
            const float pL = std::abs(xL);
            const float pR = std::abs(xR);
            const float pMax = std::max(pL, pR);

            const float detL = pL * (1.0f - transLinkNorm) + pMax * transLinkNorm;
            const float detR = pR * (1.0f - transLinkNorm) + pMax * transLinkNorm;

            peakQueue[0].push(osSampleCounter, detL, static_cast<uint64_t>(lookaheadOs));
            peakQueue[1].push(osSampleCounter, detR, static_cast<uint64_t>(lookaheadOs));

            const float winPk[2] = { peakQueue[0].maxVal(), peakQueue[1].maxVal() };

            // Delayed audio exiting lookahead buffer
            const size_t readIdx = (osDelayWrite - lookaheadOs) & osDelayMask;
            const float del[2] = { osDelayBuf[0][readIdx], osDelayBuf[1][readIdx] };

            float targetGrDb[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < 2; ++ch)
            {
                targetGrDb[ch] = (winPk[ch] > ceilTargetLin)
                    ? (20.0f * std::log10(ceilTargetLin / std::max(1.0e-7f, winPk[ch])))
                    : 0.0f;

                // Track program density for dual-stage auto release
                slowEnvDb[ch] = targetGrDb[ch] + programCoeff * (slowEnvDb[ch] - targetGrDb[ch]);
            }

            const float linkedSlow = std::min(slowEnvDb[0], slowEnvDb[1]);
            bool isReleasing[2] = { false, false };
            float relCoeffUsed[2] = { slowRelCoeff, slowRelCoeff };

            for (int ch = 0; ch < 2; ++ch)
            {
                if (targetGrDb[ch] < envDb[ch])
                {
                    envDb[ch] = targetGrDb[ch] + atkCoeff * (envDb[ch] - targetGrDb[ch]);
                }
                else
                {
                    isReleasing[ch] = true;
                    float relC = slowRelCoeff;
                    if (autoRel)
                    {
                        const float effSlow = slowEnvDb[ch] * (1.0f - relLinkNorm) + linkedSlow * relLinkNorm;
                        const float density = juce::jlimit(0.0f, 1.0f, -effSlow / 6.0f);
                        relC = fastRelCoeff + density * (slowRelCoeff - fastRelCoeff);
                    }
                    relCoeffUsed[ch] = relC;
                    envDb[ch] = targetGrDb[ch] + relC * (envDb[ch] - targetGrDb[ch]);
                }
            }

            // Release Link: smoothly couple releasing channels without crushing unlinked transients
            if (relLinkNorm > 0.0f)
            {
                const float minEnv = std::min(envDb[0], envDb[1]);
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (isReleasing[ch] && envDb[ch] > minEnv)
                        envDb[ch] += (1.0f - relCoeffUsed[ch]) * relLinkNorm * (minEnv - envDb[ch]);
                }
            }

            float out[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < 2; ++ch)
            {
                const float gainLin = dbToLin(envDb[ch]);
                float y = del[ch] * gainLin;

                if (std::abs(y) > ceilTargetLin)
                    y = shapeCeiling(y, ceilTargetLin, algoKneeMax);

                out[ch] = y;
                blkMinGrDb = std::min(blkMinGrDb, envDb[ch]);
            }

            ptrL[i] = out[0];
            ptrR[i] = out[1];

            osDelayWrite = (osDelayWrite + 1) & osDelayMask;
            ++osSampleCounter;
        }
    };

    auto baseBlock = juce::dsp::AudioBlock<float>(stereoWork).getSubBlock(0, static_cast<size_t>(numSamples));
    if (activeOs != nullptr)
    {
        auto osBlock = activeOs->processSamplesUp(baseBlock);
        runLimiterCore(osBlock);
        activeOs->processSamplesDown(baseBlock);
    }
    else
    {
        runLimiterCore(baseBlock);
    }

    // Post-limiting base-rate stage: smooth ISP micro-gain catch, UNITY, DELTA, shaped dither, LUFS & True Peak metering
    float* wL = stereoWork.getWritePointer(0);
    float* wR = stereoWork.getWritePointer(1);
    float* outL = buffer.getWritePointer(0);
    float* outR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    const float lsb = (ditherMode == 1) ? (1.0f / 32768.0f)
                    : (ditherMode == 2) ? (1.0f / 8388608.0f)
                                        : 0.0f;
    const float invLsb = (ditherMode == 1) ? 32768.0f
                       : (ditherMode == 2) ? 8388608.0f
                                           : 0.0f;

    const double rmsAlpha = 1.0 - std::exp(-1.0 / (0.30 * sampleRate));

    float blkOutPeakL = 0.0f;
    float blkOutPeakR = 0.0f;
    float blkTpL = 0.0f;
    float blkTpR = 0.0f;

    size_t wPos = dryWriteStart;
    for (int i = 0; i < numSamples; ++i)
    {
        const float hardCeilLin = ceilWork[static_cast<size_t>(i)];

        // Smooth micro-gain ISP safety catch (zero 1x hard-clip aliasing after FIR downsampling)
        const float instPk = std::max(std::abs(wL[i]), std::abs(wR[i]));
        float reqGain = (instPk > hardCeilLin) ? (hardCeilLin / std::max(1.0e-7f, instPk)) : 1.0f;
        if (truePeakOn)
        {
            const float preTpL = static_cast<float>(ispCatchFir[0].processSample(static_cast<double>(wL[i])));
            const float preTpR = static_cast<float>(ispCatchFir[1].processSample(static_cast<double>(wR[i])));
            const float preTp  = std::max(preTpL, preTpR);
            if (preTp > hardCeilLin)
                reqGain = std::min(reqGain, hardCeilLin / std::max(1.0e-7f, preTp));
        }
        if (reqGain < ispCatchGain)
            ispCatchGain = reqGain;
        else
            ispCatchGain += ispReleaseCoeff * (1.0f - ispCatchGain);
        if (ispCatchGain > 0.99995f)
            ispCatchGain = 1.0f;

        const float yL = wL[i] * ispCatchGain;
        const float yR = wR[i] * ispCatchGain;

        // Latency-aligned dry signal & smoothed input gain
        const float dL = readDelayFractional(dryDelayBuf[0], dryDelayMask, wPos, totalLatencyFloat);
        const float dR = readDelayFractional(dryDelayBuf[1], dryDelayMask, wPos, totalLatencyFloat);
        const float dGain = readDelayFractional(dryGainDelayBuf, dryDelayMask, wPos, totalLatencyFloat);
        wPos = (wPos + 1) & dryDelayMask;

        // K-weighted signals for LUFS & Unity auto-match
        const double kwWetL = kStage2Wet[0].process(kStage1Wet[0].process(static_cast<double>(yL)));
        const double kwWetR = kStage2Wet[1].process(kStage1Wet[1].process(static_cast<double>(yR)));
        const double kwDryL = kStage2Dry[0].process(kStage1Dry[0].process(static_cast<double>(dL)));
        const double kwDryR = kStage2Dry[1].process(kStage1Dry[1].process(static_cast<double>(dR)));

        const double wetEnergy = kwWetL * kwWetL + kwWetR * kwWetR;
        const double dryEnergy = kwDryL * kwDryL + kwDryR * kwDryR;

        // Update Unity loudness trackers when signal is active (> -55 dBFS)
        if (dryEnergy > 3.0e-6)
        {
            dryLoudnessSq += rmsAlpha * (dryEnergy - dryLoudnessSq);
            wetLoudnessSq += rmsAlpha * (wetEnergy - wetLoudnessSq);
        }

        // Accumulate LUFS 10 ms sub-frame (on limited output)
        lufsSubFrameAccum += wetEnergy;
        if (++lufsSubFrameSampleCount >= lufsSamplesPerSubFrame)
        {
            const float meanEnergy = static_cast<float>(lufsSubFrameAccum / static_cast<double>(lufsSubFrameSampleCount));
            pushLufsFrame(meanEnergy);
            lufsSubFrameAccum = 0.0;
            lufsSubFrameSampleCount = 0;
        }

        // Measure ITU-R BS.1770-4 4x FIR True Peak of limited output
        const float tpL = static_cast<float>(tpMeterFir[0].processSample(static_cast<double>(yL)));
        const float tpR = static_cast<float>(tpMeterFir[1].processSample(static_cast<double>(yR)));
        blkTpL = std::max(blkTpL, tpL);
        blkTpR = std::max(blkTpR, tpR);
        blkOutPeakL = std::max(blkOutPeakL, std::abs(yL));
        blkOutPeakR = std::max(blkOutPeakR, std::abs(yR));

        // Scrolling OLED history accumulation
        histInPeak  = std::max(histInPeak,  std::max(std::abs(dL), std::abs(dR)));
        histOutPeak = std::max(histOutPeak, std::max(std::abs(yL), std::abs(yR)));
        histMinGrDb = std::min(histMinGrDb, blkMinGrDb);
        if (++histSampleCount >= histSamplesPerFrame)
        {
            const int wp = historyWritePos.load(std::memory_order_relaxed);
            historyRing[static_cast<size_t>(wp)] = {
                linToDb(histInPeak),
                linToDb(histOutPeak),
                histMinGrDb
            };
            historyWritePos.store((wp + 1) % kHistorySize, std::memory_order_release);
            histSampleCount = 0;
            histInPeak = 0.0f;
            histOutPeak = 0.0f;
            histMinGrDb = 0.0f;
        }

        // Compute Unity auto-match gain
        float targetUnityLin = 1.0f;
        if (unityOn)
        {
            const float ratio = static_cast<float>(std::sqrt(std::max(1.0e-10, dryLoudnessSq) / std::max(1.0e-10, wetLoudnessSq)));
            targetUnityLin = juce::jlimit(dbToLin(-24.0f), dbToLin(6.0f), ratio);
        }
        unityGainSmooth.setTargetValue(targetUnityLin);
        const float uGain = unityGainSmooth.getNextValue();

        // Output routing: DELTA (isolates limiter GR only) vs Normal (with optional UNITY + Noise-Shaped Dither & Auto-Blanking)
        if (deltaOn)
        {
            outL[i] = yL - dL * dGain;
            if (outR) outR[i] = yR - dR * dGain;
        }
        else
        {
            float finL = yL * uGain;
            float finR = yR * uGain;
            if (lsb > 0.0f)
            {
                if (std::abs(finL) < 1.0e-6f && std::abs(finR) < 1.0e-6f)
                {
                    if (ditherSilenceSamples <= ditherSilenceThreshold)
                        ++ditherSilenceSamples;
                }
                else
                {
                    ditherSilenceSamples = 0;
                }

                const float targetGate = (ditherSilenceSamples > ditherSilenceThreshold) ? 0.0f : 1.0f;
                if (ditherGate < targetGate)
                    ditherGate = std::min(1.0f, ditherGate + ditherGateStep);
                else if (ditherGate > targetGate)
                    ditherGate = std::max(0.0f, ditherGate - ditherGateStep);

                finL = applyDitherSample(0, finL, lsb, invLsb, ditherShapeMode, ditherGate);
                finR = applyDitherSample(1, finR, lsb, invLsb, ditherShapeMode, ditherGate);
            }
            outL[i] = finL;
            if (outR) outR[i] = finR;
        }
    }

    // Store atomic meter values
    const float tpDbL = linToDb(blkTpL);
    const float tpDbR = linToDb(blkTpR);
    atomInL.store(linToDb(blkInPeakL), std::memory_order_relaxed);
    atomInR.store(linToDb(blkInPeakR), std::memory_order_relaxed);
    atomOutL.store(linToDb(blkOutPeakL), std::memory_order_relaxed);
    atomOutR.store(linToDb(blkOutPeakR), std::memory_order_relaxed);
    atomTpL.store(tpDbL, std::memory_order_relaxed);
    atomTpR.store(tpDbR, std::memory_order_relaxed);

    if (tpDbL > atomMaxTpL.load(std::memory_order_relaxed))
        atomMaxTpL.store(tpDbL, std::memory_order_relaxed);
    if (tpDbR > atomMaxTpR.load(std::memory_order_relaxed))
        atomMaxTpR.store(tpDbR, std::memory_order_relaxed);

    atomGrDb.store(blkMinGrDb, std::memory_order_relaxed);
    if (blkMinGrDb < atomMaxGrDb.load(std::memory_order_relaxed))
        atomMaxGrDb.store(blkMinGrDb, std::memory_order_relaxed);

    const float stLufs = atomLufsS.load(std::memory_order_relaxed);
    const float tpMax = std::max(tpDbL, tpDbR);
    const float dr = (stLufs > -65.0f && tpMax > -55.0f) ? juce::jlimit(0.0f, 30.0f, tpMax - stLufs) : 0.0f;
    atomDrDb.store(dr, std::memory_order_relaxed);
    atomUnityDb.store(linToDb(unityGainSmooth.getCurrentValue()), std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inPeakDbL      = atomInL.load(std::memory_order_relaxed);
    m.inPeakDbR      = atomInR.load(std::memory_order_relaxed);
    m.outPeakDbL     = atomOutL.load(std::memory_order_relaxed);
    m.outPeakDbR     = atomOutR.load(std::memory_order_relaxed);
    m.truePeakDbL    = atomTpL.load(std::memory_order_relaxed);
    m.truePeakDbR    = atomTpR.load(std::memory_order_relaxed);
    m.maxTruePeakL   = atomMaxTpL.load(std::memory_order_relaxed);
    m.maxTruePeakR   = atomMaxTpR.load(std::memory_order_relaxed);
    m.grDb           = atomGrDb.load(std::memory_order_relaxed);
    m.maxGrDb        = atomMaxGrDb.load(std::memory_order_relaxed);
    m.lufsMomentary  = atomLufsM.load(std::memory_order_relaxed);
    m.lufsShortTerm  = atomLufsS.load(std::memory_order_relaxed);
    m.lufsIntegrated = atomLufsI.load(std::memory_order_relaxed);
    m.dynamicRangeDb = atomDrDb.load(std::memory_order_relaxed);
    m.unityTrimDb    = atomUnityDb.load(std::memory_order_relaxed);
    m.latencySamples = currentLatencySamples.load(std::memory_order_relaxed);
    m.effectiveOs    = atomEffectiveOs.load(std::memory_order_relaxed);
    return m;
}

void Processor::copyHistory(std::array<HistoryFrame, kHistorySize>& dest) const noexcept
{
    const int wp = historyWritePos.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
    {
        const int idx = (wp + i) % kHistorySize;
        dest[static_cast<size_t>(i)] = historyRing[static_cast<size_t>(idx)];
    }
}
} // namespace NLimit

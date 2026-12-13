#include "NTraShaperProcessor.h"
#include <algorithm>

namespace NTraShaper
{
namespace
{
inline double msToCoeff(double ms, double sr) noexcept
{
    const double safeMs = std::max(0.05, ms);
    return std::exp(-1.0 / (safeMs * 0.001 * std::max(8000.0, sr)));
}
} // namespace

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);

    smoothGainAttCoeff = msToCoeff(0.6, sr);
    smoothGainRelCoeff = msToCoeff(4.5, sr);
    kwRmsCoeff = msToCoeff(300.0, sr);
    autoGainSmoothCoeff = msToCoeff(150.0, sr);

    scopeHopSamples = std::max(64, static_cast<int>(std::round(sr * 0.00333))); // ~3.33 ms per column (~0.85 s history)

    const double rampSec = 0.015;
    powerSmooth.reset(sr, rampSec);
    modeBlendSmooth.reset(sr, rampSec);
    lowXoverSmooth.reset(sr, 0.020);
    highXoverSmooth.reset(sr, 0.020);
    speedSmooth.reset(sr, rampSec);
    mixSmooth.reset(sr, rampSec);
    outputSmooth.reset(sr, rampSec);
    deltaSmooth.reset(sr, rampSec);
    softClipSmooth.reset(sr, rampSec);
    autoGainSmooth.reset(sr, rampSec);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        attackSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        sustainSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        bandGainSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        bandActiveSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        dcBlocker[static_cast<size_t>(ch)].prepare(sr, 5.0);
        kwIn[static_cast<size_t>(ch)].prepare(sr);
        kwOut[static_cast<size_t>(ch)].prepare(sr);
    }

    lastLowXoverHz = -1.0;
    lastHighXoverHz = -1.0;

    lookaheadSamples = std::max(1, static_cast<int>(std::round(sr * 0.0015)));
    int cap = 1;
    while (cap <= lookaheadSamples + 4)
        cap <<= 1;
    delayCap = cap;
    delayMask = cap - 1;
    delayRing.assign(static_cast<size_t>(delayCap * kDelayChannels), 0.0);
    delayWritePos = 0;

    reset();
}

void Processor::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        xover[static_cast<size_t>(ch)].reset();
        softClipper[static_cast<size_t>(ch)].reset();
        dcBlocker[static_cast<size_t>(ch)].reset();
        kwIn[static_cast<size_t>(ch)].reset();
        kwOut[static_cast<size_t>(ch)].reset();
    }

    for (auto& d : bandDet)
        d.reset();
    fullbandDet.reset();

    kwInMs = 1.0e-7;
    kwOutMs = 1.0e-7;
    currentAutoGainLin = 1.0;
    firstBlock = true;

    std::fill(delayRing.begin(), delayRing.end(), 0.0);
    delayWritePos = 0;

    scopeRing.fill(ScopeFrame {});
    scopeWritePos.store(0, std::memory_order_relaxed);
    scopeSampleCounter = 0;
    accumInPeak = accumOutPeak = 0.0f;
    accumAttDb = accumSusDb = accumTotalDb = 0.0f;

    meterInDbL.store(-60.0f, std::memory_order_relaxed);
    meterInDbR.store(-60.0f, std::memory_order_relaxed);
    meterOutDbL.store(-60.0f, std::memory_order_relaxed);
    meterOutDbR.store(-60.0f, std::memory_order_relaxed);
    meterGainModDb.store(0.0f, std::memory_order_relaxed);
    meterAutoGainDb.store(0.0f, std::memory_order_relaxed);
    for (auto& m : meterBandGainDb)
        m.store(0.0f, std::memory_order_relaxed);
    meterClipActive.store(false, std::memory_order_relaxed);
}

Processor::EnvCoeffs Processor::computeEnvCoeffs(double speed01, int bandIndex, bool multiband) const noexcept
{
    // Higher speed (1.0) -> tighter, faster transient tracking (0.5x time constants)
    // Lower speed  (0.0) -> broader, smoother tracking (1.8x time constants)
    const double speedScale = 1.8 - 1.3 * std::clamp(speed01, 0.0, 1.0);
    double bandScale = 1.0;
    if (multiband)
    {
        if (bandIndex == 0) bandScale = 1.35;      // Low band: fuller weight
        else if (bandIndex == 2) bandScale = 0.72; // High band: crisp stick/air attack
    }

    const double s = speedScale * bandScale;
    EnvCoeffs c;
    c.fastAtt = msToCoeff(0.45 * s, sr);
    c.fastRel = msToCoeff(16.0 * s, sr);
    c.medAtt  = msToCoeff(16.0 * s, sr);
    c.medRel  = msToCoeff(85.0 * s, sr);
    c.slowAtt = msToCoeff(55.0 * s, sr);
    c.slowRel = msToCoeff(280.0 * s, sr);
    return c;
}

double Processor::processBandDetector(BandDetector& det, const EnvCoeffs& c,
                                      double absL, double absR,
                                      double attackPct, double sustainPct,
                                      double& outAttDb, double& outSusDb) noexcept
{
    // Stereo-linked hybrid peak/RMS level
    const double peak = std::max(absL, absR);
    const double avg = 0.5 * (absL + absR);
    const double level = 0.75 * peak + 0.25 * avg;

    // Three leaky envelopes: fast (transient), medium (body), slow (tail)
    det.envFast = (level > det.envFast)
        ? (c.fastAtt * det.envFast + (1.0 - c.fastAtt) * level)
        : (c.fastRel * det.envFast + (1.0 - c.fastRel) * level);

    det.envMed = (level > det.envMed)
        ? (c.medAtt * det.envMed + (1.0 - c.medAtt) * level)
        : (c.medRel * det.envMed + (1.0 - c.medRel) * level);

    det.envSlow = (level > det.envSlow)
        ? (c.slowAtt * det.envSlow + (1.0 - c.slowAtt) * level)
        : (c.slowRel * det.envSlow + (1.0 - c.slowRel) * level);

    constexpr double kFloor = 2.5e-4; // -72 dBFS noise floor guard
    const double fastDb = 20.0 * std::log10(std::max(det.envFast, kFloor));
    const double medDb  = 20.0 * std::log10(std::max(det.envMed,  kFloor));
    const double slowDb = 20.0 * std::log10(std::max(det.envSlow, kFloor));

    // Gentle gate near silence so noise floor isn't modulated
    const double envMaxDb = std::max(fastDb, slowDb);
    const double activity = std::clamp((envMaxDb - (-68.0)) / 10.0, 0.0, 1.0);

    // Differential transient extraction
    const double attDiff = std::max(0.0, fastDb - medDb);
    const double susDiff = 0.65 * std::max(0.0, slowDb - medDb)
                         + 0.35 * std::max(0.0, medDb - fastDb);

    const double attAmt = std::tanh(attDiff / 8.5) * activity;
    const double susAmt = std::tanh(susDiff / 8.5) * activity;

    const double targetAttDb = (attackPct * 0.01) * 15.0 * attAmt;
    const double targetSusDb = (sustainPct * 0.01) * 18.0 * susAmt;

    // Click-free gain smoothing
    const double attCoeff = (std::abs(targetAttDb) > std::abs(det.smoothAttDb))
        ? smoothGainAttCoeff : smoothGainRelCoeff;
    det.smoothAttDb = attCoeff * det.smoothAttDb + (1.0 - attCoeff) * targetAttDb;

    const double susCoeff = (std::abs(targetSusDb) > std::abs(det.smoothSusDb))
        ? smoothGainAttCoeff : smoothGainRelCoeff;
    det.smoothSusDb = susCoeff * det.smoothSusDb + (1.0 - susCoeff) * targetSusDb;

    outAttDb = det.smoothAttDb;
    outSusDb = det.smoothSusDb;
    det.lastTotalDb = outAttDb + outSusDb;
    return det.lastTotalDb;
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    juce::ScopedNoDenormals noDenormals;

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const bool isPowerOn = nbundle::dsp::loadBool(state, params::power, true);
    const int modeIdx = nbundle::dsp::loadInt(state, params::mode, 1);
    const bool isMultiband = (modeIdx != 0);
    const double lowXoverHz = static_cast<double>(nbundle::dsp::loadFloat(state, params::lowXover, 180.0f));
    const double highXoverHz = static_cast<double>(nbundle::dsp::loadFloat(state, params::highXover, 3200.0f));
    const double speedVal = static_cast<double>(nbundle::dsp::loadFloat(state, params::speed, 55.0f)) * 0.01;

    const bool lookaheadOn = nbundle::dsp::loadBool(state, params::lookahead, true);
    const bool softClipOn = nbundle::dsp::loadBool(state, params::softClip, true);
    const bool autoGainOn = nbundle::dsp::loadBool(state, params::autoGain, false);
    const bool deltaOn = nbundle::dsp::loadBool(state, params::delta, false);
    const double mixVal = static_cast<double>(nbundle::dsp::loadFloat(state, params::mix, 100.0f)) * 0.01;
    const double outDb = static_cast<double>(nbundle::dsp::loadFloat(state, params::output, 0.0f));

    const int activeDelay = (lookaheadOn && delayCap > 0) ? lookaheadSamples : 0;
    currentLatencySamples.store(activeDelay, std::memory_order_relaxed);
    meterLookaheadActive.store(lookaheadOn, std::memory_order_relaxed);

    bool anySolo = false;
    std::array<bool, params::kNumBands> solo {};
    std::array<bool, params::kNumBands> mute {};
    for (int b = 0; b < params::kNumBands; ++b)
    {
        solo[static_cast<size_t>(b)] = nbundle::dsp::loadBool(state, params::kSoloIds[static_cast<size_t>(b)], false);
        mute[static_cast<size_t>(b)] = nbundle::dsp::loadBool(state, params::kMuteIds[static_cast<size_t>(b)], false);
        if (solo[static_cast<size_t>(b)])
            anySolo = true;
    }

    auto setSmooth = [&](juce::SmoothedValue<double>& sv, double val)
    {
        if (firstBlock) sv.setCurrentAndTargetValue(val);
        else sv.setTargetValue(val);
    };

    setSmooth(powerSmooth, isPowerOn ? 1.0 : 0.0);
    setSmooth(modeBlendSmooth, isMultiband ? 1.0 : 0.0);
    setSmooth(lowXoverSmooth, lowXoverHz);
    setSmooth(highXoverSmooth, highXoverHz);
    setSmooth(speedSmooth, speedVal);
    setSmooth(mixSmooth, mixVal);
    setSmooth(outputSmooth, nbundle::dsp::dbToLin(outDb));
    setSmooth(deltaSmooth, deltaOn ? 1.0 : 0.0);
    setSmooth(softClipSmooth, softClipOn ? 1.0 : 0.0);
    setSmooth(autoGainSmooth, autoGainOn ? 1.0 : 0.0);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        setSmooth(attackSmooth[ub], static_cast<double>(nbundle::dsp::loadFloat(state, params::kAttackIds[ub], 0.0f)));
        setSmooth(sustainSmooth[ub], static_cast<double>(nbundle::dsp::loadFloat(state, params::kSustainIds[ub], 0.0f)));
        setSmooth(bandGainSmooth[ub], nbundle::dsp::dbToLin(
            static_cast<double>(nbundle::dsp::loadFloat(state, params::kGainIds[ub], 0.0f))));

        const bool active = anySolo ? solo[ub] : !mute[ub];
        setSmooth(bandActiveSmooth[ub], active ? 1.0 : 0.0);
    }
    firstBlock = false;

    // Initialize crossover on first block
    if (lastLowXoverHz < 0.0)
    {
        lastLowXoverHz = lowXoverHz;
        lastHighXoverHz = highXoverHz;
        for (int ch = 0; ch < 2; ++ch)
            xover[static_cast<size_t>(ch)].setCrossovers(sr, lastLowXoverHz, lastHighXoverHz);
    }

    const EnvCoeffs fbCoeffs = computeEnvCoeffs(speedVal, 0, false);
    const std::array<EnvCoeffs, params::kNumBands> mbCoeffs {
        computeEnvCoeffs(speedVal, 0, true),
        computeEnvCoeffs(speedVal, 1, true),
        computeEnvCoeffs(speedVal, 2, true)
    };

    constexpr double kClipCeiling = 0.9660508789898134; // -0.3 dBFS
    constexpr double kInvClipCeiling = 1.0 / kClipCeiling;

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    double blockInPeakL = 0.0, blockInPeakR = 0.0;
    double blockOutPeakL = 0.0, blockOutPeakR = 0.0;
    double blockMaxGainModDb = 0.0;
    std::array<double, params::kNumBands> blockBandGainDb { 0.0, 0.0, 0.0 };
    bool blockClipped = false;

    for (int i = 0; i < numSamples; ++i)
    {
        const double inL = static_cast<double>(chL[i]);
        const double inR = chR ? static_cast<double>(chR[i]) : inL;

        const double pwr = powerSmooth.getNextValue();
        const double mbBlend = modeBlendSmooth.getNextValue();
        const double curLowX = lowXoverSmooth.getNextValue();
        const double curHighX = highXoverSmooth.getNextValue();
        (void) speedSmooth.getNextValue();
        const double mix = mixSmooth.getNextValue();
        const double outTrim = outputSmooth.getNextValue();
        const double deltaBlend = deltaSmooth.getNextValue();
        const double clipBlend = softClipSmooth.getNextValue();
        const double autoBlend = autoGainSmooth.getNextValue();

        // Update crossover coefficients every 16 samples if frequency moved
        if ((i & 15) == 0 && (std::abs(curLowX - lastLowXoverHz) > 0.05 || std::abs(curHighX - lastHighXoverHz) > 0.1))
        {
            lastLowXoverHz = curLowX;
            lastHighXoverHz = curHighX;
            for (int ch = 0; ch < 2; ++ch)
                xover[static_cast<size_t>(ch)].setCrossovers(sr, lastLowXoverHz, lastHighXoverHz);
        }

        std::array<double, params::kNumBands> attPct {};
        std::array<double, params::kNumBands> susPct {};
        std::array<double, params::kNumBands> bGain {};
        std::array<double, params::kNumBands> bAct {};
        for (int b = 0; b < params::kNumBands; ++b)
        {
            const size_t ub = static_cast<size_t>(b);
            attPct[ub] = attackSmooth[ub].getNextValue();
            susPct[ub] = sustainSmooth[ub].getNextValue();
            bGain[ub]  = bandGainSmooth[ub].getNextValue();
            bAct[ub]   = bandActiveSmooth[ub].getNextValue();
        }

        // --- Fullband detector (runs ahead on un-delayed input) ---
        double fbAttDb = 0.0, fbSusDb = 0.0;
        const double fbTotalDb = processBandDetector(
            fullbandDet, fbCoeffs, std::abs(inL), std::abs(inR),
            attPct[0], susPct[0], fbAttDb, fbSusDb);
        const double fbLin = nbundle::dsp::dbToLin(fbTotalDb) * bGain[0] * bAct[0];

        // --- 3-Band LR4 crossover & detectors (run ahead on un-delayed input) ---
        double loL = 0.0, midL = 0.0, hiL = 0.0;
        double loR = 0.0, midR = 0.0, hiR = 0.0;
        xover[0].process(inL, loL, midL, hiL);
        xover[1].process(inR, loR, midR, hiR);

        const std::array<double, params::kNumBands> bInL { loL, midL, hiL };
        const std::array<double, params::kNumBands> bInR { loR, midR, hiR };

        // --- 1.5 ms Lookahead delay ring (latency-aligns dry + 3 bands) ---
        double dryL = inL;
        double dryR = inR;
        std::array<double, params::kNumBands> dInL { loL, midL, hiL };
        std::array<double, params::kNumBands> dInR { loR, midR, hiR };
        if (delayCap > 0)
        {
            const size_t wBase = static_cast<size_t>(delayWritePos * kDelayChannels);
            delayRing[wBase + 0] = inL;
            delayRing[wBase + 1] = inR;
            delayRing[wBase + 2] = loL;
            delayRing[wBase + 3] = loR;
            delayRing[wBase + 4] = midL;
            delayRing[wBase + 5] = midR;
            delayRing[wBase + 6] = hiL;
            delayRing[wBase + 7] = hiR;

            const int rPos = (delayWritePos - activeDelay) & delayMask;
            const size_t rBase = static_cast<size_t>(rPos * kDelayChannels);
            dryL    = delayRing[rBase + 0];
            dryR    = delayRing[rBase + 1];
            dInL[0] = delayRing[rBase + 2];
            dInR[0] = delayRing[rBase + 3];
            dInL[1] = delayRing[rBase + 4];
            dInR[1] = delayRing[rBase + 5];
            dInL[2] = delayRing[rBase + 6];
            dInR[2] = delayRing[rBase + 7];

            delayWritePos = (delayWritePos + 1) & delayMask;
        }

        blockInPeakL = std::max(blockInPeakL, std::abs(dryL));
        blockInPeakR = std::max(blockInPeakR, std::abs(dryR));

        const double fbL = dryL * fbLin;
        const double fbR = dryR * fbLin;

        double mbL = 0.0, mbR = 0.0;
        double mbWeightedAttDb = 0.0, mbWeightedSusDb = 0.0, mbWeightSum = 1.0e-6;

        for (int b = 0; b < params::kNumBands; ++b)
        {
            const size_t ub = static_cast<size_t>(b);
            double aDb = 0.0, sDb = 0.0;
            const double totDb = processBandDetector(
                bandDet[ub], mbCoeffs[ub], std::abs(bInL[ub]), std::abs(bInR[ub]),
                attPct[ub], susPct[ub], aDb, sDb);
            const double lin = nbundle::dsp::dbToLin(totDb) * bGain[ub] * bAct[ub];
            mbL += dInL[ub] * lin;
            mbR += dInR[ub] * lin;

            // Energy-weighted aggregate curve for OLED display
            const double w = (std::abs(dInL[ub]) + std::abs(dInR[ub])) * 0.5 * bAct[ub] + 1.0e-5;
            mbWeightedAttDb += aDb * w;
            mbWeightedSusDb += sDb * w;
            mbWeightSum += w;

            if (std::abs(totDb) > std::abs(blockBandGainDb[ub]))
                blockBandGainDb[ub] = totDb;
        }
        mbWeightedAttDb /= mbWeightSum;
        mbWeightedSusDb /= mbWeightSum;

        // Crossfade Single <-> 3-Band
        double wetL = fbL + mbBlend * (mbL - fbL);
        double wetR = fbR + mbBlend * (mbR - fbR);

        const double visAttDb = fbAttDb + mbBlend * (mbWeightedAttDb - fbAttDb);
        const double visSusDb = fbSusDb + mbBlend * (mbWeightedSusDb - fbSusDb);
        const double visTotalDb = visAttDb + visSusDb;

        if (std::abs(visTotalDb) > std::abs(blockMaxGainModDb))
            blockMaxGainModDb = visTotalDb;

        // K-weighted 1:1 perceptual Auto-Gain (latency-aligned dry vs wet)
        const double kInL = kwIn[0].process(dryL);
        const double kInR = kwIn[1].process(dryR);
        const double kOutL = kwOut[0].process(wetL);
        const double kOutR = kwOut[1].process(wetR);

        const double inSq = 0.5 * (kInL * kInL + kInR * kInR);
        const double outSq = 0.5 * (kOutL * kOutL + kOutR * kOutR);
        kwInMs = kwRmsCoeff * kwInMs + (1.0 - kwRmsCoeff) * inSq;
        kwOutMs = kwRmsCoeff * kwOutMs + (1.0 - kwRmsCoeff) * outSq;

        double targetAutoLin = 1.0;
        if (kwInMs > 3.0e-6 && kwOutMs > 3.0e-6) // > -55 dBFS
        {
            targetAutoLin = std::sqrt(kwInMs / kwOutMs);
            targetAutoLin = std::clamp(targetAutoLin, 0.2511886, 3.9810717); // +/- 12 dB
        }
        currentAutoGainLin = autoGainSmoothCoeff * currentAutoGainLin
                           + (1.0 - autoGainSmoothCoeff) * targetAutoLin;

        const double appliedAutoGain = 1.0 + autoBlend * (currentAutoGainLin - 1.0);
        wetL *= appliedAutoGain;
        wetR *= appliedAutoGain;

        // Mix & Delta (latency-aligned dry buffer)
        const double mixedL = dryL + mix * (wetL - dryL);
        const double mixedR = dryR + mix * (wetR - dryR);
        const double diffL = wetL - dryL;
        const double diffR = wetR - dryR;

        double stageL = (mixedL + deltaBlend * (diffL - mixedL)) * outTrim;
        double stageR = (mixedR + deltaBlend * (diffR - mixedR)) * outTrim;

        // DC blocker before final soft clipper so ceiling is strictly respected
        stageL = dcBlocker[0].process(stageL);
        stageR = dcBlocker[1].process(stageR);

        // Transparent ADAA1 Soft Clip (-0.3 dBFS ceiling)
        const double clippedL = kClipCeiling * softClipper[0].process(stageL * kInvClipCeiling);
        const double clippedR = kClipCeiling * softClipper[1].process(stageR * kInvClipCeiling);
        if (clipBlend > 0.5 && (std::abs(stageL) > kClipCeiling * 0.78 || std::abs(stageR) > kClipCeiling * 0.78))
            blockClipped = true;

        stageL = stageL + clipBlend * (clippedL - stageL);
        stageR = stageR + clipBlend * (clippedR - stageR);

        // Power bypass crossfade (latency-aligned dry buffer)

        const double finalL = dryL + pwr * (stageL - dryL);
        const double finalR = dryR + pwr * (stageR - dryR);

        chL[i] = static_cast<float>(finalL);
        if (chR)
            chR[i] = static_cast<float>(finalR);

        blockOutPeakL = std::max(blockOutPeakL, std::abs(finalL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(finalR));

        // Accumulate OLED scrolling scope column (time-aligned dry vs out)
        const float curInPk = static_cast<float>(std::max(std::abs(dryL), std::abs(dryR)));
        const float curOutPk = static_cast<float>(std::max(std::abs(finalL), std::abs(finalR)));
        accumInPeak = std::max(accumInPeak, curInPk);
        accumOutPeak = std::max(accumOutPeak, curOutPk);
        if (std::abs(visAttDb) > std::abs(accumAttDb)) accumAttDb = static_cast<float>(visAttDb);
        if (std::abs(visSusDb) > std::abs(accumSusDb)) accumSusDb = static_cast<float>(visSusDb);
        if (std::abs(visTotalDb) > std::abs(accumTotalDb)) accumTotalDb = static_cast<float>(visTotalDb);

        if (++scopeSampleCounter >= scopeHopSamples)
        {
            scopeSampleCounter = 0;
            const uint32_t wp = scopeWritePos.load(std::memory_order_relaxed);
            scopeRing[wp % static_cast<uint32_t>(kScopeSize)] = ScopeFrame {
                std::clamp(accumInPeak, 0.0f, 1.25f),
                std::clamp(accumOutPeak, 0.0f, 1.25f),
                static_cast<float>(std::clamp(accumAttDb, -18.0f, 18.0f)),
                static_cast<float>(std::clamp(accumSusDb, -18.0f, 18.0f)),
                static_cast<float>(std::clamp(accumTotalDb, -18.0f, 18.0f))
            };
            scopeWritePos.store(wp + 1u, std::memory_order_release);

            accumInPeak = accumOutPeak = 0.0f;
            accumAttDb = accumSusDb = accumTotalDb = 0.0f;
        }
    }

    // Update atomic meters
    auto smoothMeter = [](std::atomic<float>& atom, float targetDb)
    {
        const float prev = atom.load(std::memory_order_relaxed);
        const float next = (targetDb > prev) ? targetDb : (prev * 0.78f + targetDb * 0.22f);
        atom.store(next, std::memory_order_relaxed);
    };

    smoothMeter(meterInDbL,  static_cast<float>(nbundle::dsp::linToDb(blockInPeakL)));
    smoothMeter(meterInDbR,  static_cast<float>(nbundle::dsp::linToDb(blockInPeakR)));
    smoothMeter(meterOutDbL, static_cast<float>(nbundle::dsp::linToDb(blockOutPeakL)));
    smoothMeter(meterOutDbR, static_cast<float>(nbundle::dsp::linToDb(blockOutPeakR)));

    meterGainModDb.store(static_cast<float>(blockMaxGainModDb), std::memory_order_relaxed);
    meterAutoGainDb.store(static_cast<float>(nbundle::dsp::linToDb(currentAutoGainLin)), std::memory_order_relaxed);
    for (int b = 0; b < params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        const float val = isMultiband ? static_cast<float>(blockBandGainDb[ub])
                                      : (b == 0 ? static_cast<float>(blockMaxGainModDb) : 0.0f);
        meterBandGainDb[ub].store(val, std::memory_order_relaxed);
    }
    meterClipActive.store(blockClipped, std::memory_order_relaxed);
    meterIsMultiband.store(isMultiband, std::memory_order_relaxed);
    meterLowXoverHz.store(static_cast<float>(lowXoverHz), std::memory_order_relaxed);
    meterHighXoverHz.store(static_cast<float>(highXoverHz), std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inDbL = meterInDbL.load(std::memory_order_relaxed);
    s.inDbR = meterInDbR.load(std::memory_order_relaxed);
    s.outDbL = meterOutDbL.load(std::memory_order_relaxed);
    s.outDbR = meterOutDbR.load(std::memory_order_relaxed);
    s.gainModDb = meterGainModDb.load(std::memory_order_relaxed);
    s.autoGainDb = meterAutoGainDb.load(std::memory_order_relaxed);
    for (int b = 0; b < params::kNumBands; ++b)
        s.bandGainDb[static_cast<size_t>(b)] = meterBandGainDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
    s.clipActive = meterClipActive.load(std::memory_order_relaxed);
    s.isMultiband = meterIsMultiband.load(std::memory_order_relaxed);
    s.lookaheadActive = meterLookaheadActive.load(std::memory_order_relaxed);
    s.latencySamples = currentLatencySamples.load(std::memory_order_relaxed);
    s.lowXoverHz = meterLowXoverHz.load(std::memory_order_relaxed);
    s.highXoverHz = meterHighXoverHz.load(std::memory_order_relaxed);
    return s;
}

void Processor::copyScopeHistory(ScopeFrame* dest, int count) const noexcept
{
    if (dest == nullptr || count <= 0)
        return;
    const int n = std::min(count, kScopeSize);
    const uint32_t wp = scopeWritePos.load(std::memory_order_acquire);
    const uint32_t start = wp - static_cast<uint32_t>(n);
    for (int i = 0; i < n; ++i)
        dest[i] = scopeRing[(start + static_cast<uint32_t>(i)) % static_cast<uint32_t>(kScopeSize)];
}
} // namespace NTraShaper

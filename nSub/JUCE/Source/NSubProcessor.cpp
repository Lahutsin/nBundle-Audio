#include "NSubProcessor.h"
#include <algorithm>
#include <cmath>

namespace NSub
{
void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    boundState = &state;
    cachedParams.bypass.bind(state, params::bypass, 0.0f);
    cachedParams.xoverFreq.bind(state, params::xoverFreq, 80.0f);
    cachedParams.subLevel.bind(state, params::subLevel, 40.0f);
    cachedParams.subLp.bind(state, params::subLp, 72.0f);
    cachedParams.subPhase.bind(state, params::subPhase, 0.0f);
    cachedParams.subMode.bind(state, params::subMode, 0.0f);
    cachedParams.harmonics.bind(state, params::harmonics, 45.0f);
    cachedParams.oddEven.bind(state, params::oddEven, -20.0f);
    cachedParams.harmShape.bind(state, params::harmShape, 0.0f);
    cachedParams.harmCutoff.bind(state, params::harmCutoff, 280.0f);
    cachedParams.punch.bind(state, params::punch, 30.0f);
    cachedParams.subTight.bind(state, params::subTight, 0.0f);
    cachedParams.subLimit.bind(state, params::subLimit, 0.0f);
    cachedParams.origBass.bind(state, params::origBass, 0.0f);
    cachedParams.subMono.bind(state, params::subMono, 1.0f);
    cachedParams.hpfOn.bind(state, params::hpfOn, 1.0f);
    cachedParams.hpfFreq.bind(state, params::hpfFreq, 28.0f);
    cachedParams.soloLow.bind(state, params::soloLow, 0.0f);
    cachedParams.autoGain.bind(state, params::autoGain, 0.0f);
    cachedParams.delta.bind(state, params::delta, 0.0f);
    cachedParams.mix.bind(state, params::mix, 100.0f);
    cachedParams.output.bind(state, params::output, 0.0f);
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    lastXoverHz = -1.0;
    lastSubLpHz = -1.0;
    lastResHz = -1.0;
    lastHarmCutHz = -1.0;
    lastHpfHz = -1.0;

    subDc.prepare(sampleRate, 6.0);
    harmEvenDc.prepare(sampleRate, 12.0);
    harmOddDc.prepare(sampleRate, 12.0);
    harmH4Dc.prepare(sampleRate, 12.0);

    // 4x decimation at <= 56 kHz (~12 kHz YIN rate), scaling cleanly for 88.2/96/192 kHz
    if (sampleRate > 112000.0)
        yinDecim = 16;
    else if (sampleRate > 56000.0)
        yinDecim = 8;
    else
        yinDecim = 4;

    // Anti-aliasing lowpass before YIN decimation
    const double yinAaCut = std::min(350.0, 0.35 * (sampleRate / static_cast<double>(yinDecim)));
    yinAaLp.setLowpass(sampleRate, yinAaCut, 0.70710678);

    for (size_t ch = 0; ch < 2; ++ch)
    {
        kwDry[ch].prepare(sampleRate);
        kwWet[ch].prepare(sampleRate);
    }

    updateFilters(80.0, 72.0, 280.0, 28.0);
    reset();
}

void Processor::reset()
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        xoverLp1[ch].reset();
        xoverLp2[ch].reset();
        xoverHp1[ch].reset();
        xoverHp2[ch].reset();
        subSonicHp1[ch].reset();
        subSonicHp2[ch].reset();
        kwDry[ch].reset();
        kwWet[ch].reset();
    }

    subDetHp.reset();
    subDetLp.reset();
    subSmoothLp1.reset();
    subSmoothLp2.reset();
    subResBp.reset();
    subDc.reset();
    subLimiter.reset();
    subFlipState = 1.0;
    subAbovePos = false;
    subEnv = 0.0;
    subAllpassZ1 = 0.0;
    subQuadAllpassZ1 = 0.0;
    lastCachedPhaseDeg = -1.0;
    cachedPhaseA = 1.0;
    cachedPhasePol = 1.0;
    smSubPhaseDeg = 0.0;

    pllPhase = 0.0;
    pllFreqHz = 35.0;
    pllTargetFreqHz = 35.0;
    pllPhaseErrLp = 0.0;
    pllFreqHist.fill(70.0);
    pllHistIdx = 0;
    yinAaLp.reset();
    yinRing.fill(0.0f);
    yinWork.fill(0.0f);
    yinCmndf.fill(1.0f);
    yinDecimCount = 0;
    yinDecimAccum = 0.0;
    yinWritePos = 0;
    yinFilled = 0;
    yinHopCounter = 0;
    yinLocked = false;

    subPostQuadAllpassZ1 = 0.0;
    corrXY = 0.0;
    corrXX = 0.0;
    corrYY = 0.0;
    refCorr0 = 0.0;
    refCorr90 = 0.0;
    lastSolvedPhaseDeg = 0.0;
    mPhaseCorr.store(0.0f, std::memory_order_relaxed);
    mOptimalPhaseDeg.store(0.0f, std::memory_order_relaxed);
    mSubLimGrDb.store(0.0f, std::memory_order_relaxed);

    harmInputSat.reset();
    harmEvenAdaa.reset();
    harmOddAdaa.reset();
    harmH4Sat.reset();
    harmEvenDc.reset();
    harmOddDc.reset();
    harmH4Dc.reset();
    harmHp1.reset();
    harmHp2.reset();
    harmLp1.reset();
    harmLp2.reset();
    harmLimiter.reset();
    harmRmsEnv = 0.05;
    smHarmShape = 0.0;

    fastLowEnv = 0.0;
    slowLowEnv = 0.0;
    subTightEnv = 0.0;
    subLimGrDb = 0.0;
    smSubTight = 0.0;
    smSubLimitDb = 0.0;
    smOrigBassGain = 1.0;

    kwDryPower = 1.0e-5;
    kwWetPower = 1.0e-5;
    smoothAutoGain = 1.0;
    scDuckEnv = 0.0;
    smSubFifth = 0.0;
    pllFifthPhase = 0.0;

    preRing.fill(0.0f);
    postRing.fill(0.0f);
    ringWriteIdx.store(0, std::memory_order_relaxed);
}

void Processor::updateFilters(double xoverHz, double subLpHz, double harmCutHz, double hpfHz)
{
    constexpr double kButtQ = 0.7071067811865476;
    constexpr double kButt4Q1 = 0.541196100146197;
    constexpr double kButt4Q2 = 1.3065629648763766;

    if (std::abs(xoverHz - lastXoverHz) > 0.05)
    {
        lastXoverHz = xoverHz;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            xoverLp1[ch].setLowpass(sampleRate, xoverHz, kButtQ);
            xoverLp2[ch].setLowpass(sampleRate, xoverHz, kButtQ);
            xoverHp1[ch].setHighpass(sampleRate, xoverHz, kButtQ);
            xoverHp2[ch].setHighpass(sampleRate, xoverHz, kButtQ);
        }

        // Detector band-limits the fundamental low band cleanly
        subDetHp.setHighpass(sampleRate, 24.0, kButtQ);
        subDetLp.setLowpass(sampleRate, xoverHz, kButtQ);

        // Harmonics strictly band-limited above the crossover so they translate cleanly
        const double harmHpFreq = std::clamp(xoverHz * 1.05, 45.0, 220.0);
        harmHp1.setHighpass(sampleRate, harmHpFreq, kButtQ);
        harmHp2.setHighpass(sampleRate, harmHpFreq, kButtQ);
    }

    const double clampedSubLp = std::clamp(subLpHz, 32.0, std::max(38.0, xoverHz * 0.96));
    if (std::abs(clampedSubLp - lastSubLpHz) > 0.05)
    {
        lastSubLpHz = clampedSubLp;
        subSmoothLp1.setLowpass(sampleRate, clampedSubLp, kButt4Q1);
        subSmoothLp2.setLowpass(sampleRate, clampedSubLp, kButt4Q2);
    }

    const double clampedResHz = std::clamp(subLpHz, 32.0, 110.0);
    if (std::abs(clampedResHz - lastResHz) > 0.05)
    {
        lastResHz = clampedResHz;
        subResBp.setBandpass(sampleRate, clampedResHz, 6.5);
    }

    const double clampedHarmCut = std::clamp(harmCutHz, std::max(120.0, xoverHz * 1.35), 480.0);
    if (std::abs(clampedHarmCut - lastHarmCutHz) > 0.2)
    {
        lastHarmCutHz = clampedHarmCut;
        harmLp1.setLowpass(sampleRate, clampedHarmCut, kButt4Q1);
        harmLp2.setLowpass(sampleRate, clampedHarmCut, kButt4Q2);
    }

    if (std::abs(hpfHz - lastHpfHz) > 0.05)
    {
        lastHpfHz = hpfHz;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            subSonicHp1[ch].setHighpass(sampleRate, hpfHz, kButt4Q1);
            subSonicHp2[ch].setHighpass(sampleRate, hpfHz, kButt4Q2);
        }
    }
}

void Processor::updateYinPitch(double maxSubLpHz)
{
    const double yinSr = sampleRate / static_cast<double>(std::max(1, yinDecim));
    const int tauMin = std::clamp(static_cast<int>(std::floor(yinSr / 160.0)), 12, kYinMaxTau - 4);
    const int tauMax = std::clamp(static_cast<int>(std::ceil(yinSr / 30.0)), tauMin + 4, kYinMaxTau);
    const int winLen = std::min(tauMax, kYinRingSize - tauMax - 2);
    const int totalLen = winLen + tauMax + 1;

    if (yinFilled < totalLen)
        return;

    constexpr int kMask = kYinRingSize - 1;
    const int startIdx = (yinWritePos - totalLen) & kMask;
    double energy = 0.0;
    for (int k = 0; k < totalLen; ++k)
    {
        const float s = yinRing[static_cast<size_t>((startIdx + k) & kMask)];
        yinWork[static_cast<size_t>(k)] = s;
        if (k < winLen)
            energy += static_cast<double>(s) * static_cast<double>(s);
    }

    const double rms = std::sqrt(energy / static_cast<double>(std::max(1, winLen)));
    if (rms < 0.0035)
    {
        yinLocked = false;
        return;
    }

    // Cumulative Mean Normalized Difference Function (CMNDF) with stride-4 integration
    // (safe for <200 Hz band-limited low band at ~12 kHz decimated rate)
    yinCmndf[0] = 1.0f;
    double runningSum = 0.0;
    constexpr int kStride = 4;
    const float* workPtr = yinWork.data();

    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double diffSum = 0.0;
        const float* shifted = workPtr + tau;
        for (int j = 0; j < winLen; j += kStride)
        {
            const double d = static_cast<double>(workPtr[j]) - static_cast<double>(shifted[j]);
            diffSum += d * d;
        }
        runningSum += diffSum;
        if (runningSum > 1.0e-12)
            yinCmndf[static_cast<size_t>(tau)] = static_cast<float>(diffSum * static_cast<double>(tau) / runningSum);
        else
            yinCmndf[static_cast<size_t>(tau)] = 1.0f;
    }

    // First local minimum below absolute threshold (prevents octave/sub-octave flutter)
    constexpr float kYinThresh = 0.18f;
    constexpr float kYinConfCeiling = 0.35f;
    int bestTau = -1;

    for (int tau = tauMin; tau <= tauMax; ++tau)
    {
        if (yinCmndf[static_cast<size_t>(tau)] < kYinThresh)
        {
            while (tau + 1 <= tauMax && yinCmndf[static_cast<size_t>(tau + 1)] < yinCmndf[static_cast<size_t>(tau)])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        float minVal = 1.0e9f;
        int minTau = -1;
        for (int tau = tauMin; tau <= tauMax; ++tau)
        {
            const float v = yinCmndf[static_cast<size_t>(tau)];
            if (v < minVal)
            {
                minVal = v;
                minTau = tau;
            }
        }
        if (minTau >= tauMin && minVal < kYinConfCeiling)
            bestTau = minTau;
    }

    if (bestTau < tauMin)
        return; // Confidence gate: hold last locked pitch cleanly

    // Parabolic interpolation around bestTau for sub-sample pitch precision
    double refinedTau = static_cast<double>(bestTau);
    if (bestTau > 1 && bestTau < tauMax)
    {
        const double s0 = static_cast<double>(yinCmndf[static_cast<size_t>(bestTau - 1)]);
        const double s1 = static_cast<double>(yinCmndf[static_cast<size_t>(bestTau)]);
        const double s2 = static_cast<double>(yinCmndf[static_cast<size_t>(bestTau + 1)]);
        const double denom = 2.0 * (s0 - 2.0 * s1 + s2);
        if (std::abs(denom) > 1.0e-9)
            refinedTau += std::clamp((s0 - s2) / denom, -0.5, 0.5);
    }

    const double detectedFundHz = std::clamp(yinSr / std::max(1.0, refinedTau), 30.0, 160.0);

    // Fast onset lock + median-of-3 de-glitching
    if (!yinLocked)
    {
        pllFreqHist.fill(detectedFundHz);
        pllHistIdx = 0;
        yinLocked = true;
    }
    else
    {
        pllFreqHist[static_cast<size_t>(pllHistIdx)] = detectedFundHz;
        pllHistIdx = (pllHistIdx + 1) % 3;
    }

    double ma = pllFreqHist[0], mb = pllFreqHist[1], mc = pllFreqHist[2];
    if (ma > mb) std::swap(ma, mb);
    if (mb > mc) std::swap(mb, mc);
    if (ma > mb) std::swap(ma, mb);
    const double medFundHz = mb;

    pllTargetFreqHz = std::clamp(0.5 * medFundHz, 15.0, std::max(38.0, maxSubLpHz * 1.15));
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        const juce::AudioBuffer<float>* sidechain)
{
    using namespace nbundle::dsp;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    const bool bypassed  = cachedParams.bypass.loadBool();
    const double xoverHz = std::clamp(static_cast<double>(cachedParams.xoverFreq.load()), 35.0, 140.0);
    const double subLvlT = std::clamp(static_cast<double>(cachedParams.subLevel.load()) * 0.01, 0.0, 1.0);
    const double subLpHz = std::clamp(static_cast<double>(cachedParams.subLp.load()), 35.0, 110.0);
    const double subPhaseT = std::clamp(static_cast<double>(cachedParams.subPhase.load()), 0.0, 360.0);
    const int    subMode = std::clamp(cachedParams.subMode.loadInt(), 0, 2);
    const double harmT   = std::clamp(static_cast<double>(cachedParams.harmonics.load()) * 0.01, 0.0, 1.0);
    const double oddEvenT = std::clamp(static_cast<double>(cachedParams.oddEven.load()) * 0.01, -1.0, 1.0);
    const double harmShapeT = std::clamp(static_cast<double>(cachedParams.harmShape.load()) * 0.01, -1.0, 1.0);
    const double harmCut = std::clamp(static_cast<double>(cachedParams.harmCutoff.load()), 120.0, 450.0);
    const double punchT  = std::clamp(static_cast<double>(cachedParams.punch.load()) * 0.01, 0.0, 1.0);
    const double subTightT = std::clamp(static_cast<double>(cachedParams.subTight.load()) * 0.01, 0.0, 1.0);
    const double subLimitDbT = std::clamp(static_cast<double>(cachedParams.subLimit.load()), -12.0, 0.0);
    const bool subLimActive = (subLimitDbT < -0.05);
    const double origBassDb = std::clamp(static_cast<double>(cachedParams.origBass.load()), -12.0, 0.0);
    const double origBassGainT = dbToLin(origBassDb);
    const bool subMono   = cachedParams.subMono.loadBool();
    const bool hpfOn     = cachedParams.hpfOn.loadBool();
    const double hpfHz   = std::clamp(static_cast<double>(cachedParams.hpfFreq.load()), 18.0, 45.0);
    const bool soloLow   = cachedParams.soloLow.loadBool();
    const bool autoGain  = cachedParams.autoGain.loadBool();
    const bool deltaMode = cachedParams.delta.loadBool();
    const double mixT    = std::clamp(static_cast<double>(cachedParams.mix.load()) * 0.01, 0.0, 1.0);
    const double outGainT = dbToLin(std::clamp(static_cast<double>(cachedParams.output.load()), -12.0, 12.0));
    const double scDuckT  = std::clamp(static_cast<double>(extScDuckAmt.load(std::memory_order_relaxed)), 0.0, 1.0);
    const double subFifthT = std::clamp(static_cast<double>(subFifthBlend.load(std::memory_order_relaxed)), 0.0, 1.0);

    const bool hasSc = (sidechain != nullptr && sidechain->getNumChannels() > 0 && sidechain->getNumSamples() >= numSamples);
    const float* scPtrL = hasSc ? sidechain->getReadPointer(0) : nullptr;
    const float* scPtrR = (hasSc && sidechain->getNumChannels() > 1) ? sidechain->getReadPointer(1) : scPtrL;
    const double scDuckAtt = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
    const double scDuckRel = 1.0 - std::exp(-1.0 / (0.085  * sampleRate));

    updateFilters(xoverHz, subLpHz, harmCut, hpfHz);

    const double smoothCoeff = 1.0 - std::exp(-1.0 / (0.012 * sampleRate));
    const double subAtt = 1.0 - std::exp(-1.0 / (0.003 * sampleRate));
    const double fastAtt = 1.0 - std::exp(-1.0 / (0.002 * sampleRate));
    const double fastRel = 1.0 - std::exp(-1.0 / (0.025 * sampleRate));
    const double slowAtt = 1.0 - std::exp(-1.0 / (0.016 * sampleRate));
    const double slowRel = 1.0 - std::exp(-1.0 / (0.140 * sampleRate));
    const double rmsCoeff = 1.0 - std::exp(-1.0 / (0.080 * sampleRate));
    const double kwCoeff  = 1.0 - std::exp(-1.0 / (0.280 * sampleRate));
    const double agSmooth = 1.0 - std::exp(-1.0 / (0.120 * sampleRate));
    const double pllFreqSmooth = 1.0 - std::exp(-1.0 / (0.025 * sampleRate));
    const double pllLoopAlpha  = 1.0 - std::exp(-kTwoPi * 7.0 / sampleRate);
    const double corrCoeff = 1.0 - std::exp(-1.0 / (0.120 * sampleRate));
    const double tightAtt = 1.0 - std::exp(-1.0 / (0.004 * sampleRate));
    const double tightRel = 1.0 - std::exp(-1.0 / (0.055 * sampleRate));
    const double subLimAtt = 1.0 - std::exp(-1.0 / (0.001 * sampleRate));
    const double subLimRelOff = 1.0 - std::exp(-1.0 / (0.045 * sampleRate));
    const double invYinDecim = 1.0 / static_cast<double>(std::max(1, yinDecim));

    // Reference frequency for 1st-order allpass phase rotator & 90-deg quadrature solver
    const double phaseRefHz = (subMode == 2)
        ? std::clamp(lastResHz, 25.0, 110.0)
        : ((subMode == 1 && yinLocked)
            ? std::clamp(pllFreqHz, 20.0, 110.0)
            : std::clamp(0.55 * lastSubLpHz, 25.0, 110.0));
    const double tanHalfPhaseW = std::tan(0.5 * (kTwoPi * phaseRefHz / sampleRate));
    const double quadAllpassA = std::clamp((tanHalfPhaseW - 1.0) / (tanHalfPhaseW + 1.0), -0.9999, 0.9999);

    auto* chL = buffer.getWritePointer(0);
    auto* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    double pkInL = 0.0, pkInR = 0.0;
    double pkOutL = 0.0, pkOutR = 0.0;
    double subSqSum = 0.0;
    double harmSqSum = 0.0;
    double maxSubLimGrDb = 0.0;

    uint32_t wIdx = ringWriteIdx.load(std::memory_order_relaxed);
    constexpr uint32_t kMask = static_cast<uint32_t>(kFftSize - 1);

    for (int i = 0; i < numSamples; ++i)
    {
        const double dryL = static_cast<double>(chL[i]);
        const double dryR = chR ? static_cast<double>(chR[i]) : dryL;

        pkInL = std::max(pkInL, std::abs(dryL));
        pkInR = std::max(pkInR, std::abs(dryR));

        const float preMono = static_cast<float>(0.5 * (dryL + dryR));
        preRing[wIdx & kMask] = preMono;

        if (bypassed)
        {
            postRing[wIdx & kMask] = preMono;
            ++wIdx;
            pkOutL = std::max(pkOutL, std::abs(dryL));
            pkOutR = std::max(pkOutR, std::abs(dryR));
            continue;
        }

        // Smooth parameters per sample
        smSubLevel     += (subLvlT       - smSubLevel)     * smoothCoeff;
        smSubPhaseDeg  += (subPhaseT     - smSubPhaseDeg)  * smoothCoeff;
        smHarmonics    += (harmT         - smHarmonics)    * smoothCoeff;
        smOddEven      += (oddEvenT      - smOddEven)      * smoothCoeff;
        smHarmShape    += (harmShapeT    - smHarmShape)    * smoothCoeff;
        smPunch        += (punchT        - smPunch)        * smoothCoeff;
        smSubTight     += (subTightT     - smSubTight)     * smoothCoeff;
        smSubLimitDb   += (subLimitDbT   - smSubLimitDb)   * smoothCoeff;
        smOrigBassGain += (origBassGainT - smOrigBassGain) * smoothCoeff;
        smMix          += (mixT          - smMix)          * smoothCoeff;
        smOutGain      += (outGainT      - smOutGain)      * smoothCoeff;
        smSubFifth     += (subFifthT     - smSubFifth)     * smoothCoeff;

        // 1. Phase-coherent LR4 2-band split
        double lowL  = xoverLp2[0].process(xoverLp1[0].process(dryL));
        double highL = xoverHp2[0].process(xoverHp1[0].process(dryL));
        double lowR  = xoverLp2[1].process(xoverLp1[1].process(dryR));
        double highR = xoverHp2[1].process(xoverHp1[1].process(dryR));

        // Phase-matched dry reference (LR4 LP + HP sums flat with identical allpass phase)
        const double dryPhaseL = lowL + highL;
        const double dryPhaseR = lowR + highR;
        const double lowMono   = 0.5 * (lowL + lowR);

        // 2. Sub Mono: force everything below Crossover Freq to pure mono
        if (subMono)
        {
            lowL = lowMono;
            lowR = lowMono;
        }

        // 3. Low-End Punch / Tightness transient shaper + Original Bass Trim (MaxxBass/RBass workflow)
        const double absLow = std::abs(lowMono);
        fastLowEnv += (absLow - fastLowEnv) * (absLow > fastLowEnv ? fastAtt : fastRel);
        slowLowEnv += (absLow - slowLowEnv) * (absLow > slowLowEnv ? slowAtt : slowRel);

        const double transientDelta = std::max(0.0, fastLowEnv - slowLowEnv);
        const double punchGain = 1.0 + smPunch * std::min(0.65, transientDelta * 3.8);
        const double lowBandGain = punchGain * smOrigBassGain;

        lowL *= lowBandGain;
        lowR *= lowBandGain;

        // 4. Multi-Engine Sub Generator: DIVIDER (adaptive hysteresis) / YIN PLL SYNTH / RESONATOR
        const double detSig = subDetLp.process(subDetHp.process(lowMono));
        const double adaptiveHyst = std::max(0.0015, subEnv * 0.14);

        if (!subAbovePos && detSig > adaptiveHyst)
        {
            subAbovePos = true;
            subFlipState = -subFlipState;
        }
        else if (subAbovePos && detSig < -adaptiveHyst)
        {
            subAbovePos = false;
        }

        // Feed anti-aliased decimated low-band ring buffer for YIN pitch tracker (zero-allocation)
        const double detAa = yinAaLp.process(detSig);
        yinDecimAccum += detAa;
        if (++yinDecimCount >= yinDecim)
        {
            yinRing[static_cast<size_t>(yinWritePos)] = static_cast<float>(yinDecimAccum * invYinDecim);
            yinWritePos = (yinWritePos + 1) & (kYinRingSize - 1);
            if (yinFilled < kYinRingSize)
                ++yinFilled;
            yinDecimAccum = 0.0;
            yinDecimCount = 0;

            if (subMode == 1 && ++yinHopCounter >= kYinHop)
            {
                yinHopCounter = 0;
                updateYinPitch(lastSubLpHz);
            }
        }

        // True 2nd-harmonic phase-locked loop (locks sub-octave f0/2 oscillator phase to detSig fundamental f0)
        pllFreqHz += (pllTargetFreqHz - pllFreqHz) * pllFreqSmooth;
        double pllFreqCorr = 0.0;
        if (subMode == 1 && yinLocked && subEnv > 0.004)
        {
            const double normDet = std::clamp(detSig / std::max(0.015, subEnv * 1.41421356), -1.5, 1.5);
            const double pdErr = normDet * std::cos(2.0 * pllPhase);
            pllPhaseErrLp += (pdErr - pllPhaseErrLp) * pllLoopAlpha;
            pllFreqCorr = std::clamp(pllPhaseErrLp, -0.75, 0.75) * (0.045 * pllFreqHz);
        }
        else
        {
            pllPhaseErrLp *= (1.0 - pllLoopAlpha);
        }

        pllPhase += kTwoPi * (pllFreqHz + pllFreqCorr) / sampleRate;
        if (pllPhase >= kTwoPi)
            pllPhase -= kTwoPi * std::floor(pllPhase / kTwoPi);
        else if (pllPhase < 0.0)
            pllPhase += kTwoPi;

        pllFifthPhase += kTwoPi * 1.5 * (pllFreqHz + pllFreqCorr) / sampleRate;
        if (pllFifthPhase >= kTwoPi)
            pllFifthPhase -= kTwoPi * std::floor(pllFifthPhase / kTwoPi);
        else if (pllFifthPhase < 0.0)
            pllFifthPhase += kTwoPi;

        // Punch tightens the sub release envelope (150 ms -> 38 ms) — exact 2nd-order Taylor, zero std::exp per sample
        const double subRelSec = 0.150 - smPunch * 0.112;
        const double invSubTau = 1.0 / (std::max(0.025, subRelSec) * sampleRate);
        const double subRel = invSubTau * (1.0 - 0.5 * invSubTau);
        subEnv += (absLow - subEnv) * (absLow > subEnv ? subAtt : subRel);

        // Keep resonant bandpass warm for seamless mode switching
        const double resSample = subResBp.process(lowMono + 0.35 * std::tanh(lowMono * 2.5));

        double subUnit = 0.0;
        if (subMode == 0)
        {
            // DIVIDER: adaptive-hysteresis flip-flop + 4th-order Butterworth LP
            const double rawSub = subFlipState * subEnv * 1.45;
            subUnit = subSmoothLp2.process(subSmoothLp1.process(rawSub));
        }
        else if (subMode == 1)
        {
            // PLL SYNTH: phase-locked pitch-tracked clean sine sub-octave oscillator (+ optional Perfect 5th voicing)
            const double fifthOsc = (smSubFifth > 1.0e-4) ? (std::sin(pllFifthPhase) * smSubFifth * 0.55) : 0.0;
            const double rawSub = (std::sin(pllPhase) + fifthOsc) * subEnv * 1.35;
            subUnit = subSmoothLp2.process(subSmoothLp1.process(rawSub));
        }
        else
        {
            // RESONATOR: tuned resonant sub-kick / 808 enhancer at subLp frequency
            (void) subSmoothLp2.process(subSmoothLp1.process(0.0));
            subUnit = resSample * 1.75;
        }

        if (smSubFifth > 1.0e-4 && subMode != 1)
            subUnit += std::sin(pllFifthPhase) * subEnv * smSubFifth * 0.45;

        subUnit = subDc.process(subUnit);
        const double subPrePhase = 0.85 * subLimiter.process(subUnit * 1.35);

        // Quadrature 90-deg reference on unrotated sub for 1-click AUTO PHASE solver:
        // - RESONATOR (f0): direct linear quadrature correlation with lowMono
        // - DIVIDER & PLL SYNTH (f0/2): frequency-doubled quadrature correlation (c2 = s^2 - q^2, s2 = 2*s*q)
        //   aligning sub-octave crests directly with fundamental crests!
        const double subQuad90 = quadAllpassA * subPrePhase + subQuadAllpassZ1;
        subQuadAllpassZ1 = subPrePhase - quadAllpassA * subQuad90;
        if (subMode == 2)
        {
            refCorr0  += (lowMono * subPrePhase - refCorr0)  * corrCoeff;
            refCorr90 += (lowMono * subQuad90   - refCorr90) * corrCoeff;
        }
        else
        {
            const double subNormInv = 1.0 / std::max(0.02, subEnv);
            const double sn = std::clamp(subPrePhase * subNormInv, -2.5, 2.5);
            const double qn = std::clamp(subQuad90   * subNormInv, -2.5, 2.5);
            const double c2 = (sn * sn - qn * qn) * subEnv;
            const double s2 = (2.0 * sn * qn) * subEnv;
            refCorr0  += (lowMono * c2 - refCorr0)  * corrCoeff;
            refCorr90 += (lowMono * s2 - refCorr90) * corrCoeff;
        }

        // 1st-order allpass phase rotator (0..360 deg) for phase-aligning sub with dry bass/kick
        double subPostPhase = subPrePhase;
        if (smSubPhaseDeg > 0.05 && smSubPhaseDeg < 359.95)
        {
            if (i == 0 || std::abs(smSubPhaseDeg - lastCachedPhaseDeg) > 1.0e-3)
            {
                lastCachedPhaseDeg = smSubPhaseDeg;
                if (smSubPhaseDeg >= 179.5 && smSubPhaseDeg <= 180.5)
                {
                    cachedPhasePol = -1.0;
                    cachedPhaseA = 1.0;
                }
                else
                {
                    cachedPhasePol = (smSubPhaseDeg >= 180.0) ? -1.0 : 1.0;
                    const double effDeg = (smSubPhaseDeg >= 180.0) ? (smSubPhaseDeg - 180.0) : smSubPhaseDeg;
                    if (effDeg < 0.05)
                    {
                        cachedPhaseA = 1.0;
                    }
                    else
                    {
                        const double tanHalfPhi = std::tan(0.5 * effDeg * (kPi / 180.0));
                        const double omegaC = tanHalfPhaseW / std::max(1.0e-6, tanHalfPhi);
                        cachedPhaseA = std::clamp((omegaC - 1.0) / (omegaC + 1.0), -0.9999, 0.9999);
                    }
                }
            }

            if (cachedPhaseA >= 0.999999)
            {
                subPostPhase *= cachedPhasePol;
                subAllpassZ1 = 0.0;
            }
            else
            {
                const double apOut = cachedPhaseA * subPostPhase + subAllpassZ1;
                subAllpassZ1 = subPostPhase - cachedPhaseA * apOut;
                subPostPhase = cachedPhasePol * apOut;
            }
        }
        else
        {
            subAllpassZ1 = 0.0;
            lastCachedPhaseDeg = 0.0;
            cachedPhaseA = 1.0;
            cachedPhasePol = 1.0;
        }

        // Real-time smoothed sub-to-dry low-end phase correlation (frequency-doubled for f0/2 modes)
        const double subPostQuad90 = quadAllpassA * subPostPhase + subPostQuadAllpassZ1;
        subPostQuadAllpassZ1 = subPostPhase - quadAllpassA * subPostQuad90;
        double corrRefSub = subPostPhase;
        if (subMode != 2)
        {
            const double subNormInv = 1.0 / std::max(0.02, subEnv);
            const double sn = std::clamp(subPostPhase   * subNormInv, -2.5, 2.5);
            const double qn = std::clamp(subPostQuad90  * subNormInv, -2.5, 2.5);
            corrRefSub = (sn * sn - qn * qn) * subEnv;
        }
        corrXY += (lowMono * corrRefSub    - corrXY) * corrCoeff;
        corrXX += (lowMono * lowMono       - corrXX) * corrCoeff;
        corrYY += (corrRefSub * corrRefSub - corrYY) * corrCoeff;

        const double subSig = subPostPhase * (smSubLevel * 1.35);

        // 5. Psychoacoustic Upper Harmonics (MaxxBass / RBass style H2 / H3 / H4 + Order Tilt, ADAA1 anti-aliased)
        harmRmsEnv += (lowMono * lowMono - harmRmsEnv) * rmsCoeff;
        const double lowRms = std::sqrt(std::max(1.0e-7, harmRmsEnv));
        // Smooth silence gate prevents normScale from amplifying noise floor when input is silent
        const double silenceGate = std::clamp((lowRms - 0.002) / 0.015, 0.0, 1.0);
        const double normScale = std::clamp(0.45 / std::max(0.04, lowRms), 0.6, 4.5) * silenceGate;
        const double u = 1.6 * harmInputSat.process((lowMono * normScale) / 1.6);

        // Warm Even (H2) vs Punchy Odd (H3 + subtle H4) + Dedicated Chebyshev H4 upper-bass cut (ADAA1)
        const double hEven = harmEvenDc.process(0.85 * (u * u) + 0.35 * harmEvenAdaa.process(1.5 * u, 0.35));
        const double h3 = harmOddAdaa.process(2.5 * u) - 0.86 * u;
        const double h4Base = (2.0 * u * u - 1.0) * std::min(1.0, std::abs(u) * 1.6) * 0.22;

        // C1-smooth peak-normalized Chebyshev T4(u) = 8 u^4 - 8 u^2 + 1 for pure H4 upper-bass cut without H2 leakage
        const double u4In = (lowMono / std::max(0.04, lowRms * 1.41421356)) * silenceGate;
        const double au4 = std::abs(u4In);
        const double u4 = (au4 <= 0.95)
            ? u4In
            : std::copysign(0.95 + 0.10 * std::tanh((au4 - 0.95) * 10.0), u4In);
        const double u4Sq = u4 * u4;
        const double h4Cut = harmH4Dc.process(harmH4Sat.process((8.0 * u4Sq * u4Sq - 8.0 * u4Sq + 1.0) * 0.48));

        const double warmAmt = std::max(0.0, -smHarmShape); // 0..1: warm 2nd/3rd body
        const double cutAmt  = std::max(0.0,  smHarmShape); // 0..1: punchy 3rd/4th cut-through

        const double hOdd = harmOddDc.process(h3 * (1.0 + 0.15 * warmAmt + 0.35 * cutAmt)
                                            + h4Base * (1.0 - 0.85 * warmAmt));

        const double oddMix = 0.5 * (smOddEven + 1.0); // 0 = pure even, 1 = pure odd
        const double evenWeight = 1.0 + 0.30 * warmAmt - 0.72 * cutAmt;
        const double harmBlend = (1.0 - oddMix) * (hEven * evenWeight)
                               + oddMix * hOdd
                               + 0.65 * cutAmt * h4Cut;

        // Band-limit strictly above crossover & below ceiling, envelope-shaped by low band
        double harmSig = harmHp2.process(harmHp1.process(harmBlend));
        harmSig = harmLp2.process(harmLp1.process(harmSig));
        const double envGate = std::min(1.0, subEnv * 4.5);
        // Dynamic harmonic envelope: tight transient pop on upper-bass cut, exact legacy at harmShape=0
        const double dynHarmEnv = 1.0 + 0.40 * cutAmt * std::min(1.0, transientDelta * 5.0);
        harmSig = 0.65 * harmLimiter.process(harmSig * 1.6) * envGate * dynHarmEnv * (smHarmonics * 1.15);

        subSqSum  += subSig * subSig;
        harmSqSum += harmSig * harmSig;

        // 6. Fast Sub-Band Tightener (locks sub level without pumping highs) & Recombine / Solo Low
        const double subBandL = lowL + subSig;
        const double subBandR = lowR + subSig;
        const double subBandAbs = std::abs(0.5 * (subBandL + subBandR));
        subTightEnv += (subBandAbs - subTightEnv) * (subBandAbs > subTightEnv ? tightAtt : tightRel);

        double tightGain = 1.0;
        if (smSubTight > 1.0e-4)
        {
            const double threshLin = dbToLin(-6.0 - 18.0 * smSubTight);
            const double slope = smSubTight * (5.0 / 6.0);
            double gr = 1.0;
            if (subTightEnv > threshLin && subTightEnv > 1.0e-7)
                gr = std::pow(threshLin / subTightEnv, slope);
            const double makeup = 1.0 + smSubTight * 0.35;
            tightGain = std::clamp(gr * makeup, 0.15, 1.5);
        }

        double lowOutL = soloLow ? (subSig * tightGain) : (subBandL * tightGain);
        double lowOutR = soloLow ? (subSig * tightGain) : (subBandR * tightGain);

        // 6b. Zero-Latency Soft-Knee Sub Limiter (1 ms attack / 45 ms program-release, low+sub path only)
        if (subLimActive)
        {
            const double subLimPeak = std::max(std::abs(lowOutL), std::abs(lowOutR));
            const double xDb = linToDb(std::max(1.0e-7, subLimPeak));
            constexpr double kKneeDb = 3.0;
            constexpr double kHalfKnee = 0.5 * kKneeDb;
            double targetGrDb = 0.0;
            if (xDb > smSubLimitDb - kHalfKnee)
            {
                if (xDb < smSubLimitDb + kHalfKnee)
                {
                    const double d = xDb - (smSubLimitDb - kHalfKnee);
                    targetGrDb = (d * d) / (2.0 * kKneeDb);
                }
                else
                {
                    targetGrDb = xDb - smSubLimitDb;
                }
            }

            // Program-dependent release: 45 ms on transients, extending to ~75 ms on sustained sub (zero std::exp per sample)
            const double relSec = 0.045 + 0.030 * std::min(1.0, subLimGrDb / 6.0);
            const double invLimTau = 1.0 / (relSec * sampleRate);
            const double subLimRel = invLimTau * (1.0 - 0.5 * invLimTau);
            subLimGrDb += (targetGrDb - subLimGrDb) * (targetGrDb > subLimGrDb ? subLimAtt : subLimRel);
            maxSubLimGrDb = std::max(maxSubLimGrDb, subLimGrDb);

            const double subLimGain = dbToLin(-subLimGrDb);
            lowOutL *= subLimGain;
            lowOutR *= subLimGain;
        }
        else if (subLimGrDb > 1.0e-4)
        {
            subLimGrDb += (0.0 - subLimGrDb) * subLimRelOff;
            const double subLimGain = dbToLin(-subLimGrDb);
            lowOutL *= subLimGain;
            lowOutR *= subLimGain;
        }
        else
        {
            subLimGrDb = 0.0;
        }

        // 6c. External Sidechain Sub Ducking (ducks sub/low band cleanly on kick while keeping highs intact)
        if (hasSc && scDuckT > 1.0e-4)
        {
            const double scAbs = std::max(std::abs(static_cast<double>(scPtrL[i])), std::abs(static_cast<double>(scPtrR[i])));
            scDuckEnv += ((scAbs > scDuckEnv) ? scDuckAtt : scDuckRel) * (scAbs - scDuckEnv);
            const double scGain = 1.0 / (1.0 + scDuckT * 8.0 * scDuckEnv);
            lowOutL *= scGain;
            lowOutR *= scGain;
        }
        else if (scDuckEnv > 1.0e-5)
        {
            scDuckEnv *= (1.0 - scDuckRel);
        }

        double wetL = 0.0;
        double wetR = 0.0;
        if (soloLow)
        {
            wetL = lowOutL + harmSig;
            wetR = wetL;
        }
        else
        {
            wetL = lowOutL + highL + harmSig;
            wetR = lowOutR + highR + harmSig;
        }

        // 7. Sub-Sonic HPF (24 dB/oct Butterworth rumble filter)
        if (hpfOn)
        {
            wetL = subSonicHp2[0].process(subSonicHp1[0].process(wetL));
            wetR = subSonicHp2[1].process(subSonicHp1[1].process(wetR));
        }

        // 8. ITU-R BS.1770-4 K-weighted 1:1 Auto-Gain
        const double kDryL = kwDry[0].process(dryPhaseL);
        const double kDryR = kwDry[1].process(dryPhaseR);
        const double kWetL = kwWet[0].process(wetL);
        const double kWetR = kwWet[1].process(wetR);
        kwDryPower += (0.5 * (kDryL * kDryL + kDryR * kDryR) - kwDryPower) * kwCoeff;
        kwWetPower += (0.5 * (kWetL * kWetL + kWetR * kWetR) - kwWetPower) * kwCoeff;

        double targetAg = 1.0;
        if (autoGain && !soloLow && kwDryPower > 1.0e-7 && kwWetPower > 1.0e-7)
        {
            targetAg = std::clamp(std::sqrt(kwDryPower / kwWetPower), 0.25, 4.0);
        }
        smoothAutoGain += (targetAg - smoothAutoGain) * agSmooth;

        wetL *= smoothAutoGain;
        wetR *= smoothAutoGain;

        // 9. Phase-Matched Delta / Parallel Mix / Output Trim
        double outL = 0.0;
        double outR = 0.0;
        if (deltaMode)
        {
            outL = (wetL - dryPhaseL) * smOutGain;
            outR = (wetR - dryPhaseR) * smOutGain;
        }
        else if (soloLow)
        {
            outL = wetL * smOutGain;
            outR = wetR * smOutGain;
        }
        else
        {
            outL = (dryPhaseL * (1.0 - smMix) + wetL * smMix) * smOutGain;
            outR = (dryPhaseR * (1.0 - smMix) + wetR * smMix) * smOutGain;
        }

        chL[i] = static_cast<float>(outL);
        if (chR)
            chR[i] = static_cast<float>(outR);

        pkOutL = std::max(pkOutL, std::abs(outL));
        pkOutR = std::max(pkOutR, std::abs(outR));

        postRing[wIdx & kMask] = static_cast<float>(0.5 * (outL + outR));
        ++wIdx;
    }

    ringWriteIdx.store(wIdx, std::memory_order_release);

    const double invN = 1.0 / static_cast<double>(numSamples);
    const double subRms  = std::sqrt(subSqSum * invN);
    const double harmRms = std::sqrt(harmSqSum * invN);

    const float subDbVal  = static_cast<float>(std::max(-60.0, linToDb(subRms)));
    const float harmDbVal = static_cast<float>(std::max(-60.0, linToDb(harmRms)));

    mInDbL.store(static_cast<float>(std::max(-60.0, linToDb(pkInL))), std::memory_order_relaxed);
    mInDbR.store(static_cast<float>(std::max(-60.0, linToDb(pkInR))), std::memory_order_relaxed);
    mOutDbL.store(static_cast<float>(std::max(-60.0, linToDb(pkOutL))), std::memory_order_relaxed);
    mOutDbR.store(static_cast<float>(std::max(-60.0, linToDb(pkOutR))), std::memory_order_relaxed);
    mSubDb.store(subDbVal, std::memory_order_relaxed);
    mHarmDb.store(harmDbVal, std::memory_order_relaxed);
    mSubAct.store(std::clamp((subDbVal + 48.0f) / 42.0f, 0.0f, 1.0f), std::memory_order_relaxed);
    mHarmAct.store(std::clamp((harmDbVal + 48.0f) / 42.0f, 0.0f, 1.0f), std::memory_order_relaxed);
    mAutoGainDb.store(static_cast<float>(linToDb(smoothAutoGain)), std::memory_order_relaxed);

    double phaseCorrVal = 0.0;
    const double corrDenom = std::sqrt(std::max(0.0, corrXX * corrYY));
    if (corrDenom > 1.0e-7)
        phaseCorrVal = std::clamp(corrXY / corrDenom, -1.0, 1.0);
    mPhaseCorr.store(static_cast<float>(phaseCorrVal), std::memory_order_relaxed);

    const double refMag = std::hypot(refCorr0, refCorr90);
    if (refMag > 1.0e-7)
    {
        double deg = std::atan2(refCorr90, refCorr0) * (180.0 / kPi);
        if (subMode == 2)
        {
            if (deg < 0.0)
                deg += 360.0;
            lastSolvedPhaseDeg = std::clamp(deg, 0.0, 359.9);
        }
        else
        {
            // Frequency-doubled sub correlation returns 2*delta -> divide by 2 for exact sub-octave phase lag
            deg *= 0.5;
            if (deg < 0.0)
                deg += 180.0;
            lastSolvedPhaseDeg = std::clamp(deg, 0.0, 179.9);
        }
    }
    mOptimalPhaseDeg.store(static_cast<float>(lastSolvedPhaseDeg), std::memory_order_relaxed);
    mSubLimGrDb.store(static_cast<float>(maxSubLimGrDb), std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inDbL           = mInDbL.load(std::memory_order_relaxed);
    s.inDbR           = mInDbR.load(std::memory_order_relaxed);
    s.outDbL          = mOutDbL.load(std::memory_order_relaxed);
    s.outDbR          = mOutDbR.load(std::memory_order_relaxed);
    s.subActivity     = mSubAct.load(std::memory_order_relaxed);
    s.harmActivity    = mHarmAct.load(std::memory_order_relaxed);
    s.subDb           = mSubDb.load(std::memory_order_relaxed);
    s.harmDb          = mHarmDb.load(std::memory_order_relaxed);
    s.autoGainDb      = mAutoGainDb.load(std::memory_order_relaxed);
    s.phaseCorr       = mPhaseCorr.load(std::memory_order_relaxed);
    s.optimalPhaseDeg = mOptimalPhaseDeg.load(std::memory_order_relaxed);
    s.subLimGrDb      = mSubLimGrDb.load(std::memory_order_relaxed);
    return s;
}

void Processor::copySpectrumBuffers(std::array<float, kFftSize>& preOut,
                                    std::array<float, kFftSize>& postOut) const noexcept
{
    const uint32_t wIdx = ringWriteIdx.load(std::memory_order_acquire);
    constexpr uint32_t kMask = static_cast<uint32_t>(kFftSize - 1);
    const uint32_t start = wIdx - static_cast<uint32_t>(kFftSize);
    for (int i = 0; i < kFftSize; ++i)
    {
        const uint32_t idx = (start + static_cast<uint32_t>(i)) & kMask;
        preOut[static_cast<size_t>(i)]  = preRing[idx];
        postOut[static_cast<size_t>(i)] = postRing[idx];
    }
}
} // namespace NSub

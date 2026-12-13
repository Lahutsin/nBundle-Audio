#include "NFilterProcessor.h"
#include <algorithm>
#include <cmath>

namespace NFilter
{
void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    const int maxCombSamples = static_cast<int>(std::ceil(sr / 18.0)) + 16;
    filterA.prepare(maxCombSamples);
    filterB.prepare(maxCombSamples);
    reset();
}

void Processor::reset()
{
    filterA.reset();
    filterB.reset();
    lfoPhase = 0.0;
    prevLfoPhaseL = 0.0;
    prevLfoPhaseR = 0.0;
    shHoldL = 0.0;
    shHoldR = 0.0;
    envFollower = 0.0;
    stepPhase = 0.0;
    trigEnv = 0.0;
    trigWasAbove = false;
    trigHoldoff = 0;
    trigFlashSamples = 0;
}

double Processor::processFilterUnit(FilterUnit& unit,
                                    int ch,
                                    int mode,
                                    double x,
                                    double g,
                                    double kSvf,
                                    double fc,
                                    double drive,
                                    double res,
                                    double maxFreq) noexcept
{
    const double inDriven = (drive > 1.0e-4)
        ? std::tanh(x * (1.0 + drive * 2.5)) / (1.0 + drive * 0.85)
        : x;

    double lp = 0.0, bp = 0.0, hp = 0.0, notch = 0.0;
    if (mode == 0) // LP 24dB
    {
        unit.stage1[static_cast<size_t>(ch)].process(inDriven, g, kSvf, drive, lp, bp, hp, notch);
        unit.stage2[static_cast<size_t>(ch)].process(lp,       g, kSvf, drive * 0.5, lp, bp, hp, notch);
        return lp;
    }
    if (mode == 1) // LP 12dB
    {
        unit.stage1[static_cast<size_t>(ch)].process(inDriven, g, kSvf, drive, lp, bp, hp, notch);
        return lp;
    }
    if (mode == 2) // HP 24dB
    {
        unit.stage1[static_cast<size_t>(ch)].process(inDriven, g, kSvf, drive, lp, bp, hp, notch);
        unit.stage2[static_cast<size_t>(ch)].process(hp,       g, kSvf, drive * 0.5, lp, bp, hp, notch);
        return hp;
    }
    if (mode == 3) // BP 12dB
    {
        unit.stage1[static_cast<size_t>(ch)].process(inDriven, g, kSvf, drive, lp, bp, hp, notch);
        return bp * (1.0 + res * 0.65);
    }
    if (mode == 4) // NOTCH
    {
        unit.stage1[static_cast<size_t>(ch)].process(inDriven, g, kSvf, drive, lp, bp, hp, notch);
        return notch;
    }

    // Mode 5: COMB / FORMANT
    auto& cb = unit.comb[static_cast<size_t>(ch)];
    const int bufLen = static_cast<int>(cb.delayBuf.size());
    const double delaySamples = std::clamp(sr / std::max(20.0, fc), 2.0, static_cast<double>(bufLen - 3));
    const double readPos = static_cast<double>(cb.writeIdx) - delaySamples;
    const double wrappedPos = (readPos < 0.0) ? (readPos + bufLen) : readPos;
    const int idx0 = static_cast<int>(wrappedPos) % bufLen;
    const int idx1 = (idx0 + 1) % bufLen;
    const double frac = wrappedPos - std::floor(wrappedPos);
    const double delayed = cb.delayBuf[static_cast<size_t>(idx0)] * (1.0 - frac)
                         + cb.delayBuf[static_cast<size_t>(idx1)] * frac;

    cb.lpState = 0.65 * delayed + 0.35 * cb.lpState;
    const double fb = std::clamp(0.18 + res * 0.76, 0.0, 0.94);
    double combNext = inDriven + fb * cb.lpState;
    if (drive > 1.0e-4)
        combNext = std::tanh(combNext * (1.0 + drive * 1.8));

    cb.delayBuf[static_cast<size_t>(cb.writeIdx)] = combNext;
    cb.writeIdx = (cb.writeIdx + 1) % bufLen;

    const double gF1 = std::tan(nbundle::dsp::kPi * std::clamp(fc * 0.9, 40.0, maxFreq) / sr);
    const double gF2 = std::tan(nbundle::dsp::kPi * std::clamp(fc * 2.35, 80.0, maxFreq) / sr);
    double fLp1, fBp1, fHp1, fN1;
    double fLp2, fBp2, fHp2, fN2;
    cb.formantBp1.process(inDriven, gF1, 0.35, drive * 0.5, fLp1, fBp1, fHp1, fN1);
    cb.formantBp2.process(inDriven, gF2, 0.42, drive * 0.5, fLp2, fBp2, fHp2, fN2);

    return 0.65 * (0.5 * inDriven + 0.5 * delayed) + 0.45 * (fBp1 + 0.65 * fBp2);
}

double Processor::evalLfoWave(int shape, double phase01, double& shHold, double prevPhase01, uint32_t& rng) noexcept
{
    const double p = phase01 - std::floor(phase01);
    switch (shape)
    {
        case 0: // Sine
            return std::sin(nbundle::dsp::kTwoPi * p);
        case 1: // Triangle
            return 1.0 - 4.0 * std::abs(std::round(p - 0.25) - (p - 0.25));
        case 2: // Saw
            return 2.0 * p - 1.0;
        case 3: // Square
            return (p < 0.5) ? 1.0 : -1.0;
        case 4: // S&H
        default:
            if (p < prevPhase01)
            {
                rng = rng * 1664525u + 1013904223u;
                shHold = (static_cast<double>(rng & 0xFFFFu) / 32767.5) - 1.0;
            }
            return shHold;
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm)
{
    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const bool powerOn = nbundle::dsp::loadBool(apvts, params::kPower, true);
    meterPower.store(powerOn, std::memory_order_relaxed);

    // Measure input peak for meters even when bypassed
    double inPeakL = 0.0;
    double inPeakR = 0.0;
    {
        const float* inL = buffer.getReadPointer(0);
        const float* inR = (numChannels > 1) ? buffer.getReadPointer(1) : inL;
        for (int i = 0; i < numSamples; ++i)
        {
            inPeakL = std::max(inPeakL, static_cast<double>(std::abs(inL[i])));
            inPeakR = std::max(inPeakR, static_cast<double>(std::abs(inR[i])));
        }
    }

    if (!powerOn)
    {
        meterInL.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
        meterInR.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
        meterOutL.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
        meterOutR.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
        return;
    }

    const int    filterMode    = std::clamp(nbundle::dsp::loadInt(apvts, params::kFilterMode, 0), 0, params::kFilterModeCount - 1);
    const int    filterRouting = std::clamp(nbundle::dsp::loadInt(apvts, params::kFilterRouting, 0), 0, params::kFilterRoutingCount - 1);
    const int    filterBMode   = std::clamp(nbundle::dsp::loadInt(apvts, params::kFilterBMode, 2), 0, params::kFilterModeCount - 1);
    const double tgtBMorph     = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kFilterBMorph, 0.0f)), -36.0, 36.0);
    const double tgtCutoff     = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kCutoff, 1200.0f)), 20.0, 20000.0);
    const double tgtRes     = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kResonance, 25.0f)) * 0.01, 0.0, 0.95);
    const double tgtDrive   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDrive, 12.0f)) * 0.01, 0.0, 1.0);
    const double tgtSpread  = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kSpread, 0.0f)) * 0.01, -1.0, 1.0);
    const double tgtMix     = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f)) * 0.01, 0.0, 1.0);
    const double outDb      = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kOutput, 0.0f)), -12.0, 12.0);
    const double tgtOutGain = nbundle::dsp::dbToLin(outDb);

    const int    lfoShape   = std::clamp(nbundle::dsp::loadInt(apvts, params::kLfoShape, 0), 0, params::kLfoShapeCount - 1);
    const bool   lfoSync    = nbundle::dsp::loadBool(apvts, params::kLfoSync, false);
    const double lfoRateHz  = lfoSync
        ? (1000.0 / std::max(10.0, nbundle::dsp::syncDivisionToMs(nbundle::dsp::loadInt(apvts, params::kLfoSyncDiv, 5), hostBpm)))
        : std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLfoRate, 1.2f)), 0.05, 20.0);
    const double lfoDepth   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLfoDepth, 30.0f)) * 0.01, -1.0, 1.0);
    const double lfoStereo  = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLfoStereo, 0.0f)) / 360.0, 0.0, 0.5);

    const double envDepth   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kEnvDepth, 0.0f)) * 0.01, -1.0, 1.0);
    const double envAtkMs   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kEnvAttack, 10.0f)), 1.0, 100.0);
    const double envRelMs   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kEnvRelease, 150.0f)), 10.0, 1000.0);
    const double atkCoeff   = std::exp(-1.0 / (0.001 * envAtkMs * sr));
    const double relCoeff   = std::exp(-1.0 / (0.001 * envRelMs * sr));

    const double stepDepth  = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kStepDepth, 0.0f)) * 0.01, -1.0, 1.0);
    const bool   stepSync   = nbundle::dsp::loadBool(apvts, params::kStepSync, true);
    const double stepRateHz = stepSync
        ? (1000.0 / std::max(10.0, nbundle::dsp::syncDivisionToMs(nbundle::dsp::loadInt(apvts, params::kStepSyncDiv, 2), hostBpm)))
        : std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kStepRate, 4.0f)), 0.25, 20.0);

    const bool   trigReset    = nbundle::dsp::loadBool(apvts, params::kTrigReset, false);
    const double trigThreshDb = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kTrigThresh, -18.0f)), -48.0, 0.0);
    const double trigThreshLin = nbundle::dsp::dbToLin(trigThreshDb);
    const double trigRelCoeff = std::exp(-1.0 / (0.030 * sr));
    const int    trigHoldoffSamples = static_cast<int>(0.025 * sr);
    const int    trigFlashMaxSamples = static_cast<int>(0.085 * sr);

    std::array<double, 8> stepLevels {};
    for (int s = 0; s < 8; ++s)
        stepLevels[static_cast<size_t>(s)] = std::clamp(
            static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kStepIds[static_cast<size_t>(s)], 0.5f)), 0.0, 1.0);

    const double smoothAlpha = 1.0 - std::exp(-1.0 / (0.004 * sr));
    const double stepSlewAlpha = 1.0 - std::exp(-1.0 / (0.0025 * sr));
    const double lfoInc = lfoRateHz / sr;
    const double stepInc = stepRateHz / sr;
    const double maxFreq = std::min(20000.0, sr * 0.45);

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    double outPeakL = 0.0;
    double outPeakR = 0.0;
    double lastFcL = tgtCutoff;
    double lastFcR = tgtCutoff;
    double lastFcBL = tgtCutoff;
    double lastFcBR = tgtCutoff;
    double lastLfo = 0.0;
    double lastEnv = 0.0;
    double lastStepV = 0.0;
    int lastStepIdx = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        smCutoff  += (tgtCutoff  - smCutoff)  * smoothAlpha;
        smRes     += (tgtRes     - smRes)     * smoothAlpha;
        smDrive   += (tgtDrive   - smDrive)   * smoothAlpha;
        smSpread  += (tgtSpread  - smSpread)  * smoothAlpha;
        smMix     += (tgtMix     - smMix)     * smoothAlpha;
        smOutGain += (tgtOutGain - smOutGain) * smoothAlpha;
        smBMorph  += (tgtBMorph  - smBMorph)  * smoothAlpha;

        const double dryL = static_cast<double>(chL[i]);
        const double dryR = chR ? static_cast<double>(chR[i]) : dryL;

        // 0. Transient Trigger Reset (rising edge above trigThreshLin with holdoff & hysteresis)
        const double rect = std::max(std::abs(dryL), std::abs(dryR));
        trigEnv = (rect > trigEnv) ? rect : (trigRelCoeff * trigEnv + (1.0 - trigRelCoeff) * rect);
        if (trigHoldoff > 0)
            --trigHoldoff;
        if (trigFlashSamples > 0)
            --trigFlashSamples;

        if (trigReset)
        {
            if (trigHoldoff <= 0 && !trigWasAbove && rect >= trigThreshLin)
            {
                lfoPhase = 0.0;
                prevLfoPhaseL = 0.0;
                prevLfoPhaseR = 0.0;
                stepPhase = 0.0;
                trigWasAbove = true;
                trigHoldoff = trigHoldoffSamples;
                trigFlashSamples = trigFlashMaxSamples;
            }
            else if (trigWasAbove && trigEnv < trigThreshLin * 0.65)
            {
                trigWasAbove = false;
            }
        }
        else
        {
            trigWasAbove = false;
        }

        // 1. Envelope follower
        const double envCoeff = (rect > envFollower) ? atkCoeff : relCoeff;
        envFollower = envCoeff * envFollower + (1.0 - envCoeff) * rect;
        const double envNorm = std::clamp(envFollower * 2.2, 0.0, 1.0);

        // 2. LFO (L + R with stereo phase offset)
        const double phL = lfoPhase;
        const double phR = lfoPhase + lfoStereo - std::floor(lfoPhase + lfoStereo);
        const double lfoL = evalLfoWave(lfoShape, phL, shHoldL, prevLfoPhaseL, rngStateL);
        const double lfoR = evalLfoWave(lfoShape, phR, shHoldR, prevLfoPhaseR, rngStateR);
        prevLfoPhaseL = phL;
        prevLfoPhaseR = phR;
        lfoPhase += lfoInc;
        if (lfoPhase >= 1.0)
            lfoPhase -= std::floor(lfoPhase);

        // 3. 8-Step Sequencer
        const int curStep = std::clamp(static_cast<int>(std::floor(stepPhase)), 0, 7);
        const double tgtStep = stepLevels[static_cast<size_t>(curStep)];
        smStepVal += (tgtStep - smStepVal) * stepSlewAlpha;
        stepPhase += stepInc;
        if (stepPhase >= 8.0)
            stepPhase -= 8.0 * std::floor(stepPhase / 8.0);

        // Sum modulation in octaves (up to +/- 4 octaves per source)
        constexpr double kModOctRange = 3.8;
        const double envOct  = envNorm   * envDepth  * kModOctRange;
        const double stepOct = smStepVal * stepDepth * kModOctRange;
        const double lfoOctL = lfoL      * lfoDepth  * kModOctRange;
        const double lfoOctR = lfoR      * lfoDepth  * kModOctRange;
        const double sprOct  = smSpread  * 1.25;

        const double fcL = std::clamp(smCutoff * std::pow(2.0, lfoOctL + envOct + stepOct - sprOct), 20.0, maxFreq);
        const double fcR = std::clamp(smCutoff * std::pow(2.0, lfoOctR + envOct + stepOct + sprOct), 20.0, maxFreq);
        const double morphRatio = std::pow(2.0, smBMorph / 12.0);
        const double fcBL = std::clamp(fcL * morphRatio, 20.0, maxFreq);
        const double fcBR = std::clamp(fcR * morphRatio, 20.0, maxFreq);

        // Process L and R through selected filter topology & routing
        const double kSvf = std::max(0.05, 2.0 * (1.0 - smRes * 0.96));
        const double gL   = std::tan(nbundle::dsp::kPi * fcL / sr);
        const double gR   = std::tan(nbundle::dsp::kPi * fcR / sr);
        const double gBL  = std::tan(nbundle::dsp::kPi * fcBL / sr);
        const double gBR  = std::tan(nbundle::dsp::kPi * fcBR / sr);

        auto processRouted = [&](int ch, double dry, double gA, double fcA, double gB, double fcB) -> double
        {
            const double outA = processFilterUnit(filterA, ch, filterMode, dry, gA, kSvf, fcA, smDrive, smRes, maxFreq);
            if (filterRouting == 1) // SERIAL: A -> B
                return processFilterUnit(filterB, ch, filterBMode, outA, gB, kSvf, fcB, smDrive * 0.35, smRes, maxFreq);
            if (filterRouting == 2) // PARALLEL: 0.5 * (A + B)
            {
                const double outB = processFilterUnit(filterB, ch, filterBMode, dry, gB, kSvf, fcB, smDrive, smRes, maxFreq);
                return 0.5 * (outA + outB);
            }
            return outA; // SINGLE
        };

        const double wetL = processRouted(0, dryL, gL, fcL, gBL, fcBL);
        const double outL = (dryL * (1.0 - smMix) + wetL * smMix) * smOutGain;
        chL[i] = static_cast<float>(outL);
        outPeakL = std::max(outPeakL, std::abs(outL));

        if (chR)
        {
            const double wetR = processRouted(1, dryR, gR, fcR, gBR, fcBR);
            const double outR = (dryR * (1.0 - smMix) + wetR * smMix) * smOutGain;
            chR[i] = static_cast<float>(outR);
            outPeakR = std::max(outPeakR, std::abs(outR));
        }
        else
        {
            outPeakR = outPeakL;
        }

        lastFcL = fcL;
        lastFcR = fcR;
        lastFcBL = fcBL;
        lastFcBR = fcBR;
        lastLfo = lfoL;
        lastEnv = envNorm;
        lastStepV = smStepVal;
        lastStepIdx = curStep;
    }

    meterInL.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
    meterInR.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
    meterOutL.store(static_cast<float>(nbundle::dsp::linToDb(outPeakL)), std::memory_order_relaxed);
    meterOutR.store(static_cast<float>(nbundle::dsp::linToDb(outPeakR)), std::memory_order_relaxed);
    meterModCutoffL.store(static_cast<float>(lastFcL), std::memory_order_relaxed);
    meterModCutoffR.store(static_cast<float>(lastFcR), std::memory_order_relaxed);
    meterModCutoffBL.store(static_cast<float>(lastFcBL), std::memory_order_relaxed);
    meterModCutoffBR.store(static_cast<float>(lastFcBR), std::memory_order_relaxed);
    meterLfo.store(static_cast<float>(lastLfo), std::memory_order_relaxed);
    meterEnv.store(static_cast<float>(lastEnv), std::memory_order_relaxed);
    meterStepVal.store(static_cast<float>(lastStepV), std::memory_order_relaxed);
    meterStepIdx.store(lastStepIdx, std::memory_order_relaxed);
    meterTrigActive.store(trigFlashSamples > 0, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inLDb       = meterInL.load(std::memory_order_relaxed);
    m.inRDb       = meterInR.load(std::memory_order_relaxed);
    m.outLDb      = meterOutL.load(std::memory_order_relaxed);
    m.outRDb      = meterOutR.load(std::memory_order_relaxed);
    m.modCutoffL  = meterModCutoffL.load(std::memory_order_relaxed);
    m.modCutoffR  = meterModCutoffR.load(std::memory_order_relaxed);
    m.modCutoffBL = meterModCutoffBL.load(std::memory_order_relaxed);
    m.modCutoffBR = meterModCutoffBR.load(std::memory_order_relaxed);
    m.lfoValue    = meterLfo.load(std::memory_order_relaxed);
    m.envValue    = meterEnv.load(std::memory_order_relaxed);
    m.stepValue   = meterStepVal.load(std::memory_order_relaxed);
    m.stepIndex   = meterStepIdx.load(std::memory_order_relaxed);
    m.trigActive  = meterTrigActive.load(std::memory_order_relaxed);
    m.powerOn     = meterPower.load(std::memory_order_relaxed);
    return m;
}

double Processor::evaluateResponseDb(int mode,
                                     double freqHz,
                                     double cutoffHz,
                                     double resonancePct,
                                     double sampleRate) noexcept
{
    const double fs = std::max(8000.0, sampleRate);
    const double fc = std::clamp(cutoffHz, 20.0, fs * 0.45);
    const double f  = std::clamp(freqHz, 10.0, fs * 0.48);
    const double res = std::clamp(resonancePct * 0.01, 0.0, 0.95);
    const double q = 0.5 / std::max(0.05, 1.0 - res * 0.96);

    if (mode == 5) // COMB / FORMANT
    {
        const double delaySamples = std::clamp(fs / fc, 2.0, fs / 18.0);
        const double w = nbundle::dsp::kTwoPi * f / fs;
        const double fb = std::clamp(0.18 + res * 0.76, 0.0, 0.94);
        const double cosWd = std::cos(w * delaySamples);
        const double combMagSq = 1.0 / std::max(0.02, 1.0 + fb * fb - 2.0 * fb * cosWd);
        const double combDb = 10.0 * std::log10(combMagSq);
        // Subtle formant envelope accent
        const double r1 = f / std::max(40.0, fc * 0.9);
        const double r2 = f / std::max(80.0, fc * 2.35);
        const double fBump = 4.5 / (1.0 + 3.0 * (r1 - 1.0 / r1) * (r1 - 1.0 / r1))
                           + 3.0 / (1.0 + 3.0 * (r2 - 1.0 / r2) * (r2 - 1.0 / r2));
        return std::clamp(combDb * 0.55 + fBump - 2.0, -36.0, 24.0);
    }

    const double ratio = f / fc;
    const double r2 = ratio * ratio;
    const double denom = std::sqrt(std::max(1.0e-8, (1.0 - r2) * (1.0 - r2) + (ratio / q) * (ratio / q)));

    double mag = 1.0;
    switch (mode)
    {
        case 0: // LP 24dB
            mag = 1.0 / (denom * denom);
            break;
        case 1: // LP 12dB
            mag = 1.0 / denom;
            break;
        case 2: // HP 24dB
            mag = (r2 * r2) / (denom * denom);
            break;
        case 3: // BP 12dB
            mag = ((ratio / q) / denom) * (1.0 + res * 0.65);
            break;
        case 4: // NOTCH
            mag = std::abs(1.0 - r2) / denom;
            break;
        default:
            break;
    }
    return std::clamp(20.0 * std::log10(std::max(1.0e-5, mag)), -36.0, 24.0);
}
} // namespace NFilter

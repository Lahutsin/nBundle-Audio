#include "NSubProcessor.h"
#include <algorithm>
#include <cmath>

namespace NSub
{
void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    lastXoverHz = -1.0;
    lastSubLpHz = -1.0;
    lastHarmCutHz = -1.0;
    lastHpfHz = -1.0;

    subDc.prepare(sampleRate, 6.0);
    harmEvenDc.prepare(sampleRate, 12.0);
    harmOddDc.prepare(sampleRate, 12.0);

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
    subDc.reset();
    subLimiter.reset();
    subFlipState = 1.0;
    subAbovePos = false;
    subEnv = 0.0;
    subAllpassZ1 = 0.0;
    lastCachedPhaseDeg = -1.0;
    cachedPhaseA = 1.0;
    cachedPhasePol = 1.0;
    smSubPhaseDeg = 0.0;

    harmEvenDc.reset();
    harmOddDc.reset();
    harmHp1.reset();
    harmHp2.reset();
    harmLp1.reset();
    harmLp2.reset();
    harmLimiter.reset();
    harmRmsEnv = 0.05;

    fastLowEnv = 0.0;
    slowLowEnv = 0.0;

    kwDryPower = 1.0e-5;
    kwWetPower = 1.0e-5;
    smoothAutoGain = 1.0;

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

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    using namespace nbundle::dsp;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const bool bypassed  = loadBool(state, params::bypass, false);
    const double xoverHz = std::clamp(static_cast<double>(loadFloat(state, params::xoverFreq, 80.0f)), 35.0, 140.0);
    const double subLvlT = std::clamp(static_cast<double>(loadFloat(state, params::subLevel, 40.0f)) * 0.01, 0.0, 1.0);
    const double subLpHz = std::clamp(static_cast<double>(loadFloat(state, params::subLp, 72.0f)), 35.0, 110.0);
    const double subPhaseT = std::clamp(static_cast<double>(loadFloat(state, params::subPhase, 0.0f)), 0.0, 360.0);
    const double harmT   = std::clamp(static_cast<double>(loadFloat(state, params::harmonics, 45.0f)) * 0.01, 0.0, 1.0);
    const double oddEvenT = std::clamp(static_cast<double>(loadFloat(state, params::oddEven, -20.0f)) * 0.01, -1.0, 1.0);
    const double harmCut = std::clamp(static_cast<double>(loadFloat(state, params::harmCutoff, 280.0f)), 120.0, 450.0);
    const double punchT  = std::clamp(static_cast<double>(loadFloat(state, params::punch, 30.0f)) * 0.01, 0.0, 1.0);
    const bool subMono   = loadBool(state, params::subMono, true);
    const bool hpfOn     = loadBool(state, params::hpfOn, true);
    const double hpfHz   = std::clamp(static_cast<double>(loadFloat(state, params::hpfFreq, 28.0f)), 18.0, 45.0);
    const bool soloLow   = loadBool(state, params::soloLow, false);
    const bool autoGain  = loadBool(state, params::autoGain, false);
    const bool deltaMode = loadBool(state, params::delta, false);
    const double mixT    = std::clamp(static_cast<double>(loadFloat(state, params::mix, 100.0f)) * 0.01, 0.0, 1.0);
    const double outGainT = dbToLin(std::clamp(static_cast<double>(loadFloat(state, params::output, 0.0f)), -12.0, 12.0));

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

    auto* chL = buffer.getWritePointer(0);
    auto* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    double pkInL = 0.0, pkInR = 0.0;
    double pkOutL = 0.0, pkOutR = 0.0;
    double subSqSum = 0.0;
    double harmSqSum = 0.0;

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
        smSubLevel    += (subLvlT   - smSubLevel)    * smoothCoeff;
        smSubPhaseDeg += (subPhaseT - smSubPhaseDeg) * smoothCoeff;
        smHarmonics   += (harmT     - smHarmonics)   * smoothCoeff;
        smOddEven   += (oddEvenT - smOddEven)   * smoothCoeff;
        smPunch     += (punchT   - smPunch)     * smoothCoeff;
        smMix       += (mixT     - smMix)       * smoothCoeff;
        smOutGain   += (outGainT - smOutGain)   * smoothCoeff;

        // 1. Phase-coherent LR4 2-band split
        double lowL  = xoverLp2[0].process(xoverLp1[0].process(dryL));
        double highL = xoverHp2[0].process(xoverHp1[0].process(dryL));
        double lowR  = xoverLp2[1].process(xoverLp1[1].process(dryR));
        double highR = xoverHp2[1].process(xoverHp1[1].process(dryR));

        const double lowMono = 0.5 * (lowL + lowR);

        // 2. Sub Mono: force everything below Crossover Freq to pure mono
        if (subMono)
        {
            lowL = lowMono;
            lowR = lowMono;
        }

        // 3. Low-End Punch / Tightness transient shaper
        const double absLow = std::abs(lowMono);
        fastLowEnv += (absLow - fastLowEnv) * (absLow > fastLowEnv ? fastAtt : fastRel);
        slowLowEnv += (absLow - slowLowEnv) * (absLow > slowLowEnv ? slowAtt : slowRel);

        const double transientDelta = std::max(0.0, fastLowEnv - slowLowEnv);
        const double punchGain = 1.0 + smPunch * std::min(0.65, transientDelta * 3.8);

        lowL *= punchGain;
        lowR *= punchGain;

        // 4. Sub-Octave Generator (zero-crossing flip-flop divider + envelope follower + 4th-order LP)
        const double detSig = subDetLp.process(subDetHp.process(lowMono));
        constexpr double kHyst = 0.0006;
        if (!subAbovePos && detSig > kHyst)
        {
            subAbovePos = true;
            subFlipState = -subFlipState;
        }
        else if (subAbovePos && detSig < -kHyst)
        {
            subAbovePos = false;
        }

        // Punch tightens the sub release envelope (150 ms -> 38 ms)
        const double subRelSec = 0.150 - smPunch * 0.112;
        const double subRel = 1.0 - std::exp(-1.0 / (std::max(0.025, subRelSec) * sampleRate));
        subEnv += (absLow - subEnv) * (absLow > subEnv ? subAtt : subRel);

        // Smooth divided wave through 4th-order Butterworth LP to yield pure sub-octave sine weight
        const double rawSub = subFlipState * subEnv * 1.45;
        double subSig = subSmoothLp2.process(subSmoothLp1.process(rawSub));
        subSig = subDc.process(subSig);
        subSig = 0.85 * subLimiter.process(subSig * 1.35) * (smSubLevel * 1.35);

        // 1st-order allpass phase rotator (0..360 deg) for phase-aligning sub with dry bass/kick
        if (smSubPhaseDeg > 0.05 && smSubPhaseDeg < 359.95)
        {
            if (std::abs(smSubPhaseDeg - lastCachedPhaseDeg) > 1.0e-3)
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
                        const double refHz = std::clamp(0.55 * lastSubLpHz, 25.0, 75.0);
                        const double omega0 = kTwoPi * refHz / sampleRate;
                        const double tanHalfW = std::tan(0.5 * omega0);
                        const double tanHalfPhi = std::tan(0.5 * effDeg * (kPi / 180.0));
                        const double omegaC = tanHalfW / std::max(1.0e-6, tanHalfPhi);
                        cachedPhaseA = std::clamp((omegaC - 1.0) / (omegaC + 1.0), -0.9999, 0.9999);
                    }
                }
            }

            if (cachedPhaseA >= 0.999999)
            {
                subSig *= cachedPhasePol;
                subAllpassZ1 = 0.0;
            }
            else
            {
                const double apOut = cachedPhaseA * subSig + subAllpassZ1;
                subAllpassZ1 = subSig - cachedPhaseA * apOut;
                subSig = cachedPhasePol * apOut;
            }
        }
        else
        {
            subAllpassZ1 = 0.0;
            lastCachedPhaseDeg = 0.0;
            cachedPhaseA = 1.0;
            cachedPhasePol = 1.0;
        }

        // 5. Psychoacoustic Upper Harmonics (MaxxBass / RBass style H2 / H3 / H4 above crossover)
        harmRmsEnv += (lowMono * lowMono - harmRmsEnv) * rmsCoeff;
        const double lowRms = std::sqrt(std::max(1.0e-7, harmRmsEnv));
        const double normScale = std::clamp(0.45 / std::max(0.04, lowRms), 0.6, 4.5);
        const double u = std::clamp(lowMono * normScale, -1.6, 1.6);

        // Warm Even (H2) vs Punchy Odd (H3 + subtle H4)
        const double hEven = harmEvenDc.process(0.85 * (u * u) + 0.35 * (std::tanh(1.5 * u + 0.35) - std::tanh(0.35)));
        const double h3 = std::tanh(2.5 * u) - 0.86 * u;
        const double h4 = (2.0 * u * u - 1.0) * std::min(1.0, std::abs(u) * 1.6) * 0.22;
        const double hOdd = harmOddDc.process(h3 + h4);

        const double oddMix = 0.5 * (smOddEven + 1.0); // 0 = pure even, 1 = pure odd
        const double harmBlend = (1.0 - oddMix) * hEven + oddMix * hOdd;

        // Band-limit strictly above crossover & below ceiling, envelope-shaped by low band
        double harmSig = harmHp2.process(harmHp1.process(harmBlend));
        harmSig = harmLp2.process(harmLp1.process(harmSig));
        const double envGate = std::min(1.0, subEnv * 4.5);
        harmSig = 0.65 * harmLimiter.process(harmSig * 1.6) * envGate * (smHarmonics * 1.15);

        subSqSum  += subSig * subSig;
        harmSqSum += harmSig * harmSig;

        // 6. Recombine or Solo Low
        double wetL = 0.0;
        double wetR = 0.0;
        if (soloLow)
        {
            wetL = subSig + harmSig;
            wetR = wetL;
        }
        else
        {
            wetL = lowL + highL + subSig + harmSig;
            wetR = lowR + highR + subSig + harmSig;
        }

        // 7. Sub-Sonic HPF (24 dB/oct Butterworth rumble filter)
        if (hpfOn)
        {
            wetL = subSonicHp2[0].process(subSonicHp1[0].process(wetL));
            wetR = subSonicHp2[1].process(subSonicHp1[1].process(wetR));
        }

        // 8. ITU-R BS.1770-4 K-weighted 1:1 Auto-Gain
        const double kDryL = kwDry[0].process(dryL);
        const double kDryR = kwDry[1].process(dryR);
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

        // 9. Delta / Mix / Output Trim
        double outL = 0.0;
        double outR = 0.0;
        if (deltaMode)
        {
            outL = (wetL - dryL) * smOutGain;
            outR = (wetR - dryR) * smOutGain;
        }
        else if (soloLow)
        {
            outL = wetL * smOutGain;
            outR = wetR * smOutGain;
        }
        else
        {
            outL = (dryL * (1.0 - smMix) + wetL * smMix) * smOutGain;
            outR = (dryR * (1.0 - smMix) + wetR * smMix) * smOutGain;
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
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inDbL        = mInDbL.load(std::memory_order_relaxed);
    s.inDbR        = mInDbR.load(std::memory_order_relaxed);
    s.outDbL       = mOutDbL.load(std::memory_order_relaxed);
    s.outDbR       = mOutDbR.load(std::memory_order_relaxed);
    s.subActivity  = mSubAct.load(std::memory_order_relaxed);
    s.harmActivity = mHarmAct.load(std::memory_order_relaxed);
    s.subDb        = mSubDb.load(std::memory_order_relaxed);
    s.harmDb       = mHarmDb.load(std::memory_order_relaxed);
    s.autoGainDb   = mAutoGainDb.load(std::memory_order_relaxed);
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

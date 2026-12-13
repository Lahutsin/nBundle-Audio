#include "NAlignProcessor.h"
#include <algorithm>
#include <cmath>

namespace NAlign
{
namespace
{
constexpr double kMaxDelayMs = 25.0;
} // namespace

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    const int minDelaySamples = static_cast<int>(std::ceil(sr * (kMaxDelayMs * 0.001))) + 128;
    for (auto& dl : delayLines)
        dl.prepare(minDelaySamples);

    delaySmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.0015)); // 1.5 ms fast smooth
    paramSmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.005));  // 5 ms smooth
    autoTrackIntervalSamples = std::max(512, static_cast<int>(std::round(sr * 0.200))); // ~200 ms

    reset();
}

void Processor::reset()
{
    for (auto& dl : delayLines)
        dl.reset();
    for (auto& chStages : allPass)
        for (auto& st : chStages)
            st.reset();
    for (auto& chStages : xoverLP)
        for (auto& st : chStages)
            st.reset();
    for (auto& chStages : xoverHP)
        for (auto& st : chStages)
            st.reset();
    for (auto& chStages : lowAllPass)
        for (auto& st : chStages)
            st.reset();

    corrRefBuf.fill(0.0f);
    corrTgtRawBuf.fill(0.0f);
    corrTgtPostBuf.fill(0.0f);
    corrWriteIdx = 0;
    corrCounter = 0;

    scopeRefRing.fill(0.0f);
    scopeTgtRing.fill(0.0f);
    scopeIdx = 0;

    smoothedDelaySamples = 0.0;
    smoothedMix = 1.0;
    smoothedTrimLin = 1.0;
    smoothedPhaseWet = 0.0;
    smoothedLowPhaseWet = 0.0;
    lastPhaseDeg = -1.0;
    lastPhaseFreq = -1.0;
    lastLowPhaseDeg = -999.0;
    lastLowXoverHz = -1.0;
    autoTrackCounter = 0;
    autoTrackPeak = 0.0f;

    atomCorrBefore.store(0.0f, std::memory_order_relaxed);
    atomCorrAfter.store(0.0f, std::memory_order_relaxed);
    atomSuggDelayMs.store(0.0f, std::memory_order_relaxed);
    atomSuggPol.store(false, std::memory_order_relaxed);
    atomDetValid.store(false, std::memory_order_relaxed);
    for (auto& v : atomCorrCurve)
        v.store(0.0f, std::memory_order_relaxed);
    for (auto& v : atomScopeRef)
        v.store(0.0f, std::memory_order_relaxed);
    for (auto& v : atomScopeTgt)
        v.store(0.0f, std::memory_order_relaxed);
    for (auto& v : atomWaveRef)
        v.store(0.0f, std::memory_order_relaxed);
    for (auto& v : atomWaveTgt)
        v.store(0.0f, std::memory_order_relaxed);
}

void Processor::updateAllPassCoeffs(double phaseDeg, double phaseFreqHz)
{
    if (std::abs(phaseDeg - lastPhaseDeg) < 1.0e-4 && std::abs(phaseFreqHz - lastPhaseFreq) < 1.0e-4)
        return;

    lastPhaseDeg = phaseDeg;
    lastPhaseFreq = phaseFreqHz;

    const double theta = std::clamp(phaseDeg, 0.0, 360.0);
    const double f0 = std::clamp(phaseFreqHz, 20.0, sr * 0.45);
    const double omega0 = std::tan(nbundle::dsp::kPi * f0 / sr);
    constexpr double Q = 0.7071067811865476;

    // Two cascaded 2nd-order all-pass stages, each contributing theta / 2 in [0, 180] deg.
    const double theta1Deg = theta * 0.5;
    double omegaC = omega0;

    if (theta1Deg <= 0.1)
    {
        for (auto& chStages : allPass)
            for (auto& st : chStages)
                st.setUnity();
        return;
    }
    else if (theta1Deg >= 179.9)
    {
        omegaC = omega0;
    }
    else
    {
        const double halfRad = (theta1Deg * 0.5) * (nbundle::dsp::kPi / 180.0);
        const double k = Q * std::tan(halfRad);
        const double r = (-1.0 + std::sqrt(1.0 + 4.0 * k * k)) / std::max(1.0e-9, 2.0 * k);
        omegaC = omega0 / std::max(1.0e-5, r);
    }

    for (auto& chStages : allPass)
        for (auto& st : chStages)
            st.setFromOmegaC(omegaC, Q);
}

void Processor::updateLowBandCoeffs(double lowPhaseDeg, double lowXoverHz)
{
    if (std::abs(lowPhaseDeg - lastLowPhaseDeg) < 1.0e-4 && std::abs(lowXoverHz - lastLowXoverHz) < 1.0e-4)
        return;

    lastLowPhaseDeg = lowPhaseDeg;
    lastLowXoverHz = lowXoverHz;

    const double fc = std::clamp(lowXoverHz, 60.0, 400.0);
    for (auto& chStages : xoverLP)
        for (auto& st : chStages)
            st.setButterworthLP(fc, sr);
    for (auto& chStages : xoverHP)
        for (auto& st : chStages)
            st.setButterworthHP(fc, sr);

    const double clampedDeg = std::clamp(lowPhaseDeg, -180.0, 180.0);
    if (std::abs(clampedDeg) <= 0.1)
    {
        for (auto& chStages : lowAllPass)
            for (auto& st : chStages)
                st.setUnity();
        return;
    }

    // Map [-180, +180] deg to [0, 360) deg lag at f0 = fc * 0.5
    const double theta = (clampedDeg < 0.0) ? -clampedDeg : (360.0 - clampedDeg);
    const double f0 = std::clamp(fc * 0.5, 20.0, sr * 0.45);
    const double omega0 = std::tan(nbundle::dsp::kPi * f0 / sr);
    constexpr double Q = 0.7071067811865476;

    const double theta1Deg = theta * 0.5;
    double omegaC = omega0;
    if (theta1Deg < 179.9)
    {
        const double halfRad = (theta1Deg * 0.5) * (nbundle::dsp::kPi / 180.0);
        const double k = Q * std::tan(halfRad);
        const double r = (-1.0 + std::sqrt(1.0 + 4.0 * k * k)) / std::max(1.0e-9, 2.0 * k);
        omegaC = omega0 / std::max(1.0e-5, r);
    }

    for (auto& chStages : lowAllPass)
        for (auto& st : chStages)
            st.setFromOmegaC(omegaC, Q);
}

inline double Processor::applyTargetPhase(int ch, double x) noexcept
{
    const size_t c = static_cast<size_t>(ch);
    const double apFull = allPass[c][1].process(allPass[c][0].process(x));
    const double full = x + smoothedPhaseWet * (apFull - x);

    const double low = xoverLP[c][1].process(xoverLP[c][0].process(full));
    const double high = xoverHP[c][1].process(xoverHP[c][0].process(full));
    const double apLow = lowAllPass[c][1].process(lowAllPass[c][0].process(low));
    const double multiBand = apLow + high;
    return full + smoothedLowPhaseWet * (multiBand - full);
}

void Processor::process(juce::AudioBuffer<float>& mainBuffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        const juce::AudioBuffer<float>* sidechainBuffer)
{
    const int numCh = mainBuffer.getNumChannels();
    const int numSamples = mainBuffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool powerOn = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const int mode = nbundle::dsp::loadInt(apvts, params::kMode, 0); // 0=STEREO L/R, 1=EXT SIDECHAIN
    const double delayMs = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDelayMs, 0.0f));
    const double fineSamples = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kFineSamples, 0.0f));
    const bool invertPol = nbundle::dsp::loadBool(apvts, params::kInvert, false);
    const double phaseDeg = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kPhaseDeg, 0.0f));
    const double phaseFreq = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kPhaseFreq, 250.0f));
    const double lowPhaseDeg = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLowPhaseDeg, 0.0f));
    const double lowXoverHz = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLowXoverHz, 160.0f));
    const double mixTarget = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f)) * 0.01, 0.0, 1.0);
    const double trimDb = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kTrimDb, 0.0f));
    const double trimTarget = nbundle::dsp::dbToLin(trimDb);
    const bool autoTrackOn = nbundle::dsp::loadBool(apvts, params::kAutoTrack, false);

    const bool hasSidechain = (sidechainBuffer != nullptr && sidechainBuffer->getNumChannels() > 0
                               && sidechainBuffer->getNumSamples() == numSamples);
    const bool extScMode = (mode == 1) && hasSidechain;
    atomExtSc.store(extScMode, std::memory_order_relaxed);

    updateAllPassCoeffs(phaseDeg, phaseFreq);
    updateLowBandCoeffs(lowPhaseDeg, lowXoverHz);
    const double phaseWetTarget = (phaseDeg <= 0.1) ? 0.0 : std::clamp((phaseDeg - 0.1) / 1.9, 0.0, 1.0);
    const double lowPhaseWetTarget = (std::abs(lowPhaseDeg) <= 0.1) ? 0.0 : std::clamp((std::abs(lowPhaseDeg) - 0.1) / 1.9, 0.0, 1.0);

    const double totalDelaySamplesTarget = delayMs * (sr * 0.001) + fineSamples;
    const double polSign = invertPol ? -1.0 : 1.0;

    float peakInL = 0.0f, peakInR = 0.0f;
    float peakOutL = 0.0f, peakOutR = 0.0f;
    float peakSc = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        smoothedDelaySamples += delaySmoothCoeff * (totalDelaySamplesTarget - smoothedDelaySamples);
        smoothedMix += paramSmoothCoeff * (mixTarget - smoothedMix);
        smoothedTrimLin += paramSmoothCoeff * (trimTarget - smoothedTrimLin);
        smoothedPhaseWet += paramSmoothCoeff * (phaseWetTarget - smoothedPhaseWet);
        smoothedLowPhaseWet += paramSmoothCoeff * (lowPhaseWetTarget - smoothedLowPhaseWet);

        const double inL = static_cast<double>(mainBuffer.getSample(0, i));
        const double inR = (numCh > 1) ? static_cast<double>(mainBuffer.getSample(1, i)) : inL;

        peakInL = std::max(peakInL, static_cast<float>(std::abs(inL)));
        peakInR = std::max(peakInR, static_cast<float>(std::abs(inR)));

        double scMono = 0.0;
        if (hasSidechain)
        {
            const int scCh = sidechainBuffer->getNumChannels();
            const double scL = static_cast<double>(sidechainBuffer->getSample(0, i));
            const double scR = (scCh > 1) ? static_cast<double>(sidechainBuffer->getSample(1, i)) : scL;
            scMono = (scCh > 1) ? 0.5 * (scL + scR) : scL;
            peakSc = std::max(peakSc, static_cast<float>(std::abs(scMono)));
        }

        delayLines[0].push(inL);
        if (numCh > 1)
            delayLines[1].push(inR);

        double outL = inL;
        double outR = inR;

        // Reference & Target signals for correlation estimator
        double refSample = inL;
        double rawTgtSample = (numCh > 1) ? inR : inL;
        double postTgtSample = rawTgtSample;

        if (powerOn)
        {
            if (mode == 0) // STEREO L/R: L is Reference, R is Target (if delay < 0, delay L instead)
            {
                if (numCh > 1)
                {
                    const double delayL = (smoothedDelaySamples < 0.0) ? -smoothedDelaySamples : 0.0;
                    const double delayR = (smoothedDelaySamples >= 0.0) ? smoothedDelaySamples : 0.0;

                    const double delL = delayLines[0].readFractional(delayL);
                    const double delR = delayLines[1].readFractional(delayR);

                    // Apply polarity & multi-band all-pass phase rotation to Target (R)
                    const double wetR = applyTargetPhase(1, delR * polSign);

                    outL = inL + smoothedMix * (delL - inL);
                    outR = inR + smoothedMix * (wetR - inR);

                    outL *= smoothedTrimLin;
                    outR *= smoothedTrimLin;

                    refSample = outL;
                    rawTgtSample = inR;
                    postTgtSample = outR;
                }
                else
                {
                    const double delayM = std::max(0.0, smoothedDelaySamples);
                    const double wetM = applyTargetPhase(0, delayLines[0].readFractional(delayM) * polSign);

                    outL = (inL + smoothedMix * (wetM - inL)) * smoothedTrimLin;
                    outR = outL;
                    refSample = inL;
                    rawTgtSample = inL;
                    postTgtSample = outL;
                }
            }
            else // EXT SIDECHAIN: Sidechain is Reference, Main L/R is Target
            {
                const double delayMain = std::max(0.0, smoothedDelaySamples);
                const double delL = delayLines[0].readFractional(delayMain);
                const double delR = (numCh > 1) ? delayLines[1].readFractional(delayMain) : delL;

                const double wetL = applyTargetPhase(0, delL * polSign);
                const double wetR = (numCh > 1) ? applyTargetPhase(1, delR * polSign) : wetL;

                outL = (inL + smoothedMix * (wetL - inL)) * smoothedTrimLin;
                outR = (inR + smoothedMix * (wetR - inR)) * smoothedTrimLin;

                refSample = hasSidechain ? scMono : inL;
                rawTgtSample = (numCh > 1) ? 0.5 * (inL + inR) : inL;
                postTgtSample = (numCh > 1) ? 0.5 * (outL + outR) : outL;
            }
        }
        else
        {
            refSample = (mode == 1 && hasSidechain) ? scMono : inL;
            rawTgtSample = (numCh > 1 && mode == 0) ? inR : ((numCh > 1) ? 0.5 * (inL + inR) : inL);
            postTgtSample = rawTgtSample;
        }

        mainBuffer.setSample(0, i, static_cast<float>(outL));
        if (numCh > 1)
            mainBuffer.setSample(1, i, static_cast<float>(outR));

        peakOutL = std::max(peakOutL, static_cast<float>(std::abs(outL)));
        peakOutR = std::max(peakOutR, static_cast<float>(std::abs(outR)));

        corrRefBuf[static_cast<size_t>(corrWriteIdx)] = static_cast<float>(refSample);
        corrTgtRawBuf[static_cast<size_t>(corrWriteIdx)] = static_cast<float>(rawTgtSample);
        corrTgtPostBuf[static_cast<size_t>(corrWriteIdx)] = static_cast<float>(postTgtSample);
        corrWriteIdx = (corrWriteIdx + 1) & kCorrMask;

        scopeRefRing[static_cast<size_t>(scopeIdx)] = static_cast<float>(refSample);
        scopeTgtRing[static_cast<size_t>(scopeIdx)] = static_cast<float>(postTgtSample);
        scopeIdx = (scopeIdx + 1) % kScopeSize;

        if (++corrCounter >= 2048)
        {
            corrCounter = 0;
            runCrossCorrelation();
        }

        autoTrackPeak = std::max(autoTrackPeak, static_cast<float>(std::max(std::abs(inL), std::abs(inR))));
        if (hasSidechain)
            autoTrackPeak = std::max(autoTrackPeak, static_cast<float>(std::abs(scMono)));

        if (++autoTrackCounter >= autoTrackIntervalSamples)
        {
            autoTrackCounter = 0;
            constexpr float kMinTrackAmp = 0.00316227766f; // -50 dBFS
            if (autoTrackOn && powerOn && atomDetValid.load(std::memory_order_relaxed) && autoTrackPeak > kMinTrackAmp)
            {
                const float curDelay = nbundle::dsp::loadFloat(apvts, params::kDelayMs, 0.0f);
                const float sugDelay = atomSuggDelayMs.load(std::memory_order_relaxed);
                const float diff = sugDelay - curDelay;
                if (std::abs(diff) >= 0.005f)
                {
                    const float nextDelay = (std::abs(diff) < 0.015f)
                        ? sugDelay
                        : std::clamp(curDelay + 0.55f * diff, -20.0f, 20.0f);
                    nbundle::dsp::setParamPlain(apvts, params::kDelayMs, nextDelay);
                }
            }
            autoTrackPeak = 0.0f;
        }
    }

    meterInLDb.store(static_cast<float>(nbundle::dsp::linToDb(peakInL)), std::memory_order_relaxed);
    meterInRDb.store(static_cast<float>(nbundle::dsp::linToDb(peakInR)), std::memory_order_relaxed);
    meterOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(peakOutL)), std::memory_order_relaxed);
    meterOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(peakOutR)), std::memory_order_relaxed);
    meterScDb.store(static_cast<float>(nbundle::dsp::linToDb(peakSc)), std::memory_order_relaxed);

    for (int i = 0; i < kScopeSize; ++i)
    {
        const int idx = (scopeIdx + i) % kScopeSize;
        atomScopeRef[static_cast<size_t>(i)].store(scopeRefRing[static_cast<size_t>(idx)], std::memory_order_relaxed);
        atomScopeTgt[static_cast<size_t>(i)].store(scopeTgtRing[static_cast<size_t>(idx)], std::memory_order_relaxed);
    }

    // Lock-free 128-sample aligned time-domain snapshot (rising zero-crossing triggered on Ref)
    int trigStart = (scopeIdx - kWaveformSize + kScopeSize) % kScopeSize;
    for (int offset = kWaveformSize; offset < kScopeSize - 1; ++offset)
    {
        const int idxPrev = (scopeIdx - offset - 1 + kScopeSize) % kScopeSize;
        const int idxCurr = (scopeIdx - offset + kScopeSize) % kScopeSize;
        const float vPrev = scopeRefRing[static_cast<size_t>(idxPrev)];
        const float vCurr = scopeRefRing[static_cast<size_t>(idxCurr)];
        if (vPrev <= 0.0f && vCurr > 0.001f)
        {
            trigStart = idxCurr;
            break;
        }
    }
    for (int i = 0; i < kWaveformSize; ++i)
    {
        const int idx = (trigStart + i) % kScopeSize;
        atomWaveRef[static_cast<size_t>(i)].store(scopeRefRing[static_cast<size_t>(idx)], std::memory_order_relaxed);
        atomWaveTgt[static_cast<size_t>(i)].store(scopeTgtRing[static_cast<size_t>(idx)], std::memory_order_relaxed);
    }
}

void Processor::runCrossCorrelation()
{
    constexpr int kWin = 1024;
    const int maxLag = std::min(1920, static_cast<int>(std::round(0.020 * sr)));
    const int baseEnd = (corrWriteIdx - 1 - maxLag) & kCorrMask;

    // Compute energy of Reference, Raw Target, and Post Target over the window
    double eRef = 0.0;
    double eRaw = 0.0;
    double ePost = 0.0;
    double dotBefore = 0.0;
    double dotAfter = 0.0;

    for (int n = 0; n < kWin; ++n)
    {
        const int idx = (baseEnd - n) & kCorrMask;
        const double r = static_cast<double>(corrRefBuf[static_cast<size_t>(idx)]);
        const double tRaw = static_cast<double>(corrTgtRawBuf[static_cast<size_t>(idx)]);
        const double tPost = static_cast<double>(corrTgtPostBuf[static_cast<size_t>(idx)]);
        eRef += r * r;
        eRaw += tRaw * tRaw;
        ePost += tPost * tPost;
        dotBefore += r * tRaw;
        dotAfter += r * tPost;
    }

    const double minEnergy = 1.0e-7 * static_cast<double>(kWin);
    if (eRef < minEnergy || eRaw < minEnergy)
    {
        atomDetValid.store(false, std::memory_order_relaxed);
        return;
    }

    const float corrBefore = static_cast<float>(std::clamp(dotBefore / std::sqrt(eRef * eRaw), -1.0, 1.0));
    const float corrAfter = (ePost >= minEnergy)
        ? static_cast<float>(std::clamp(dotAfter / std::sqrt(eRef * ePost), -1.0, 1.0))
        : 0.0f;

    atomCorrBefore.store(corrBefore, std::memory_order_relaxed);
    atomCorrAfter.store(corrAfter, std::memory_order_relaxed);

    auto evalCorrAtLag = [&](int lagSamples) -> double
    {
        double dot = 0.0;
        double eT = 0.0;
        for (int n = 0; n < kWin; n += 2)
        {
            const int rIdx = (baseEnd - n) & kCorrMask;
            const int tIdx = (baseEnd - n - lagSamples) & kCorrMask;
            const double r = static_cast<double>(corrRefBuf[static_cast<size_t>(rIdx)]);
            const double t = static_cast<double>(corrTgtRawBuf[static_cast<size_t>(tIdx)]);
            dot += r * t;
            eT += t * t;
        }
        const double eR = eRef * 0.5;
        if (eT < minEnergy * 0.25 || eR < minEnergy * 0.25)
            return 0.0;
        return std::clamp(dot / std::sqrt(eR * eT), -1.0, 1.0);
    };

    // Populate 129-point correlation curve (-20 ms .. +20 ms)
    for (int p = 0; p < kCorrCurvePoints; ++p)
    {
        const double frac = (static_cast<double>(p) / static_cast<double>(kCorrCurvePoints - 1)) * 2.0 - 1.0;
        const int lag = static_cast<int>(std::lround(frac * static_cast<double>(maxLag)));
        atomCorrCurve[static_cast<size_t>(p)].store(static_cast<float>(evalCorrAtLag(lag)), std::memory_order_relaxed);
    }

    // Coarse search (step 4 samples)
    int bestCoarseLag = 0;
    double bestAbsR = -1.0;
    for (int lag = -maxLag; lag <= maxLag; lag += 4)
    {
        const double r = evalCorrAtLag(lag);
        if (std::abs(r) > bestAbsR)
        {
            bestAbsR = std::abs(r);
            bestCoarseLag = lag;
        }
    }

    // Fine 1-sample search around bestCoarseLag using full window
    auto evalCorrFull = [&](int lagSamples) -> double
    {
        double dot = 0.0;
        double eT = 0.0;
        for (int n = 0; n < kWin; ++n)
        {
            const int rIdx = (baseEnd - n) & kCorrMask;
            const int tIdx = (baseEnd - n - lagSamples) & kCorrMask;
            const double r = static_cast<double>(corrRefBuf[static_cast<size_t>(rIdx)]);
            const double t = static_cast<double>(corrTgtRawBuf[static_cast<size_t>(tIdx)]);
            dot += r * t;
            eT += t * t;
        }
        if (eT < minEnergy)
            return 0.0;
        return std::clamp(dot / std::sqrt(eRef * eT), -1.0, 1.0);
    };

    int bestLag = bestCoarseLag;
    double bestSignedR = 0.0;
    double bestFineAbs = -1.0;
    const int lo = std::max(-maxLag, bestCoarseLag - 6);
    const int hi = std::min(maxLag, bestCoarseLag + 6);
    for (int lag = lo; lag <= hi; ++lag)
    {
        const double r = evalCorrFull(lag);
        if (std::abs(r) > bestFineAbs)
        {
            bestFineAbs = std::abs(r);
            bestLag = lag;
            bestSignedR = r;
        }
    }

    // Parabolic sub-sample refinement
    double fracLag = static_cast<double>(bestLag);
    if (bestLag > -maxLag && bestLag < maxLag)
    {
        const double yM1 = std::abs(evalCorrFull(bestLag - 1));
        const double y0  = bestFineAbs;
        const double yP1 = std::abs(evalCorrFull(bestLag + 1));
        const double denom = 2.0 * (yM1 - 2.0 * y0 + yP1);
        if (std::abs(denom) > 1.0e-9)
        {
            const double delta = std::clamp((yM1 - yP1) / denom, -0.5, 0.5);
            fracLag += delta;
        }
    }

    const float delayMs = static_cast<float>((fracLag / sr) * 1000.0);
    atomSuggDelayMs.store(std::clamp(delayMs, -20.0f, 20.0f), std::memory_order_relaxed);
    atomSuggPol.store(bestSignedR < 0.0, std::memory_order_relaxed);
    atomDetValid.store(true, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inLDb = meterInLDb.load(std::memory_order_relaxed);
    m.inRDb = meterInRDb.load(std::memory_order_relaxed);
    m.outLDb = meterOutLDb.load(std::memory_order_relaxed);
    m.outRDb = meterOutRDb.load(std::memory_order_relaxed);
    m.scDb = meterScDb.load(std::memory_order_relaxed);
    m.correlationBefore = atomCorrBefore.load(std::memory_order_relaxed);
    m.correlationAfter = atomCorrAfter.load(std::memory_order_relaxed);
    m.suggestedDelayMs = atomSuggDelayMs.load(std::memory_order_relaxed);
    m.suggestedPolarity = atomSuggPol.load(std::memory_order_relaxed);
    m.detectorValid = atomDetValid.load(std::memory_order_relaxed);
    m.extSidechainActive = atomExtSc.load(std::memory_order_relaxed);
    m.sampleRate = sr;
    return m;
}

std::array<float, Processor::kCorrCurvePoints> Processor::getCorrelationCurve() const noexcept
{
    std::array<float, kCorrCurvePoints> out {};
    for (int i = 0; i < kCorrCurvePoints; ++i)
        out[static_cast<size_t>(i)] = atomCorrCurve[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    return out;
}

void Processor::getPhaseScope(std::array<float, kScopeSize>& refOut,
                              std::array<float, kScopeSize>& tgtOut) const noexcept
{
    for (int i = 0; i < kScopeSize; ++i)
    {
        refOut[static_cast<size_t>(i)] = atomScopeRef[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        tgtOut[static_cast<size_t>(i)] = atomScopeTgt[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    }
}

void Processor::getWaveformSnapshot(std::array<float, kWaveformSize>& refOut,
                                    std::array<float, kWaveformSize>& tgtOut) const noexcept
{
    for (int i = 0; i < kWaveformSize; ++i)
    {
        refOut[static_cast<size_t>(i)] = atomWaveRef[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        tgtOut[static_cast<size_t>(i)] = atomWaveTgt[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    }
}
} // namespace NAlign

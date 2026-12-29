#include "NAlignProcessor.h"
#include <algorithm>
#include <cmath>

namespace NAlign
{
namespace
{
constexpr double kMaxDelayMs = 50.0; // Covers +20 ms PDC bias + 20 ms user delay + 50 fine samples
} // namespace

//==============================================================================
// AnalysisWorker (runs FFT GCC-PHAT completely off the audio thread)
//==============================================================================
void Processor::AnalysisWorker::run()
{
    while (!threadShouldExit())
    {
        const uint32_t w = owner.fifoWritePos.load(std::memory_order_acquire);
        const uint32_t last = owner.lastAnalyzedPos.load(std::memory_order_relaxed);
        const uint32_t hop = owner.atomHopSamples.load(std::memory_order_relaxed);
        if (static_cast<uint32_t>(w - last) >= hop)
        {
            std::lock_guard<std::mutex> lock(owner.analysisMutex);
            const uint32_t latestW = owner.fifoWritePos.load(std::memory_order_acquire);
            owner.runCrossCorrelationFromFifo(latestW);
            owner.lastAnalyzedPos.store(latestW, std::memory_order_release);
        }
        else
        {
            wait(10);
        }
    }
}

//==============================================================================
// Processor
//==============================================================================
Processor::Processor()
    : fifoRefRaw(kFifoSize, 0.0f),
      fifoTgtRaw(kFifoSize, 0.0f),
      fifoRefPost(kFifoSize, 0.0f),
      fifoTgtPost(kFifoSize, 0.0f),
      analysisWorker(*this)
{
    allocateAnalysisBuffersLocked(48000.0);
}

void Processor::allocateAnalysisBuffersLocked(double sampleRate)
{
    const int targetOrder = (sampleRate > 100000.0) ? 15 : ((sampleRate > 50000.0) ? 14 : 13);
    if (fft != nullptr && targetOrder == fftOrder)
        return;

    fftOrder = targetOrder;
    fftSize  = 1 << fftOrder;
    corrWin  = fftSize / 2;
    fft = std::make_unique<juce::dsp::FFT>(fftOrder);

    fftInRef.assign(static_cast<size_t>(fftSize), { 0.0f, 0.0f });
    fftInTgt.assign(static_cast<size_t>(fftSize), { 0.0f, 0.0f });
    fftOutRef.assign(static_cast<size_t>(fftSize), { 0.0f, 0.0f });
    fftOutTgt.assign(static_cast<size_t>(fftSize), { 0.0f, 0.0f });
    fftProd.assign(static_cast<size_t>(fftSize), { 0.0f, 0.0f });
    fftCorr.assign(static_cast<size_t>(fftSize), { 0.0f, 0.0f });
    workRef.assign(static_cast<size_t>(fftSize), 0.0f);
    workTgt.assign(static_cast<size_t>(fftSize), 0.0f);

    hannWindow.resize(static_cast<size_t>(corrWin));
    for (int n = 0; n < corrWin; ++n)
    {
        hannWindow[static_cast<size_t>(n)] = static_cast<float>(
            0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(n) / static_cast<double>(corrWin - 1))));
    }

    atomHopSamples.store(static_cast<uint32_t>(std::max(2048, corrWin / 2)), std::memory_order_relaxed);
}

Processor::~Processor()
{
    analysisWorker.stopThread(500);
}

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    atomSampleRate.store(sr, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(analysisMutex);
        allocateAnalysisBuffersLocked(sr);
    }

    const int minDelaySamples = static_cast<int>(std::ceil(sr * (kMaxDelayMs * 0.001))) + 128;
    for (auto& dl : delayLines)
        dl.prepare(minDelaySamples);
    for (auto& dl : scDelayLines)
        dl.prepare(minDelaySamples);

    delaySmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.0015)); // 1.5 ms fast smooth
    paramSmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.005));  // 5 ms smooth
    autoTrackIntervalSamples = std::max(512, static_cast<int>(std::round(sr * 0.200))); // ~200 ms

    reset();

    if (!analysisWorker.isThreadRunning())
        analysisWorker.startThread(juce::Thread::Priority::low);
}

void Processor::reset()
{
    for (auto& dl : delayLines)
        dl.reset();
    for (auto& dl : scDelayLines)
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

    {
        std::lock_guard<std::mutex> lock(analysisMutex);
        std::fill(fifoRefRaw.begin(), fifoRefRaw.end(), 0.0f);
        std::fill(fifoTgtRaw.begin(), fifoTgtRaw.end(), 0.0f);
        std::fill(fifoRefPost.begin(), fifoRefPost.end(), 0.0f);
        std::fill(fifoTgtPost.begin(), fifoTgtPost.end(), 0.0f);
        fifoWritePos.store(0u, std::memory_order_release);
        lastAnalyzedPos.store(0u, std::memory_order_release);
    }

    scopeRefRing.fill(0.0f);
    scopeTgtRing.fill(0.0f);
    scopeIdx = 0;

    smoothedDelaySamples = 0.0;
    smoothedPdcBias = 0.0;
    smoothedMix = 1.0;
    smoothedTrimLin = 1.0;
    smoothedPolSign = 1.0;
    smoothedPower = 1.0;
    smoothedPhaseDeg = 0.0;
    smoothedPhaseFreq = 250.0;
    smoothedLowPhaseDeg = 0.0;
    smoothedLowXoverHz = 160.0;
    smoothedLowPhaseWet = 0.0;
    smoothedSkewSamples = 0.0;
    lastPhaseDeg = -1.0;
    lastPhaseFreq = -1.0;
    lastLowPhaseDeg = -999.0;
    lastLowXoverHz = -1.0;
    firstBlockAfterReset = true;

    autoTrackCounter = 0;
    autoTrackPeak = 0.0f;
    autoTrackActive = false;
    autoTrackDelayMs = 0.0f;
    pendingAutoTrackDelayMs.store(0.0f, std::memory_order_relaxed);
    autoTrackParamDirty.store(false, std::memory_order_release);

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

void Processor::configureAllPassPair(AllPassStage& s0, AllPassStage& s1,
                                     double phaseDeg, double phaseFreqHz, double sampleRate) noexcept
{
    const double theta = std::clamp(phaseDeg, 0.0, 360.0);
    const double f0 = std::clamp(phaseFreqHz, 20.0, sampleRate * 0.45);
    const double omega0 = std::tan(nbundle::dsp::kPi * f0 / sampleRate);
    constexpr double Q = 0.7071067811865476;

    // Two cascaded 2nd-order TPT SVF all-pass stages, each contributing theta / 2 in [0, 180] deg.
    // Smoothly sweeps omegaC -> gMax as theta -> 0 so magnitude stays strictly 1.0 (zero dry/wet comb notch).
    const double theta1Deg = theta * 0.5;
    double omegaC = omega0;

    if (theta1Deg <= 0.01)
    {
        omegaC = 250.0;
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
        omegaC = std::min(250.0, omega0 / std::max(1.0e-5, r));
    }

    s0.setFromOmegaC(omegaC, Q);
    s1.setFromOmegaC(omegaC, Q);
}

void Processor::updateAllPassCoeffs(double phaseDeg, double phaseFreqHz)
{
    if (std::abs(phaseDeg - lastPhaseDeg) < 1.0e-4 && std::abs(phaseFreqHz - lastPhaseFreq) < 1.0e-4)
        return;

    lastPhaseDeg = phaseDeg;
    lastPhaseFreq = phaseFreqHz;

    for (auto& chStages : allPass)
        configureAllPassPair(chStages[0], chStages[1], phaseDeg, phaseFreqHz, sr);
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
    // Map [-180, +180] deg to [0, 360) deg lag at f0 = fc * 0.5; 0 deg maps continuously to omegaC = 250 (unity)
    const double theta = (std::abs(clampedDeg) <= 0.01)
        ? 0.0
        : ((clampedDeg < 0.0) ? -clampedDeg : (360.0 - clampedDeg));
    const double f0 = std::clamp(fc * 0.5, 20.0, sr * 0.45);
    for (auto& chStages : lowAllPass)
        configureAllPassPair(chStages[0], chStages[1], theta, f0, sr);
}

inline double Processor::applyTargetPhase(int ch, double x, bool fullActive) noexcept
{
    const size_t c = static_cast<size_t>(ch);
    const double apFull = allPass[c][1].process(allPass[c][0].process(x));
    const double full = fullActive ? apFull : x;

    const double low = xoverLP[c][1].process(xoverLP[c][0].process(full));
    const double high = xoverHP[c][1].process(xoverHP[c][0].process(full));
    const double apLow = lowAllPass[c][1].process(lowAllPass[c][0].process(low));
    const double multiBand = apLow + high;
    return full + smoothedLowPhaseWet * (multiBand - full);
}

bool Processor::consumeAutoTrackParamUpdate(float& outDelayMs) noexcept
{
    if (autoTrackParamDirty.exchange(false, std::memory_order_acq_rel))
    {
        outDelayMs = pendingAutoTrackDelayMs.load(std::memory_order_relaxed);
        return true;
    }
    return false;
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
    const double delayMsParam = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDelayMs, 0.0f));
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
    const bool pdcModeOn = nbundle::dsp::loadBool(apvts, params::kPdcMode, false);
    const int detectMode = nbundle::dsp::loadInt(apvts, params::kDetectMode, 0);
    const float focusHpf = nbundle::dsp::loadFloat(apvts, params::kFocusHpf, 20.0f);
    const float focusLpf = nbundle::dsp::loadFloat(apvts, params::kFocusLpf, 20000.0f);
    const int monitorMode = nbundle::dsp::loadInt(apvts, params::kMonitorMode, 0); // 0=TARGET, 1=SUM, 2=REF, 3=DIFF

    const bool hasSidechain = (sidechainBuffer != nullptr && sidechainBuffer->getNumChannels() > 0
                               && sidechainBuffer->getNumSamples() == numSamples);
    const bool extScMode = (mode == 1) && hasSidechain;
    atomExtSc.store(extScMode, std::memory_order_relaxed);
    atomPdcActive.store(pdcModeOn, std::memory_order_relaxed);
    atomDetectMode.store(detectMode, std::memory_order_relaxed);
    atomFocusHpf.store(focusHpf, std::memory_order_relaxed);
    atomFocusLpf.store(focusLpf, std::memory_order_relaxed);

    const double lowPhaseWetTarget = (std::abs(lowPhaseDeg) <= 0.1) ? 0.0 : std::clamp((std::abs(lowPhaseDeg) - 0.1) / 1.9, 0.0, 1.0);

    // RT-safe Auto-Track state management (uses internal smoothed offset, never mutates APVTS on audio thread)
    if (!autoTrackOn)
    {
        autoTrackActive = false;
    }
    else if (!autoTrackActive)
    {
        autoTrackDelayMs = static_cast<float>(delayMsParam);
        autoTrackActive = true;
    }

    const double pdcBiasTarget = pdcModeOn ? std::round(0.020 * sr) : 0.0;
    const double polSignTarget = invertPol ? -1.0 : 1.0;
    const double powerTarget = powerOn ? 1.0 : 0.0;
    const double skewTargetSmp = static_cast<double>(stereoSkewMs.load(std::memory_order_relaxed)) * (sr * 0.001);
    const bool phaseCancelOn = phaseCancelMonitor.load(std::memory_order_relaxed);

    if (firstBlockAfterReset)
    {
        firstBlockAfterReset = false;
        const double initDelayMs = autoTrackActive ? static_cast<double>(autoTrackDelayMs) : delayMsParam;
        smoothedDelaySamples = initDelayMs * (sr * 0.001) + fineSamples;
        smoothedSkewSamples = skewTargetSmp;
        smoothedPdcBias = pdcBiasTarget;
        smoothedMix = mixTarget;
        smoothedTrimLin = trimTarget;
        smoothedPolSign = polSignTarget;
        smoothedPower = powerTarget;
        smoothedPhaseDeg = phaseDeg;
        smoothedPhaseFreq = phaseFreq;
        smoothedLowPhaseDeg = lowPhaseDeg;
        smoothedLowXoverHz = lowXoverHz;
        smoothedLowPhaseWet = lowPhaseWetTarget;
        updateAllPassCoeffs(smoothedPhaseDeg, smoothedPhaseFreq);
        updateLowBandCoeffs(smoothedLowPhaseDeg, smoothedLowXoverHz);
    }

    float peakInL = 0.0f, peakInR = 0.0f;
    float peakOutL = 0.0f, peakOutR = 0.0f;
    float peakSc = 0.0f;

    uint32_t localWritePos = fifoWritePos.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const double effectiveDelayMs = autoTrackActive ? static_cast<double>(autoTrackDelayMs) : delayMsParam;
        const double totalDelaySamplesTarget = effectiveDelayMs * (sr * 0.001) + fineSamples;

        smoothedDelaySamples += delaySmoothCoeff * (totalDelaySamplesTarget - smoothedDelaySamples);
        smoothedSkewSamples  += delaySmoothCoeff * (skewTargetSmp - smoothedSkewSamples);
        smoothedPdcBias += delaySmoothCoeff * (pdcBiasTarget - smoothedPdcBias);
        smoothedMix += paramSmoothCoeff * (mixTarget - smoothedMix);
        smoothedTrimLin += paramSmoothCoeff * (trimTarget - smoothedTrimLin);
        smoothedPolSign += paramSmoothCoeff * (polSignTarget - smoothedPolSign);
        smoothedPower += paramSmoothCoeff * (powerTarget - smoothedPower);
        smoothedPhaseDeg += paramSmoothCoeff * (phaseDeg - smoothedPhaseDeg);
        smoothedPhaseFreq += paramSmoothCoeff * (phaseFreq - smoothedPhaseFreq);
        smoothedLowPhaseDeg += paramSmoothCoeff * (lowPhaseDeg - smoothedLowPhaseDeg);
        smoothedLowXoverHz += paramSmoothCoeff * (lowXoverHz - smoothedLowXoverHz);
        smoothedLowPhaseWet += paramSmoothCoeff * (lowPhaseWetTarget - smoothedLowPhaseWet);

        if (std::abs(smoothedPhaseDeg - lastPhaseDeg) > 1.0e-3 || std::abs(smoothedPhaseFreq - lastPhaseFreq) > 1.0e-2)
            updateAllPassCoeffs(smoothedPhaseDeg, smoothedPhaseFreq);
        if (std::abs(smoothedLowPhaseDeg - lastLowPhaseDeg) > 1.0e-3 || std::abs(smoothedLowXoverHz - lastLowXoverHz) > 1.0e-2)
            updateLowBandCoeffs(smoothedLowPhaseDeg, smoothedLowXoverHz);

        const bool fullPhaseActive = (phaseDeg > 0.02) || (smoothedPhaseDeg > 0.02);

        const double inL = static_cast<double>(mainBuffer.getSample(0, i));
        const double inR = (numCh > 1) ? static_cast<double>(mainBuffer.getSample(1, i)) : inL;

        peakInL = std::max(peakInL, static_cast<float>(std::abs(inL)));
        peakInR = std::max(peakInR, static_cast<float>(std::abs(inR)));

        double scL = 0.0;
        double scR = 0.0;
        double scMono = 0.0;
        if (hasSidechain)
        {
            const int scCh = sidechainBuffer->getNumChannels();
            scL = static_cast<double>(sidechainBuffer->getSample(0, i));
            scR = (scCh > 1) ? static_cast<double>(sidechainBuffer->getSample(1, i)) : scL;
            scMono = (scCh > 1) ? 0.5 * (scL + scR) : scL;
            peakSc = std::max(peakSc, static_cast<float>(std::abs(scMono)));
        }

        delayLines[0].push(inL);
        if (numCh > 1)
            delayLines[1].push(inR);
        scDelayLines[0].push(scL);
        scDelayLines[1].push(scR);

        const double dryL = (smoothedPdcBias > 0.001) ? delayLines[0].readFractional(smoothedPdcBias) : inL;
        const double dryR = (numCh > 1)
            ? ((smoothedPdcBias > 0.001) ? delayLines[1].readFractional(smoothedPdcBias) : inR)
            : dryL;

        const double scDelL = hasSidechain
            ? ((smoothedPdcBias > 0.001) ? scDelayLines[0].readFractional(smoothedPdcBias) : scL)
            : dryL;
        const double scDelR = hasSidechain
            ? ((smoothedPdcBias > 0.001) ? scDelayLines[1].readFractional(smoothedPdcBias) : scR)
            : dryR;
        const double scDelMono = hasSidechain
            ? ((sidechainBuffer->getNumChannels() > 1) ? 0.5 * (scDelL + scDelR) : scDelL)
            : dryL;

        double procL = dryL;
        double procR = dryR;

        // Reference & Target signals for off-thread correlation estimator
        double refRawSample = inL;
        double tgtRawSample = (numCh > 1) ? inR : inL;
        double refPostSample = dryL;
        double tgtPostSample = dryR;

        if (mode == 0) // STEREO L/R: L is Reference, R is Target
        {
            if (numCh > 1)
            {
                // In PDC mode, keep L strictly locked to reported PDC latency (clamp R >= 0 when delayMs=-20ms + fine=-50)
                const double rawDelayR = smoothedPdcBias + smoothedDelaySamples;
                const double delayL = pdcModeOn
                    ? smoothedPdcBias
                    : ((rawDelayR < 0.0) ? (smoothedPdcBias - rawDelayR) : smoothedPdcBias);
                const double delayR = (rawDelayR >= 0.0) ? rawDelayR : 0.0;

                const double delL = delayLines[0].readFractional(delayL);
                const double delR = delayLines[1].readFractional(delayR);

                // Keep all-pass & crossover warm; apply smoothed polarity & phase rotation to Target (R)
                const double wetR = applyTargetPhase(1, delR * smoothedPolSign, fullPhaseActive);

                procL = (dryL + smoothedMix * (delL - dryL)) * smoothedTrimLin;
                procR = (dryR + smoothedMix * (wetR - dryR)) * smoothedTrimLin;
            }
            else
            {
                const double delayM = std::max(0.0, smoothedPdcBias + smoothedDelaySamples);
                const double wetM = applyTargetPhase(0, delayLines[0].readFractional(delayM) * smoothedPolSign, fullPhaseActive);

                procL = (dryL + smoothedMix * (wetM - dryL)) * smoothedTrimLin;
                procR = procL;
            }
        }
        else // EXT SIDECHAIN: Sidechain is Reference, Main L/R is Target (+ optional Stereo L/R internal skew!)
        {
            // With PDC +/-20ms enabled, smoothedPdcBias = +20 ms so negative delays genuinely advance Target!
            const double delayMain = std::max(0.0, smoothedPdcBias + smoothedDelaySamples);
            const double delayL = std::max(0.0, delayMain + std::max(0.0, smoothedSkewSamples));
            const double delayR = std::max(0.0, delayMain + std::max(0.0, -smoothedSkewSamples));
            const double delL = delayLines[0].readFractional(delayL);
            const double delR = (numCh > 1) ? delayLines[1].readFractional(delayR) : delL;

            const double wetL = applyTargetPhase(0, delL * smoothedPolSign, fullPhaseActive);
            const double wetR = (numCh > 1) ? applyTargetPhase(1, delR * smoothedPolSign, fullPhaseActive) : wetL;

            procL = (dryL + smoothedMix * (wetL - dryL)) * smoothedTrimLin;
            procR = (dryR + smoothedMix * (wetR - dryR)) * smoothedTrimLin;
        }

        // Click-free powerOn crossfade
        const double outL = dryL + smoothedPower * (procL - dryL);
        const double outR = dryR + smoothedPower * (procR - dryR);

        if (mode == 0)
        {
            refRawSample = inL;
            tgtRawSample = (numCh > 1) ? inR : inL;
            refPostSample = (numCh > 1) ? outL : dryL;
            tgtPostSample = (numCh > 1) ? outR : outL;
        }
        else
        {
            refRawSample = hasSidechain ? scMono : inL;
            tgtRawSample = (numCh > 1) ? 0.5 * (inL + inR) : inL;
            refPostSample = hasSidechain ? scDelMono : dryL;
            tgtPostSample = (numCh > 1) ? 0.5 * (outL + outR) : outL;
        }

        // Reference Audition Monitor routing (TARGET / SUM (R+T) / REF / DIFF, plus Phase-Cancel override)
        double finalL = outL;
        double finalR = outR;
        const int effMonMode = phaseCancelOn ? 3 : monitorMode;
        if (effMonMode != 0)
        {
            if (mode == 1 && hasSidechain)
            {
                if (effMonMode == 1) // SUM (Ref + Target)
                {
                    finalL = 0.5 * (scDelL + outL);
                    finalR = 0.5 * (scDelR + outR);
                }
                else if (effMonMode == 2) // REF
                {
                    finalL = scDelL;
                    finalR = scDelR;
                }
                else if (effMonMode == 3) // DIFF (Ref - Target)
                {
                    finalL = 0.5 * (scDelL - outL);
                    finalR = 0.5 * (scDelR - outR);
                }
            }
            else if (numCh > 1)
            {
                if (effMonMode == 1) // SUM (L + R mono)
                {
                    finalL = finalR = 0.5 * (outL + outR);
                }
                else if (effMonMode == 2) // REF (L mono)
                {
                    finalL = finalR = outL;
                }
                else if (effMonMode == 3) // DIFF (L - R mono)
                {
                    finalL = finalR = 0.5 * (outL - outR);
                }
            }
        }

        mainBuffer.setSample(0, i, static_cast<float>(finalL));
        if (numCh > 1)
            mainBuffer.setSample(1, i, static_cast<float>(finalR));

        peakOutL = std::max(peakOutL, static_cast<float>(std::abs(finalL)));
        peakOutR = std::max(peakOutR, static_cast<float>(std::abs(finalR)));

        // Lock-free push to SPSC ring buffer for off-audio-thread FFT GCC-PHAT
        const size_t fIdx = static_cast<size_t>(localWritePos & kFifoMask);
        fifoRefRaw[fIdx]  = static_cast<float>(refRawSample);
        fifoTgtRaw[fIdx]  = static_cast<float>(tgtRawSample);
        fifoRefPost[fIdx] = static_cast<float>(refPostSample);
        fifoTgtPost[fIdx] = static_cast<float>(tgtPostSample);
        ++localWritePos;

        scopeRefRing[static_cast<size_t>(scopeIdx)] = static_cast<float>(refPostSample);
        scopeTgtRing[static_cast<size_t>(scopeIdx)] = static_cast<float>(tgtPostSample);
        scopeIdx = (scopeIdx + 1) % kScopeSize;

        autoTrackPeak = std::max(autoTrackPeak, static_cast<float>(std::max(std::abs(inL), std::abs(inR))));
        if (hasSidechain)
            autoTrackPeak = std::max(autoTrackPeak, static_cast<float>(std::abs(scMono)));

        if (++autoTrackCounter >= autoTrackIntervalSamples)
        {
            autoTrackCounter = 0;
            constexpr float kMinTrackAmp = 0.00316227766f; // -50 dBFS
            if (autoTrackOn && powerOn && atomDetValid.load(std::memory_order_relaxed) && autoTrackPeak > kMinTrackAmp)
            {
                const float curDelay = autoTrackDelayMs;
                const float sugDelay = atomSuggDelayMs.load(std::memory_order_relaxed);
                const float diff = sugDelay - curDelay;
                if (std::abs(diff) >= 0.005f)
                {
                    const float nextDelay = (std::abs(diff) < 0.015f)
                        ? sugDelay
                        : std::clamp(curDelay + 0.55f * diff, -20.0f, 20.0f);
                    autoTrackDelayMs = nextDelay;
                    pendingAutoTrackDelayMs.store(nextDelay, std::memory_order_relaxed);
                    autoTrackParamDirty.store(true, std::memory_order_release);
                }
            }
            autoTrackPeak = 0.0f;
        }
    }

    // Publish ring buffer write index once per block with release semantics
    fifoWritePos.store(localWritePos, std::memory_order_release);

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

void Processor::runAnalysisNow()
{
    std::lock_guard<std::mutex> lock(analysisMutex);
    const uint32_t w = fifoWritePos.load(std::memory_order_acquire);
    if (w >= static_cast<uint32_t>(corrWin))
    {
        runCrossCorrelationFromFifo(w);
        lastAnalyzedPos.store(w, std::memory_order_release);
    }
}

void Processor::runCrossCorrelationFromFifo(uint32_t writePos)
{
    if (fft == nullptr || corrWin <= 0)
        return;

    const double curSr = std::max(8000.0, atomSampleRate.load(std::memory_order_relaxed));
    const int maxLag = std::min(corrWin - 64, static_cast<int>(std::round(0.020 * curSr)));
    const int meterWin = std::max(2048, corrWin / 2);

    // 1) Compute broadband before/after correlation over latest meterWin samples
    double eRef = 0.0, eRaw = 0.0, eRefPost = 0.0, ePost = 0.0;
    double dotBefore = 0.0, dotAfter = 0.0;

    for (int n = 0; n < meterWin; ++n)
    {
        const size_t idx = static_cast<size_t>((writePos - 1u - static_cast<uint32_t>(n)) & kFifoMask);
        const double r = static_cast<double>(fifoRefRaw[idx]);
        const double tRaw = static_cast<double>(fifoTgtRaw[idx]);
        const double rPost = static_cast<double>(fifoRefPost[idx]);
        const double tPost = static_cast<double>(fifoTgtPost[idx]);
        eRef += r * r;
        eRaw += tRaw * tRaw;
        eRefPost += rPost * rPost;
        ePost += tPost * tPost;
        dotBefore += r * tRaw;
        dotAfter += rPost * tPost;
    }

    const double minEnergy = 1.0e-7 * static_cast<double>(meterWin);
    if (eRef < minEnergy || eRaw < minEnergy)
    {
        atomDetValid.store(false, std::memory_order_relaxed);
        return;
    }

    const float corrBefore = static_cast<float>(std::clamp(dotBefore / std::sqrt(eRef * eRaw), -1.0, 1.0));
    const float corrAfter = (eRefPost >= minEnergy && ePost >= minEnergy)
        ? static_cast<float>(std::clamp(dotAfter / std::sqrt(eRefPost * ePost), -1.0, 1.0))
        : 0.0f;

    atomCorrBefore.store(corrBefore, std::memory_order_relaxed);
    atomCorrAfter.store(corrAfter, std::memory_order_relaxed);

    // 2) Copy corrWin samples chronologically: oldest at [0], newest at [corrWin - 1]
    const uint32_t startPos = writePos - static_cast<uint32_t>(corrWin);
    for (int i = 0; i < corrWin; ++i)
    {
        const size_t idx = static_cast<size_t>((startPos + static_cast<uint32_t>(i)) & kFifoMask);
        workRef[static_cast<size_t>(i)] = fifoRefRaw[idx];
        workTgt[static_cast<size_t>(i)] = fifoTgtRaw[idx];
    }

    // 3) Optional Band-Focus HPF / LPF (applied identically to Ref & Tgt so relative phase/delay is preserved)
    const double hpfHz = static_cast<double>(atomFocusHpf.load(std::memory_order_relaxed));
    const double lpfHz = static_cast<double>(atomFocusLpf.load(std::memory_order_relaxed));
    const bool useHpf = (hpfHz > 20.5);
    const bool useLpf = (lpfHz < 19950.0 && lpfHz > hpfHz * 1.15);

    if (useHpf || useLpf)
    {
        BiquadFilter hpfRef, hpfTgt, lpfRef, lpfTgt;
        if (useHpf)
        {
            hpfRef.setButterworthHP(hpfHz, curSr);
            hpfTgt.setButterworthHP(hpfHz, curSr);
        }
        if (useLpf)
        {
            lpfRef.setButterworthLP(lpfHz, curSr);
            lpfTgt.setButterworthLP(lpfHz, curSr);
        }
        for (int i = 0; i < corrWin; ++i)
        {
            double r = static_cast<double>(workRef[static_cast<size_t>(i)]);
            double t = static_cast<double>(workTgt[static_cast<size_t>(i)]);
            if (useHpf) { r = hpfRef.process(r); t = hpfTgt.process(t); }
            if (useLpf) { r = lpfRef.process(r); t = lpfTgt.process(t); }
            workRef[static_cast<size_t>(i)] = static_cast<float>(r);
            workTgt[static_cast<size_t>(i)] = static_cast<float>(t);
        }
    }

    // 4) Symmetric Hann-windowed, zero-padded FFT linear cross-correlation (O(N log N))
    std::fill(fftInRef.begin(), fftInRef.end(), std::complex<float>(0.0f, 0.0f));
    std::fill(fftInTgt.begin(), fftInTgt.end(), std::complex<float>(0.0f, 0.0f));

    double eRefWin = 0.0;
    double eTgtWin = 0.0;
    for (int n = 0; n < corrWin; ++n)
    {
        const float w = hannWindow[static_cast<size_t>(n)];
        const float r = workRef[static_cast<size_t>(n)] * w;
        const float t = workTgt[static_cast<size_t>(n)] * w;
        fftInRef[static_cast<size_t>(n)] = { r, 0.0f };
        fftInTgt[static_cast<size_t>(n)] = { t, 0.0f };
        eRefWin += static_cast<double>(r) * static_cast<double>(r);
        eTgtWin += static_cast<double>(t) * static_cast<double>(t);
    }

    if (eRefWin < 1.0e-9 || eTgtWin < 1.0e-9)
    {
        atomDetValid.store(false, std::memory_order_relaxed);
        return;
    }

    fft->perform(fftInRef.data(), fftOutRef.data(), false);
    fft->perform(fftInTgt.data(), fftOutTgt.data(), false);

    const bool useGccPhat = (atomDetectMode.load(std::memory_order_relaxed) == 0);

    float maxCrossMag = 0.0f;
    for (int k = 0; k < fftSize; ++k)
    {
        const auto g = fftOutRef[static_cast<size_t>(k)] * std::conj(fftOutTgt[static_cast<size_t>(k)]);
        fftProd[static_cast<size_t>(k)] = g;
        if (useGccPhat)
        {
            const float mag = std::abs(g);
            if (mag > maxCrossMag)
                maxCrossMag = mag;
        }
    }

    if (useGccPhat)
    {
        const float eps = std::max(1.0e-12f, maxCrossMag * 1.0e-2f); // -40 dB regularization floor
        for (int k = 0; k < fftSize; ++k)
        {
            const auto g = fftProd[static_cast<size_t>(k)];
            const float mag = std::abs(g);
            fftProd[static_cast<size_t>(k)] = g / (mag + eps);
        }
    }

    fft->perform(fftProd.data(), fftCorr.data(), true);

    // IFFT(X * conj(Y))[lag] = sum_n x[n] * y[n - lag]
    auto corrAtLag = [&](int lag) -> double
    {
        const int fftIdx = (lag >= 0) ? lag : (fftSize + lag);
        return static_cast<double>(fftCorr[static_cast<size_t>(fftIdx)].real());
    };

    // 5) Peak search over [-maxLag, +maxLag]
    int bestLag = 0;
    double bestAbs = -1.0;
    double bestSigned = 0.0;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        const double val = corrAtLag(lag);
        const double av = std::abs(val);
        if (av > bestAbs)
        {
            bestAbs = av;
            bestLag = lag;
            bestSigned = val;
        }
    }

    // 6) Parabolic sub-sample refinement
    double fracLag = static_cast<double>(bestLag);
    if (bestLag > -maxLag && bestLag < maxLag)
    {
        const double yM1 = std::abs(corrAtLag(bestLag - 1));
        const double y0  = bestAbs;
        const double yP1 = std::abs(corrAtLag(bestLag + 1));
        const double denom = 2.0 * (yM1 - 2.0 * y0 + yP1);
        if (std::abs(denom) > 1.0e-12)
        {
            const double delta = std::clamp((yM1 - yP1) / denom, -0.5, 0.5);
            fracLag += delta;
        }
    }

    // 7) Compute normalized broadband correlation at bestLag for display scaling
    double dotBest = 0.0, eRBest = 0.0, eTBest = 0.0;
    const int nStart = std::max(0, bestLag);
    const int nEnd = std::min(corrWin, corrWin + bestLag);
    for (int n = nStart; n < nEnd; ++n)
    {
        const double r = static_cast<double>(workRef[static_cast<size_t>(n)]);
        const double t = static_cast<double>(workTgt[static_cast<size_t>(n - bestLag)]);
        dotBest += r * t;
        eRBest += r * r;
        eTBest += t * t;
    }
    const double normBroadbandAtPeak = (eRBest > 1.0e-9 && eTBest > 1.0e-9)
        ? std::clamp(dotBest / std::sqrt(eRBest * eTBest), -1.0, 1.0)
        : 0.0;

    // 8) Populate 129-point correlation curve (-20 ms .. +20 ms)
    const double curveScale = (bestAbs > 1.0e-12)
        ? (std::max(0.25, std::abs(normBroadbandAtPeak)) / bestAbs)
        : 0.0;

    for (int p = 0; p < kCorrCurvePoints; ++p)
    {
        const double frac = (static_cast<double>(p) / static_cast<double>(kCorrCurvePoints - 1)) * 2.0 - 1.0;
        const int lag = static_cast<int>(std::lround(frac * static_cast<double>(maxLag)));
        const double val = std::clamp(corrAtLag(lag) * curveScale, -1.0, 1.0);
        atomCorrCurve[static_cast<size_t>(p)].store(static_cast<float>(val), std::memory_order_relaxed);
    }

    const float delayMs = static_cast<float>((fracLag / curSr) * 1000.0);
    atomSuggDelayMs.store(std::clamp(delayMs, -20.0f, 20.0f), std::memory_order_relaxed);
    atomSuggPol.store(bestSigned < 0.0, std::memory_order_relaxed);
    atomDetValid.store(true, std::memory_order_relaxed);
}

bool Processor::computeOptimalPhase(double phaseFreqHz,
                                    double currentDelayMs,
                                    double currentFineSamples,
                                    float& outPhaseDeg,
                                    bool& outInvert) const
{
    const double curSr = std::max(8000.0, atomSampleRate.load(std::memory_order_relaxed));
    const double delaySamples = currentDelayMs * (curSr * 0.001) + currentFineSamples;
    const int margin = static_cast<int>(std::ceil(std::abs(delaySamples))) + 64;
    const int phaseWin = std::clamp(static_cast<int>(std::round(curSr * 0.0427)), 2048, 8192);
    const int settle = std::max(256, phaseWin / 8);
    const int totalNeeded = phaseWin + 2 * margin;
    if (totalNeeded >= static_cast<int>(kFifoSize))
        return false;

    std::vector<double> refBuf(static_cast<size_t>(totalNeeded), 0.0);
    std::vector<double> tgtBuf(static_cast<size_t>(totalNeeded), 0.0);
    {
        std::lock_guard<std::mutex> lock(analysisMutex);
        const uint32_t w = fifoWritePos.load(std::memory_order_acquire);
        if (w < static_cast<uint32_t>(totalNeeded))
            return false;

        const uint32_t startPos = w - static_cast<uint32_t>(totalNeeded);
        for (int i = 0; i < totalNeeded; ++i)
        {
            const size_t idx = static_cast<size_t>((startPos + static_cast<uint32_t>(i)) & kFifoMask);
            refBuf[static_cast<size_t>(i)] = static_cast<double>(fifoRefRaw[idx]);
            tgtBuf[static_cast<size_t>(i)] = static_cast<double>(fifoTgtRaw[idx]);
        }
    }

    // Apply band-focus filters if active so AUTO PHASE honors Focus HPF/LPF
    const double hpfHz = static_cast<double>(atomFocusHpf.load(std::memory_order_relaxed));
    const double lpfHz = static_cast<double>(atomFocusLpf.load(std::memory_order_relaxed));
    const bool useHpf = (hpfHz > 20.5);
    const bool useLpf = (lpfHz < 19950.0 && lpfHz > hpfHz * 1.15);
    if (useHpf || useLpf)
    {
        BiquadFilter hpfRef, hpfTgt, lpfRef, lpfTgt;
        if (useHpf) { hpfRef.setButterworthHP(hpfHz, curSr); hpfTgt.setButterworthHP(hpfHz, curSr); }
        if (useLpf) { lpfRef.setButterworthLP(lpfHz, curSr); lpfTgt.setButterworthLP(lpfHz, curSr); }
        for (int i = 0; i < totalNeeded; ++i)
        {
            double r = refBuf[static_cast<size_t>(i)];
            double t = tgtBuf[static_cast<size_t>(i)];
            if (useHpf) { r = hpfRef.process(r); t = hpfTgt.process(t); }
            if (useLpf) { r = lpfRef.process(r); t = lpfTgt.process(t); }
            refBuf[static_cast<size_t>(i)] = r;
            tgtBuf[static_cast<size_t>(i)] = t;
        }
    }

    // Build delay-aligned Ref & Tgt arrays of length phaseWin
    std::vector<double> alignedRef(static_cast<size_t>(phaseWin), 0.0);
    std::vector<double> alignedTgt(static_cast<size_t>(phaseWin), 0.0);
    double eRef = 0.0, eTgt = 0.0;

    for (int n = 0; n < phaseWin; ++n)
    {
        const double r = refBuf[static_cast<size_t>(margin + n)];
        const double tgtPos = static_cast<double>(margin + n) - delaySamples;
        const int i0 = std::clamp(static_cast<int>(std::floor(tgtPos)), 0, totalNeeded - 2);
        const double frac = std::clamp(tgtPos - static_cast<double>(i0), 0.0, 1.0);
        const double t = tgtBuf[static_cast<size_t>(i0)] * (1.0 - frac)
                       + tgtBuf[static_cast<size_t>(i0 + 1)] * frac;

        alignedRef[static_cast<size_t>(n)] = r;
        alignedTgt[static_cast<size_t>(n)] = t;
        if (n >= settle)
        {
            eRef += r * r;
            eTgt += t * t;
        }
    }

    const double minEnergy = 1.0e-7 * static_cast<double>(phaseWin - settle);
    if (eRef < minEnergy || eTgt < minEnergy)
        return false;

    auto evalSumEnergy = [&](double deg, bool inv) -> double
    {
        AllPassStage s0, s1;
        configureAllPassPair(s0, s1, deg, phaseFreqHz, curSr);
        const double pol = inv ? -1.0 : 1.0;
        const bool active = (deg > 0.02);
        double sumE = 0.0;
        for (int n = 0; n < phaseWin; ++n)
        {
            const double x = alignedTgt[static_cast<size_t>(n)] * pol;
            const double y = active ? s1.process(s0.process(x)) : x;
            if (n >= settle)
            {
                const double s = alignedRef[static_cast<size_t>(n)] + y;
                sumE += s * s;
            }
        }
        return sumE;
    };

    // Coarse sweep: 5 deg steps x {normal, invert}
    double bestEnergy = -1.0;
    double bestDeg = 0.0;
    bool bestInv = false;

    for (int invIdx = 0; invIdx < 2; ++invIdx)
    {
        const bool inv = (invIdx == 1);
        for (int degInt = 0; degInt < 360; degInt += 5)
        {
            const double deg = static_cast<double>(degInt);
            const double e = evalSumEnergy(deg, inv);
            if (e > bestEnergy)
            {
                bestEnergy = e;
                bestDeg = deg;
                bestInv = inv;
            }
        }
    }

    // Fine sweep: 0.5 deg steps around bestDeg
    const double centerDeg = bestDeg;
    for (int step = -10; step <= 10; ++step)
    {
        double deg = centerDeg + static_cast<double>(step) * 0.5;
        while (deg < 0.0) deg += 360.0;
        while (deg >= 360.0) deg -= 360.0;
        const double e = evalSumEnergy(deg, bestInv);
        if (e > bestEnergy)
        {
            bestEnergy = e;
            bestDeg = deg;
        }
    }

    outPhaseDeg = static_cast<float>(std::clamp(bestDeg, 0.0, 360.0));
    outInvert = bestInv;
    return true;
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
    m.pdcActive = atomPdcActive.load(std::memory_order_relaxed);
    m.sampleRate = atomSampleRate.load(std::memory_order_relaxed);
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

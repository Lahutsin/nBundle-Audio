#include "NAlignMixProcessor.h"
#include <algorithm>
#include <cmath>

namespace NAlignMix
{
namespace
{
inline float peakToDb(float pk) noexcept
{
    return static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4, static_cast<double>(pk))));
}
} // namespace

//==============================================================================
// SpectralFirConvolver (1024-tap Unity-Magnitude FIR, Exact Latency = 640 samples)
//==============================================================================
SpectralFirConvolver::SpectralFirConvolver()
{
    loadIdentity();
}

SpectralFirConvolver::~SpectralFirConvolver()
{
    publishedKernel.store(nullptr, std::memory_order_seq_cst);
    std::lock_guard<std::mutex> lock(ownerMutex);
    retiredKernels.clear();
    ownedKernel.reset();
}

void SpectralFirConvolver::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        prevIn[static_cast<size_t>(ch)].fill(0.0f);
        curIn[static_cast<size_t>(ch)].fill(0.0f);
        outBuf[static_cast<size_t>(ch)].fill(0.0f);
        for (int p = 0; p < kNumParts; ++p)
            fdl[static_cast<size_t>(ch)][static_cast<size_t>(p)].fill({ 0.0f, 0.0f });
    }
    accumPos = 0;
    fdlWriteIdx = 0;
}

void SpectralFirConvolver::loadIdentity()
{
    std::array<float, kSpectralIrSize> id {};
    id[static_cast<size_t>(kSpectralIrHalf)] = 1.0f;
    loadIr(id);
}

void SpectralFirConvolver::reclaimRetiredLocked()
{
    const uint64_t curEpoch = rtEpoch.load(std::memory_order_acquire);
    retiredKernels.erase(
        std::remove_if(retiredKernels.begin(), retiredKernels.end(),
                       [curEpoch](const RetiredEntry& e) { return curEpoch >= e.safeEpoch; }),
        retiredKernels.end());
}

void SpectralFirConvolver::loadIr(const std::array<float, kSpectralIrSize>& ir)
{
    std::lock_guard<std::mutex> lock(ownerMutex);

    auto k = std::make_shared<Kernel>();
    std::array<std::complex<float>, kFftSize> timeIn {};

    // Full 1024-tap partitioned FIR: partition p covers taps [p*128 .. p*128 + 127].
    // Exact latency = kBlockSize (128) + kSpectralIrHalf (512) = 640 samples.
    for (int p = 0; p < kNumParts; ++p)
    {
        timeIn.fill({ 0.0f, 0.0f });
        const int srcBase = p * kBlockSize;
        for (int i = 0; i < kBlockSize; ++i)
        {
            const int idx = srcBase + i;
            if (idx >= 0 && idx < kSpectralIrSize)
                timeIn[static_cast<size_t>(i)] = { ir[static_cast<size_t>(idx)], 0.0f };
        }
        buildFft.perform(timeIn.data(), k->parts[static_cast<size_t>(p)].data(), false);
    }

    // Publish raw pointer atomically; retire previous kernel off the audio thread
    publishedKernel.store(k.get(), std::memory_order_seq_cst);
    const uint64_t snapEpoch = rtEpoch.load(std::memory_order_seq_cst);
    if (ownedKernel)
    {
        const uint64_t safeEp = ((snapEpoch & 1u) != 0u) ? (snapEpoch + 1u) : snapEpoch;
        retiredKernels.push_back({ std::move(ownedKernel), safeEp });
    }
    ownedKernel = std::move(k);
    reclaimRetiredLocked();
}

void SpectralFirConvolver::process(juce::AudioBuffer<float>& buf) noexcept
{
    rtEpoch.fetch_add(1u, std::memory_order_seq_cst); // odd = RT in-flight
    const Kernel* kernel = publishedKernel.load(std::memory_order_acquire);
    if (kernel == nullptr)
    {
        rtEpoch.fetch_add(1u, std::memory_order_release);
        return;
    }

    const int numCh = std::min(2, buf.getNumChannels());
    const int numSamples = buf.getNumSamples();

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            const float x = buf.getSample(ch, i);
            const float y = outBuf[c][static_cast<size_t>(accumPos)];
            curIn[c][static_cast<size_t>(accumPos)] = x;
            buf.setSample(ch, i, y);
        }

        if (++accumPos >= kBlockSize)
        {
            fdlWriteIdx = (fdlWriteIdx + 1) % kNumParts;
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto c = static_cast<size_t>(ch);
                for (int n = 0; n < kBlockSize; ++n)
                {
                    workIn[static_cast<size_t>(n)]              = { prevIn[c][static_cast<size_t>(n)], 0.0f };
                    workIn[static_cast<size_t>(kBlockSize + n)] = { curIn[c][static_cast<size_t>(n)],  0.0f };
                }
                audioFft.perform(workIn.data(), fdl[c][static_cast<size_t>(fdlWriteIdx)].data(), false);

                workSpec.fill({ 0.0f, 0.0f });
                for (int p = 0; p < kNumParts; ++p)
                {
                    const int fIdx = (fdlWriteIdx - p + kNumParts) % kNumParts;
                    const auto& xS = fdl[c][static_cast<size_t>(fIdx)];
                    const auto& hS = kernel->parts[static_cast<size_t>(p)];
                    for (int b = 0; b < kFftSize; ++b)
                        workSpec[static_cast<size_t>(b)] += xS[static_cast<size_t>(b)] * hS[static_cast<size_t>(b)];
                }

                audioFft.perform(workSpec.data(), workOut.data(), true);
                for (int n = 0; n < kBlockSize; ++n)
                    outBuf[c][static_cast<size_t>(n)] = workOut[static_cast<size_t>(kBlockSize + n)].real();

                prevIn[c] = curIn[c];
            }
            accumPos = 0;
        }
    }

    rtEpoch.fetch_add(1u, std::memory_order_release); // even = RT complete
}

//==============================================================================
// DspProcessor
//==============================================================================
DspProcessor::DspProcessor() = default;

void DspProcessor::prepare(double sampleRate, int maxBlockSize)
{
    sr = std::max(8000.0, sampleRate);
    maxBlock = std::max(16, maxBlockSize);
    atomSr.store(sr, std::memory_order_relaxed);

    const int maxDelaySamp = static_cast<int>(std::ceil(0.060 * sr)) + 512;
    for (int ch = 0; ch < 2; ++ch)
    {
        wetDelay[static_cast<size_t>(ch)].prepare(maxDelaySamp);
        dryPdcDelay[static_cast<size_t>(ch)].prepare(maxDelaySamp);
        for (int s = 0; s < 2; ++s)
            allPass[static_cast<size_t>(ch)][static_cast<size_t>(s)].reset();
    }

    spectralConv.reset();
    dryScratch.setSize(2, std::max(4096, maxBlock), false, true, true);
    wetScratch.setSize(2, std::max(4096, maxBlock), false, true, true);

    delaySmoothCoeff = 1.0 - std::exp(-1.0 / (0.012 * sr));
    paramSmoothCoeff = 1.0 - std::exp(-1.0 / (0.010 * sr));
    lastPhaseDeg = -1.0;
    lastPhaseFreq = -1.0;
    firstBlockAfterReset = true;
}

void DspProcessor::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        wetDelay[static_cast<size_t>(ch)].reset();
        dryPdcDelay[static_cast<size_t>(ch)].reset();
        for (int s = 0; s < 2; ++s)
            allPass[static_cast<size_t>(ch)][static_cast<size_t>(s)].reset();
    }
    spectralConv.reset();
    firstBlockAfterReset = true;
}

void DspProcessor::loadSpectralIr(const std::array<float, kSpectralIrSize>& ir)
{
    {
        std::lock_guard<std::mutex> lock(savedSpectralIrMutex);
        savedSpectralIr = ir;
    }
    spectralConv.loadIr(ir);
    hasCustomSpectralIr.store(true, std::memory_order_release);
}

void DspProcessor::clearSpectralIr()
{
    {
        std::lock_guard<std::mutex> lock(savedSpectralIrMutex);
        savedSpectralIr.fill(0.0f);
        savedSpectralIr[static_cast<size_t>(kSpectralIrHalf)] = 1.0f;
    }
    spectralConv.loadIdentity();
    hasCustomSpectralIr.store(false, std::memory_order_release);
}

bool DspProcessor::getSavedSpectralIr(std::array<float, kSpectralIrSize>& outIr) const
{
    if (!hasCustomSpectralIr.load(std::memory_order_acquire))
        return false;
    std::lock_guard<std::mutex> lock(savedSpectralIrMutex);
    outIr = savedSpectralIr;
    return true;
}

int DspProcessor::computePdcSamples(juce::AudioProcessorValueTreeState& apvts) const noexcept
{
    const bool pdcOn = nbundle::dsp::loadBool(apvts, params::kPdcMode, true);
    const int alignMode = nbundle::dsp::loadInt(apvts, params::kAlignMode, 1);
    if (pdcOn)
        return static_cast<int>(std::round(0.025 * sr)); // Fixed 25 ms PDC for entire group!
    return (alignMode == 2) ? SpectralFirConvolver::kLatencySamples : 0; // Zero-lat (640 smp only if Spectral FIR selected)
}

void DspProcessor::updateAllPassCoeffs(double phaseDeg, double phaseFreqHz)
{
    if (std::abs(phaseDeg - lastPhaseDeg) < 1.0e-3 && std::abs(phaseFreqHz - lastPhaseFreq) < 0.05)
        return;

    lastPhaseDeg = phaseDeg;
    lastPhaseFreq = phaseFreqHz;

    const double wrapped = std::fmod(std::max(0.0, phaseDeg), 360.0);
    double omegaC = 250.0;
    if (wrapped > 0.02 && wrapped < 359.98)
    {
        const double phiHalfRad = (wrapped * 0.5) * (nbundle::dsp::kPi / 180.0);
        const double tanHalf = std::tan(std::clamp(phiHalfRad * 0.5, 1.0e-5, nbundle::dsp::kPi * 0.499));
        const double gRef = std::tan(nbundle::dsp::kPi * std::clamp(phaseFreqHz, 30.0, sr * 0.42) / sr);
        omegaC = std::clamp(gRef / tanHalf, 1.0e-5, 250.0);
    }

    for (int ch = 0; ch < 2; ++ch)
        for (int s = 0; s < 2; ++s)
            allPass[static_cast<size_t>(ch)][static_cast<size_t>(s)].setFromOmegaC(omegaC);
}

void DspProcessor::process(juce::AudioBuffer<float>& buffer,
                           juce::AudioPlayHead* playHead,
                           TrackChannel* hubChannel,
                           juce::AudioProcessorValueTreeState& apvts)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool  powerOn     = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const int   alignMode   = nbundle::dsp::loadInt(apvts, params::kAlignMode, 1);
    const bool  pdcOn       = nbundle::dsp::loadBool(apvts, params::kPdcMode, true);
    const float delayMs     = nbundle::dsp::loadFloat(apvts, params::kDelayMs, 0.0f);
    const float fineSamples = nbundle::dsp::loadFloat(apvts, params::kFineSamples, 0.0f);
    const bool  invert      = nbundle::dsp::loadBool(apvts, params::kInvert, false);
    const float phaseDeg    = nbundle::dsp::loadFloat(apvts, params::kPhaseDeg, 0.0f);
    const float phaseFreq   = nbundle::dsp::loadFloat(apvts, params::kPhaseFreq, 220.0f);
    const float mixPct      = nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f);
    const float trimDb      = nbundle::dsp::loadFloat(apvts, params::kTrimDb, 0.0f);

    // 1) Push raw pre-alignment audio into AlignGroupHub (lock-free, with DAW timeline timestamp)
    if (hubChannel != nullptr)
    {
        int64_t timeSamples = 0;
        bool validTime = false;
        if (playHead != nullptr)
        {
            if (const auto pos = playHead->getPosition(); pos.hasValue())
            {
                if (const auto t = pos->getTimeInSamples(); t.hasValue())
                {
                    timeSamples = *t;
                    validTime = pos->getIsPlaying();
                }
            }
        }
        hubChannel->pushAudioBlock(buffer.getReadPointer(0),
                                   numCh > 1 ? buffer.getReadPointer(1) : nullptr,
                                   numSamples, sr, timeSamples, validTime);
        hubChannel->bypassed.store(!powerOn, std::memory_order_relaxed);
        const float totalDelayMs = delayMs + static_cast<float>((static_cast<double>(fineSamples) / sr) * 1000.0);
        hubChannel->appliedDelayMs.store(totalDelayMs, std::memory_order_relaxed);
        hubChannel->appliedInvert.store(invert, std::memory_order_relaxed);
        hubChannel->appliedPhaseDeg.store((alignMode == 1) ? phaseDeg : 0.0f, std::memory_order_relaxed);
    }

    // Input meters
    float pkInL = 0.0f, pkInR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        pkInL = std::max(pkInL, std::abs(buffer.getSample(0, i)));
        pkInR = std::max(pkInR, std::abs(buffer.getSample(numCh > 1 ? 1 : 0, i)));
    }
    meterInLDb.store(peakToDb(pkInL), std::memory_order_relaxed);
    meterInRDb.store(peakToDb(pkInR), std::memory_order_relaxed);

    const bool useSpectral = (alignMode == 2);
    const bool useAllPass  = (alignMode == 1);
    const int pdcSamples = computePdcSamples(apvts);
    atomPdcSamples.store(pdcSamples, std::memory_order_relaxed);

    // Total target fractional delay inside wetDelay:
    // baseDelay equals pdcSamples (25ms in PDC mode, 640 in ZERO LAT + SPECTRAL, 0 in ZERO LAT non-spectral).
    // If SPECTRAL is active, spectralConv adds exactly kLatencySamples (640), so subtracting firComp keeps
    // total latency == pdcSamples + requestedSamples in EVERY mode without crushing positive delays < 512!
    const double requestedSamples = static_cast<double>(delayMs) * (sr * 0.001) + static_cast<double>(fineSamples);
    const double baseDelay = static_cast<double>(pdcSamples);
    const double firComp   = useSpectral ? static_cast<double>(SpectralFirConvolver::kLatencySamples) : 0.0;
    const double targetWetDelay = std::clamp(baseDelay + requestedSamples - firComp, 0.0, 0.055 * sr);

    const double targetPol   = invert ? -1.0 : 1.0;
    const double targetMix   = std::clamp(static_cast<double>(mixPct) * 0.01, 0.0, 1.0);
    const double targetTrim  = nbundle::dsp::dbToLin(static_cast<double>(trimDb));
    const double targetPower = powerOn ? 1.0 : 0.0;
    const double targetPhaseDeg = useAllPass ? static_cast<double>(phaseDeg) : 0.0;
    const double targetPhaseFreq = static_cast<double>(phaseFreq);
    const double targetSkew = (numCh > 1) ? targetStereoSkewSamples.load(std::memory_order_relaxed) : 0.0;

    if (firstBlockAfterReset)
    {
        firstBlockAfterReset = false;
        smoothedDelaySamples = targetWetDelay;
        smoothedStereoSkew   = targetSkew;
        smoothedPolarity     = targetPol;
        smoothedMix          = targetMix;
        smoothedTrim         = targetTrim;
        smoothedPower        = targetPower;
        smoothedPhaseDeg     = targetPhaseDeg;
        smoothedPhaseFreq    = targetPhaseFreq;
        updateAllPassCoeffs(smoothedPhaseDeg, smoothedPhaseFreq);
    }

    // Process in chunks <= scratch capacity
    const int maxChunk = dryScratch.getNumSamples();
    float pkOutL = 0.0f, pkOutR = 0.0f;

    for (int offset = 0; offset < numSamples; offset += maxChunk)
    {
        const int chunk = std::min(maxChunk, numSamples - offset);

        // Pass 1: Fractional delay + Stereo L/R skew + Dry PDC alignment + 2nd-order TPT All-Pass + Polarity
        for (int i = 0; i < chunk; ++i)
        {
            smoothedDelaySamples += delaySmoothCoeff * (targetWetDelay - smoothedDelaySamples);
            smoothedStereoSkew   += delaySmoothCoeff * (targetSkew     - smoothedStereoSkew);
            smoothedPolarity     += paramSmoothCoeff * (targetPol      - smoothedPolarity);
            smoothedPhaseDeg     += paramSmoothCoeff * (targetPhaseDeg - smoothedPhaseDeg);
            smoothedPhaseFreq    += paramSmoothCoeff * (targetPhaseFreq - smoothedPhaseFreq);

            if (std::abs(smoothedPhaseDeg - lastPhaseDeg) > 1.0e-3 || std::abs(smoothedPhaseFreq - lastPhaseFreq) > 0.05)
                updateAllPassCoeffs(smoothedPhaseDeg, smoothedPhaseFreq);

            const double inL = static_cast<double>(buffer.getSample(0, offset + i));
            const double inR = static_cast<double>(buffer.getSample(numCh > 1 ? 1 : 0, offset + i));

            dryPdcDelay[0].push(inL);
            dryPdcDelay[1].push(inR);
            dryScratch.setSample(0, i, static_cast<float>(dryPdcDelay[0].readFractional(static_cast<double>(pdcSamples))));
            dryScratch.setSample(1, i, static_cast<float>(dryPdcDelay[1].readFractional(static_cast<double>(pdcSamples))));

            wetDelay[0].push(inL);
            wetDelay[1].push(inR);

            double delayL = smoothedDelaySamples + 0.5 * smoothedStereoSkew;
            double delayR = smoothedDelaySamples - 0.5 * smoothedStereoSkew;
            const double minLR = std::min(delayL, delayR);
            if (minLR < 0.0)
            {
                delayL -= minLR;
                delayR -= minLR;
            }
            double wL = wetDelay[0].readFractional(delayL) * smoothedPolarity;
            double wR = wetDelay[1].readFractional(delayR) * smoothedPolarity;

            // Pure all-pass output (zero dry/wet comb-filter notch); keep filter state warm when at 0 deg
            const double apL = allPass[0][1].process(allPass[0][0].process(wL));
            const double apR = allPass[1][1].process(allPass[1][0].process(wR));
            if (targetPhaseDeg > 0.02 || smoothedPhaseDeg > 0.02)
            {
                wL = apL;
                wR = apR;
            }

            wetScratch.setSample(0, i, static_cast<float>(wL));
            wetScratch.setSample(1, i, static_cast<float>(wR));
        }

        // Pass 2: Spectral 512-tap Unity-Magnitude All-Pass FIR (when SPECTRAL mode is selected)
        if (useSpectral)
        {
            juce::AudioBuffer<float> wetView(wetScratch.getArrayOfWritePointers(), 2, chunk);
            spectralConv.process(wetView);
        }

        // Pass 3: Mix, Trim & PDC-matched Power Bypass
        for (int i = 0; i < chunk; ++i)
        {
            smoothedMix   += paramSmoothCoeff * (targetMix   - smoothedMix);
            smoothedTrim  += paramSmoothCoeff * (targetTrim  - smoothedTrim);
            smoothedPower += paramSmoothCoeff * (targetPower - smoothedPower);

            const double dL = static_cast<double>(dryScratch.getSample(0, i));
            const double dR = static_cast<double>(dryScratch.getSample(1, i));
            const double wL = static_cast<double>(wetScratch.getSample(0, i));
            const double wR = static_cast<double>(wetScratch.getSample(1, i));

            double outL = (dL * (1.0 - smoothedMix) + wL * smoothedMix) * smoothedTrim;
            double outR = (dR * (1.0 - smoothedMix) + wR * smoothedMix) * smoothedTrim;

            outL = dL + smoothedPower * (outL - dL);
            outR = dR + smoothedPower * (outR - dR);

            const float fL = static_cast<float>(outL);
            const float fR = static_cast<float>(outR);
            buffer.setSample(0, offset + i, fL);
            if (numCh > 1)
                buffer.setSample(1, offset + i, fR);

            pkOutL = std::max(pkOutL, std::abs(fL));
            pkOutR = std::max(pkOutR, std::abs(fR));
        }
    }

    meterOutLDb.store(peakToDb(pkOutL), std::memory_order_relaxed);
    meterOutRDb.store(peakToDb(pkOutR), std::memory_order_relaxed);
}

MeterSnapshot DspProcessor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inLDb = meterInLDb.load(std::memory_order_relaxed);
    m.inRDb = meterInRDb.load(std::memory_order_relaxed);
    m.outLDb = meterOutLDb.load(std::memory_order_relaxed);
    m.outRDb = meterOutRDb.load(std::memory_order_relaxed);
    m.sampleRate = atomSr.load(std::memory_order_relaxed);
    m.pdcSamples = atomPdcSamples.load(std::memory_order_relaxed);
    m.spectralActive = hasCustomSpectralIr.load(std::memory_order_relaxed);
    return m;
}

} // namespace NAlignMix

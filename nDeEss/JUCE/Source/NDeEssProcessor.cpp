#include "NDeEssProcessor.h"
#include <algorithm>
#include <cmath>

namespace NDeEss
{
namespace
{
constexpr double kMinSpecFreq = 20.0;
constexpr double kMaxSpecFreq = 20000.0;
} // namespace

float Processor::binIndexToFreq(int idx) noexcept
{
    const double t = static_cast<double>(std::clamp(idx, 0, kSpectrumBins - 1))
                   / static_cast<double>(kSpectrumBins - 1);
    return static_cast<float>(kMinSpecFreq * std::pow(kMaxSpecFreq / kMinSpecFreq, t));
}

double Processor::evalSensitivityDb(double freqHz, double sensLowDb, double sensMidDb, double sensHighDb) noexcept
{
    if (std::abs(sensLowDb) < 1.0e-5 && std::abs(sensMidDb) < 1.0e-5 && std::abs(sensHighDb) < 1.0e-5)
        return 0.0;

    constexpr double kLogLow  = 10.550746785383243; // log2(1500.0)
    constexpr double kLogMid  = 12.287712379549449; // log2(5000.0)
    constexpr double kLogHigh = 13.425215903200974; // log2(11000.0)

    const double lf = std::log2(std::max(20.0, freqHz));
    if (lf <= kLogLow)
        return sensLowDb;
    if (lf >= kLogHigh)
        return sensHighDb;

    if (lf <= kLogMid)
    {
        const double t = (lf - kLogLow) / (kLogMid - kLogLow);
        const double s = t * t * (3.0 - 2.0 * t);
        return sensLowDb + s * (sensMidDb - sensLowDb);
    }

    const double t = (lf - kLogMid) / (kLogHigh - kLogMid);
    const double s = t * t * (3.0 - 2.0 * t);
    return sensMidDb + s * (sensHighDb - sensMidDb);
}

Processor::Processor()
{
    for (int i = 0; i < kFftSize; ++i)
    {
        hannWindow[static_cast<size_t>(i)] = static_cast<float>(
            0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kFftSize - 1))));
    }
    for (int i = 0; i < kSpecFftSize; ++i)
    {
        // Periodic Hann window guarantees exact COLA = 1.5 at 75% overlap (hop = N/4)
        specHann[static_cast<size_t>(i)] = static_cast<float>(
            0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kSpecFftSize))));
    }
    for (int n = 0; n <= kSpecIrHalfLen; ++n)
    {
        if (n <= kSpecIrFlatLen)
            specIrWindow[static_cast<size_t>(n)] = 1.0f;
        else
        {
            const double t = static_cast<double>(n - kSpecIrFlatLen)
                           / static_cast<double>(kSpecIrHalfLen - kSpecIrFlatLen);
            specIrWindow[static_cast<size_t>(n)] = static_cast<float>(0.5 * (1.0 + std::cos(nbundle::dsp::kPi * t)));
        }
    }
    smoothPreDb.fill(-72.0f);
    smoothPostDb.fill(-72.0f);
    smoothGrCurveDb.fill(0.0f);
    spectrumSnap.preDb.fill(-72.0f);
    spectrumSnap.postDb.fill(-72.0f);
    spectrumSnap.grCurveDb.fill(0.0f);

    for (int b = 0; b < kResonanceBands; ++b)
    {
        const double norm = -1.0 + 2.0 * (static_cast<double>(b) / static_cast<double>(kResonanceBands - 1));
        const double fb = 5500.0 * std::pow(2.0, 1.15 * norm);
        resFreqs[static_cast<size_t>(b)] = fb;
        meterSnap.bandFreqsHz[static_cast<size_t>(b)] = static_cast<float>(fb);
        spectrumSnap.bandFreqsHz[static_cast<size_t>(b)] = static_cast<float>(fb);
        curveParams.resFreqs[static_cast<size_t>(b)] = fb;
        for (int k = 0; k < kResonanceBands; ++k)
            resOverlap[static_cast<size_t>(b)][static_cast<size_t>(k)] = (b == k) ? 1.0 : 0.0;
    }
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    boundState = &state;
    cachedParams.bypass.bind(state, params::bypass, 0.0f);
    cachedParams.mode.bind(state, params::mode, 0.0f);
    cachedParams.channelMode.bind(state, params::channelMode, 0.0f);
    cachedParams.freq.bind(state, params::freq, 6500.0f);
    cachedParams.width.bind(state, params::width, 1.6f);
    cachedParams.threshold.bind(state, params::threshold, -20.0f);
    cachedParams.range.bind(state, params::range, 12.0f);
    cachedParams.sharpness.bind(state, params::sharpness, 55.0f);
    cachedParams.attack.bind(state, params::attack, 1.5f);
    cachedParams.release.bind(state, params::release, 65.0f);
    cachedParams.lookahead.bind(state, params::lookahead, 1.5f);
    cachedParams.relative.bind(state, params::relative, 1.0f);
    cachedParams.delta.bind(state, params::delta, 0.0f);
    cachedParams.scListen.bind(state, params::scListen, 0.0f);
    cachedParams.extSc.bind(state, params::extSc, 0.0f);
    cachedParams.mix.bind(state, params::mix, 100.0f);
    cachedParams.output.bind(state, params::output, 0.0f);
    cachedParams.sensLow.bind(state, params::sensLow, 0.0f);
    cachedParams.sensMid.bind(state, params::sensMid, 0.0f);
    cachedParams.sensHigh.bind(state, params::sensHigh, 0.0f);
}

void Processor::clearSpectralState() noexcept
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        specInRing[ch].fill(0.0f);
        specDetRing[ch].fill(0.0f);
        specOutRing[ch].fill(0.0f);
        specGrDb[ch].fill(0.0);
        specGainLin[ch].fill(1.0f);
    }
    specVisGrDb.fill(0.0f);
    specPos = 0;
    specHopCounter = 0;
    specLastMaxGrDb = 0.0;
    specLastDetDb = -72.0;
}

void Processor::windowSpectralGainMask(const std::array<double, kSpecBins>& grDbArr,
                                       std::array<float, kSpecBins>& outLinGain) noexcept
{
    // Impulse-response windowing of the spectral gain mask:
    // Converts bin gains -> zero-phase impulse response -> 256-tap Hann window -> linear-convolution-safe gain mask.
    // Eliminates circular time-aliasing & pre-echo ringing on sharp sibilants while preserving exact unity COLA!
    bool allUnity = true;
    specGainWork.fill(0.0f);
    for (int k = 0; k < kSpecBins; ++k)
    {
        const double gr = grDbArr[static_cast<size_t>(k)];
        if (gr > 1.0e-4)
            allUnity = false;
        const float g = static_cast<float>(nbundle::dsp::dbToLin(-gr));
        specGainWork[static_cast<size_t>(k * 2)] = g;
        specGainWork[static_cast<size_t>(k * 2 + 1)] = 0.0f;
    }

    if (allUnity)
    {
        outLinGain.fill(1.0f);
        return;
    }

    for (int k = 1; k < kSpecFftSize / 2; ++k)
    {
        const size_t pos = static_cast<size_t>(k * 2);
        const size_t neg = static_cast<size_t>((kSpecFftSize - k) * 2);
        specGainWork[neg]     =  specGainWork[pos];
        specGainWork[neg + 1] = -specGainWork[pos + 1];
    }

    specFft.performRealOnlyInverseTransform(specGainWork.data());

    // Symmetric raised-cosine impulse window limiting support to |n| <= kSpecIrHalfLen (128 samples)
    for (int n = 1; n <= kSpecIrHalfLen; ++n)
    {
        const float w = specIrWindow[static_cast<size_t>(n)];
        specGainWork[static_cast<size_t>(n)] *= w;
        specGainWork[static_cast<size_t>(kSpecFftSize - n)] *= w;
    }
    for (int n = kSpecIrHalfLen + 1; n < kSpecFftSize - kSpecIrHalfLen; ++n)
        specGainWork[static_cast<size_t>(n)] = 0.0f;
    std::fill(specGainWork.begin() + kSpecFftSize, specGainWork.end(), 0.0f);

    specFft.performRealOnlyForwardTransform(specGainWork.data(), false);

    for (int k = 0; k < kSpecBins; ++k)
        outLinGain[static_cast<size_t>(k)] = std::clamp(specGainWork[static_cast<size_t>(k * 2)], 0.01f, 1.0f);
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec, double initialLookaheadMs, int initialMode)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    maxBlockSize = std::max(64, static_cast<int>(spec.maximumBlockSize));

    // Allocate lookahead buffer for up to 12 ms at any sample rate
    delayBufSize = std::max(512, static_cast<int>(std::ceil(sampleRate * 0.012)) + 16);
    delayBufL.assign(static_cast<size_t>(delayBufSize), 0.0);
    delayBufR.assign(static_cast<size_t>(delayBufSize), 0.0);

    // 200-1200 Hz vocal formant bandpass filters for Voiced / Sibilance Discriminator
    formantHpL.setHighpass(sampleRate, 200.0, 0.70710678);
    formantLpL.setLowpass(sampleRate, 1200.0, 0.70710678);
    formantHpR.setHighpass(sampleRate, 200.0, 0.70710678);
    formantLpR.setLowpass(sampleRate, 1200.0, 0.70710678);

    dcL.prepare(sampleRate, 5.0);
    dcR.prepare(sampleRate, 5.0);

    const int initLookSamples = std::clamp(static_cast<int>(std::lround(initialLookaheadMs * 0.001 * sampleRate)),
                                           0, delayBufSize - 4);
    currentLatencySamples.store(initialMode == params::kSpectral ? kSpecFftSize : initLookSamples,
                                std::memory_order_relaxed);

    reset();
}

void Processor::reset()
{
    std::fill(delayBufL.begin(), delayBufL.end(), 0.0);
    std::fill(delayBufR.begin(), delayBufR.end(), 0.0);
    delayWritePos = 0;
    smoothLookSamples = static_cast<double>(currentLatencySamples.load(std::memory_order_relaxed));
    delayInitialized = false;
    activeFade = 1.0;

    broadbandRmsSqL = 1.0e-10;
    broadbandRmsSqR = 1.0e-10;
    formantRmsSqL   = 1.0e-10;
    formantRmsSqR   = 1.0e-10;
    formantHpL.reset(); formantLpL.reset();
    formantHpR.reset(); formantLpR.reset();

    singleEnvL = 1.0e-7;
    singleEnvR = 1.0e-7;
    singleGrDbL = 0.0;
    singleGrDbR = 0.0;

    detFilterL1.reset(); detFilterR1.reset();
    detFilterL2.reset(); detFilterR2.reset();
    dynFilterL.reset();  dynFilterR.reset();
    dynFilterL.setUnity(); dynFilterR.setUnity();

    splitLpL1.reset(); splitLpL2.reset(); splitHpL1.reset(); splitHpL2.reset();
    splitLpR1.reset(); splitLpR2.reset(); splitHpR1.reset(); splitHpR2.reset();

    for (int b = 0; b < kResonanceBands; ++b)
    {
        const auto bi = static_cast<size_t>(b);
        resDetL[bi].reset();
        resDetR[bi].reset();
        resNotchL[bi].reset();
        resNotchR[bi].reset();
        resNotchL[bi].setUnity();
        resNotchR[bi].setUnity();
        resEnvL[bi] = 1.0e-7;
        resEnvR[bi] = 1.0e-7;
        resGrDbL[bi] = 0.0;
        resGrDbR[bi] = 0.0;
        resEffGrDbL[bi] = 0.0;
        resEffGrDbR[bi] = 0.0;
    }

    clearSpectralState();
    wasSpectralMode = false;
    specModeFade = 1.0;

    dcL.reset();
    dcR.reset();

    lastDetFreq = -1.0;
    lastDetWidth = -1.0;
    lastDetSharp = -1.0;
    lastMode = -1;
    lastSplitFreq = -1.0;
    coeffUpdateCounter = 0;

    preRing.fill(0.0f);
    postRing.fill(0.0f);
    analyzerWriteCount.store(0, std::memory_order_release);
    lastAnalyzerReadCount = 0;
    smoothPreDb.fill(-72.0f);
    smoothPostDb.fill(-72.0f);
    smoothGrCurveDb.fill(0.0f);
    peakGrHold = 0.0f;

    {
        const juce::SpinLock::ScopedLockType sl1(meterLock);
        meterSnap = MeterSnapshot{};
    }
    {
        const juce::SpinLock::ScopedLockType slc(curveLock);
        curveParams = CurveParamsSnapshot{};
        curveParams.sampleRate = sampleRate;
        curveParams.resFreqs = resFreqs;
    }
    {
        const juce::SpinLock::ScopedLockType sl2(spectrumLock);
        spectrumSnap.preDb.fill(-72.0f);
        spectrumSnap.postDb.fill(-72.0f);
        spectrumSnap.grCurveDb.fill(0.0f);
    }
}

void Processor::resetPeakMeters() noexcept
{
    const juce::SpinLock::ScopedLockType sl(meterLock);
    peakGrHold = 0.0f;
    meterSnap.peakGrDb = 0.0f;
}

MeterSnapshot Processor::getMeters() const noexcept
{
    const juce::SpinLock::ScopedLockType sl(meterLock);
    return meterSnap;
}

void Processor::copySpectrum(SpectrumSnapshot& dst) const noexcept
{
    const juce::SpinLock::ScopedLockType sl(spectrumLock);
    dst = spectrumSnap;
}

double Processor::computeSoftKneeGr(double overDb, double kneeDb, double ratio, double maxRangeDb) noexcept
{
    if (maxRangeDb <= 0.01 || ratio <= 1.001)
        return 0.0;

    const double slope = 1.0 - (1.0 / ratio);
    const double halfKnee = 0.5 * std::max(0.2, kneeDb);
    double gr = 0.0;

    if (overDb <= -halfKnee)
        gr = 0.0;
    else if (overDb < halfKnee)
    {
        const double x = overDb + halfKnee;
        gr = slope * (x * x) / (2.0 * std::max(0.2, kneeDb));
    }
    else
    {
        gr = slope * overDb;
    }

    return std::clamp(gr, 0.0, maxRangeDb);
}

double Processor::normalizeResonanceGr(const std::array<double, kResonanceBands>& rawGr,
                                       std::array<double, kResonanceBands>& effGr,
                                       double maxRangeDb) const noexcept
{
    if (maxRangeDb <= 0.01)
    {
        effGr.fill(0.0);
        return 0.0;
    }

    // Estimate cumulative cascaded attenuation at each band center using precomputed Q overlap kernel
    std::array<double, kResonanceBands> cumDb {};
    for (int b = 0; b < kResonanceBands; ++b)
    {
        double sum = 0.0;
        const auto& row = resOverlap[static_cast<size_t>(b)];
        for (int k = 0; k < kResonanceBands; ++k)
            sum += row[static_cast<size_t>(k)] * rawGr[static_cast<size_t>(k)];
        cumDb[static_cast<size_t>(b)] = sum;
    }

    // Scale each band by the tightest local overlap constraint so cascaded cuts never exceed maxRangeDb
    for (int k = 0; k < kResonanceBands; ++k)
    {
        double scale = 1.0;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const double w = resOverlap[static_cast<size_t>(b)][static_cast<size_t>(k)];
            if (w > 0.12 && cumDb[static_cast<size_t>(b)] > maxRangeDb)
                scale = std::min(scale, maxRangeDb / cumDb[static_cast<size_t>(b)]);
        }
        effGr[static_cast<size_t>(k)] = rawGr[static_cast<size_t>(k)] * scale;
    }

    // Compute resulting peak effective cascaded attenuation for accurate GR metering
    double maxEffCum = 0.0;
    for (int b = 0; b < kResonanceBands; ++b)
    {
        double sum = 0.0;
        const auto& row = resOverlap[static_cast<size_t>(b)];
        for (int k = 0; k < kResonanceBands; ++k)
            sum += row[static_cast<size_t>(k)] * effGr[static_cast<size_t>(k)];
        maxEffCum = std::max(maxEffCum, std::min(sum, maxRangeDb));
    }

    return maxEffCum;
}

void Processor::updateDetectorFilters(double freqHz, double widthQ, double sharpness01, int mode)
{
    const bool changed = (std::abs(freqHz - lastDetFreq) > 0.5)
                      || (std::abs(widthQ - lastDetWidth) > 0.005)
                      || (std::abs(sharpness01 - lastDetSharp) > 0.005)
                      || (mode != lastMode);

    if (!changed)
        return;

    lastDetFreq = freqHz;
    lastDetWidth = widthQ;
    lastDetSharp = sharpness01;
    lastMode = mode;

    const double maxNyq = sampleRate * 0.44;

    if (mode == params::kResonance)
    {
        // Distribute 16 dynamic resonance bands logarithmically across the focus region
        const double halfOct = std::clamp(1.15 / std::sqrt(std::max(0.4, widthQ)), 0.28, 1.45);
        const double detQ = 2.6 + 4.4 * sharpness01;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const double norm = -1.0 + 2.0 * (static_cast<double>(b) / static_cast<double>(kResonanceBands - 1));
            const double fb = std::clamp(freqHz * std::pow(2.0, halfOct * norm), 180.0, maxNyq);
            resFreqs[static_cast<size_t>(b)] = fb;
            resDetL[static_cast<size_t>(b)].setBandpass(sampleRate, fb, detQ);
            resDetR[static_cast<size_t>(b)].setBandpass(sampleRate, fb, detQ);
        }

        // Precompute 16x16 band overlap kernel for cascaded attenuation normalization
        const double notchQ = 2.4 + 6.6 * sharpness01;
        const double qSq = notchQ * notchQ;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const double fb = resFreqs[static_cast<size_t>(b)];
            for (int k = 0; k < kResonanceBands; ++k)
            {
                const double fk = resFreqs[static_cast<size_t>(k)];
                const double x = (fb / fk) - (fk / fb);
                resOverlap[static_cast<size_t>(b)][static_cast<size_t>(k)] = 1.0 / (1.0 + qSq * x * x);
            }
        }
    }
    else if (mode == params::kSplit)
    {
        detFilterL1.setHighpass(sampleRate, freqHz, 0.70710678);
        detFilterR1.setHighpass(sampleRate, freqHz, 0.70710678);
        detFilterL2.setHighpass(sampleRate, freqHz, 0.70710678);
        detFilterR2.setHighpass(sampleRate, freqHz, 0.70710678);
    }
    else if (mode == params::kMaster)
    {
        const double detQ = std::clamp(widthQ * 0.75, 0.45, 2.5);
        detFilterL1.setBandpass(sampleRate, freqHz, detQ);
        detFilterR1.setBandpass(sampleRate, freqHz, detQ);
        detFilterL2.setHighpass(sampleRate, std::max(800.0, freqHz * 0.45), 0.70710678);
        detFilterR2.setHighpass(sampleRate, std::max(800.0, freqHz * 0.45), 0.70710678);
    }
    else
    {
        // Vocal & Wideband: dual-stage focused bandpass detector
        const double detQ = std::clamp(widthQ * (0.85 + 0.45 * sharpness01), 0.45, 6.5);
        detFilterL1.setBandpass(sampleRate, freqHz, detQ);
        detFilterR1.setBandpass(sampleRate, freqHz, detQ);
        detFilterL2.setBandpass(sampleRate, freqHz, std::max(0.6, detQ * 0.75));
        detFilterR2.setBandpass(sampleRate, freqHz, std::max(0.6, detQ * 0.75));
    }

    if (std::abs(freqHz - lastSplitFreq) > 0.5)
    {
        lastSplitFreq = freqHz;
        splitLpL1.setLowpass(sampleRate, freqHz, 0.70710678);
        splitLpL2.setLowpass(sampleRate, freqHz, 0.70710678);
        splitHpL1.setHighpass(sampleRate, freqHz, 0.70710678);
        splitHpL2.setHighpass(sampleRate, freqHz, 0.70710678);

        splitLpR1.setLowpass(sampleRate, freqHz, 0.70710678);
        splitLpR2.setLowpass(sampleRate, freqHz, 0.70710678);
        splitHpR1.setHighpass(sampleRate, freqHz, 0.70710678);
        splitHpR2.setHighpass(sampleRate, freqHz, 0.70710678);
    }
}

void Processor::updateDynamicFilters(int mode, double freqHz, double widthQ, double sharpness01,
                                     double grL, double grR)
{
    if (mode == params::kVocal)
    {
        const double q = std::clamp(widthQ, 0.4, 6.0);
        dynFilterL.setPeak(sampleRate, freqHz, q, -grL);
        dynFilterR.setPeak(sampleRate, freqHz, q, -grR);
    }
    else if (mode == params::kMaster)
    {
        const double shelfQ = std::clamp(widthQ * 0.65, 0.4, 1.4);
        dynFilterL.setShelf(sampleRate, freqHz, shelfQ, -grL, true);
        dynFilterR.setShelf(sampleRate, freqHz, shelfQ, -grR, true);
    }
    else if (mode == params::kResonance)
    {
        const double notchQ = 2.4 + 6.6 * sharpness01;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            if (resEffGrDbL[bi] < 0.005)
                resNotchL[bi].setUnity();
            else
                resNotchL[bi].setPeak(sampleRate, resFreqs[bi], notchQ, -resEffGrDbL[bi]);

            if (resEffGrDbR[bi] < 0.005)
                resNotchR[bi].setUnity();
            else
                resNotchR[bi].setPeak(sampleRate, resFreqs[bi], notchQ, -resEffGrDbR[bi]);
        }
    }
}

void Processor::updateSpectrumOnUiThread(SpectrumSnapshot& dst) noexcept
{
    // 1. Lock-free read of most recent kFftSize samples from ring buffer
    const uint64_t w1 = analyzerWriteCount.load(std::memory_order_acquire);
    if (w1 >= static_cast<uint64_t>(kFftSize) && w1 != lastAnalyzerReadCount)
    {
        const uint64_t start = w1 - static_cast<uint64_t>(kFftSize);
        for (int i = 0; i < kFftSize; ++i)
        {
            const size_t idx = static_cast<size_t>((start + static_cast<uint64_t>(i)) & kAnalyzerRingMask);
            uiPreCopy[static_cast<size_t>(i)]  = preRing[idx];
            uiPostCopy[static_cast<size_t>(i)] = postRing[idx];
        }

        const uint64_t w2 = analyzerWriteCount.load(std::memory_order_acquire);
        if ((w2 - w1) < static_cast<uint64_t>(kAnalyzerRingSize - kFftSize))
        {
            lastAnalyzerReadCount = w1;

            CurveParamsSnapshot cpLocal;
            {
                const juce::SpinLock::ScopedLockType sl(curveLock);
                cpLocal = curveParams;
            }
            const double sr = std::max(8000.0, cpLocal.sampleRate);

            auto runFftInto = [this, sr](const std::array<float, kFftSize>& samples,
                                         std::array<float, kSpectrumBins>& smoothBins)
            {
                fftWork.fill(0.0f);
                for (int i = 0; i < kFftSize; ++i)
                    fftWork[static_cast<size_t>(i)] = samples[static_cast<size_t>(i)] * hannWindow[static_cast<size_t>(i)];

                fft.performFrequencyOnlyForwardTransform(fftWork.data());

                const double binHz = sr / static_cast<double>(kFftSize);
                const float normScale = 2.0f / static_cast<float>(kFftSize);

                for (int b = 0; b < kSpectrumBins; ++b)
                {
                    const float fLow  = (b == 0) ? 18.0f : 0.5f * (binIndexToFreq(b - 1) + binIndexToFreq(b));
                    const float fHigh = (b == kSpectrumBins - 1) ? 20500.0f : 0.5f * (binIndexToFreq(b) + binIndexToFreq(b + 1));

                    const int k0 = std::clamp(static_cast<int>(std::floor(fLow / binHz)), 1, kFftSize / 2 - 1);
                    const int k1 = std::clamp(static_cast<int>(std::ceil(fHigh / binHz)), k0, kFftSize / 2 - 1);

                    float peakMag = 0.0f;
                    for (int k = k0; k <= k1; ++k)
                        peakMag = std::max(peakMag, fftWork[static_cast<size_t>(k)] * normScale);

                    const float db = std::clamp(20.0f * std::log10(std::max(1.0e-5f, peakMag)) + 6.0f, -72.0f, 0.0f);
                    const float prev = smoothBins[static_cast<size_t>(b)];
                    const float coeff = (db > prev) ? 0.52f : 0.18f;
                    smoothBins[static_cast<size_t>(b)] = prev + coeff * (db - prev);
                }
            };

            runFftInto(uiPreCopy, smoothPreDb);
            runFftInto(uiPostCopy, smoothPostDb);
        }
    }

    // 2. Compute exact 128-bin dynamic attenuation curve OFF the audio thread
    CurveParamsSnapshot cp;
    {
        const juce::SpinLock::ScopedLockType sl(curveLock);
        cp = curveParams;
    }

    const double sr = std::max(8000.0, cp.sampleRate);
    nbundle::dsp::Biquad64 visSingle;
    std::array<nbundle::dsp::Biquad64, kResonanceBands> visRes;

    if (!cp.bypassed)
    {
        if (cp.mode == params::kVocal)
        {
            visSingle.setPeak(sr, cp.freqHz, std::clamp(cp.widthQ, 0.4, 6.0), -cp.singleGrDb);
        }
        else if (cp.mode == params::kMaster)
        {
            visSingle.setShelf(sr, cp.freqHz, std::clamp(cp.widthQ * 0.65, 0.4, 1.4), -cp.singleGrDb, true);
        }
        else if (cp.mode == params::kResonance)
        {
            const double notchQ = 2.4 + 6.6 * cp.sharpness01;
            for (int r = 0; r < kResonanceBands; ++r)
            {
                const auto ri = static_cast<size_t>(r);
                if (cp.resEffGrDb[ri] < 0.005)
                    visRes[ri].setUnity();
                else
                    visRes[ri].setPeak(sr, cp.resFreqs[ri], notchQ, -cp.resEffGrDb[ri]);
            }
        }
    }

    for (int b = 0; b < kSpectrumBins; ++b)
    {
        const double f = static_cast<double>(binIndexToFreq(b));
        double wetMag = 1.0;

        if (!cp.bypassed)
        {
            if (cp.mode == params::kVocal || cp.mode == params::kMaster)
            {
                wetMag = visSingle.magnitudeAt(f, sr);
            }
            else if (cp.mode == params::kResonance)
            {
                double m = 1.0;
                for (int r = 0; r < kResonanceBands; ++r)
                    m *= visRes[static_cast<size_t>(r)].magnitudeAt(f, sr);
                wetMag = m;
            }
            else if (cp.mode == params::kWideband)
            {
                wetMag = nbundle::dsp::dbToLin(-cp.singleGrDb);
            }
            else if (cp.mode == params::kSplit)
            {
                const double ratio = f / std::max(100.0, cp.freqHz);
                const double r4 = ratio * ratio * ratio * ratio;
                const double lpWeight = 1.0 / (1.0 + r4);
                const double hpWeight = r4 / (1.0 + r4);
                const double g = nbundle::dsp::dbToLin(-cp.singleGrDb);
                wetMag = lpWeight + g * hpWeight;
            }
            else if (cp.mode == params::kSpectral)
            {
                const double specBinHz = sr / static_cast<double>(kSpecFftSize);
                const float fLow  = (b == 0) ? 18.0f : 0.5f * (binIndexToFreq(b - 1) + binIndexToFreq(b));
                const float fHigh = (b == kSpectrumBins - 1) ? 20500.0f : 0.5f * (binIndexToFreq(b) + binIndexToFreq(b + 1));
                const int k0 = std::clamp(static_cast<int>(std::floor(fLow / specBinHz)), 0, kSpecBins - 1);
                const int k1 = std::clamp(static_cast<int>(std::ceil(fHigh / specBinHz)), k0, kSpecBins - 1);
                float maxGrDb = 0.0f;
                for (int k = k0; k <= k1; ++k)
                    maxGrDb = std::max(maxGrDb, cp.specGrDb[static_cast<size_t>(k)]);
                wetMag = nbundle::dsp::dbToLin(-static_cast<double>(maxGrDb));
            }
        }

        const double totalMag = (1.0 - cp.mix01) + cp.mix01 * wetMag;
        const float targetDb = static_cast<float>(std::clamp(nbundle::dsp::linToDb(totalMag), -24.0, 0.0));
        const float prev = smoothGrCurveDb[static_cast<size_t>(b)];
        smoothGrCurveDb[static_cast<size_t>(b)] = prev + 0.45f * (targetDb - prev);
    }

    dst.preDb = smoothPreDb;
    dst.postDb = smoothPostDb;
    dst.grCurveDb = smoothGrCurveDb;
    for (int b = 0; b < kResonanceBands; ++b)
    {
        const auto bi = static_cast<size_t>(b);
        dst.bandFreqsHz[bi] = static_cast<float>(cp.resFreqs[bi]);
        dst.bandGrDb[bi] = static_cast<float>(cp.resEffGrDb[bi]);
    }

    const juce::SpinLock::ScopedLockType sl(spectrumLock);
    spectrumSnap = dst;
}

void Processor::processSpectralFrame(int chMode, bool useExtSc, bool scListenOn,
                                     double freqHz, double widthQ, double threshDb,
                                     double maxRange, double sharp01, double kneeDb, double ratio,
                                     double hopAtt, double hopRel, bool relativeOn,
                                     double bbDbL, double bbDbR,
                                     double sensLowDb, double sensMidDb, double sensHighDb) noexcept
{
    // 1. Copy windowed audio frames from circular ring buffer into FFT buffers (zero allocation)
    specFftL.fill(0.0f);
    specFftR.fill(0.0f);
    for (int i = 0; i < kSpecFftSize; ++i)
    {
        const size_t idx = static_cast<size_t>((specPos + i) & kSpecFftMask);
        const float w = specHann[static_cast<size_t>(i)];
        specFftL[static_cast<size_t>(i)] = specInRing[0][idx] * w;
        specFftR[static_cast<size_t>(i)] = specInRing[1][idx] * w;
    }

    specFft.performRealOnlyForwardTransform(specFftL.data(), false);
    specFft.performRealOnlyForwardTransform(specFftR.data(), false);

    const float* detPtrL = specFftL.data();
    const float* detPtrR = specFftR.data();
    if (useExtSc)
    {
        specDetFftL.fill(0.0f);
        specDetFftR.fill(0.0f);
        for (int i = 0; i < kSpecFftSize; ++i)
        {
            const size_t idx = static_cast<size_t>((specPos + i) & kSpecFftMask);
            const float w = specHann[static_cast<size_t>(i)];
            specDetFftL[static_cast<size_t>(i)] = specDetRing[0][idx] * w;
            specDetFftR[static_cast<size_t>(i)] = specDetRing[1][idx] * w;
        }
        specFft.performRealOnlyForwardTransform(specDetFftL.data(), false);
        specFft.performRealOnlyForwardTransform(specDetFftR.data(), false);
        detPtrL = specDetFftL.data();
        detPtrR = specDetFftR.data();
    }

    const double binHz   = sampleRate / static_cast<double>(kSpecFftSize);
    const double normMag = 4.0 / static_cast<double>(kSpecFftSize);
    const double halfOct = std::clamp(1.15 / std::sqrt(std::max(0.4, widthQ)), 0.28, 1.55);
    const double invHalfOct = 1.0 / halfOct;
    const double promWeight = 0.25 + 0.75 * sharp01;
    const double sideW   = 0.24 * (1.0 - 0.78 * sharp01);
    const double centerW = 1.0 - 2.0 * sideW;

    double frameDetPeak = -72.0;

    auto computeChannelGains = [&](const float* dA, const float* dB, int detMode, double bbDb, int grCh)
    {
        // detMode: 0=StereoLinked, 1=Mid, 2=Side, 3=Single(dA)
        specPrefixDb[0] = 0.0;
        for (int k = 0; k < kSpecBins; ++k)
        {
            const size_t k2 = static_cast<size_t>(k * 2);
            double mag = 0.0;
            if (detMode == 0)
            {
                const double mL = std::hypot(static_cast<double>(dA[k2]), static_cast<double>(dA[k2 + 1]));
                const double mR = std::hypot(static_cast<double>(dB[k2]), static_cast<double>(dB[k2 + 1]));
                mag = std::max(mL, mR);
            }
            else if (detMode == 1)
            {
                const double re = 0.5 * (static_cast<double>(dA[k2])     + static_cast<double>(dB[k2]));
                const double im = 0.5 * (static_cast<double>(dA[k2 + 1]) + static_cast<double>(dB[k2 + 1]));
                mag = std::hypot(re, im);
            }
            else if (detMode == 2)
            {
                const double re = 0.5 * (static_cast<double>(dA[k2])     - static_cast<double>(dB[k2]));
                const double im = 0.5 * (static_cast<double>(dA[k2 + 1]) - static_cast<double>(dB[k2 + 1]));
                mag = std::hypot(re, im);
            }
            else
            {
                mag = std::hypot(static_cast<double>(dA[k2]), static_cast<double>(dA[k2 + 1]));
            }

            const double db = std::max(-84.0, nbundle::dsp::linToDb(mag * normMag));
            specBinDb[static_cast<size_t>(k)] = db;
            specPrefixDb[static_cast<size_t>(k + 1)] = specPrefixDb[static_cast<size_t>(k)] + db;
        }

        specTargetGr[0] = 0.0;
        specTargetGr[static_cast<size_t>(kSpecBins - 1)] = 0.0;

        for (int k = 1; k < kSpecBins - 1; ++k)
        {
            const size_t ku = static_cast<size_t>(k);
            const double fk = static_cast<double>(k) * binHz;
            if (specBinDb[ku] <= -72.0 || fk < 120.0)
            {
                specTargetGr[ku] = 0.0;
                continue;
            }

            // O(1) constant-Q local smoothed spectral envelope excluding Hann main lobe [k-2..k+2]
            const int halfWin = std::clamp(static_cast<int>(std::lround(static_cast<double>(k) * (0.24 - 0.10 * sharp01))), 4, 36);
            const int lo = std::max(1, k - halfWin);
            const int hi = std::min(kSpecBins - 2, k + halfWin);
            const int exLo = std::max(lo, k - 2);
            const int exHi = std::min(hi, k + 2);

            const double totalSum = (specPrefixDb[static_cast<size_t>(hi + 1)] - specPrefixDb[static_cast<size_t>(lo)])
                                  - (specPrefixDb[static_cast<size_t>(exHi + 1)] - specPrefixDb[static_cast<size_t>(exLo)]);
            const int totalCnt = (hi - lo + 1) - (exHi - exLo + 1);
            const double localEnvDb = (totalCnt > 0) ? (totalSum / static_cast<double>(totalCnt)) : specBinDb[ku];
            const double prominence = std::clamp(specBinDb[ku] - localEnvDb, 0.0, 20.0);

            // Smooth log-frequency focus weighting around freqHz
            const double octDist = std::log2(fk / std::max(100.0, freqHz)) * invHalfOct;
            double focusBiasDb = std::max(-36.0, -7.5 * octDist * octDist);
            if (fk < 220.0)
                focusBiasDb -= 12.0 * (1.0 - (fk - 120.0) / 100.0);

            // 3-node interactive sensitivity weighting (0.0 dB when all nodes are at default)
            const double sensBiasDb = evalSensitivityDb(fk, sensLowDb, sensMidDb, sensHighDb);

            const double baseLevel = relativeOn ? (specBinDb[ku] - bbDb - 4.0) : specBinDb[ku];
            const double effDb = baseLevel + promWeight * (prominence - 6.0) + focusBiasDb + sensBiasDb;
            frameDetPeak = std::max(frameDetPeak, effDb);

            specTargetGr[ku] = computeSoftKneeGr(effDb - threshDb, kneeDb, ratio, maxRange);
        }

        // Frequency-axis gain smoothing (controlled by Sharpness)
        specSmoothGr[0] = 0.0;
        specSmoothGr[static_cast<size_t>(kSpecBins - 1)] = 0.0;
        for (int k = 1; k < kSpecBins - 1; ++k)
        {
            const size_t ku = static_cast<size_t>(k);
            specSmoothGr[ku] = sideW * specTargetGr[ku - 1]
                             + centerW * specTargetGr[ku]
                             + sideW * specTargetGr[ku + 1];
        }

        // Per-bin Attack / Release temporal ballistics
        auto& grArr = specGrDb[static_cast<size_t>(grCh)];
        for (int k = 0; k < kSpecBins; ++k)
        {
            const size_t ku = static_cast<size_t>(k);
            const double t = specSmoothGr[ku];
            const double c = (t > grArr[ku]) ? hopAtt : hopRel;
            grArr[ku] += c * (t - grArr[ku]);
        }
    };

    if (chMode == params::kChStereo)
    {
        computeChannelGains(detPtrL, detPtrR, 0, bbDbL, 0);
        specGrDb[1] = specGrDb[0];
    }
    else if (chMode == params::kChMid)
    {
        computeChannelGains(detPtrL, detPtrR, 1, bbDbL, 0);
        for (int k = 0; k < kSpecBins; ++k)
            specGrDb[1][static_cast<size_t>(k)] *= 0.85;
    }
    else if (chMode == params::kChSide)
    {
        computeChannelGains(detPtrL, detPtrR, 2, bbDbR, 1);
        for (int k = 0; k < kSpecBins; ++k)
            specGrDb[0][static_cast<size_t>(k)] *= 0.85;
    }
    else // kChDualMono
    {
        computeChannelGains(detPtrL, detPtrL, 3, bbDbL, 0);
        computeChannelGains(detPtrR, detPtrR, 3, bbDbR, 1);
    }

    // Impulse-response windowing of bin gain masks prevents circular time-aliasing / pre-echo ringing
    if (!scListenOn)
    {
        if (chMode == params::kChStereo)
        {
            windowSpectralGainMask(specGrDb[0], specGainLin[0]);
            specGainLin[1] = specGainLin[0];
        }
        else if (chMode == params::kChMid)
        {
            windowSpectralGainMask(specGrDb[0], specGainLin[0]);
        }
        else if (chMode == params::kChSide)
        {
            windowSpectralGainMask(specGrDb[1], specGainLin[1]);
        }
        else
        {
            windowSpectralGainMask(specGrDb[0], specGainLin[0]);
            windowSpectralGainMask(specGrDb[1], specGainLin[1]);
        }
    }

    // Apply per-bin impulse-windowed real (linear-phase) attenuation gains or SC Listen focus mask
    double frameMaxGr = 0.0;
    for (int k = 0; k < kSpecBins; ++k)
    {
        const size_t ku = static_cast<size_t>(k);
        const size_t k2 = static_cast<size_t>(k * 2);

        const float grVis = static_cast<float>((chMode == params::kChMid) ? specGrDb[0][ku]
                                             : (chMode == params::kChSide) ? specGrDb[1][ku]
                                             : std::max(specGrDb[0][ku], specGrDb[1][ku]));
        specVisGrDb[ku] = grVis;
        frameMaxGr = std::max(frameMaxGr, static_cast<double>(grVis));

        if (scListenOn)
        {
            const double fk = static_cast<double>(k) * binHz;
            double w = 0.0;
            if (fk >= 120.0)
            {
                const double octDist = std::log2(fk / std::max(100.0, freqHz)) * invHalfOct;
                const double focusBiasDb = std::max(-36.0, -7.5 * octDist * octDist);
                const double sensBiasDb  = evalSensitivityDb(fk, sensLowDb, sensMidDb, sensHighDb);
                w = std::min(2.0, nbundle::dsp::dbToLin(focusBiasDb + 0.5 * sensBiasDb));
            }
            const float wf = static_cast<float>(w);
            if (chMode == params::kChMid)
            {
                const float mRe = 0.5f * (detPtrL[k2]     + detPtrR[k2])     * wf;
                const float mIm = 0.5f * (detPtrL[k2 + 1] + detPtrR[k2 + 1]) * wf;
                specFftL[k2] = mRe; specFftL[k2 + 1] = mIm;
                specFftR[k2] = mRe; specFftR[k2 + 1] = mIm;
            }
            else if (chMode == params::kChSide)
            {
                const float sRe = 0.5f * (detPtrL[k2]     - detPtrR[k2])     * wf;
                const float sIm = 0.5f * (detPtrL[k2 + 1] - detPtrR[k2 + 1]) * wf;
                specFftL[k2] =  sRe; specFftL[k2 + 1] =  sIm;
                specFftR[k2] = -sRe; specFftR[k2 + 1] = -sIm;
            }
            else
            {
                specFftL[k2] = detPtrL[k2] * wf; specFftL[k2 + 1] = detPtrL[k2 + 1] * wf;
                specFftR[k2] = detPtrR[k2] * wf; specFftR[k2 + 1] = detPtrR[k2 + 1] * wf;
            }
        }
        else if (chMode == params::kChMid)
        {
            const float gM = specGainLin[0][ku];
            const float mRe = 0.5f * (specFftL[k2]     + specFftR[k2]);
            const float mIm = 0.5f * (specFftL[k2 + 1] + specFftR[k2 + 1]);
            const float sRe = 0.5f * (specFftL[k2]     - specFftR[k2]);
            const float sIm = 0.5f * (specFftL[k2 + 1] - specFftR[k2 + 1]);
            specFftL[k2] = gM * mRe + sRe; specFftL[k2 + 1] = gM * mIm + sIm;
            specFftR[k2] = gM * mRe - sRe; specFftR[k2 + 1] = gM * mIm - sIm;
        }
        else if (chMode == params::kChSide)
        {
            const float gS = specGainLin[1][ku];
            const float mRe = 0.5f * (specFftL[k2]     + specFftR[k2]);
            const float mIm = 0.5f * (specFftL[k2 + 1] + specFftR[k2 + 1]);
            const float sRe = 0.5f * (specFftL[k2]     - specFftR[k2]);
            const float sIm = 0.5f * (specFftL[k2 + 1] - specFftR[k2 + 1]);
            specFftL[k2] = mRe + gS * sRe; specFftL[k2 + 1] = mIm + gS * sIm;
            specFftR[k2] = mRe - gS * sRe; specFftR[k2 + 1] = mIm - gS * sIm;
        }
        else
        {
            const float gL = specGainLin[0][ku];
            const float gR = specGainLin[1][ku];
            specFftL[k2] *= gL; specFftL[k2 + 1] *= gL;
            specFftR[k2] *= gR; specFftR[k2 + 1] *= gR;
        }
    }

    // Ensure exact conjugate symmetry for all JUCE FFT backends (Accelerate / FFTW / Fallback)
    specFftL[1] = 0.0f;
    specFftR[1] = 0.0f;
    specFftL[static_cast<size_t>(kSpecFftSize + 1)] = 0.0f;
    specFftR[static_cast<size_t>(kSpecFftSize + 1)] = 0.0f;
    for (int k = 1; k < kSpecFftSize / 2; ++k)
    {
        const size_t pos = static_cast<size_t>(k * 2);
        const size_t neg = static_cast<size_t>((kSpecFftSize - k) * 2);
        specFftL[neg]     =  specFftL[pos];
        specFftL[neg + 1] = -specFftL[pos + 1];
        specFftR[neg]     =  specFftR[pos];
        specFftR[neg + 1] = -specFftR[pos + 1];
    }

    specFft.performRealOnlyInverseTransform(specFftL.data());
    specFft.performRealOnlyInverseTransform(specFftR.data());

    // Synthesis Hann window + exact 75% OLA normalization (2/3)
    constexpr float kOlaScale = 2.0f / 3.0f;
    for (int i = 0; i < kSpecFftSize; ++i)
    {
        const size_t idx = static_cast<size_t>((specPos + i) & kSpecFftMask);
        const float w = specHann[static_cast<size_t>(i)] * kOlaScale;
        specOutRing[0][idx] += specFftL[static_cast<size_t>(i)] * w;
        specOutRing[1][idx] += specFftR[static_cast<size_t>(i)] * w;
    }

    specLastMaxGrDb = frameMaxGr;
    specLastDetDb   = frameDetPeak;
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        const juce::AudioBuffer<float>* externalSidechain)
{
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    const bool bypassed    = cachedParams.bypass.loadBool();
    const int  mode        = std::clamp(cachedParams.mode.loadInt(), 0, params::kModeCount - 1);
    const int  chModeParam = std::clamp(cachedParams.channelMode.loadInt(), 0, params::kChCount - 1);
    const int  chMode      = (numCh > 1) ? chModeParam : params::kChStereo;
    const double freqHz    = static_cast<double>(cachedParams.freq.load());
    const double widthQ    = static_cast<double>(cachedParams.width.load());
    const double threshDb  = static_cast<double>(cachedParams.threshold.load());
    const double maxRange  = static_cast<double>(cachedParams.range.load());
    const double sharp01   = static_cast<double>(cachedParams.sharpness.load()) * 0.01;
    const double attackMs  = static_cast<double>(cachedParams.attack.load());
    const double releaseMs = static_cast<double>(cachedParams.release.load());
    const double lookMs    = static_cast<double>(cachedParams.lookahead.load());
    const bool relativeOn  = cachedParams.relative.loadBool();
    const bool deltaOn     = cachedParams.delta.loadBool();
    const bool scListenOn  = cachedParams.scListen.loadBool();
    const bool extScOn     = cachedParams.extSc.loadBool();
    const double mixTarget = static_cast<double>(cachedParams.mix.load()) * 0.01;
    const double outTarget = nbundle::dsp::dbToLin(static_cast<double>(cachedParams.output.load()));
    const double sensLowDb  = static_cast<double>(cachedParams.sensLow.load());
    const double sensMidDb  = static_cast<double>(cachedParams.sensMid.load());
    const double sensHighDb = static_cast<double>(cachedParams.sensHigh.load());

    // Clear stale SPECTRAL ring buffers on mode switch + arm smooth 15 ms crossfade
    const bool isSpectral = (mode == params::kSpectral);
    if (isSpectral && !wasSpectralMode)
    {
        clearSpectralState();
        specModeFade = 0.0;
    }
    wasSpectralMode = isSpectral;

    // Keep latency CONSTANT on bypass to eliminate PDC jumps and clicks.
    // SPECTRAL mode reports fixed 1024-sample STFT OLA latency; all other modes report lookahead latency.
    const int targetLookSamples = std::clamp(static_cast<int>(std::lround(lookMs * 0.001 * sampleRate)), 0, delayBufSize - 4);
    currentLatencySamples.store(mode == params::kSpectral ? kSpecFftSize : targetLookSamples,
                                std::memory_order_relaxed);

    if (!delayInitialized)
    {
        delayInitialized = true;
        smoothLookSamples = static_cast<double>(targetLookSamples);
        activeFade = bypassed ? 0.0 : 1.0;
        smoothOutGain = outTarget;
        smoothMix = mixTarget;
    }

    updateDetectorFilters(freqHz, widthQ, sharp01, mode);

    // Ballistics & smoothing coefficients
    const double envAtt = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(0.15, attackMs * 0.5) * sampleRate));
    const double envRel = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(8.0, releaseMs * 0.6) * sampleRate));
    const double grAtt  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(0.1, attackMs) * sampleRate));
    const double grRel  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(10.0, releaseMs) * sampleRate));
    const double hopAtt = 1.0 - std::exp(-static_cast<double>(kSpecHopSize) / std::max(1.0, 0.001 * std::max(0.5, attackMs) * sampleRate));
    const double hopRel = 1.0 - std::exp(-static_cast<double>(kSpecHopSize) / std::max(1.0, 0.001 * std::max(10.0, releaseMs) * sampleRate));
    const double bbAtt  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.008 * sampleRate));
    const double bbRel  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.065 * sampleRate));
    const double paramSmooth = 1.0 - std::exp(-1.0 / std::max(1.0, 0.005 * sampleRate));
    const double lookSmooth  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.015 * sampleRate));
    const double bypassStep  = 1.0 / std::max(1.0, 0.010 * sampleRate); // ~10 ms click-free crossfade

    const double kneeDb = (mode == params::kMaster) ? 8.0 : (6.5 - 4.0 * sharp01);
    const double ratio  = (mode == params::kMaster) ? 2.6 : (3.6 + 4.4 * sharp01);

    float* chL = buffer.getWritePointer(0);
    float* chR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    const bool hasExtSc = (externalSidechain != nullptr
                        && externalSidechain->getNumChannels() > 0
                        && externalSidechain->getNumSamples() >= numSamples);
    const bool useExtSc = extScOn && hasExtSc;
    const float* scChL = useExtSc ? externalSidechain->getReadPointer(0) : nullptr;
    const float* scChR = (useExtSc && externalSidechain->getNumChannels() > 1) ? externalSidechain->getReadPointer(1) : scChL;

    double blockInPeakL = 0.0, blockInPeakR = 0.0;
    double blockOutPeakL = 0.0, blockOutPeakR = 0.0;
    double blockMaxGr = 0.0;
    double blockDetDb = -72.0;
    double blockVoiced01 = 0.0;

    uint64_t ringW = analyzerWriteCount.load(std::memory_order_relaxed);
    const double targetActive = bypassed ? 0.0 : 1.0;

    // Helper for computing VOCAL Voiced / Sibilance Discriminator effDb
    auto computeSingleEffDb = [&](double bandDb, double bbDb, double formDb, double& voicedOut) -> double
    {
        voicedOut = 0.0;
        if (!relativeOn)
            return bandDb;

        double eff = bandDb - bbDb - 12.0;
        if (mode == params::kVocal)
        {
            // Compare 200-1200 Hz vocal formant energy against broadband energy.
            // Unvoiced sibilants ("s", "sh", "t") have very low formant energy (formantRatioDb < -14 dB -> voiced = 0),
            // whereas bright sung vowels have strong 200-1200 Hz formant energy (formantRatioDb near 0 dB -> voiced -> 1).
            const double formantRatioDb = formDb - bbDb;
            const double v01 = std::clamp((formantRatioDb + 14.0) / 11.0, 0.0, 1.0);
            voicedOut = v01;
            eff -= 10.0 * v01;
        }
        eff += evalSensitivityDb(freqHz, sensLowDb, sensMidDb, sensHighDb);
        return eff;
    };

    // Helper for running 16-band resonance detection on one channel's arrays
    auto processResonanceDetector = [&](double detIn,
                                        std::array<nbundle::dsp::Biquad64, kResonanceBands>& detFilters,
                                        std::array<double, kResonanceBands>& envArr,
                                        std::array<double, kResonanceBands>& grArr,
                                        double bbDb,
                                        double& scSumOut,
                                        double& detPeakDbOut)
    {
        std::array<double, kResonanceBands> bandDb {};
        double avgBandDb = 0.0;
        double scSum = 0.0;

        for (int b = 0; b < kResonanceBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            const double d = detFilters[bi].process(detIn);
            scSum += d;
            const double detMag = std::abs(d);
            const double c = (detMag > envArr[bi]) ? envAtt : envRel;
            envArr[bi] += c * (detMag - envArr[bi]);
            bandDb[bi] = nbundle::dsp::linToDb(envArr[bi]);
            avgBandDb += bandDb[bi];
        }
        avgBandDb /= static_cast<double>(kResonanceBands);
        scSumOut = scSum * 0.25; // normalized focus-region audition

        for (int b = 0; b < kResonanceBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            double targetGr = 0.0;

            if (bandDb[bi] > -72.0)
            {
                double neighSum = 0.0;
                int neighCount = 0;
                for (int nb = std::max(0, b - 2); nb <= std::min(kResonanceBands - 1, b + 2); ++nb)
                {
                    if (nb == b)
                        continue;
                    neighSum += bandDb[static_cast<size_t>(nb)];
                    ++neighCount;
                }
                const double localAvgDb = (neighCount > 0) ? (neighSum / static_cast<double>(neighCount)) : avgBandDb;
                const double localContrast  = std::max(0.0, bandDb[bi] - localAvgDb);
                const double globalContrast = std::max(0.0, bandDb[bi] - avgBandDb);
                const double contrast = 0.65 * localContrast + 0.35 * globalContrast;
                const double sharpBoost = (0.12 + 0.68 * sharp01) * contrast;

                double effDb = bandDb[bi] + sharpBoost;
                if (relativeOn)
                    effDb = (bandDb[bi] + sharpBoost) - bbDb - 8.0;
                effDb += evalSensitivityDb(resFreqs[bi], sensLowDb, sensMidDb, sensHighDb);

                detPeakDbOut = std::max(detPeakDbOut, effDb);
                const double overDb = effDb - threshDb;
                targetGr = computeSoftKneeGr(overDb, kneeDb, ratio, maxRange);
            }

            const double gc = (targetGr > grArr[bi]) ? grAtt : grRel;
            grArr[bi] += gc * (targetGr - grArr[bi]);
        }
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const double inL = static_cast<double>(chL[i]);
        const double inR = chR ? static_cast<double>(chR[i]) : inL;

        blockInPeakL = std::max(blockInPeakL, std::abs(inL));
        blockInPeakR = std::max(blockInPeakR, std::abs(inR));

        // Smooth lookahead delay time to prevent clicks when adjusting Lookahead
        const double lookDiff = static_cast<double>(targetLookSamples) - smoothLookSamples;
        if (std::abs(lookDiff) < 0.01)
            smoothLookSamples = static_cast<double>(targetLookSamples);
        else
            smoothLookSamples += lookSmooth * lookDiff;

        // Write lookahead delay line & read linearly interpolated dry signal
        delayBufL[static_cast<size_t>(delayWritePos)] = inL;
        delayBufR[static_cast<size_t>(delayWritePos)] = inR;

        const double clampedLook = std::clamp(smoothLookSamples, 0.0, static_cast<double>(delayBufSize - 2));
        const int d0 = static_cast<int>(std::floor(clampedLook));
        const double frac = clampedLook - static_cast<double>(d0);
        int r0 = delayWritePos - d0;
        if (r0 < 0) r0 += delayBufSize;
        int r1 = r0 - 1;
        if (r1 < 0) r1 += delayBufSize;

        const double dryL = delayBufL[static_cast<size_t>(r0)] * (1.0 - frac) + delayBufL[static_cast<size_t>(r1)] * frac;
        const double dryR = delayBufR[static_cast<size_t>(r0)] * (1.0 - frac) + delayBufR[static_cast<size_t>(r1)] * frac;
        if (++delayWritePos >= delayBufSize) delayWritePos = 0;

        // Click-free ~10 ms bypass crossfade ramp
        if (activeFade < targetActive)
            activeFade = std::min(targetActive, activeFade + bypassStep);
        else if (activeFade > targetActive)
            activeFade = std::max(targetActive, activeFade - bypassStep);

        // Smooth mix & output gain
        smoothOutGain += paramSmooth * (outTarget - smoothOutGain);
        smoothMix     += paramSmooth * (mixTarget - smoothMix);

        // Detector input (internal or external sidechain)
        const double rawDetL = useExtSc ? static_cast<double>(scChL[i]) : inL;
        const double rawDetR = useExtSc ? static_cast<double>(scChR[i]) : inR;

        // Channel-mode encoding for detector & audio paths
        double detInL = rawDetL;
        double detInR = rawDetR;
        double sigM = 0.0, sigS = 0.0;
        if (chMode == params::kChMid)
        {
            sigM = 0.5 * (dryL + dryR);
            sigS = 0.5 * (dryL - dryR);
            detInL = 0.5 * (rawDetL + rawDetR);
            detInR = detInL;
        }
        else if (chMode == params::kChSide)
        {
            sigM = 0.5 * (dryL + dryR);
            sigS = 0.5 * (dryL - dryR);
            detInR = 0.5 * (rawDetL - rawDetR);
            detInL = detInR;
        }

        // Broadband & 200-1200 Hz Vocal Formant RMS references
        double bbDbL = -60.0, bbDbR = -60.0;
        double formDbL = -60.0, formDbR = -60.0;
        {
            const double fL = formantLpL.process(formantHpL.process(detInL));
            const double fR = formantLpR.process(formantHpR.process(detInR));

            if (chMode == params::kChDualMono)
            {
                const double bbSqL = detInL * detInL;
                const double bbSqR = detInR * detInR;
                broadbandRmsSqL += ((bbSqL > broadbandRmsSqL) ? bbAtt : bbRel) * (bbSqL - broadbandRmsSqL);
                broadbandRmsSqR += ((bbSqR > broadbandRmsSqR) ? bbAtt : bbRel) * (bbSqR - broadbandRmsSqR);

                const double fmSqL = fL * fL;
                const double fmSqR = fR * fR;
                formantRmsSqL += ((fmSqL > formantRmsSqL) ? bbAtt : bbRel) * (fmSqL - formantRmsSqL);
                formantRmsSqR += ((fmSqR > formantRmsSqR) ? bbAtt : bbRel) * (fmSqR - formantRmsSqR);

                bbDbL   = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, broadbandRmsSqL)));
                bbDbR   = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, broadbandRmsSqR)));
                formDbL = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, formantRmsSqL)));
                formDbR = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, formantRmsSqR)));
            }
            else
            {
                const double bbSq = (chMode == params::kChStereo)
                    ? (0.5 * (detInL * detInL + detInR * detInR))
                    : (detInL * detInL);
                broadbandRmsSqL += ((bbSq > broadbandRmsSqL) ? bbAtt : bbRel) * (bbSq - broadbandRmsSqL);
                broadbandRmsSqR = broadbandRmsSqL;

                const double fmSq = (chMode == params::kChStereo)
                    ? (0.5 * (fL * fL + fR * fR))
                    : (fL * fL);
                formantRmsSqL += ((fmSq > formantRmsSqL) ? bbAtt : bbRel) * (fmSq - formantRmsSqL);
                formantRmsSqR = formantRmsSqL;

                bbDbL = bbDbR = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, broadbandRmsSqL)));
                formDbL = formDbR = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, formantRmsSqL)));
            }
        }

        double outL = dryL;
        double outR = dryR;
        double instGrDb = 0.0;

        if (mode == params::kSpectral)
        {
            // STFT 1024-pt 75% Overlap-Add path:
            // specInRing[ch][specPos] before overwrite holds exact 1024-sample latency-aligned dry signal!
            const double specDryL = static_cast<double>(specInRing[0][static_cast<size_t>(specPos)]);
            const double specDryR = static_cast<double>(specInRing[1][static_cast<size_t>(specPos)]);
            const double specWetL = static_cast<double>(specOutRing[0][static_cast<size_t>(specPos)]);
            const double specWetR = static_cast<double>(specOutRing[1][static_cast<size_t>(specPos)]);
            specOutRing[0][static_cast<size_t>(specPos)] = 0.0f;
            specOutRing[1][static_cast<size_t>(specPos)] = 0.0f;

            specInRing[0][static_cast<size_t>(specPos)]  = static_cast<float>(inL);
            specInRing[1][static_cast<size_t>(specPos)]  = static_cast<float>(inR);
            specDetRing[0][static_cast<size_t>(specPos)] = static_cast<float>(rawDetL);
            specDetRing[1][static_cast<size_t>(specPos)] = static_cast<float>(rawDetR);

            specPos = (specPos + 1) & kSpecFftMask;
            if (++specHopCounter >= kSpecHopSize)
            {
                specHopCounter = 0;
                if (activeFade > 1.0e-5)
                {
                    processSpectralFrame(chMode, useExtSc, scListenOn,
                                         freqHz, widthQ, threshDb, maxRange, sharp01, kneeDb, ratio,
                                         hopAtt, hopRel, relativeOn, bbDbL, bbDbR,
                                         sensLowDb, sensMidDb, sensHighDb);
                }
                else
                {
                    // Bypassed: keep OLA ring warm with unity Hann^2*(2/3) so un-bypassing is 100% click/dip-free
                    constexpr float kOlaScale = 2.0f / 3.0f;
                    for (int k = 0; k < kSpecFftSize; ++k)
                    {
                        const size_t idx = static_cast<size_t>((specPos + k) & kSpecFftMask);
                        const float w2 = specHann[static_cast<size_t>(k)] * specHann[static_cast<size_t>(k)] * kOlaScale;
                        specOutRing[0][idx] += specInRing[0][idx] * w2;
                        specOutRing[1][idx] += specInRing[1][idx] * w2;
                    }
                    for (int k = 0; k < kSpecBins; ++k)
                    {
                        const size_t ku = static_cast<size_t>(k);
                        specGrDb[0][ku] *= 0.85;
                        specGrDb[1][ku] *= 0.85;
                        specVisGrDb[ku] *= 0.85f;
                    }
                    specLastMaxGrDb *= 0.85;
                }
            }

            outL = specDryL;
            outR = specDryR;
            if (specModeFade < 1.0)
                specModeFade = std::min(1.0, specModeFade + bypassStep);
            const double effSpecFade = activeFade * specModeFade;
            if (effSpecFade > 1.0e-5)
            {
                double procL = specDryL;
                double procR = specDryR;
                if (scListenOn)
                {
                    procL = specWetL * smoothOutGain;
                    procR = specWetR * smoothOutGain;
                }
                else if (deltaOn)
                {
                    procL = (specDryL - specWetL) * smoothOutGain;
                    procR = (specDryR - specWetR) * smoothOutGain;
                }
                else
                {
                    procL = (specDryL * (1.0 - smoothMix) + specWetL * smoothMix) * smoothOutGain;
                    procR = (specDryR * (1.0 - smoothMix) + specWetR * smoothMix) * smoothOutGain;
                }

                procL = dcL.process(procL);
                procR = dcR.process(procR);
                outL = specDryL + effSpecFade * (procL - specDryL);
                outR = specDryR + effSpecFade * (procR - specDryR);
                instGrDb = specLastMaxGrDb;
                blockDetDb = std::max(blockDetDb, specLastDetDb);
            }

            blockMaxGr = std::max(blockMaxGr, instGrDb * activeFade);
            blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
            blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));

            chL[i] = static_cast<float>(outL);
            if (chR)
                chR[i] = static_cast<float>(outR);

            const size_t rIdx = static_cast<size_t>(ringW & kAnalyzerRingMask);
            preRing[rIdx]  = static_cast<float>(0.5 * (specDryL + specDryR));
            postRing[rIdx] = static_cast<float>(0.5 * (outL + outR));
            ++ringW;
            continue;
        }

        if (activeFade > 1.0e-5)
        {
            double wetL = dryL;
            double wetR = dryR;
            double refDryL = dryL;
            double refDryR = dryR;
            double scOutL = 0.0;
            double scOutR = 0.0;

            if (mode == params::kResonance)
            {
                double maxBandDet = -72.0;

                if (chMode == params::kChStereo)
                {
                    std::array<double, kResonanceBands> bandDb {};
                    double avgBandDb = 0.0;
                    double scL = 0.0, scR = 0.0;

                    for (int b = 0; b < kResonanceBands; ++b)
                    {
                        const auto bi = static_cast<size_t>(b);
                        const double dL = resDetL[bi].process(detInL);
                        const double dR = resDetR[bi].process(detInR);
                        scL += dL;
                        scR += dR;
                        const double detMag = std::max(std::abs(dL), std::abs(dR));
                        const double c = (detMag > resEnvL[bi]) ? envAtt : envRel;
                        resEnvL[bi] += c * (detMag - resEnvL[bi]);
                        resEnvR[bi] = resEnvL[bi];
                        bandDb[bi] = nbundle::dsp::linToDb(resEnvL[bi]);
                        avgBandDb += bandDb[bi];
                    }
                    avgBandDb /= static_cast<double>(kResonanceBands);
                    scOutL = scL * 0.25;
                    scOutR = scR * 0.25;

                    for (int b = 0; b < kResonanceBands; ++b)
                    {
                        const auto bi = static_cast<size_t>(b);
                        double targetGr = 0.0;
                        if (bandDb[bi] > -72.0)
                        {
                            double neighSum = 0.0;
                            int neighCount = 0;
                            for (int nb = std::max(0, b - 2); nb <= std::min(kResonanceBands - 1, b + 2); ++nb)
                            {
                                if (nb == b) continue;
                                neighSum += bandDb[static_cast<size_t>(nb)];
                                ++neighCount;
                            }
                            const double localAvgDb = (neighCount > 0) ? (neighSum / static_cast<double>(neighCount)) : avgBandDb;
                            const double localContrast  = std::max(0.0, bandDb[bi] - localAvgDb);
                            const double globalContrast = std::max(0.0, bandDb[bi] - avgBandDb);
                            const double contrast = 0.65 * localContrast + 0.35 * globalContrast;
                            const double sharpBoost = (0.12 + 0.68 * sharp01) * contrast;

                            double effDb = bandDb[bi] + sharpBoost;
                            if (relativeOn)
                                effDb = (bandDb[bi] + sharpBoost) - bbDbL - 8.0;
                            effDb += evalSensitivityDb(resFreqs[bi], sensLowDb, sensMidDb, sensHighDb);

                            maxBandDet = std::max(maxBandDet, effDb);
                            targetGr = computeSoftKneeGr(effDb - threshDb, kneeDb, ratio, maxRange);
                        }
                        const double gc = (targetGr > resGrDbL[bi]) ? grAtt : grRel;
                        resGrDbL[bi] += gc * (targetGr - resGrDbL[bi]);
                        resGrDbR[bi] = resGrDbL[bi];
                    }
                }
                else if (chMode == params::kChMid)
                {
                    double scM = 0.0;
                    processResonanceDetector(detInL, resDetL, resEnvL, resGrDbL, bbDbL, scM, maxBandDet);
                    resGrDbR.fill(0.0);
                    scOutL = scM;
                    scOutR = scM;
                }
                else if (chMode == params::kChSide)
                {
                    double scS = 0.0;
                    processResonanceDetector(detInR, resDetR, resEnvR, resGrDbR, bbDbR, scS, maxBandDet);
                    resGrDbL.fill(0.0);
                    scOutL = scS;
                    scOutR = -scS;
                }
                else // kChDualMono
                {
                    processResonanceDetector(detInL, resDetL, resEnvL, resGrDbL, bbDbL, scOutL, maxBandDet);
                    processResonanceDetector(detInR, resDetR, resEnvR, resGrDbR, bbDbR, scOutR, maxBandDet);
                }

                if (++coeffUpdateCounter >= 8)
                {
                    coeffUpdateCounter = 0;
                    const double peakL = normalizeResonanceGr(resGrDbL, resEffGrDbL, maxRange);
                    const double peakR = (chMode == params::kChStereo)
                        ? (resEffGrDbR = resEffGrDbL, peakL)
                        : normalizeResonanceGr(resGrDbR, resEffGrDbR, maxRange);
                    singleGrDbL = peakL;
                    singleGrDbR = peakR;
                    updateDynamicFilters(mode, freqHz, widthQ, sharp01, singleGrDbL, singleGrDbR);
                }

                instGrDb = std::max(singleGrDbL, singleGrDbR);
                blockDetDb = std::max(blockDetDb, maxBandDet);

                if (chMode == params::kChMid)
                {
                    double wetM = sigM;
                    for (int b = 0; b < kResonanceBands; ++b)
                        wetM = resNotchL[static_cast<size_t>(b)].process(wetM);
                    wetL = wetM + sigS;
                    wetR = wetM - sigS;
                }
                else if (chMode == params::kChSide)
                {
                    double wetS = sigS;
                    for (int b = 0; b < kResonanceBands; ++b)
                        wetS = resNotchR[static_cast<size_t>(b)].process(wetS);
                    wetL = sigM + wetS;
                    wetR = sigM - wetS;
                }
                else
                {
                    wetL = dryL;
                    wetR = dryR;
                    for (int b = 0; b < kResonanceBands; ++b)
                    {
                        const auto bi = static_cast<size_t>(b);
                        wetL = resNotchL[bi].process(wetL);
                        wetR = resNotchR[bi].process(wetR);
                    }
                }
            }
            else
            {
                // Single-band detector path (Vocal / Wideband / Split / Master)
                double v01L = 0.0, v01R = 0.0;

                if (chMode == params::kChStereo)
                {
                    const double dL = detFilterL2.process(detFilterL1.process(detInL));
                    const double dR = detFilterR2.process(detFilterR1.process(detInR));
                    scOutL = dL;
                    scOutR = dR;

                    const double detMag = std::max(std::abs(dL), std::abs(dR));
                    const double c = (detMag > singleEnvL) ? envAtt : envRel;
                    singleEnvL += c * (detMag - singleEnvL);
                    singleEnvR = singleEnvL;

                    const double bandDb = nbundle::dsp::linToDb(singleEnvL);
                    double targetGr = 0.0;
                    if (bandDb > -72.0)
                    {
                        const double effDb = computeSingleEffDb(bandDb, bbDbL, formDbL, v01L);
                        blockDetDb = std::max(blockDetDb, effDb);
                        targetGr = computeSoftKneeGr(effDb - threshDb, kneeDb, ratio, maxRange);
                    }
                    const double gc = (targetGr > singleGrDbL) ? grAtt : grRel;
                    singleGrDbL += gc * (targetGr - singleGrDbL);
                    singleGrDbR = singleGrDbL;
                }
                else if (chMode == params::kChMid)
                {
                    const double dM = detFilterL2.process(detFilterL1.process(detInL));
                    scOutL = dM;
                    scOutR = dM;

                    const double detMag = std::abs(dM);
                    const double c = (detMag > singleEnvL) ? envAtt : envRel;
                    singleEnvL += c * (detMag - singleEnvL);

                    const double bandDb = nbundle::dsp::linToDb(singleEnvL);
                    double targetGr = 0.0;
                    if (bandDb > -72.0)
                    {
                        const double effDb = computeSingleEffDb(bandDb, bbDbL, formDbL, v01L);
                        blockDetDb = std::max(blockDetDb, effDb);
                        targetGr = computeSoftKneeGr(effDb - threshDb, kneeDb, ratio, maxRange);
                    }
                    const double gc = (targetGr > singleGrDbL) ? grAtt : grRel;
                    singleGrDbL += gc * (targetGr - singleGrDbL);
                    singleGrDbR *= 0.995;
                }
                else if (chMode == params::kChSide)
                {
                    const double dS = detFilterR2.process(detFilterR1.process(detInR));
                    scOutL = dS;
                    scOutR = -dS;

                    const double detMag = std::abs(dS);
                    const double c = (detMag > singleEnvR) ? envAtt : envRel;
                    singleEnvR += c * (detMag - singleEnvR);

                    const double bandDb = nbundle::dsp::linToDb(singleEnvR);
                    double targetGr = 0.0;
                    if (bandDb > -72.0)
                    {
                        const double effDb = computeSingleEffDb(bandDb, bbDbR, formDbR, v01R);
                        blockDetDb = std::max(blockDetDb, effDb);
                        targetGr = computeSoftKneeGr(effDb - threshDb, kneeDb, ratio, maxRange);
                    }
                    const double gc = (targetGr > singleGrDbR) ? grAtt : grRel;
                    singleGrDbR += gc * (targetGr - singleGrDbR);
                    singleGrDbL *= 0.995;
                }
                else // kChDualMono
                {
                    const double dL = detFilterL2.process(detFilterL1.process(detInL));
                    const double dR = detFilterR2.process(detFilterR1.process(detInR));
                    scOutL = dL;
                    scOutR = dR;

                    const double detMagL = std::abs(dL);
                    const double detMagR = std::abs(dR);
                    singleEnvL += ((detMagL > singleEnvL) ? envAtt : envRel) * (detMagL - singleEnvL);
                    singleEnvR += ((detMagR > singleEnvR) ? envAtt : envRel) * (detMagR - singleEnvR);

                    const double bandDbL = nbundle::dsp::linToDb(singleEnvL);
                    const double bandDbR = nbundle::dsp::linToDb(singleEnvR);
                    double targetGrL = 0.0, targetGrR = 0.0;

                    if (bandDbL > -72.0)
                    {
                        const double effDbL = computeSingleEffDb(bandDbL, bbDbL, formDbL, v01L);
                        blockDetDb = std::max(blockDetDb, effDbL);
                        targetGrL = computeSoftKneeGr(effDbL - threshDb, kneeDb, ratio, maxRange);
                    }
                    if (bandDbR > -72.0)
                    {
                        const double effDbR = computeSingleEffDb(bandDbR, bbDbR, formDbR, v01R);
                        blockDetDb = std::max(blockDetDb, effDbR);
                        targetGrR = computeSoftKneeGr(effDbR - threshDb, kneeDb, ratio, maxRange);
                    }

                    singleGrDbL += ((targetGrL > singleGrDbL) ? grAtt : grRel) * (targetGrL - singleGrDbL);
                    singleGrDbR += ((targetGrR > singleGrDbR) ? grAtt : grRel) * (targetGrR - singleGrDbR);
                }

                blockVoiced01 = std::max(blockVoiced01, std::max(v01L, v01R));
                instGrDb = (chMode == params::kChMid) ? singleGrDbL
                         : (chMode == params::kChSide) ? singleGrDbR
                         : std::max(singleGrDbL, singleGrDbR);

                // Decay resonance band meters when not in resonance mode
                for (int b = 0; b < kResonanceBands; ++b)
                {
                    const auto bi = static_cast<size_t>(b);
                    resGrDbL[bi] *= 0.995;
                    resGrDbR[bi] *= 0.995;
                    resEffGrDbL[bi] *= 0.995;
                    resEffGrDbR[bi] *= 0.995;
                }

                // Process dynamic attenuation
                if (mode == params::kVocal || mode == params::kMaster)
                {
                    if (++coeffUpdateCounter >= 4)
                    {
                        coeffUpdateCounter = 0;
                        updateDynamicFilters(mode, freqHz, widthQ, sharp01, singleGrDbL, singleGrDbR);
                    }

                    if (chMode == params::kChMid)
                    {
                        const double wetM = dynFilterL.process(sigM);
                        wetL = wetM + sigS;
                        wetR = wetM - sigS;
                    }
                    else if (chMode == params::kChSide)
                    {
                        const double wetS = dynFilterR.process(sigS);
                        wetL = sigM + wetS;
                        wetR = sigM - wetS;
                    }
                    else
                    {
                        wetL = dynFilterL.process(dryL);
                        wetR = dynFilterR.process(dryR);
                    }
                }
                else if (mode == params::kWideband)
                {
                    if (chMode == params::kChMid)
                    {
                        const double wetM = sigM * nbundle::dsp::dbToLin(-singleGrDbL);
                        wetL = wetM + sigS;
                        wetR = wetM - sigS;
                    }
                    else if (chMode == params::kChSide)
                    {
                        const double wetS = sigS * nbundle::dsp::dbToLin(-singleGrDbR);
                        wetL = sigM + wetS;
                        wetR = sigM - wetS;
                    }
                    else
                    {
                        wetL = dryL * nbundle::dsp::dbToLin(-singleGrDbL);
                        wetR = dryR * nbundle::dsp::dbToLin(-singleGrDbR);
                    }
                }
                else if (mode == params::kSplit)
                {
                    // Phase-coherent LR4 reference (low + high) eliminates comb-filter notch in Mix & DELTA!
                    if (chMode == params::kChMid)
                    {
                        const double lowM  = splitLpL2.process(splitLpL1.process(sigM));
                        const double highM = splitHpL2.process(splitHpL1.process(sigM));
                        const double dryM  = lowM + highM;
                        const double wetM  = lowM + highM * nbundle::dsp::dbToLin(-singleGrDbL);
                        refDryL = dryM + sigS;
                        refDryR = dryM - sigS;
                        wetL = wetM + sigS;
                        wetR = wetM - sigS;
                    }
                    else if (chMode == params::kChSide)
                    {
                        const double lowS  = splitLpR2.process(splitLpR1.process(sigS));
                        const double highS = splitHpR2.process(splitHpR1.process(sigS));
                        const double dryS  = lowS + highS;
                        const double wetS  = lowS + highS * nbundle::dsp::dbToLin(-singleGrDbR);
                        refDryL = sigM + dryS;
                        refDryR = sigM - dryS;
                        wetL = sigM + wetS;
                        wetR = sigM - wetS;
                    }
                    else
                    {
                        const double lowL  = splitLpL2.process(splitLpL1.process(dryL));
                        const double highL = splitHpL2.process(splitHpL1.process(dryL));
                        const double lowR  = splitLpR2.process(splitLpR1.process(dryR));
                        const double highR = splitHpR2.process(splitHpR1.process(dryR));
                        refDryL = lowL + highL;
                        refDryR = lowR + highR;
                        wetL = lowL + highL * nbundle::dsp::dbToLin(-singleGrDbL);
                        wetR = lowR + highR * nbundle::dsp::dbToLin(-singleGrDbR);
                    }
                }
            }

            double procL = refDryL;
            double procR = refDryR;
            if (scListenOn)
            {
                procL = scOutL * smoothOutGain;
                procR = scOutR * smoothOutGain;
            }
            else if (deltaOn)
            {
                procL = (refDryL - wetL) * smoothOutGain;
                procR = (refDryR - wetR) * smoothOutGain;
            }
            else
            {
                procL = (refDryL * (1.0 - smoothMix) + wetL * smoothMix) * smoothOutGain;
                procR = (refDryR * (1.0 - smoothMix) + wetR * smoothMix) * smoothOutGain;
            }

            procL = dcL.process(procL);
            procR = dcR.process(procR);

            outL = refDryL + activeFade * (procL - refDryL);
            outR = refDryR + activeFade * (procR - refDryR);
        }
        else
        {
            singleGrDbL *= 0.99;
            singleGrDbR *= 0.99;
            for (int b = 0; b < kResonanceBands; ++b)
            {
                const auto bi = static_cast<size_t>(b);
                resGrDbL[bi] *= 0.99;
                resGrDbR[bi] *= 0.99;
                resEffGrDbL[bi] *= 0.99;
                resEffGrDbR[bi] *= 0.99;
            }
        }

        blockMaxGr = std::max(blockMaxGr, instGrDb * activeFade);
        blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));

        chL[i] = static_cast<float>(outL);
        if (chR)
            chR[i] = static_cast<float>(outR);

        // Push Pre/Post mono audio into lock-free ring buffer (ZERO FFT / trig on audio thread)
        const size_t rIdx = static_cast<size_t>(ringW & kAnalyzerRingMask);
        preRing[rIdx]  = static_cast<float>(0.5 * (dryL + dryR));
        postRing[rIdx] = static_cast<float>(0.5 * (outL + outR));
        ++ringW;
    }

    analyzerWriteCount.store(ringW, std::memory_order_release);

    // Publish lightweight display curve parameters (non-blocking tryEnter)
    if (curveLock.tryEnter())
    {
        curveParams.sampleRate  = sampleRate;
        curveParams.mode        = mode;
        curveParams.freqHz      = freqHz;
        curveParams.widthQ      = widthQ;
        curveParams.sharpness01 = sharp01;
        curveParams.mix01       = smoothMix;
        curveParams.singleGrDb  = (chMode == params::kChMid) ? singleGrDbL
                                : (chMode == params::kChSide) ? singleGrDbR
                                : std::max(singleGrDbL, singleGrDbR);
        curveParams.bypassed    = bypassed;
        curveParams.resFreqs    = resFreqs;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            curveParams.resEffGrDb[bi] = (chMode == params::kChMid) ? resEffGrDbL[bi]
                                       : (chMode == params::kChSide) ? resEffGrDbR[bi]
                                       : std::max(resEffGrDbL[bi], resEffGrDbR[bi]);
        }
        curveParams.specGrDb = specVisGrDb;
        curveLock.exit();
    }

    // Update meter snapshot (non-blocking tryEnter)
    if (meterLock.tryEnter())
    {
        meterSnap.inDbL = static_cast<float>(std::clamp(nbundle::dsp::linToDb(blockInPeakL), -60.0, 6.0));
        meterSnap.inDbR = static_cast<float>(std::clamp(nbundle::dsp::linToDb(blockInPeakR), -60.0, 6.0));
        meterSnap.outDbL = static_cast<float>(std::clamp(nbundle::dsp::linToDb(blockOutPeakL), -60.0, 6.0));
        meterSnap.outDbR = static_cast<float>(std::clamp(nbundle::dsp::linToDb(blockOutPeakR), -60.0, 6.0));
        meterSnap.currentGrDb = static_cast<float>(blockMaxGr);
        peakGrHold = std::max(peakGrHold * 0.992f, meterSnap.currentGrDb);
        meterSnap.peakGrDb = peakGrHold;
        meterSnap.detectorDb = static_cast<float>(std::clamp(blockDetDb, -60.0, 6.0));
        meterSnap.voicedGuard = static_cast<float>(blockVoiced01);
        meterSnap.activeMode = mode;
        meterSnap.channelMode = chMode;
        meterSnap.relativeOn = relativeOn;
        meterSnap.deltaOn = deltaOn;
        meterSnap.scListenOn = scListenOn;
        meterSnap.extScOn = extScOn;
        meterSnap.extScConnected = hasExtSc;
        meterSnap.bypassed = bypassed;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            meterSnap.bandFreqsHz[bi] = static_cast<float>(resFreqs[bi]);
            meterSnap.bandGrDb[bi] = static_cast<float>((chMode == params::kChMid) ? resEffGrDbL[bi]
                                                      : (chMode == params::kChSide) ? resEffGrDbR[bi]
                                                      : std::max(resEffGrDbL[bi], resEffGrDbR[bi]));
        }
        meterLock.exit();
    }
}
} // namespace NDeEss

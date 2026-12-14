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

Processor::Processor()
{
    for (int i = 0; i < kFftSize; ++i)
    {
        hannWindow[static_cast<size_t>(i)] = static_cast<float>(
            0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kFftSize - 1))));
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

void Processor::prepare(const juce::dsp::ProcessSpec& spec, double initialLookaheadMs)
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
    currentLatencySamples.store(initLookSamples, std::memory_order_relaxed);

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

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        const juce::AudioBuffer<float>* externalSidechain)
{
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const bool bypassed    = nbundle::dsp::loadBool(state, params::bypass, false);
    const int  mode        = std::clamp(nbundle::dsp::loadInt(state, params::mode, 0), 0, params::kModeCount - 1);
    const int  chModeParam = std::clamp(nbundle::dsp::loadInt(state, params::channelMode, 0), 0, params::kChCount - 1);
    const int  chMode      = (numCh > 1) ? chModeParam : params::kChStereo;
    const double freqHz    = static_cast<double>(nbundle::dsp::loadFloat(state, params::freq, 6500.0f));
    const double widthQ    = static_cast<double>(nbundle::dsp::loadFloat(state, params::width, 1.6f));
    const double threshDb  = static_cast<double>(nbundle::dsp::loadFloat(state, params::threshold, -20.0f));
    const double maxRange  = static_cast<double>(nbundle::dsp::loadFloat(state, params::range, 12.0f));
    const double sharp01   = static_cast<double>(nbundle::dsp::loadFloat(state, params::sharpness, 55.0f)) * 0.01;
    const double attackMs  = static_cast<double>(nbundle::dsp::loadFloat(state, params::attack, 1.5f));
    const double releaseMs = static_cast<double>(nbundle::dsp::loadFloat(state, params::release, 65.0f));
    const double lookMs    = static_cast<double>(nbundle::dsp::loadFloat(state, params::lookahead, 1.5f));
    const bool relativeOn  = nbundle::dsp::loadBool(state, params::relative, true);
    const bool deltaOn     = nbundle::dsp::loadBool(state, params::delta, false);
    const bool scListenOn  = nbundle::dsp::loadBool(state, params::scListen, false);
    const bool extScOn     = nbundle::dsp::loadBool(state, params::extSc, false);
    const double mixTarget = static_cast<double>(nbundle::dsp::loadFloat(state, params::mix, 100.0f)) * 0.01;
    const double outTarget = nbundle::dsp::dbToLin(static_cast<double>(nbundle::dsp::loadFloat(state, params::output, 0.0f)));

    // Keep lookahead latency CONSTANT on bypass to eliminate PDC jumps and clicks
    const int targetLookSamples = std::clamp(static_cast<int>(std::lround(lookMs * 0.001 * sampleRate)), 0, delayBufSize - 4);
    currentLatencySamples.store(targetLookSamples, std::memory_order_relaxed);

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

        if (activeFade > 1.0e-5)
        {
            double wetL = dryL;
            double wetR = dryR;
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
                    if (chMode == params::kChMid)
                    {
                        const double lowM  = splitLpL2.process(splitLpL1.process(sigM));
                        const double highM = splitHpL2.process(splitHpL1.process(sigM));
                        const double wetM  = lowM + highM * nbundle::dsp::dbToLin(-singleGrDbL);
                        wetL = wetM + sigS;
                        wetR = wetM - sigS;
                    }
                    else if (chMode == params::kChSide)
                    {
                        const double lowS  = splitLpR2.process(splitLpR1.process(sigS));
                        const double highS = splitHpR2.process(splitHpR1.process(sigS));
                        const double wetS  = lowS + highS * nbundle::dsp::dbToLin(-singleGrDbR);
                        wetL = sigM + wetS;
                        wetR = sigM - wetS;
                    }
                    else
                    {
                        const double lowL  = splitLpL2.process(splitLpL1.process(dryL));
                        const double highL = splitHpL2.process(splitHpL1.process(dryL));
                        const double lowR  = splitLpR2.process(splitLpR1.process(dryR));
                        const double highR = splitHpR2.process(splitHpR1.process(dryR));
                        wetL = lowL + highL * nbundle::dsp::dbToLin(-singleGrDbL);
                        wetR = lowR + highR * nbundle::dsp::dbToLin(-singleGrDbR);
                    }
                }
            }

            double procL = dryL;
            double procR = dryR;
            if (scListenOn)
            {
                procL = scOutL * smoothOutGain;
                procR = scOutR * smoothOutGain;
            }
            else if (deltaOn)
            {
                procL = (dryL - wetL) * smoothOutGain;
                procR = (dryR - wetR) * smoothOutGain;
            }
            else
            {
                procL = (dryL * (1.0 - smoothMix) + wetL * smoothMix) * smoothOutGain;
                procR = (dryR * (1.0 - smoothMix) + wetR * smoothMix) * smoothOutGain;
            }

            procL = dcL.process(procL);
            procR = dcR.process(procR);

            outL = dryL + activeFade * (procL - dryL);
            outR = dryR + activeFade * (procR - dryR);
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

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
    }
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    maxBlockSize = std::max(64, static_cast<int>(spec.maximumBlockSize));

    // Allocate lookahead buffer for up to 10 ms at any sample rate
    delayBufSize = std::max(512, static_cast<int>(std::ceil(sampleRate * 0.012)) + 16);
    delayBufL.assign(static_cast<size_t>(delayBufSize), 0.0);
    delayBufR.assign(static_cast<size_t>(delayBufSize), 0.0);

    dcL.prepare(sampleRate, 5.0);
    dcR.prepare(sampleRate, 5.0);

    reset();
}

void Processor::reset()
{
    std::fill(delayBufL.begin(), delayBufL.end(), 0.0);
    std::fill(delayBufR.begin(), delayBufR.end(), 0.0);
    delayWritePos = 0;

    broadbandRmsSq = 1.0e-10;
    singleEnv = 1.0e-7;
    singleGrDb = 0.0;

    detFilterL1.reset(); detFilterR1.reset();
    detFilterL2.reset(); detFilterR2.reset();
    dynFilterL.reset();  dynFilterR.reset();
    dynFilterL.setUnity(); dynFilterR.setUnity();

    splitLpL1.reset(); splitLpL2.reset(); splitHpL1.reset(); splitHpL2.reset();
    splitLpR1.reset(); splitLpR2.reset(); splitHpR1.reset(); splitHpR2.reset();

    for (int b = 0; b < kResonanceBands; ++b)
    {
        auto bi = static_cast<size_t>(b);
        resDetL[bi].reset();
        resDetR[bi].reset();
        resNotchL[bi].reset();
        resNotchR[bi].reset();
        resNotchL[bi].setUnity();
        resNotchR[bi].setUnity();
        resEnv[bi] = 1.0e-7;
        resGrDb[bi] = 0.0;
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
    fftWritePos = 0;
    fftHopCounter = 0;
    smoothPreDb.fill(-72.0f);
    smoothPostDb.fill(-72.0f);
    smoothGrCurveDb.fill(0.0f);
    peakGrHold = 0.0f;

    const juce::SpinLock::ScopedLockType sl1(meterLock);
    meterSnap = MeterSnapshot{};
    const juce::SpinLock::ScopedLockType sl2(spectrumLock);
    spectrumSnap.preDb.fill(-72.0f);
    spectrumSnap.postDb.fill(-72.0f);
    spectrumSnap.grCurveDb.fill(0.0f);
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
    }
    else if (mode == params::kSplit)
    {
        // Detector listens to HF above crossover freq
        detFilterL1.setHighpass(sampleRate, freqHz, 0.70710678);
        detFilterR1.setHighpass(sampleRate, freqHz, 0.70710678);
        detFilterL2.setHighpass(sampleRate, freqHz, 0.70710678);
        detFilterR2.setHighpass(sampleRate, freqHz, 0.70710678);
    }
    else if (mode == params::kMaster)
    {
        // Gentle high-mid / air detector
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

void Processor::updateDynamicFilters(int mode, double freqHz, double widthQ, double sharpness01)
{
    if (mode == params::kVocal)
    {
        const double q = std::clamp(widthQ, 0.4, 6.0);
        dynFilterL.setPeak(sampleRate, freqHz, q, -singleGrDb);
        dynFilterR.setPeak(sampleRate, freqHz, q, -singleGrDb);
    }
    else if (mode == params::kMaster)
    {
        const double shelfQ = std::clamp(widthQ * 0.65, 0.4, 1.4);
        dynFilterL.setShelf(sampleRate, freqHz, shelfQ, -singleGrDb, true);
        dynFilterR.setShelf(sampleRate, freqHz, shelfQ, -singleGrDb, true);
    }
    else if (mode == params::kResonance)
    {
        const double notchQ = 2.4 + 6.6 * sharpness01;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            if (resGrDb[bi] < 0.005)
            {
                resNotchL[bi].setUnity();
                resNotchR[bi].setUnity();
            }
            else
            {
                resNotchL[bi].setPeak(sampleRate, resFreqs[bi], notchQ, -resGrDb[bi]);
                resNotchR[bi].setPeak(sampleRate, resFreqs[bi], notchQ, -resGrDb[bi]);
            }
        }
    }
}

void Processor::computeFftAndCurve(int mode, double freqHz, double widthQ, double mix01, bool bypassed)
{
    auto runFftInto = [this](const std::array<float, kFftSize>& ring, std::array<float, kSpectrumBins>& smoothBins)
    {
        fftWork.fill(0.0f);
        for (int i = 0; i < kFftSize; ++i)
        {
            const int rIdx = (fftWritePos + i) & (kFftSize - 1);
            fftWork[static_cast<size_t>(i)] = ring[static_cast<size_t>(rIdx)] * hannWindow[static_cast<size_t>(i)];
        }
        fft.performFrequencyOnlyForwardTransform(fftWork.data());

        const double binHz = sampleRate / static_cast<double>(kFftSize);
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

    runFftInto(preRing, smoothPreDb);
    runFftInto(postRing, smoothPostDb);

    // Compute exact dynamic attenuation curve across 128 log-spaced bins
    for (int b = 0; b < kSpectrumBins; ++b)
    {
        const double f = static_cast<double>(binIndexToFreq(b));
        double wetMag = 1.0;

        if (!bypassed)
        {
            if (mode == params::kVocal || mode == params::kMaster)
            {
                wetMag = dynFilterL.magnitudeAt(f, sampleRate);
            }
            else if (mode == params::kResonance)
            {
                double m = 1.0;
                for (int r = 0; r < kResonanceBands; ++r)
                    m *= resNotchL[static_cast<size_t>(r)].magnitudeAt(f, sampleRate);
                wetMag = m;
            }
            else if (mode == params::kWideband)
            {
                wetMag = nbundle::dsp::dbToLin(-singleGrDb);
            }
            else if (mode == params::kSplit)
            {
                // LR4 split-band magnitude response: |LP^2(f) + g * HP^2(f)|
                const double ratio = f / std::max(100.0, freqHz);
                const double r4 = ratio * ratio * ratio * ratio;
                const double lpWeight = 1.0 / (1.0 + r4);
                const double hpWeight = r4 / (1.0 + r4);
                const double g = nbundle::dsp::dbToLin(-singleGrDb);
                wetMag = lpWeight + g * hpWeight;
            }
        }

        const double totalMag = (1.0 - mix01) + mix01 * wetMag;
        const float targetDb = static_cast<float>(std::clamp(nbundle::dsp::linToDb(totalMag), -24.0, 0.0));
        const float prev = smoothGrCurveDb[static_cast<size_t>(b)];
        smoothGrCurveDb[static_cast<size_t>(b)] = prev + 0.45f * (targetDb - prev);
    }
    juce::ignoreUnused(widthQ);

    if (spectrumLock.tryEnter())
    {
        spectrumSnap.preDb = smoothPreDb;
        spectrumSnap.postDb = smoothPostDb;
        spectrumSnap.grCurveDb = smoothGrCurveDb;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            spectrumSnap.bandFreqsHz[static_cast<size_t>(b)] = static_cast<float>(resFreqs[static_cast<size_t>(b)]);
            spectrumSnap.bandGrDb[static_cast<size_t>(b)] = static_cast<float>(resGrDb[static_cast<size_t>(b)]);
        }
        spectrumLock.exit();
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const bool bypassed    = nbundle::dsp::loadBool(state, params::bypass, false);
    const int  mode        = std::clamp(nbundle::dsp::loadInt(state, params::mode, 0), 0, params::kModeCount - 1);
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
    const double mixTarget = static_cast<double>(nbundle::dsp::loadFloat(state, params::mix, 100.0f)) * 0.01;
    const double outTarget = nbundle::dsp::dbToLin(static_cast<double>(nbundle::dsp::loadFloat(state, params::output, 0.0f)));

    const int lookSamples = bypassed ? 0 : std::clamp(static_cast<int>(std::lround(lookMs * 0.001 * sampleRate)), 0, delayBufSize - 4);
    currentLatencySamples.store(lookSamples, std::memory_order_relaxed);

    updateDetectorFilters(freqHz, widthQ, sharp01, mode);

    // Ballistics coefficients
    const double envAtt = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(0.15, attackMs * 0.5) * sampleRate));
    const double envRel = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(8.0, releaseMs * 0.6) * sampleRate));
    const double grAtt  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(0.1, attackMs) * sampleRate));
    const double grRel  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.001 * std::max(10.0, releaseMs) * sampleRate));
    const double bbAtt  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.008 * sampleRate));
    const double bbRel  = 1.0 - std::exp(-1.0 / std::max(1.0, 0.065 * sampleRate));
    const double paramSmooth = 1.0 - std::exp(-1.0 / std::max(1.0, 0.005 * sampleRate));

    const double kneeDb = (mode == params::kMaster) ? 8.0 : (6.5 - 4.0 * sharp01);
    const double ratio  = (mode == params::kMaster) ? 2.6 : (3.6 + 4.4 * sharp01);

    float* chL = buffer.getWritePointer(0);
    float* chR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    double blockInPeakL = 0.0, blockInPeakR = 0.0;
    double blockOutPeakL = 0.0, blockOutPeakR = 0.0;
    double blockMaxGr = 0.0;
    double blockDetDb = -72.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const double inL = static_cast<double>(chL[i]);
        const double inR = chR ? static_cast<double>(chR[i]) : inL;

        blockInPeakL = std::max(blockInPeakL, std::abs(inL));
        blockInPeakR = std::max(blockInPeakR, std::abs(inR));

        // Write lookahead delay line
        delayBufL[static_cast<size_t>(delayWritePos)] = inL;
        delayBufR[static_cast<size_t>(delayWritePos)] = inR;
        int readPos = delayWritePos - lookSamples;
        if (readPos < 0) readPos += delayBufSize;
        const double dryL = delayBufL[static_cast<size_t>(readPos)];
        const double dryR = delayBufR[static_cast<size_t>(readPos)];
        if (++delayWritePos >= delayBufSize) delayWritePos = 0;

        // Broadband RMS reference for Relative/Auto threshold
        const double bbInstSq = 0.5 * (inL * inL + inR * inR);
        const double bbCoeff = (bbInstSq > broadbandRmsSq) ? bbAtt : bbRel;
        broadbandRmsSq += bbCoeff * (bbInstSq - broadbandRmsSq);
        const double broadbandDb = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, broadbandRmsSq)));

        // Smooth mix & output gain
        smoothOutGain += paramSmooth * (outTarget - smoothOutGain);
        smoothMix     += paramSmooth * (mixTarget - smoothMix);

        double outL = dryL;
        double outR = dryR;
        double instGrDb = 0.0;

        if (!bypassed)
        {
            if (mode == params::kResonance)
            {
                std::array<double, kResonanceBands> bandDb {};
                double avgBandDb = 0.0;

                for (int b = 0; b < kResonanceBands; ++b)
                {
                    const auto bi = static_cast<size_t>(b);
                    const double dL = resDetL[bi].process(inL);
                    const double dR = resDetR[bi].process(inR);
                    const double detMag = std::max(std::abs(dL), std::abs(dR));
                    const double c = (detMag > resEnv[bi]) ? envAtt : envRel;
                    resEnv[bi] += c * (detMag - resEnv[bi]);
                    bandDb[bi] = nbundle::dsp::linToDb(resEnv[bi]);
                    avgBandDb += bandDb[bi];
                }
                avgBandDb /= static_cast<double>(kResonanceBands);

                double maxBandGr = 0.0;
                double maxBandDet = -72.0;

                for (int b = 0; b < kResonanceBands; ++b)
                {
                    const auto bi = static_cast<size_t>(b);
                    double targetGr = 0.0;

                    if (bandDb[bi] > -72.0)
                    {
                        // Spectral-contrast weighting: compare each band against both its local
                        // neighborhood (+/-2 bands) and the focus-region mean so moving vocal
                        // or guitar resonances stand out surgically over broadband energy.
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
                            effDb = (bandDb[bi] + sharpBoost) - broadbandDb - 8.0;

                        maxBandDet = std::max(maxBandDet, effDb);
                        const double overDb = effDb - threshDb;
                        targetGr = computeSoftKneeGr(overDb, kneeDb, ratio, maxRange);
                    }

                    const double gc = (targetGr > resGrDb[bi]) ? grAtt : grRel;
                    resGrDb[bi] += gc * (targetGr - resGrDb[bi]);
                    maxBandGr = std::max(maxBandGr, resGrDb[bi]);
                }

                singleGrDb = maxBandGr;
                instGrDb = maxBandGr;
                blockDetDb = std::max(blockDetDb, maxBandDet);

                if (++coeffUpdateCounter >= 12)
                {
                    coeffUpdateCounter = 0;
                    updateDynamicFilters(mode, freqHz, widthQ, sharp01);
                }

                double wetL = dryL;
                double wetR = dryR;
                for (int b = 0; b < kResonanceBands; ++b)
                {
                    const auto bi = static_cast<size_t>(b);
                    wetL = resNotchL[bi].process(wetL);
                    wetR = resNotchR[bi].process(wetR);
                }

                if (deltaOn)
                {
                    outL = (dryL - wetL) * smoothOutGain;
                    outR = (dryR - wetR) * smoothOutGain;
                }
                else
                {
                    outL = (dryL * (1.0 - smoothMix) + wetL * smoothMix) * smoothOutGain;
                    outR = (dryR * (1.0 - smoothMix) + wetR * smoothMix) * smoothOutGain;
                }
            }
            else
            {
                // Single-band detector path (Vocal / Wideband / Split / Master)
                const double dL = detFilterL2.process(detFilterL1.process(inL));
                const double dR = detFilterR2.process(detFilterR1.process(inR));
                const double detMag = std::max(std::abs(dL), std::abs(dR));
                const double c = (detMag > singleEnv) ? envAtt : envRel;
                singleEnv += c * (detMag - singleEnv);

                const double bandDb = nbundle::dsp::linToDb(singleEnv);
                double targetGr = 0.0;

                if (bandDb > -72.0)
                {
                    double effDb = bandDb;
                    if (relativeOn)
                        effDb = bandDb - broadbandDb - 12.0;

                    blockDetDb = std::max(blockDetDb, effDb);
                    const double overDb = effDb - threshDb;
                    targetGr = computeSoftKneeGr(overDb, kneeDb, ratio, maxRange);
                }

                const double gc = (targetGr > singleGrDb) ? grAtt : grRel;
                singleGrDb += gc * (targetGr - singleGrDb);
                instGrDb = singleGrDb;

                // Clear resonance band meters when not in resonance mode
                for (int b = 0; b < kResonanceBands; ++b)
                    resGrDb[static_cast<size_t>(b)] *= 0.995;

                double wetL = dryL;
                double wetR = dryR;

                if (mode == params::kVocal || mode == params::kMaster)
                {
                    if (++coeffUpdateCounter >= 8)
                    {
                        coeffUpdateCounter = 0;
                        updateDynamicFilters(mode, freqHz, widthQ, sharp01);
                    }
                    wetL = dynFilterL.process(dryL);
                    wetR = dynFilterR.process(dryR);
                }
                else if (mode == params::kWideband)
                {
                    const double gain = nbundle::dsp::dbToLin(-singleGrDb);
                    wetL = dryL * gain;
                    wetR = dryR * gain;
                }
                else if (mode == params::kSplit)
                {
                    const double lowL  = splitLpL2.process(splitLpL1.process(dryL));
                    const double highL = splitHpL2.process(splitHpL1.process(dryL));
                    const double lowR  = splitLpR2.process(splitLpR1.process(dryR));
                    const double highR = splitHpR2.process(splitHpR1.process(dryR));
                    const double gain  = nbundle::dsp::dbToLin(-singleGrDb);
                    wetL = lowL + highL * gain;
                    wetR = lowR + highR * gain;
                }

                if (deltaOn)
                {
                    outL = (dryL - wetL) * smoothOutGain;
                    outR = (dryR - wetR) * smoothOutGain;
                }
                else
                {
                    outL = (dryL * (1.0 - smoothMix) + wetL * smoothMix) * smoothOutGain;
                    outR = (dryR * (1.0 - smoothMix) + wetR * smoothMix) * smoothOutGain;
                }
            }

            outL = dcL.process(outL);
            outR = dcR.process(outR);
        }
        else
        {
            singleGrDb *= 0.99;
            for (int b = 0; b < kResonanceBands; ++b)
                resGrDb[static_cast<size_t>(b)] *= 0.99;
        }

        blockMaxGr = std::max(blockMaxGr, instGrDb);
        blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));

        chL[i] = static_cast<float>(outL);
        if (chR)
            chR[i] = static_cast<float>(outR);

        // Feed FFT ring buffers
        preRing[static_cast<size_t>(fftWritePos)]  = static_cast<float>(0.5 * (dryL + dryR));
        postRing[static_cast<size_t>(fftWritePos)] = static_cast<float>(0.5 * (outL + outR));
        fftWritePos = (fftWritePos + 1) & (kFftSize - 1);

        if (++fftHopCounter >= 512)
        {
            fftHopCounter = 0;
            computeFftAndCurve(mode, freqHz, widthQ, smoothMix, bypassed);
        }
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
        meterSnap.activeMode = mode;
        meterSnap.relativeOn = relativeOn;
        meterSnap.deltaOn = deltaOn;
        meterSnap.bypassed = bypassed;
        for (int b = 0; b < kResonanceBands; ++b)
        {
            meterSnap.bandFreqsHz[static_cast<size_t>(b)] = static_cast<float>(resFreqs[static_cast<size_t>(b)]);
            meterSnap.bandGrDb[static_cast<size_t>(b)] = static_cast<float>(resGrDb[static_cast<size_t>(b)]);
        }
        meterLock.exit();
    }
}
} // namespace NDeEss

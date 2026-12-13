#include "NMeterProcessor.h"
#include <algorithm>
#include <cmath>

namespace NMeter
{
namespace
{
inline float energyToLufs(double energy) noexcept
{
    if (energy <= 1.0e-10)
        return -70.0f;
    return static_cast<float>(std::clamp(-0.691 + 10.0 * std::log10(energy), -70.0, 12.0));
}

inline float linToDbSafe(double v, float floorDb = -60.0f) noexcept
{
    if (v <= 1.0e-7)
        return floorDb;
    return std::max(floorDb, static_cast<float>(20.0 * std::log10(v)));
}
} // namespace

Processor::Processor()
{
    for (int i = 0; i < kFftSize; ++i)
    {
        hannWindow[static_cast<size_t>(i)] =
            0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i)
                                    / static_cast<float>(kFftSize - 1)));
    }
    smoothSpecDb.fill(-96.0f);
    peakHoldSpecDb.fill(-96.0f);
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    samplesPer100ms = std::max(64, static_cast<int>(std::lround(sampleRate * 0.1)));

    kwMainL.prepare(sampleRate);
    kwMainR.prepare(sampleRate);
    kwLiveL.prepare(sampleRate);
    kwLiveR.prepare(sampleRate);

    crossoverL.setCrossovers(sampleRate, 200.0, 3000.0);
    crossoverR.setCrossovers(sampleRate, 200.0, 3000.0);

    rmsCoeff     = std::exp(-1.0 / (0.300 * sampleRate));
    corrCoeff    = std::exp(-1.0 / (0.150 * sampleRate));
    tpDecayCoeff = std::exp(-1.0 / (0.450 * sampleRate));

    reset();
}

void Processor::reset()
{
    kwMainL.reset();
    kwMainR.reset();
    kwLiveL.reset();
    kwLiveR.reset();
    crossoverL.reset();
    crossoverR.reset();

    blockSampleCount = 0;
    mainBlockSumSq = 0.0;
    liveBlockSumSq = 0.0;
    mainBlockEnergy.fill(0.0);
    liveBlockEnergy.fill(0.0);
    blockWriteIdx = 0;
    blocksFilled = 0;

    histCount.fill(0);
    histEnergySum.fill(0.0);
    histTotalBlocks = 0;
    histTotalEnergy = 0.0;

    tpHistL.fill(0.0f);
    tpHistR.fill(0.0f);
    tpCurrentL = 0.0f;
    tpCurrentR = 0.0f;
    tpMaxLin = 0.0f;

    rmsSqL = rmsSqR = 0.0;
    outRmsSqL = outRmsSqR = 0.0;
    corrLR = corrLL = corrRR = 0.0;
    corrMM = corrSS = 0.0;

    refPlayhead = 0;
    refCrossfade = 0.0;
    matchGainLinSmooth = 1.0;
    liveShortTermLufsForMatch = -14.0f;

    fftRing.fill(0.0f);
    fftWritePos.store(0, std::memory_order_relaxed);
    scopeRingL.fill(0.0f);
    scopeRingR.fill(0.0f);
    scopeWritePos.store(0, std::memory_order_relaxed);
    smoothSpecDb.fill(-96.0f);
    peakHoldSpecDb.fill(-96.0f);

    outMomentaryLufs.store(-70.0f, std::memory_order_relaxed);
    outShortTermLufs.store(-70.0f, std::memory_order_relaxed);
    outIntegratedLufs.store(-70.0f, std::memory_order_relaxed);
    outTruePeakL.store(-60.0f, std::memory_order_relaxed);
    outTruePeakR.store(-60.0f, std::memory_order_relaxed);
    outMaxTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    outRmsL.store(-60.0f, std::memory_order_relaxed);
    outRmsR.store(-60.0f, std::memory_order_relaxed);
    outMonRmsL.store(-60.0f, std::memory_order_relaxed);
    outMonRmsR.store(-60.0f, std::memory_order_relaxed);
    outPlrDb.store(0.0f, std::memory_order_relaxed);
    outCorrelation.store(1.0f, std::memory_order_relaxed);
    outBalance.store(0.0f, std::memory_order_relaxed);
    outStereoWidth.store(0.0f, std::memory_order_relaxed);
    outMatchDeltaDb.store(0.0f, std::memory_order_relaxed);
}

void Processor::resetMeters()
{
    resetRequested.store(true, std::memory_order_release);
    peakHoldSpecDb.fill(-96.0f);
}

float Processor::computeTruePeak4x(float y0, float y1, float y2, float y3) noexcept
{
    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

    float pk = std::abs(y1);
    for (int k = 1; k <= 3; ++k)
    {
        const float t = 0.25f * static_cast<float>(k);
        const float v = ((c3 * t + c2) * t + c1) * t + c0;
        pk = std::max(pk, std::abs(v));
    }
    return pk;
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    if (resetRequested.exchange(false, std::memory_order_acquire))
    {
        histCount.fill(0);
        histEnergySum.fill(0.0);
        histTotalBlocks = 0;
        histTotalEnergy = 0.0;
        tpMaxLin = 0.0f;
        outIntegratedLufs.store(-70.0f, std::memory_order_relaxed);
        outMaxTruePeakDb.store(-60.0f, std::memory_order_relaxed);
        outPlrDb.store(0.0f, std::memory_order_relaxed);
    }

    const bool powerOn     = nbundle::dsp::loadBool(state, params::power, true);
    const int auditionBand = std::clamp(nbundle::dsp::loadInt(state, params::auditionBand, 0), 0, params::kAuditionBandCount - 1);
    const bool refAbOn     = nbundle::dsp::loadBool(state, params::refAb, false);
    const bool refPlayOn   = nbundle::dsp::loadBool(state, params::refPlay, true);
    const bool refLoopOn   = nbundle::dsp::loadBool(state, params::refLoop, true);
    const bool refMatchOn  = nbundle::dsp::loadBool(state, params::refMatch, true);
    const float refGainDb  = nbundle::dsp::loadFloat(state, params::refGain, 0.0f);

    const ReferenceTrack* ref = activeRefTrack.load(std::memory_order_acquire);
    const bool refAvailable = (ref != nullptr && ref->numSamples > 0);
    const bool wantRef = powerOn && refAbOn && refAvailable;

    // Crossfade step (~15 ms)
    const double xfadeStep = 1.0 / std::max(1.0, 0.015 * sampleRate);

    // Target loudness match gain for reference track
    double matchDeltaDb = 0.0;
    if (refAvailable && refMatchOn)
    {
        if (liveShortTermLufsForMatch > -55.0f)
            matchDeltaDb = std::clamp(static_cast<double>(liveShortTermLufsForMatch - ref->integratedLufs), -24.0, 24.0);
    }
    const double totalRefGainTarget = nbundle::dsp::dbToLin(static_cast<double>(refGainDb) + matchDeltaDb);
    const double matchSmoothCoeff = std::exp(-1.0 / (0.080 * sampleRate));

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    uint32_t fftW = fftWritePos.load(std::memory_order_relaxed);
    uint32_t scopeW = scopeWritePos.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float liveL = chL[i];
        const float liveR = (chR != nullptr) ? chR[i] : liveL;

        // Always track live K-weighted energy for Reference MATCH stability
        const double kwLL = kwLiveL.process(static_cast<double>(liveL));
        const double kwLR = kwLiveR.process(static_cast<double>(liveR));
        liveBlockSumSq += kwLL * kwLL + kwLR * kwLR;

        // Reference player sample fetch
        float refL = 0.0f;
        float refR = 0.0f;
        if (refAvailable)
        {
            if (refPlayhead >= 0 && refPlayhead < ref->numSamples)
            {
                const size_t idx = static_cast<size_t>(refPlayhead);
                refL = ref->left[idx];
                refR = ref->right[idx];
            }
            if (refPlayOn)
            {
                ++refPlayhead;
                if (refPlayhead >= ref->numSamples)
                    refPlayhead = refLoopOn ? 0 : (ref->numSamples - 1);
            }
        }

        // Smooth match/trim gain and crossfade
        matchGainLinSmooth = matchSmoothCoeff * matchGainLinSmooth + (1.0 - matchSmoothCoeff) * totalRefGainTarget;
        refL *= static_cast<float>(matchGainLinSmooth);
        refR *= static_cast<float>(matchGainLinSmooth);

        if (wantRef)
            refCrossfade = std::min(1.0, refCrossfade + xfadeStep);
        else
            refCrossfade = std::max(0.0, refCrossfade - xfadeStep);

        const float mixF = static_cast<float>(refCrossfade);
        const float srcL = liveL * (1.0f - mixF) + refL * mixF;
        const float srcR = liveR * (1.0f - mixF) + refR * mixF;

        // Analyze monitored source (Live or Reference)
        const double kwML = kwMainL.process(static_cast<double>(srcL));
        const double kwMR = kwMainR.process(static_cast<double>(srcR));
        mainBlockSumSq += kwML * kwML + kwMR * kwMR;
        ++blockSampleCount;

        if (blockSampleCount >= samplesPer100ms)
        {
            const double invN = 1.0 / static_cast<double>(blockSampleCount);
            const double eMain = mainBlockSumSq * invN;
            const double eLive = liveBlockSumSq * invN;
            mainBlockSumSq = 0.0;
            liveBlockSumSq = 0.0;
            blockSampleCount = 0;

            mainBlockEnergy[static_cast<size_t>(blockWriteIdx)] = eMain;
            liveBlockEnergy[static_cast<size_t>(blockWriteIdx)] = eLive;
            blockWriteIdx = (blockWriteIdx + 1) % kShortTermBlocks;
            blocksFilled = std::min(kShortTermBlocks, blocksFilled + 1);

            // Momentary (400 ms = 4 blocks)
            const int mCount = std::min(4, blocksFilled);
            double mSum = 0.0;
            for (int k = 0; k < mCount; ++k)
            {
                const int idx = (blockWriteIdx - 1 - k + kShortTermBlocks) % kShortTermBlocks;
                mSum += mainBlockEnergy[static_cast<size_t>(idx)];
            }
            const double mEnergy = (mCount > 0) ? (mSum / static_cast<double>(mCount)) : 0.0;
            const float mLufs = energyToLufs(mEnergy);
            outMomentaryLufs.store(mLufs, std::memory_order_relaxed);

            // Short-term (3.0 s = 30 blocks)
            double sSumMain = 0.0;
            double sSumLive = 0.0;
            for (int k = 0; k < blocksFilled; ++k)
            {
                sSumMain += mainBlockEnergy[static_cast<size_t>(k)];
                sSumLive += liveBlockEnergy[static_cast<size_t>(k)];
            }
            const double sEnergyMain = (blocksFilled > 0) ? (sSumMain / static_cast<double>(blocksFilled)) : 0.0;
            const double sEnergyLive = (blocksFilled > 0) ? (sSumLive / static_cast<double>(blocksFilled)) : 0.0;
            const float sLufs = energyToLufs(sEnergyMain);
            liveShortTermLufsForMatch = energyToLufs(sEnergyLive);
            outShortTermLufs.store(sLufs, std::memory_order_relaxed);

            // BS.1770-4 Two-Stage Gated Integrated Loudness (400 ms blocks, 75% overlap = every 100 ms)
            if (blocksFilled >= 4 && mLufs > -70.0f)
            {
                const int bin = std::clamp(static_cast<int>(std::floor((mLufs + 70.0f) * 10.0f)), 0, kHistBins - 1);
                histCount[static_cast<size_t>(bin)] += 1;
                histEnergySum[static_cast<size_t>(bin)] += mEnergy;
                histTotalBlocks += 1;
                histTotalEnergy += mEnergy;

                const double ungatedEnergy = histTotalEnergy / static_cast<double>(histTotalBlocks);
                const float relGateLufs = energyToLufs(ungatedEnergy) - 10.0f;
                const int startBin = std::clamp(static_cast<int>(std::floor((relGateLufs + 70.0f) * 10.0f)), 0, kHistBins - 1);

                uint64_t gatedCount = 0;
                double gatedEnergy = 0.0;
                for (int b = startBin; b < kHistBins; ++b)
                {
                    gatedCount += histCount[static_cast<size_t>(b)];
                    gatedEnergy += histEnergySum[static_cast<size_t>(b)];
                }
                const float iLufs = (gatedCount > 0)
                                        ? energyToLufs(gatedEnergy / static_cast<double>(gatedCount))
                                        : -70.0f;
                outIntegratedLufs.store(iLufs, std::memory_order_relaxed);
            }
        }

        // 4x True Peak
        tpHistL[0] = tpHistL[1]; tpHistL[1] = tpHistL[2]; tpHistL[2] = tpHistL[3]; tpHistL[3] = srcL;
        tpHistR[0] = tpHistR[1]; tpHistR[1] = tpHistR[2]; tpHistR[2] = tpHistR[3]; tpHistR[3] = srcR;
        const float tpL = computeTruePeak4x(tpHistL[0], tpHistL[1], tpHistL[2], tpHistL[3]);
        const float tpR = computeTruePeak4x(tpHistR[0], tpHistR[1], tpHistR[2], tpHistR[3]);
        tpCurrentL = std::max(tpL, tpCurrentL * static_cast<float>(tpDecayCoeff));
        tpCurrentR = std::max(tpR, tpCurrentR * static_cast<float>(tpDecayCoeff));
        tpMaxLin   = std::max(tpMaxLin, std::max(tpL, tpR));

        // RMS & Correlation
        const double dL = static_cast<double>(srcL);
        const double dR = static_cast<double>(srcR);
        rmsSqL = rmsCoeff * rmsSqL + (1.0 - rmsCoeff) * (dL * dL);
        rmsSqR = rmsCoeff * rmsSqR + (1.0 - rmsCoeff) * (dR * dR);

        corrLR = corrCoeff * corrLR + (1.0 - corrCoeff) * (dL * dR);
        corrLL = corrCoeff * corrLL + (1.0 - corrCoeff) * (dL * dL);
        corrRR = corrCoeff * corrRR + (1.0 - corrCoeff) * (dR * dR);

        const double mid  = 0.5 * (dL + dR);
        const double side = 0.5 * (dL - dR);
        corrMM = corrCoeff * corrMM + (1.0 - corrCoeff) * (mid * mid);
        corrSS = corrCoeff * corrSS + (1.0 - corrCoeff) * (side * side);

        // Push to lock-free FFT & Goniometer ring buffers
        fftRing[fftW & (kFftRingSize - 1)] = 0.5f * (srcL + srcR);
        ++fftW;

        scopeRingL[scopeW & (kScopeRingSize - 1)] = srcL;
        scopeRingR[scopeW & (kScopeRingSize - 1)] = srcR;
        ++scopeW;

        // Monitor Audition Band processing (applied to output when power is on)
        float outL = srcL;
        float outR = srcR;
        if (powerOn && auditionBand != 0)
        {
            if (auditionBand >= 1 && auditionBand <= 3)
            {
                double loL, miL, hiL, loR, miR, hiR;
                crossoverL.process(dL, loL, miL, hiL);
                crossoverR.process(dR, loR, miR, hiR);
                if (auditionBand == 1)      { outL = static_cast<float>(loL); outR = static_cast<float>(loR); }
                else if (auditionBand == 2) { outL = static_cast<float>(miL); outR = static_cast<float>(miR); }
                else                        { outL = static_cast<float>(hiL); outR = static_cast<float>(hiR); }
            }
            else if (auditionBand == 4) // MONO
            {
                const float m = 0.5f * (srcL + srcR);
                outL = m;
                outR = m;
            }
            else if (auditionBand == 5) // SIDE
            {
                const float s = 0.5f * (srcL - srcR);
                outL = s;
                outR = -s;
            }
        }
        else if (!powerOn)
        {
            outL = liveL;
            outR = liveR;
        }

        outRmsSqL = rmsCoeff * outRmsSqL + (1.0 - rmsCoeff) * (static_cast<double>(outL) * outL);
        outRmsSqR = rmsCoeff * outRmsSqR + (1.0 - rmsCoeff) * (static_cast<double>(outR) * outR);

        chL[i] = outL;
        if (chR != nullptr)
            chR[i] = outR;
    }

    fftWritePos.store(fftW, std::memory_order_release);
    scopeWritePos.store(scopeW, std::memory_order_release);

    // Publish atomic telemetry
    const float tpDbL = linToDbSafe(tpCurrentL);
    const float tpDbR = linToDbSafe(tpCurrentR);
    const float maxTpDb = linToDbSafe(tpMaxLin);
    const float iLufs = outIntegratedLufs.load(std::memory_order_relaxed);
    const float sLufs = outShortTermLufs.load(std::memory_order_relaxed);

    float plr = 0.0f;
    if (iLufs > -65.0f && maxTpDb > -59.0f)
        plr = std::clamp(maxTpDb - iLufs, 0.0f, 36.0f);
    else if (sLufs > -65.0f && std::max(tpDbL, tpDbR) > -59.0f)
        plr = std::clamp(std::max(tpDbL, tpDbR) - sLufs, 0.0f, 36.0f);

    const double denom = std::sqrt(std::max(1.0e-14, corrLL * corrRR));
    const float corr = (denom > 1.0e-7) ? static_cast<float>(std::clamp(corrLR / denom, -1.0, 1.0)) : 1.0f;

    const double rL = std::sqrt(std::max(0.0, rmsSqL));
    const double rR = std::sqrt(std::max(0.0, rmsSqR));
    const float bal = static_cast<float>(std::clamp((rR - rL) / (rR + rL + 1.0e-9), -1.0, 1.0));
    const float width = static_cast<float>(std::clamp(corrSS / (corrMM + corrSS + 1.0e-12), 0.0, 1.0));

    outTruePeakL.store(tpDbL, std::memory_order_relaxed);
    outTruePeakR.store(tpDbR, std::memory_order_relaxed);
    outMaxTruePeakDb.store(maxTpDb, std::memory_order_relaxed);
    outRmsL.store(linToDbSafe(rL), std::memory_order_relaxed);
    outRmsR.store(linToDbSafe(rR), std::memory_order_relaxed);
    outMonRmsL.store(linToDbSafe(std::sqrt(std::max(0.0, outRmsSqL))), std::memory_order_relaxed);
    outMonRmsR.store(linToDbSafe(std::sqrt(std::max(0.0, outRmsSqR))), std::memory_order_relaxed);
    outPlrDb.store(plr, std::memory_order_relaxed);
    outCorrelation.store(corr, std::memory_order_relaxed);
    outBalance.store(bal, std::memory_order_relaxed);
    outStereoWidth.store(width, std::memory_order_relaxed);
    outMatchDeltaDb.store(static_cast<float>(matchDeltaDb), std::memory_order_relaxed);
    outRefLoaded.store(refAvailable, std::memory_order_relaxed);
    outMonitoringRef.store(refCrossfade > 0.5, std::memory_order_relaxed);

    if (refAvailable)
    {
        outRefLufs.store(ref->integratedLufs, std::memory_order_relaxed);
        outRefProgress.store(static_cast<float>(refPlayhead) / static_cast<float>(std::max(1, ref->numSamples)),
                             std::memory_order_relaxed);
    }
    else
    {
        outRefProgress.store(0.0f, std::memory_order_relaxed);
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.momentaryLufs  = outMomentaryLufs.load(std::memory_order_relaxed);
    m.shortTermLufs  = outShortTermLufs.load(std::memory_order_relaxed);
    m.integratedLufs = outIntegratedLufs.load(std::memory_order_relaxed);
    m.truePeakL      = outTruePeakL.load(std::memory_order_relaxed);
    m.truePeakR      = outTruePeakR.load(std::memory_order_relaxed);
    m.maxTruePeakDb  = outMaxTruePeakDb.load(std::memory_order_relaxed);
    m.rmsL           = outRmsL.load(std::memory_order_relaxed);
    m.rmsR           = outRmsR.load(std::memory_order_relaxed);
    m.outRmsL        = outMonRmsL.load(std::memory_order_relaxed);
    m.outRmsR        = outMonRmsR.load(std::memory_order_relaxed);
    m.plrDb          = outPlrDb.load(std::memory_order_relaxed);
    m.correlation    = outCorrelation.load(std::memory_order_relaxed);
    m.balance        = outBalance.load(std::memory_order_relaxed);
    m.stereoWidth    = outStereoWidth.load(std::memory_order_relaxed);
    m.matchDeltaDb   = outMatchDeltaDb.load(std::memory_order_relaxed);
    m.refProgress    = outRefProgress.load(std::memory_order_relaxed);
    m.refLufs        = outRefLufs.load(std::memory_order_relaxed);
    m.refLoaded      = outRefLoaded.load(std::memory_order_relaxed);
    m.monitoringRef  = outMonitoringRef.load(std::memory_order_relaxed);
    return m;
}

void Processor::pullVisualData(VisualSnapshot& out, float slopeDbPerOct, int speedIdx, bool peakHoldOn)
{
    out.sampleRate = sampleRate;

    // 1) Read latest 2048 samples from lock-free FFT ring buffer
    const uint32_t wPos = fftWritePos.load(std::memory_order_acquire);
    const uint32_t start = wPos - static_cast<uint32_t>(kFftSize);
    fftBuffer.fill(0.0f);
    for (int i = 0; i < kFftSize; ++i)
    {
        const float s = fftRing[(start + static_cast<uint32_t>(i)) & (kFftRingSize - 1)];
        fftBuffer[static_cast<size_t>(i)] = s * hannWindow[static_cast<size_t>(i)];
    }

    fft.performFrequencyOnlyForwardTransform(fftBuffer.data());

    // Ballistics smoothing
    const float attackAlpha  = (speedIdx == 0) ? 0.65f : (speedIdx == 2 ? 0.25f : 0.45f);
    const float releaseAlpha = (speedIdx == 0) ? 0.35f : (speedIdx == 2 ? 0.08f : 0.18f);
    const float peakDecayDb  = (speedIdx == 0) ? 0.35f : (speedIdx == 2 ? 0.08f : 0.16f);

    // Hann window coherent gain is 0.5 -> scale by 4 / N for 0 dBFS sine ~= 0 dB
    const float normScale = 4.0f / static_cast<float>(kFftSize);
    const double binHz = sampleRate / static_cast<double>(kFftSize);

    for (int b = 0; b < kSpectrumBins; ++b)
    {
        const float mag = fftBuffer[static_cast<size_t>(b)] * normScale;
        const float rawDb = (mag > 1.0e-6f) ? (20.0f * std::log10(mag)) : -96.0f;

        const double freq = std::max(20.0, static_cast<double>(b) * binHz);
        const float tiltDb = slopeDbPerOct * static_cast<float>(std::log2(freq / 1000.0));
        const float tiltedDb = std::clamp(rawDb + tiltDb, -96.0f, 6.0f);

        float& sm = smoothSpecDb[static_cast<size_t>(b)];
        const float a = (tiltedDb > sm) ? attackAlpha : releaseAlpha;
        sm += a * (tiltedDb - sm);
        out.liveDb[static_cast<size_t>(b)] = sm;

        float& pk = peakHoldSpecDb[static_cast<size_t>(b)];
        if (peakHoldOn)
        {
            if (sm >= pk)
                pk = sm;
            else
                pk = std::max(sm, pk - peakDecayDb);
        }
        else
        {
            pk = sm;
        }
        out.peakHoldDb[static_cast<size_t>(b)] = pk;
    }

    // 2) Reference spectrum overlay (if loaded)
    const ReferenceTrack* ref = activeRefTrack.load(std::memory_order_acquire);
    if (ref != nullptr && ref->numSamples > 0)
    {
        out.hasRefSpectrum = true;
        const double refBinHz = ref->sampleRate / static_cast<double>(kFftSize);
        for (int b = 0; b < kSpectrumBins; ++b)
        {
            const double freq = std::max(20.0, static_cast<double>(b) * refBinHz);
            const float tiltDb = slopeDbPerOct * static_cast<float>(std::log2(freq / 1000.0));
            out.refDb[static_cast<size_t>(b)] = std::clamp(ref->avgSpectrumDb[static_cast<size_t>(b)] + tiltDb, -96.0f, 6.0f);
        }
    }
    else
    {
        out.hasRefSpectrum = false;
        out.refDb.fill(-96.0f);
    }

    // 3) Read latest 512 stereo pairs for Goniometer
    const uint32_t sPos = scopeWritePos.load(std::memory_order_acquire);
    const uint32_t sStart = sPos - static_cast<uint32_t>(kScopePoints);
    for (int i = 0; i < kScopePoints; ++i)
    {
        const uint32_t idx = (sStart + static_cast<uint32_t>(i)) & (kScopeRingSize - 1);
        out.scopeL[static_cast<size_t>(i)] = scopeRingL[idx];
        out.scopeR[static_cast<size_t>(i)] = scopeRingR[idx];
    }
}

void Processor::analyzeReferenceTrack(ReferenceTrack& track)
{
    if (track.numSamples <= 0)
        return;

    // 1) Compute BS.1770-4 gated integrated LUFS of the reference track
    nbundle::dsp::KWeightFilter kwL, kwR;
    kwL.prepare(track.sampleRate);
    kwR.prepare(track.sampleRate);

    const int hop = std::max(64, static_cast<int>(std::lround(track.sampleRate * 0.1)));
    std::vector<double> block100ms;
    block100ms.reserve(static_cast<size_t>(track.numSamples / hop + 2));

    double acc = 0.0;
    int cnt = 0;
    for (int i = 0; i < track.numSamples; ++i)
    {
        const double l = kwL.process(static_cast<double>(track.left[static_cast<size_t>(i)]));
        const double r = kwR.process(static_cast<double>(track.right[static_cast<size_t>(i)]));
        acc += l * l + r * r;
        if (++cnt >= hop)
        {
            block100ms.push_back(acc / static_cast<double>(cnt));
            acc = 0.0;
            cnt = 0;
        }
    }

    std::vector<double> momEnergies;
    double ungatedSum = 0.0;
    for (size_t i = 3; i < block100ms.size(); ++i)
    {
        const double e400 = 0.25 * (block100ms[i - 3] + block100ms[i - 2] + block100ms[i - 1] + block100ms[i]);
        if (energyToLufs(e400) > -70.0f)
        {
            momEnergies.push_back(e400);
            ungatedSum += e400;
        }
    }

    if (!momEnergies.empty())
    {
        const float relGate = energyToLufs(ungatedSum / static_cast<double>(momEnergies.size())) - 10.0f;
        double gatedSum = 0.0;
        size_t gatedCnt = 0;
        for (double e : momEnergies)
        {
            if (energyToLufs(e) >= relGate)
            {
                gatedSum += e;
                ++gatedCnt;
            }
        }
        track.integratedLufs = (gatedCnt > 0) ? energyToLufs(gatedSum / static_cast<double>(gatedCnt)) : -14.0f;
    }
    else
    {
        track.integratedLufs = -14.0f;
    }

    // 2) Compute average 2048-pt Hann FFT spectrum across the reference track (up to 64 evenly spaced frames)
    juce::dsp::FFT refFft(kFftOrder);
    std::array<float, kFftSize> win {};
    for (int i = 0; i < kFftSize; ++i)
        win[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(kFftSize - 1)));

    std::array<double, kSpectrumBins> magSqSum {};
    std::array<float, kFftSize * 2> buf {};
    const int maxFrames = 64;
    const int available = std::max(1, track.numSamples - kFftSize);
    const int stride = std::max(kFftSize / 2, available / maxFrames);
    int frameCount = 0;
    const float normScale = 4.0f / static_cast<float>(kFftSize);

    for (int pos = 0; pos + kFftSize <= track.numSamples && frameCount < maxFrames; pos += stride)
    {
        buf.fill(0.0f);
        for (int i = 0; i < kFftSize; ++i)
        {
            const size_t idx = static_cast<size_t>(pos + i);
            const float m = 0.5f * (track.left[idx] + track.right[idx]);
            buf[static_cast<size_t>(i)] = m * win[static_cast<size_t>(i)];
        }
        refFft.performFrequencyOnlyForwardTransform(buf.data());
        for (int b = 0; b < kSpectrumBins; ++b)
        {
            const double mag = static_cast<double>(buf[static_cast<size_t>(b)] * normScale);
            magSqSum[static_cast<size_t>(b)] += mag * mag;
        }
        ++frameCount;
    }

    if (frameCount > 0)
    {
        for (int b = 0; b < kSpectrumBins; ++b)
        {
            const double rmsMag = std::sqrt(magSqSum[static_cast<size_t>(b)] / static_cast<double>(frameCount));
            track.avgSpectrumDb[static_cast<size_t>(b)] =
                (rmsMag > 1.0e-6) ? static_cast<float>(20.0 * std::log10(rmsMag)) : -96.0f;
        }
    }
    else
    {
        track.avgSpectrumDb.fill(-96.0f);
    }
}

bool Processor::loadReferenceBuffer(const juce::String& trackName,
                                    const juce::AudioBuffer<float>& source,
                                    double sourceSampleRate)
{
    if (source.getNumChannels() <= 0 || source.getNumSamples() <= 0)
        return false;

    const double srcSr = std::max(8000.0, sourceSampleRate);
    const double dstSr = std::max(8000.0, sampleRate);
    const double ratio = srcSr / dstSr;
    const int srcN = source.getNumSamples();
    const int dstN = std::max(1, static_cast<int>(std::lround(static_cast<double>(srcN) / ratio)));

    auto track = std::make_unique<ReferenceTrack>();
    track->name = trackName;
    track->sampleRate = dstSr;
    track->numSamples = dstN;
    track->left.resize(static_cast<size_t>(dstN), 0.0f);
    track->right.resize(static_cast<size_t>(dstN), 0.0f);

    const float* srcL = source.getReadPointer(0);
    const float* srcR = (source.getNumChannels() > 1) ? source.getReadPointer(1) : srcL;

    if (std::abs(ratio - 1.0) < 1.0e-4)
    {
        const int copyN = std::min(srcN, dstN);
        std::copy(srcL, srcL + copyN, track->left.begin());
        std::copy(srcR, srcR + copyN, track->right.begin());
    }
    else
    {
        juce::LagrangeInterpolator interpL, interpR;
        interpL.reset();
        interpR.reset();
        interpL.process(ratio, srcL, track->left.data(), dstN);
        interpR.process(ratio, srcR, track->right.data(), dstN);
    }

    analyzeReferenceTrack(*track);

    const ReferenceTrack* rawPtr = track.get();
    {
        std::lock_guard<std::mutex> lock(refMutex);
        ownedRefTracks.push_back(std::move(track));
        refTrackName = trackName;
    }

    refPlayhead = 0;
    activeRefTrack.store(rawPtr, std::memory_order_release);
    outRefLoaded.store(true, std::memory_order_relaxed);
    outRefLufs.store(rawPtr->integratedLufs, std::memory_order_relaxed);
    return true;
}

bool Processor::loadReferenceFile(const juce::File& file, juce::String& errorOut)
{
    if (!file.existsAsFile())
    {
        errorOut = "File does not exist.";
        return false;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr)
    {
        errorOut = "Unsupported audio format.";
        return false;
    }

    // Cap at 12 minutes to protect memory
    const int64_t maxSamples = static_cast<int64_t>(reader->sampleRate * 720.0);
    const int numSamples = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, maxSamples));
    if (numSamples <= 0)
    {
        errorOut = "Audio file is empty.";
        return false;
    }

    const int numCh = std::min(2, static_cast<int>(reader->numChannels));
    juce::AudioBuffer<float> temp(numCh, numSamples);
    reader->read(&temp, 0, numSamples, 0, true, numCh > 1);

    return loadReferenceBuffer(file.getFileName(), temp, reader->sampleRate);
}

void Processor::clearReferenceTrack()
{
    activeRefTrack.store(nullptr, std::memory_order_release);
    outRefLoaded.store(false, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(refMutex);
    refTrackName.clear();
}

juce::String Processor::getReferenceTrackName() const
{
    std::lock_guard<std::mutex> lock(refMutex);
    return refTrackName;
}
} // namespace NMeter

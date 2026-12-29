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

struct AudioProcessGuard
{
    std::atomic<bool>& flag;
    std::atomic<uint64_t>& epoch;
    AudioProcessGuard(std::atomic<bool>& f, std::atomic<uint64_t>& e) noexcept : flag(f), epoch(e)
    {
        flag.store(true, std::memory_order_seq_cst);
    }
    ~AudioProcessGuard() noexcept
    {
        flag.store(false, std::memory_order_release);
        epoch.fetch_add(1, std::memory_order_release);
    }
};

// Compute EBU Tech 3342 LRA (10th-95th percentile) from a 0.1-LU histogram [-70..+10 LUFS]
template <size_t N>
float computeLraFromHistogram(const std::array<uint32_t, N>& counts,
                              uint64_t totalBlocks,
                              double totalEnergy) noexcept
{
    if (totalBlocks < 2 || totalEnergy <= 1.0e-10)
        return 0.0f;

    const double ungatedEnergy = totalEnergy / static_cast<double>(totalBlocks);
    const float relGateLufs = energyToLufs(ungatedEnergy) - 20.0f;
    const int startBin = std::clamp(static_cast<int>(std::ceil((relGateLufs + 70.0f) * 10.0f)),
                                    0, static_cast<int>(N) - 1);

    uint64_t gatedCount = 0;
    for (size_t b = static_cast<size_t>(startBin); b < N; ++b)
        gatedCount += counts[b];

    if (gatedCount < 2)
        return 0.0f;

    const double targetLow  = 0.10 * static_cast<double>(gatedCount);
    const double targetHigh = 0.95 * static_cast<double>(gatedCount);

    auto findPercentileLufs = [&](double targetRank) -> float {
        uint64_t cum = 0;
        for (size_t b = static_cast<size_t>(startBin); b < N; ++b)
        {
            const uint32_t c = counts[b];
            if (c == 0)
                continue;
            const uint64_t nextCum = cum + c;
            if (static_cast<double>(nextCum) >= targetRank)
            {
                const double frac = (targetRank - static_cast<double>(cum)) / static_cast<double>(c);
                return -70.0f + (static_cast<float>(b) + static_cast<float>(std::clamp(frac, 0.0, 1.0))) * 0.1f;
            }
            cum = nextCum;
        }
        return -70.0f + static_cast<float>(N - 1) * 0.1f;
    };

    const float p10 = findPercentileLufs(targetLow);
    const float p95 = findPercentileLufs(targetHigh);
    return std::clamp(p95 - p10, 0.0f, 40.0f);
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
    smoothSideSpecDb.fill(-96.0f);
}

Processor::~Processor()
{
    refLoadGeneration.fetch_add(1, std::memory_order_acq_rel);
    refLoadPool.removeAllJobs(true, 4000);
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    const double newSr = std::max(8000.0, spec.sampleRate);
    sampleRate = newSr;
    samplesPer100ms = std::max(64, static_cast<int>(std::lround(sampleRate * 0.1)));

    kwLiveL.prepare(sampleRate);
    kwLiveR.prepare(sampleRate);
    kwRefRawL.prepare(sampleRate);
    kwRefRawR.prepare(sampleRate);
    kwRefMonL.prepare(sampleRate);
    kwRefMonR.prepare(sampleRate);

    crossoverL.setCrossovers(sampleRate, 200.0, 3000.0);
    crossoverR.setCrossovers(sampleRate, 200.0, 3000.0);

    smPower.reset(sampleRate, 0.010);
    for (auto& sm : smAuditionGain)
        sm.reset(sampleRate, 0.010);

    rmsCoeff     = std::exp(-1.0 / (0.300 * sampleRate));
    corrCoeff    = std::exp(-1.0 / (0.150 * sampleRate));
    tpDecayCoeff = std::exp(-1.0 / (0.450 * sampleRate));

    reset();

    // If a reference track is already loaded at a different sample rate, resample it off-thread
    if (const ReferenceTrack* curRef = activeRefTrack.load(std::memory_order_acquire))
    {
        if (std::abs(curRef->sampleRate - sampleRate) > 1.0)
            resampleCurrentRefForSampleRateAsync(sampleRate);
    }
}

void Processor::reset()
{
    kwLiveL.reset();
    kwLiveR.reset();
    kwRefRawL.reset();
    kwRefRawR.reset();
    kwRefMonL.reset();
    kwRefMonR.reset();
    crossoverL.reset();
    crossoverR.reset();
    firstBlockAfterReset = true;

    blockSampleCount = 0;
    liveBlockSumSq = 0.0;
    refRawBlockSumSq = 0.0;
    refMonBlockSumSq = 0.0;
    liveBlockEnergy.fill(0.0);
    refRawBlockEnergy.fill(0.0);
    refMonBlockEnergy.fill(0.0);
    blockWriteIdx = 0;
    liveBlocksFilled = 0;
    refBlocksFilled = 0;

    histCount.fill(0);
    histEnergySum.fill(0.0);
    histTotalBlocks = 0;
    histTotalEnergy = 0.0;
    liveIntegratedLufs = -70.0f;

    lraHistCount.fill(0);
    lraHistEnergySum.fill(0.0);
    lraTotalBlocks = 0;
    lraTotalEnergy = 0.0;
    liveLraLu = 0.0f;

    liveMomLufs = -70.0f;
    liveStLufs = -70.0f;
    refRawStLufs = -70.0f;
    refMonMomLufs = -70.0f;
    refMonStLufs = -70.0f;

    tpFirLiveL.reset();
    tpFirLiveR.reset();
    tpFirRefL.reset();
    tpFirRefR.reset();
    tpCurrentLiveL = tpCurrentLiveR = 0.0f;
    tpMaxLiveLin = 0.0f;
    tpBlockPeakLive = 0.0f;
    tpOverCountLive = 0;
    tpOverCooldownLive = 0;

    tpCurrentRefL = tpCurrentRefR = 0.0f;
    tpMaxRefLin = 0.0f;
    tpBlockPeakRef = 0.0f;
    tpOverCountRef = 0;
    tpOverCooldownRef = 0;

    rmsSqL = rmsSqR = 0.0;
    outRmsSqL = outRmsSqR = 0.0;
    corrLR = corrLL = corrRR = 0.0;
    corrMM = corrSS = 0.0;

    refPlayhead = 0;
    refCrossfade = 0.0;
    matchGainLinSmooth = 1.0;
    trackedMatchDeltaDb = 0.0;
    lockedMatchDeltaDb = 0.0;
    wasWantRef = false;
    wasTransportPlaying = false;
    expectedTransportPos = 0;

    fftRingMid.fill(0.0f);
    fftRingSide.fill(0.0f);
    fftWritePos.store(0, std::memory_order_relaxed);
    scopeRingL.fill(0.0f);
    scopeRingR.fill(0.0f);
    scopeWritePos.store(0, std::memory_order_relaxed);
    historyRing.fill({});
    historyWritePos.store(0, std::memory_order_relaxed);
    historyTotalWritten.store(0, std::memory_order_relaxed);

    smoothSpecDb.fill(-96.0f);
    peakHoldSpecDb.fill(-96.0f);
    smoothSideSpecDb.fill(-96.0f);

    outMomentaryLufs.store(-70.0f, std::memory_order_relaxed);
    outShortTermLufs.store(-70.0f, std::memory_order_relaxed);
    outIntegratedLufs.store(-70.0f, std::memory_order_relaxed);
    outLraLu.store(0.0f, std::memory_order_relaxed);
    outTruePeakL.store(-60.0f, std::memory_order_relaxed);
    outTruePeakR.store(-60.0f, std::memory_order_relaxed);
    outMaxTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    outTpOverCount.store(0, std::memory_order_relaxed);
    outRmsL.store(-60.0f, std::memory_order_relaxed);
    outRmsR.store(-60.0f, std::memory_order_relaxed);
    outMonRmsL.store(-60.0f, std::memory_order_relaxed);
    outMonRmsR.store(-60.0f, std::memory_order_relaxed);
    outPlrDb.store(0.0f, std::memory_order_relaxed);
    outCorrelation.store(1.0f, std::memory_order_relaxed);
    outBalance.store(0.0f, std::memory_order_relaxed);
    outStereoWidth.store(0.0f, std::memory_order_relaxed);
    outMatchDeltaDb.store(0.0f, std::memory_order_relaxed);
    outRefStLufs.store(-70.0f, std::memory_order_relaxed);
}

void Processor::resetMeters()
{
    resetRequested.store(true, std::memory_order_release);
    peakHoldSpecDb.fill(-96.0f);
}

void Processor::seekReference(float normPos) noexcept
{
    pendingSeekNorm.store(std::clamp(normPos, 0.0f, 1.0f), std::memory_order_release);
}

void Processor::setRefLoopA(float normPos) noexcept
{
    const float a = std::clamp(normPos, 0.0f, 0.99f);
    float b = refLoopEndNorm.load(std::memory_order_relaxed);
    if (b <= a + 0.01f)
        b = 1.0f;
    refLoopStartNorm.store(a, std::memory_order_relaxed);
    refLoopEndNorm.store(b, std::memory_order_relaxed);
    refLoopRegionActive.store(true, std::memory_order_release);
}

void Processor::setRefLoopB(float normPos) noexcept
{
    const float b = std::clamp(normPos, 0.01f, 1.0f);
    float a = refLoopStartNorm.load(std::memory_order_relaxed);
    if (a >= b - 0.01f)
        a = 0.0f;
    refLoopStartNorm.store(a, std::memory_order_relaxed);
    refLoopEndNorm.store(b, std::memory_order_relaxed);
    refLoopRegionActive.store(true, std::memory_order_release);
}

void Processor::setRefLoopRegion(float startNorm, float endNorm, bool active) noexcept
{
    const float a = std::clamp(startNorm, 0.0f, 0.99f);
    const float b = std::clamp(endNorm, std::min(1.0f, a + 0.01f), 1.0f);
    refLoopStartNorm.store(a, std::memory_order_relaxed);
    refLoopEndNorm.store(b, std::memory_order_relaxed);
    refLoopRegionActive.store(active && (b > a + 0.005f), std::memory_order_release);
}

void Processor::clearRefLoopRegion() noexcept
{
    refLoopStartNorm.store(0.0f, std::memory_order_relaxed);
    refLoopEndNorm.store(1.0f, std::memory_order_relaxed);
    refLoopRegionActive.store(false, std::memory_order_release);
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        const TransportInfo& transport)
{
    AudioProcessGuard guard(audioInProcess, audioProcessEpoch);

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
        liveIntegratedLufs = -70.0f;

        lraHistCount.fill(0);
        lraHistEnergySum.fill(0.0);
        lraTotalBlocks = 0;
        lraTotalEnergy = 0.0;
        liveLraLu = 0.0f;

        tpMaxLiveLin = 0.0f;
        tpOverCountLive = 0;
        tpOverCooldownLive = 0;

        tpMaxRefLin = 0.0f;
        tpOverCountRef = 0;
        tpOverCooldownRef = 0;

        historyRing.fill({});
        historyWritePos.store(0, std::memory_order_relaxed);
        historyTotalWritten.store(0, std::memory_order_relaxed);

        outIntegratedLufs.store(-70.0f, std::memory_order_relaxed);
        outLraLu.store(0.0f, std::memory_order_relaxed);
        outMaxTruePeakDb.store(-60.0f, std::memory_order_relaxed);
        outTpOverCount.store(0, std::memory_order_relaxed);
        outPlrDb.store(0.0f, std::memory_order_relaxed);
    }

    if (refResetRequested.exchange(false, std::memory_order_acquire))
    {
        refPlayhead = 0;
        kwRefRawL.reset();
        kwRefRawR.reset();
        kwRefMonL.reset();
        kwRefMonR.reset();
        refRawBlockSumSq = 0.0;
        refMonBlockSumSq = 0.0;
        refRawBlockEnergy.fill(0.0);
        refMonBlockEnergy.fill(0.0);
        refBlocksFilled = 0;
        refRawStLufs = -70.0f;
        refMonMomLufs = -70.0f;
        refMonStLufs = -70.0f;
        tpFirRefL.reset();
        tpFirRefR.reset();
        tpCurrentRefL = tpCurrentRefR = 0.0f;
        tpMaxRefLin = 0.0f;
        tpBlockPeakRef = 0.0f;
        tpOverCountRef = 0;
        tpOverCooldownRef = 0;
    }

    const bool powerOn     = nbundle::dsp::loadBool(state, params::power, true);
    const int auditionBand = std::clamp(nbundle::dsp::loadInt(state, params::auditionBand, 0), 0, params::kAuditionBandCount - 1);
    const bool refAbOn     = nbundle::dsp::loadBool(state, params::refAb, false);
    const bool refPlayOn   = nbundle::dsp::loadBool(state, params::refPlay, true);
    const bool refLoopOn   = nbundle::dsp::loadBool(state, params::refLoop, true);
    const bool refSyncOn   = nbundle::dsp::loadBool(state, params::refSync, false);
    const bool refMatchOn  = nbundle::dsp::loadBool(state, params::refMatch, true);
    const float refGainDb  = nbundle::dsp::loadFloat(state, params::refGain, 0.0f);
    const int tpCeilIdx    = std::clamp(nbundle::dsp::loadInt(state, params::tpCeiling, 0), 0, params::kTpCeilingCount - 1);
    const float tpCeilDb   = params::kTpCeilingValues[static_cast<size_t>(tpCeilIdx)];
    const float tpCeilLin  = static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(tpCeilDb)));
    const int overCooldownSamples = std::max(16, static_cast<int>(std::lround(sampleRate * 0.002))); // 2 ms rising-edge debounce

    const ReferenceTrack* ref = activeRefTrack.load(std::memory_order_acquire);
    const bool refAvailable = (ref != nullptr && ref->numSamples > 0);
    const bool wantRef = powerOn && refAbOn && refAvailable;

    // Handle pending UI seek
    const float seekNorm = pendingSeekNorm.exchange(-1.0f, std::memory_order_acquire);
    if (refAvailable && seekNorm >= 0.0f)
    {
        refPlayhead = std::clamp(static_cast<int64_t>(std::llround(static_cast<double>(seekNorm) * (ref->numSamples - 1))),
                                 int64_t(0), static_cast<int64_t>(ref->numSamples - 1));
    }

    // Compute Loop A/B sample bounds
    const bool loopRegActive = refLoopRegionActive.load(std::memory_order_relaxed);
    int64_t loopStart = 0;
    int64_t loopEnd = refAvailable ? static_cast<int64_t>(ref->numSamples) : 1;
    if (refAvailable && loopRegActive)
    {
        const float ls = std::clamp(refLoopStartNorm.load(std::memory_order_relaxed), 0.0f, 1.0f);
        const float le = std::clamp(refLoopEndNorm.load(std::memory_order_relaxed), 0.0f, 1.0f);
        if (le > ls + 0.005f)
        {
            loopStart = std::clamp(static_cast<int64_t>(std::llround(static_cast<double>(ls) * ref->numSamples)),
                                   int64_t(0), static_cast<int64_t>(ref->numSamples - 1));
            loopEnd   = std::clamp(static_cast<int64_t>(std::llround(static_cast<double>(le) * ref->numSamples)),
                                   loopStart + 1, static_cast<int64_t>(ref->numSamples));
        }
    }

    // DAW Transport Sync
    bool effectiveRefPlay = refPlayOn;
    if (refSyncOn && transport.valid)
    {
        effectiveRefPlay = transport.isPlaying;
        if (refAvailable && transport.isPlaying)
        {
            const bool startedNow = !wasTransportPlaying;
            const bool jumped = (std::llabs(transport.samplePosition - expectedTransportPos) > std::max<int64_t>(numSamples * 2, 1024));
            if (startedNow || jumped)
            {
                const int64_t regionLen = std::max<int64_t>(1, loopEnd - loopStart);
                if (refLoopOn)
                {
                    int64_t offset = transport.samplePosition % regionLen;
                    if (offset < 0)
                        offset += regionLen;
                    refPlayhead = loopStart + offset;
                }
                else
                {
                    refPlayhead = std::clamp(transport.samplePosition, int64_t(0), static_cast<int64_t>(ref->numSamples - 1));
                }
            }
        }
        wasTransportPlaying = transport.isPlaying;
        expectedTransportPos = transport.isPlaying ? (transport.samplePosition + numSamples) : transport.samplePosition;
    }
    else
    {
        wasTransportPlaying = false;
    }

    // Crossfade step (~15 ms)
    const double xfadeStep = 1.0 / std::max(1.0, 0.015 * sampleRate);

    // Real-time Reference Short-Term LUFS match (smoothed while live, locked smoothly on A/B toggle)
    if (wantRef && !wasWantRef)
        lockedMatchDeltaDb = trackedMatchDeltaDb;
    wasWantRef = wantRef;

    double matchDeltaDb = 0.0;
    if (refAvailable && refMatchOn)
    {
        const float refStTarget = (refBlocksFilled >= 4 && refRawStLufs > -55.0f) ? refRawStLufs : ref->integratedLufs;
        if (!wantRef)
        {
            if (liveStLufs > -55.0f)
            {
                const double desired = std::clamp(static_cast<double>(liveStLufs - refStTarget), -24.0, 24.0);
                const double blockSec = static_cast<double>(numSamples) / sampleRate;
                const double alpha = 1.0 - std::exp(-blockSec / 0.250);
                trackedMatchDeltaDb += alpha * (desired - trackedMatchDeltaDb);
            }
            matchDeltaDb = trackedMatchDeltaDb;
        }
        else
        {
            matchDeltaDb = lockedMatchDeltaDb;
        }
    }

    const double totalRefGainTarget = nbundle::dsp::dbToLin(static_cast<double>(refGainDb) + matchDeltaDb);
    const double matchSmoothCoeff = std::exp(-1.0 / (0.080 * sampleRate));

    const float pwrTarget = powerOn ? 1.0f : 0.0f;
    if (firstBlockAfterReset)
    {
        firstBlockAfterReset = false;
        smPower.setCurrentAndTargetValue(pwrTarget);
        for (int b = 0; b < NMeter::params::kAuditionBandCount; ++b)
            smAuditionGain[static_cast<size_t>(b)].setCurrentAndTargetValue(b == auditionBand ? 1.0f : 0.0f);
    }
    else
    {
        smPower.setTargetValue(pwrTarget);
        for (int b = 0; b < NMeter::params::kAuditionBandCount; ++b)
            smAuditionGain[static_cast<size_t>(b)].setTargetValue(b == auditionBand ? 1.0f : 0.0f);
    }
    bool auditionSmoothing = false;
    for (const auto& sm : smAuditionGain)
        if (sm.isSmoothing())
            auditionSmoothing = true;

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    uint32_t fftW = fftWritePos.load(std::memory_order_relaxed);
    uint32_t scopeW = scopeWritePos.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float liveL = chL[i];
        const float liveR = (chR != nullptr) ? chR[i] : liveL;

        // Always K-weight live mix (isolated from REF A/B)
        const double kwLL = kwLiveL.process(static_cast<double>(liveL));
        const double kwLR = kwLiveR.process(static_cast<double>(liveR));
        liveBlockSumSq += kwLL * kwLL + kwLR * kwLR;

        // Reference player sample fetch (raw pre-gain)
        float rawRefL = 0.0f;
        float rawRefR = 0.0f;
        if (refAvailable)
        {
            if (refPlayhead >= 0 && refPlayhead < ref->numSamples)
            {
                const size_t idx = static_cast<size_t>(refPlayhead);
                rawRefL = ref->left[idx];
                rawRefR = ref->right[idx];
            }
            if (effectiveRefPlay)
            {
                ++refPlayhead;
                if (refLoopOn)
                {
                    if (refPlayhead >= loopEnd)
                        refPlayhead = loopStart;
                }
                else if (refPlayhead >= ref->numSamples)
                {
                    // Stop cleanly at EOF (output 0.0f instead of holding final sample as DC offset)
                    refPlayhead = ref->numSamples;
                }
            }
        }

        // Smooth match/trim gain applied to reference
        matchGainLinSmooth = matchSmoothCoeff * matchGainLinSmooth + (1.0 - matchSmoothCoeff) * totalRefGainTarget;
        const float refL = rawRefL * static_cast<float>(matchGainLinSmooth);
        const float refR = rawRefR * static_cast<float>(matchGainLinSmooth);

        if (refAvailable)
        {
            const double kwRRL = kwRefRawL.process(static_cast<double>(rawRefL));
            const double kwRRR = kwRefRawR.process(static_cast<double>(rawRefR));
            refRawBlockSumSq += kwRRL * kwRRL + kwRRR * kwRRR;

            const double kwRML = kwRefMonL.process(static_cast<double>(refL));
            const double kwRMR = kwRefMonR.process(static_cast<double>(refR));
            refMonBlockSumSq += kwRML * kwRML + kwRMR * kwRMR;
        }

        // Crossfade between Live and Reference for monitoring output
        if (wantRef)
            refCrossfade = std::min(1.0, refCrossfade + xfadeStep);
        else
            refCrossfade = std::max(0.0, refCrossfade - xfadeStep);

        const float mixF = static_cast<float>(refCrossfade);
        const float srcL = liveL * (1.0f - mixF) + refL * mixF;
        const float srcR = liveR * (1.0f - mixF) + refR * mixF;

        const bool isLivePure = (!wantRef && refCrossfade < 0.05);
        const bool isMonitoringRefNow = (refCrossfade > 0.5 && refAvailable);

        // True ITU-R BS.1770-4 4x Polyphase FIR True Peak (isolated Live vs Ref)
        const float tpLiveL = static_cast<float>(tpFirLiveL.processSample(static_cast<double>(liveL)));
        const float tpLiveR = static_cast<float>(tpFirLiveR.processSample(static_cast<double>(liveR)));
        const float tpLiveInst = std::max(tpLiveL, tpLiveR);
        tpCurrentLiveL = std::max(tpLiveL, tpCurrentLiveL * static_cast<float>(tpDecayCoeff));
        tpCurrentLiveR = std::max(tpLiveR, tpCurrentLiveR * static_cast<float>(tpDecayCoeff));
        tpBlockPeakLive = std::max(tpBlockPeakLive, tpLiveInst);

        if (isLivePure)
        {
            tpMaxLiveLin = std::max(tpMaxLiveLin, tpLiveInst);
            if (tpLiveInst > tpCeilLin)
            {
                if (tpOverCooldownLive <= 0)
                    ++tpOverCountLive;
                tpOverCooldownLive = overCooldownSamples;
            }
            else if (tpOverCooldownLive > 0)
            {
                --tpOverCooldownLive;
            }
        }

        if (refAvailable)
        {
            const float tpRefL = static_cast<float>(tpFirRefL.processSample(static_cast<double>(refL)));
            const float tpRefR = static_cast<float>(tpFirRefR.processSample(static_cast<double>(refR)));
            const float tpRefInst = std::max(tpRefL, tpRefR);
            tpCurrentRefL = std::max(tpRefL, tpCurrentRefL * static_cast<float>(tpDecayCoeff));
            tpCurrentRefR = std::max(tpRefR, tpCurrentRefR * static_cast<float>(tpDecayCoeff));
            tpBlockPeakRef = std::max(tpBlockPeakRef, tpRefInst);

            if (isMonitoringRefNow)
            {
                tpMaxRefLin = std::max(tpMaxRefLin, tpRefInst);
                if (tpRefInst > tpCeilLin)
                {
                    if (tpOverCooldownRef <= 0)
                        ++tpOverCountRef;
                    tpOverCooldownRef = overCooldownSamples;
                }
                else if (tpOverCooldownRef > 0)
                {
                    --tpOverCooldownRef;
                }
            }
        }

        // 100 ms loudness block evaluation
        ++blockSampleCount;
        if (blockSampleCount >= samplesPer100ms)
        {
            const double invN = 1.0 / static_cast<double>(blockSampleCount);
            const double eLive   = liveBlockSumSq * invN;
            const double eRefRaw = refRawBlockSumSq * invN;
            const double eRefMon = refMonBlockSumSq * invN;
            liveBlockSumSq = 0.0;
            refRawBlockSumSq = 0.0;
            refMonBlockSumSq = 0.0;
            blockSampleCount = 0;

            liveBlockEnergy[static_cast<size_t>(blockWriteIdx)] = eLive;
            if (refAvailable)
            {
                refRawBlockEnergy[static_cast<size_t>(blockWriteIdx)] = eRefRaw;
                refMonBlockEnergy[static_cast<size_t>(blockWriteIdx)] = eRefMon;
                refBlocksFilled = std::min(kShortTermBlocks, refBlocksFilled + 1);
            }
            blockWriteIdx = (blockWriteIdx + 1) % kShortTermBlocks;
            liveBlocksFilled = std::min(kShortTermBlocks, liveBlocksFilled + 1);

            // Live Momentary (400 ms = 4 blocks)
            const int mCount = std::min(4, liveBlocksFilled);
            double mSumLive = 0.0;
            for (int k = 0; k < mCount; ++k)
            {
                const int idx = (blockWriteIdx - 1 - k + kShortTermBlocks) % kShortTermBlocks;
                mSumLive += liveBlockEnergy[static_cast<size_t>(idx)];
            }
            const double mEnergyLive = (mCount > 0) ? (mSumLive / static_cast<double>(mCount)) : 0.0;
            liveMomLufs = energyToLufs(mEnergyLive);

            // Live Short-Term (3.0 s = 30 blocks: always divide by full 3.0s window per EBU Tech 3341)
            double sSumLive = 0.0;
            for (int k = 0; k < liveBlocksFilled; ++k)
                sSumLive += liveBlockEnergy[static_cast<size_t>(k)];
            const double sEnergyLive = sSumLive / static_cast<double>(kShortTermBlocks);
            liveStLufs = energyToLufs(sEnergyLive);

            // Live BS.1770-4 Integrated + EBU R128 LRA: ONLY accumulate when monitoring live mix (never polluted by REF)
            if (isLivePure)
            {
                if (liveBlocksFilled >= 4 && liveMomLufs > -70.0f)
                {
                    const int bin = std::clamp(static_cast<int>(std::floor((liveMomLufs + 70.0f) * 10.0f)), 0, kHistBins - 1);
                    histCount[static_cast<size_t>(bin)] += 1;
                    histEnergySum[static_cast<size_t>(bin)] += mEnergyLive;
                    histTotalBlocks += 1;
                    histTotalEnergy += mEnergyLive;

                    const double ungatedEnergy = histTotalEnergy / static_cast<double>(histTotalBlocks);
                    const float relGateLufs = energyToLufs(ungatedEnergy) - 10.0f;
                    // Use ceil so blocks strictly below -10.0 LU relative gate are excluded
                    const int startBin = std::clamp(static_cast<int>(std::ceil((relGateLufs + 70.0f) * 10.0f)), 0, kHistBins - 1);

                    uint64_t gatedCount = 0;
                    double gatedEnergy = 0.0;
                    for (int b = startBin; b < kHistBins; ++b)
                    {
                        gatedCount += histCount[static_cast<size_t>(b)];
                        gatedEnergy += histEnergySum[static_cast<size_t>(b)];
                    }
                    liveIntegratedLufs = (gatedCount > 0)
                                             ? energyToLufs(gatedEnergy / static_cast<double>(gatedCount))
                                             : -70.0f;
                }

                if (liveBlocksFilled >= kShortTermBlocks && liveStLufs > -70.0f)
                {
                    const int lraBin = std::clamp(static_cast<int>(std::floor((liveStLufs + 70.0f) * 10.0f)), 0, kHistBins - 1);
                    lraHistCount[static_cast<size_t>(lraBin)] += 1;
                    lraHistEnergySum[static_cast<size_t>(lraBin)] += sEnergyLive;
                    lraTotalBlocks += 1;
                    lraTotalEnergy += sEnergyLive;
                    liveLraLu = computeLraFromHistogram(lraHistCount, lraTotalBlocks, lraTotalEnergy);
                }
            }

            // Reference Momentary & Short-Term (raw for matching, monitored for display)
            if (refAvailable && refBlocksFilled > 0)
            {
                const int rmCount = std::min(4, refBlocksFilled);
                double mSumRefMon = 0.0;
                for (int k = 0; k < rmCount; ++k)
                {
                    const int idx = (blockWriteIdx - 1 - k + kShortTermBlocks) % kShortTermBlocks;
                    mSumRefMon += refMonBlockEnergy[static_cast<size_t>(idx)];
                }
                refMonMomLufs = energyToLufs(mSumRefMon / static_cast<double>(rmCount));

                double sSumRefRaw = 0.0;
                double sSumRefMon = 0.0;
                for (int k = 0; k < refBlocksFilled; ++k)
                {
                    const int idx = (blockWriteIdx - 1 - k + kShortTermBlocks) % kShortTermBlocks;
                    sSumRefRaw += refRawBlockEnergy[static_cast<size_t>(idx)];
                    sSumRefMon += refMonBlockEnergy[static_cast<size_t>(idx)];
                }
                refRawStLufs = energyToLufs(sSumRefRaw / static_cast<double>(kShortTermBlocks));
                refMonStLufs = energyToLufs(sSumRefMon / static_cast<double>(kShortTermBlocks));
            }

            // Push 100 ms history point for OLED Loudness/TP History view
            HistoryPoint hp;
            if (isMonitoringRefNow)
            {
                hp.momentaryLufs = refMonMomLufs;
                hp.shortTermLufs = refMonStLufs;
                hp.truePeakDb    = linToDbSafe(tpBlockPeakRef);
            }
            else
            {
                hp.momentaryLufs = liveMomLufs;
                hp.shortTermLufs = liveStLufs;
                hp.truePeakDb    = linToDbSafe(tpBlockPeakLive);
            }
            tpBlockPeakLive = 0.0f;
            tpBlockPeakRef  = 0.0f;

            const uint32_t hw = historyWritePos.load(std::memory_order_relaxed);
            historyRing[hw & (kHistoryRingSize - 1)] = hp;
            historyWritePos.store(hw + 1, std::memory_order_release);
            historyTotalWritten.fetch_add(1, std::memory_order_relaxed);
        }

        // RMS & Correlation (follows monitored source)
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

        // Push to lock-free 4096-pt Mid/Side FFT & Goniometer ring buffers
        const uint32_t fIdx = fftW & (kFftRingSize - 1);
        fftRingMid[fIdx]  = static_cast<float>(mid);
        fftRingSide[fIdx] = static_cast<float>(side);
        ++fftW;

        scopeRingL[scopeW & (kScopeRingSize - 1)] = srcL;
        scopeRingR[scopeW & (kScopeRingSize - 1)] = srcR;
        ++scopeW;

        // Keep LR4 3-band crossover continuously warm & crossfade auditionBand / powerOn cleanly
        double loL = 0.0, miL = 0.0, hiL = 0.0;
        double loR = 0.0, miR = 0.0, hiR = 0.0;
        crossoverL.process(dL, loL, miL, hiL);
        crossoverR.process(dR, loR, miR, hiR);

        const float monoS = 0.5f * (srcL + srcR);
        const float sideS = 0.5f * (srcL - srcR);
        const float pwr = smPower.getNextValue();

        float audL = srcL;
        float audR = srcR;
        if (!auditionSmoothing)
        {
            switch (auditionBand)
            {
                case 1: audL = static_cast<float>(loL); audR = static_cast<float>(loR); break;
                case 2: audL = static_cast<float>(miL); audR = static_cast<float>(miR); break;
                case 3: audL = static_cast<float>(hiL); audR = static_cast<float>(hiR); break;
                case 4: audL = monoS; audR = monoS; break;
                case 5: audL = sideS; audR = -sideS; break;
                default: break;
            }
        }
        else
        {
            const float g0 = smAuditionGain[0].getNextValue();
            const float g1 = smAuditionGain[1].getNextValue();
            const float g2 = smAuditionGain[2].getNextValue();
            const float g3 = smAuditionGain[3].getNextValue();
            const float g4 = smAuditionGain[4].getNextValue();
            const float g5 = smAuditionGain[5].getNextValue();
            audL = g0 * srcL + g1 * static_cast<float>(loL) + g2 * static_cast<float>(miL)
                 + g3 * static_cast<float>(hiL) + g4 * monoS + g5 * sideS;
            audR = g0 * srcR + g1 * static_cast<float>(loR) + g2 * static_cast<float>(miR)
                 + g3 * static_cast<float>(hiR) + g4 * monoS - g5 * sideS;
        }

        const float outL = liveL + pwr * (audL - liveL);
        const float outR = liveR + pwr * (audR - liveR);

        outRmsSqL = rmsCoeff * outRmsSqL + (1.0 - rmsCoeff) * (static_cast<double>(outL) * outL);
        outRmsSqR = rmsCoeff * outRmsSqR + (1.0 - rmsCoeff) * (static_cast<double>(outR) * outR);

        chL[i] = outL;
        if (chR != nullptr)
            chR[i] = outR;
    }

    fftWritePos.store(fftW, std::memory_order_release);
    scopeWritePos.store(scopeW, std::memory_order_release);

    // Publish atomic telemetry (isolated Live vs Ref)
    const bool monitoringRef = (refCrossfade > 0.5 && refAvailable);

    const float pubMom  = monitoringRef ? refMonMomLufs : liveMomLufs;
    const float pubSt   = monitoringRef ? refMonStLufs  : liveStLufs;
    const float pubInt  = monitoringRef ? ref->integratedLufs : liveIntegratedLufs;
    const float pubLra  = monitoringRef ? ref->lraLu : liveLraLu;
    const float tpDbL   = linToDbSafe(monitoringRef ? tpCurrentRefL : tpCurrentLiveL);
    const float tpDbR   = linToDbSafe(monitoringRef ? tpCurrentRefR : tpCurrentLiveR);
    const float maxTpDb = linToDbSafe(monitoringRef ? tpMaxRefLin : tpMaxLiveLin);
    const uint32_t overs = monitoringRef ? tpOverCountRef : tpOverCountLive;

    float plr = 0.0f;
    if (pubInt > -65.0f && maxTpDb > -59.0f)
        plr = std::clamp(maxTpDb - pubInt, 0.0f, 36.0f);
    else if (pubSt > -65.0f && std::max(tpDbL, tpDbR) > -59.0f)
        plr = std::clamp(std::max(tpDbL, tpDbR) - pubSt, 0.0f, 36.0f);

    const double denom = std::sqrt(std::max(1.0e-14, corrLL * corrRR));
    const float corr = (denom > 1.0e-7) ? static_cast<float>(std::clamp(corrLR / denom, -1.0, 1.0)) : 1.0f;

    const double rL = std::sqrt(std::max(0.0, rmsSqL));
    const double rR = std::sqrt(std::max(0.0, rmsSqR));
    const float bal = static_cast<float>(std::clamp((rR - rL) / (rR + rL + 1.0e-9), -1.0, 1.0));
    const float width = static_cast<float>(std::clamp(corrSS / (corrMM + corrSS + 1.0e-12), 0.0, 1.0));

    outMomentaryLufs.store(pubMom, std::memory_order_relaxed);
    outShortTermLufs.store(pubSt, std::memory_order_relaxed);
    outIntegratedLufs.store(pubInt, std::memory_order_relaxed);
    outLraLu.store(pubLra, std::memory_order_relaxed);
    outTruePeakL.store(tpDbL, std::memory_order_relaxed);
    outTruePeakR.store(tpDbR, std::memory_order_relaxed);
    outMaxTruePeakDb.store(maxTpDb, std::memory_order_relaxed);
    outTpOverCount.store(overs, std::memory_order_relaxed);
    outTpCeilingDb.store(tpCeilDb, std::memory_order_relaxed);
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
    outMonitoringRef.store(monitoringRef, std::memory_order_relaxed);

    if (refAvailable)
    {
        outRefLufs.store(ref->integratedLufs, std::memory_order_relaxed);
        outRefStLufs.store((refBlocksFilled >= 4 && refRawStLufs > -55.0f) ? refRawStLufs : ref->integratedLufs,
                           std::memory_order_relaxed);
        outRefProgress.store(static_cast<float>(std::min<int64_t>(refPlayhead, ref->numSamples))
                                 / static_cast<float>(std::max(1, ref->numSamples)),
                             std::memory_order_relaxed);
    }
    else
    {
        outRefStLufs.store(-70.0f, std::memory_order_relaxed);
        outRefProgress.store(0.0f, std::memory_order_relaxed);
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.momentaryLufs       = outMomentaryLufs.load(std::memory_order_relaxed);
    m.shortTermLufs       = outShortTermLufs.load(std::memory_order_relaxed);
    m.integratedLufs      = outIntegratedLufs.load(std::memory_order_relaxed);
    m.lraLu               = outLraLu.load(std::memory_order_relaxed);
    m.truePeakL           = outTruePeakL.load(std::memory_order_relaxed);
    m.truePeakR           = outTruePeakR.load(std::memory_order_relaxed);
    m.maxTruePeakDb       = outMaxTruePeakDb.load(std::memory_order_relaxed);
    m.tpOverCount         = outTpOverCount.load(std::memory_order_relaxed);
    m.tpCeilingDb         = outTpCeilingDb.load(std::memory_order_relaxed);
    m.rmsL                = outRmsL.load(std::memory_order_relaxed);
    m.rmsR                = outRmsR.load(std::memory_order_relaxed);
    m.outRmsL             = outMonRmsL.load(std::memory_order_relaxed);
    m.outRmsR             = outMonRmsR.load(std::memory_order_relaxed);
    m.plrDb               = outPlrDb.load(std::memory_order_relaxed);
    m.correlation         = outCorrelation.load(std::memory_order_relaxed);
    m.balance             = outBalance.load(std::memory_order_relaxed);
    m.stereoWidth         = outStereoWidth.load(std::memory_order_relaxed);
    m.matchDeltaDb        = outMatchDeltaDb.load(std::memory_order_relaxed);
    m.refProgress         = outRefProgress.load(std::memory_order_relaxed);
    m.refLufs             = outRefLufs.load(std::memory_order_relaxed);
    m.refShortTermLufs    = outRefStLufs.load(std::memory_order_relaxed);
    m.refLoopStart        = refLoopStartNorm.load(std::memory_order_relaxed);
    m.refLoopEnd          = refLoopEndNorm.load(std::memory_order_relaxed);
    m.refLoopRegionActive = refLoopRegionActive.load(std::memory_order_relaxed);
    m.refLoaded           = outRefLoaded.load(std::memory_order_relaxed);
    m.monitoringRef       = outMonitoringRef.load(std::memory_order_relaxed);
    return m;
}

void Processor::pullVisualData(VisualSnapshot& out,
                               float slopeDbPerOct,
                               int speedIdx,
                               bool peakHoldOn,
                               bool computeSide)
{
    pruneRetiredRefTracks();
    out.sampleRate = sampleRate;

    const float attackAlpha  = (speedIdx == 0) ? 0.65f : (speedIdx == 2 ? 0.25f : 0.45f);
    const float releaseAlpha = (speedIdx == 0) ? 0.35f : (speedIdx == 2 ? 0.08f : 0.18f);
    const float peakDecayDb  = (speedIdx == 0) ? 0.35f : (speedIdx == 2 ? 0.08f : 0.16f);

    // Hann window coherent gain is 0.5 -> scale by 4 / N for 0 dBFS sine ~= 0 dB
    const float normScale = 4.0f / static_cast<float>(kFftSize);
    const double binHz = sampleRate / static_cast<double>(kFftSize);

    // 1) Read latest 4096 samples from lock-free Mid FFT ring buffer
    const uint32_t wPos = fftWritePos.load(std::memory_order_acquire);
    const uint32_t start = wPos - static_cast<uint32_t>(kFftSize);
    fftBuffer.fill(0.0f);
    for (int i = 0; i < kFftSize; ++i)
    {
        const float s = fftRingMid[(start + static_cast<uint32_t>(i)) & (kFftRingSize - 1)];
        fftBuffer[static_cast<size_t>(i)] = s * hannWindow[static_cast<size_t>(i)];
    }

    fft.performFrequencyOnlyForwardTransform(fftBuffer.data());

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

    // 1b) Optional Side 4096-pt FFT for M/S spectrum overlay
    out.hasSideSpectrum = computeSide;
    if (computeSide)
    {
        fftBuffer.fill(0.0f);
        for (int i = 0; i < kFftSize; ++i)
        {
            const float s = fftRingSide[(start + static_cast<uint32_t>(i)) & (kFftRingSize - 1)];
            fftBuffer[static_cast<size_t>(i)] = s * hannWindow[static_cast<size_t>(i)];
        }
        fft.performFrequencyOnlyForwardTransform(fftBuffer.data());

        for (int b = 0; b < kSpectrumBins; ++b)
        {
            const float mag = fftBuffer[static_cast<size_t>(b)] * normScale;
            const float rawDb = (mag > 1.0e-6f) ? (20.0f * std::log10(mag)) : -96.0f;
            const double freq = std::max(20.0, static_cast<double>(b) * binHz);
            const float tiltDb = slopeDbPerOct * static_cast<float>(std::log2(freq / 1000.0));
            const float tiltedDb = std::clamp(rawDb + tiltDb, -96.0f, 6.0f);

            float& sm = smoothSideSpecDb[static_cast<size_t>(b)];
            const float a = (tiltedDb > sm) ? attackAlpha : releaseAlpha;
            sm += a * (tiltedDb - sm);
            out.sideDb[static_cast<size_t>(b)] = sm;
        }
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

    // 4) Read latest scrolling Loudness & True Peak history (up to kHistoryPoints)
    const uint32_t hPos = historyWritePos.load(std::memory_order_acquire);
    const uint32_t hTot = historyTotalWritten.load(std::memory_order_relaxed);
    const int count = static_cast<int>(std::min<uint32_t>(hTot, static_cast<uint32_t>(kHistoryPoints)));
    out.historyCount = count;
    const uint32_t hStart = hPos - static_cast<uint32_t>(count);
    for (int i = 0; i < count; ++i)
    {
        const uint32_t idx = (hStart + static_cast<uint32_t>(i)) & (kHistoryRingSize - 1);
        out.history[static_cast<size_t>(i)] = historyRing[idx];
    }
}

void Processor::analyzeReferenceTrack(ReferenceTrack& track)
{
    if (track.numSamples <= 0)
        return;

    // 1) Compute BS.1770-4 gated integrated LUFS and EBU R128 LRA of the reference track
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

    // EBU R128 LRA for reference track (3.0 s = 30 blocks)
    std::array<uint32_t, kHistBins> refLraCounts {};
    uint64_t refLraTotal = 0;
    double refLraEnergy = 0.0;
    if (block100ms.size() >= static_cast<size_t>(kShortTermBlocks))
    {
        double winSum = 0.0;
        for (size_t i = 0; i < static_cast<size_t>(kShortTermBlocks); ++i)
            winSum += block100ms[i];

        for (size_t i = static_cast<size_t>(kShortTermBlocks) - 1; i < block100ms.size(); ++i)
        {
            if (i >= static_cast<size_t>(kShortTermBlocks))
                winSum += block100ms[i] - block100ms[i - static_cast<size_t>(kShortTermBlocks)];
            const double e3s = winSum / static_cast<double>(kShortTermBlocks);
            const float stLufs = energyToLufs(e3s);
            if (stLufs > -70.0f)
            {
                const int b = std::clamp(static_cast<int>(std::floor((stLufs + 70.0f) * 10.0f)), 0, kHistBins - 1);
                refLraCounts[static_cast<size_t>(b)] += 1;
                refLraTotal += 1;
                refLraEnergy += e3s;
            }
        }
    }
    track.lraLu = computeLraFromHistogram(refLraCounts, refLraTotal, refLraEnergy);

    // 2) Compute average 4096-pt Hann FFT spectrum across the reference track (up to 64 evenly spaced frames)
    juce::dsp::FFT refFft(kFftOrder);
    std::vector<float> win(static_cast<size_t>(kFftSize), 0.0f);
    for (int i = 0; i < kFftSize; ++i)
        win[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(kFftSize - 1)));

    std::vector<double> magSqSum(static_cast<size_t>(kSpectrumBins), 0.0);
    std::vector<float> buf(static_cast<size_t>(kFftSize * 2), 0.0f);
    const int maxFrames = 64;
    const int available = std::max(1, track.numSamples - kFftSize);
    const int stride = std::max(kFftSize / 2, available / maxFrames);
    int frameCount = 0;
    const float normScale = 4.0f / static_cast<float>(kFftSize);

    for (int pos = 0; pos + kFftSize <= track.numSamples && frameCount < maxFrames; pos += stride)
    {
        std::fill(buf.begin(), buf.end(), 0.0f);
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

void Processor::pruneRetiredRefTracks()
{
    std::lock_guard<std::mutex> lock(refMutex);
    if (retiredRefTracks.empty())
        return;

    const bool inAudio = audioInProcess.load(std::memory_order_acquire);
    const uint64_t curEpoch = audioProcessEpoch.load(std::memory_order_acquire);

    retiredRefTracks.erase(
        std::remove_if(retiredRefTracks.begin(), retiredRefTracks.end(),
                       [inAudio, curEpoch](const RetiredRef& r) {
                           return !inAudio || curEpoch > r.retireEpoch;
                       }),
        retiredRefTracks.end());
}

bool Processor::loadReferenceBuffer(const juce::String& trackName,
                                    const juce::AudioBuffer<float>& source,
                                    double sourceSampleRate,
                                    bool resetLoopRegion,
                                    const juce::String& filePath)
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
        // Pad input buffers with +16 trailing zero samples so LagrangeInterpolator never over-reads heap memory!
        std::vector<float> padL(static_cast<size_t>(srcN + 16), 0.0f);
        std::vector<float> padR(static_cast<size_t>(srcN + 16), 0.0f);
        std::copy(srcL, srcL + srcN, padL.begin());
        std::copy(srcR, srcR + srcN, padR.begin());

        juce::LagrangeInterpolator interpL, interpR;
        interpL.reset();
        interpR.reset();
        interpL.process(ratio, padL.data(), track->left.data(), dstN);
        interpR.process(ratio, padR.data(), track->right.data(), dstN);
    }

    analyzeReferenceTrack(*track);

    const ReferenceTrack* rawPtr = track.get();
    {
        std::lock_guard<std::mutex> lock(refMutex);
        activeRefTrack.store(rawPtr, std::memory_order_seq_cst);
        if (currentOwnedRef != nullptr)
        {
            RetiredRef ret;
            ret.track = std::move(currentOwnedRef);
            ret.retireEpoch = audioProcessEpoch.load(std::memory_order_acquire);
            retiredRefTracks.push_back(std::move(ret));
        }
        currentOwnedRef = std::move(track);
        refTrackName = trackName;
        refFilePath = filePath;
    }

    if (resetLoopRegion)
        clearRefLoopRegion();
    refResetRequested.store(true, std::memory_order_release);
    outRefLoaded.store(true, std::memory_order_relaxed);
    outRefLufs.store(rawPtr->integratedLufs, std::memory_order_relaxed);
    outRefStLufs.store(rawPtr->integratedLufs, std::memory_order_relaxed);

    pruneRetiredRefTracks();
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

    return loadReferenceBuffer(file.getFileName(), temp, reader->sampleRate, true, file.getFullPathName());
}

void Processor::loadReferenceFileAsync(const juce::File& file,
                                       float preserveLoopStart,
                                       float preserveLoopEnd,
                                       bool preserveLoopActive)
{
    const uint64_t gen = refLoadGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
    refLoadPool.addJob([this, file, gen, preserveLoopStart, preserveLoopEnd, preserveLoopActive]()
    {
        if (refLoadGeneration.load(std::memory_order_acquire) != gen)
            return;
        if (!file.existsAsFile())
            return;

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
        if (reader == nullptr)
            return;

        const int64_t maxSamples = static_cast<int64_t>(reader->sampleRate * 720.0);
        const int numSamples = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, maxSamples));
        if (numSamples <= 0)
            return;

        const int numCh = std::min(2, static_cast<int>(reader->numChannels));
        juce::AudioBuffer<float> temp(numCh, numSamples);
        reader->read(&temp, 0, numSamples, 0, true, numCh > 1);

        if (refLoadGeneration.load(std::memory_order_acquire) != gen)
            return;

        if (loadReferenceBuffer(file.getFileName(), temp, reader->sampleRate, !preserveLoopActive, file.getFullPathName()))
        {
            if (preserveLoopActive)
                setRefLoopRegion(preserveLoopStart, preserveLoopEnd, true);
        }
    });
}

void Processor::resampleCurrentRefForSampleRateAsync(double targetSr)
{
    juce::String pathCopy;
    juce::String nameCopy;
    std::vector<float> srcLCopy, srcRCopy;
    double oldSr = 48000.0;
    {
        std::lock_guard<std::mutex> lock(refMutex);
        if (!currentOwnedRef || currentOwnedRef->numSamples <= 0)
            return;
        if (std::abs(currentOwnedRef->sampleRate - targetSr) <= 1.0)
            return;
        pathCopy = refFilePath;
        nameCopy = currentOwnedRef->name;
        oldSr    = currentOwnedRef->sampleRate;
        if (pathCopy.isEmpty())
        {
            srcLCopy = currentOwnedRef->left;
            srcRCopy = currentOwnedRef->right;
        }
    }

    const float ls = refLoopStartNorm.load(std::memory_order_relaxed);
    const float le = refLoopEndNorm.load(std::memory_order_relaxed);
    const bool  la = refLoopRegionActive.load(std::memory_order_relaxed);

    if (pathCopy.isNotEmpty() && juce::File(pathCopy).existsAsFile())
    {
        loadReferenceFileAsync(juce::File(pathCopy), ls, le, la);
        return;
    }

    if (srcLCopy.empty())
        return;

    const uint64_t gen = refLoadGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
    refLoadPool.addJob([this, gen, nameCopy, oldSr, ls, le, la,
                        lBuf = std::move(srcLCopy), rBuf = std::move(srcRCopy)]()
    {
        if (refLoadGeneration.load(std::memory_order_acquire) != gen)
            return;
        const int n = static_cast<int>(lBuf.size());
        juce::AudioBuffer<float> tmp(2, n);
        std::copy(lBuf.begin(), lBuf.end(), tmp.getWritePointer(0));
        std::copy(rBuf.begin(), rBuf.end(), tmp.getWritePointer(1));
        if (loadReferenceBuffer(nameCopy, tmp, oldSr, !la, {}))
        {
            if (la)
                setRefLoopRegion(ls, le, true);
        }
    });
}

void Processor::clearReferenceTrack()
{
    refLoadGeneration.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard<std::mutex> lock(refMutex);
        activeRefTrack.store(nullptr, std::memory_order_seq_cst);
        if (currentOwnedRef != nullptr)
        {
            RetiredRef ret;
            ret.track = std::move(currentOwnedRef);
            ret.retireEpoch = audioProcessEpoch.load(std::memory_order_acquire);
            retiredRefTracks.push_back(std::move(ret));
        }
        refTrackName.clear();
        refFilePath.clear();
    }
    clearRefLoopRegion();
    outRefLoaded.store(false, std::memory_order_relaxed);
    pruneRetiredRefTracks();
}

juce::String Processor::getReferenceTrackName() const
{
    std::lock_guard<std::mutex> lock(refMutex);
    return refTrackName;
}

juce::String Processor::getReferenceFilePath() const
{
    std::lock_guard<std::mutex> lock(refMutex);
    return refFilePath;
}

Processor::ComplianceReport Processor::evaluateCompliance(LoudnessTarget target,
                                                          float customLufs,
                                                          float customTpDb) const noexcept
{
    ComplianceReport r;
    switch (target)
    {
        case LoudnessTarget::Spotify:    r.targetLufs = -14.0f; r.targetTruePeakDb = -1.0f; break;
        case LoudnessTarget::AppleMusic: r.targetLufs = -16.0f; r.targetTruePeakDb = -1.0f; break;
        case LoudnessTarget::YouTube:    r.targetLufs = -14.0f; r.targetTruePeakDb = -1.0f; break;
        case LoudnessTarget::Tidal:      r.targetLufs = -14.0f; r.targetTruePeakDb = -1.0f; break;
        case LoudnessTarget::Club:       r.targetLufs =  -8.0f; r.targetTruePeakDb = -0.3f; break;
        case LoudnessTarget::EbuR128:    r.targetLufs = -23.0f; r.targetTruePeakDb = -1.0f; break;
        case LoudnessTarget::AtscA85:    r.targetLufs = -24.0f; r.targetTruePeakDb = -2.0f; break;
        case LoudnessTarget::Custom:
        default:                         r.targetLufs = customLufs; r.targetTruePeakDb = customTpDb; break;
    }

    r.measuredLufs = outIntegratedLufs.load(std::memory_order_relaxed);
    r.measuredTruePeakDb = outMaxTruePeakDb.load(std::memory_order_relaxed);
    r.loudnessDeltaDb = r.measuredLufs - r.targetLufs;
    r.platformTurnDownDb = (r.loudnessDeltaDb > 0.0f) ? -r.loudnessDeltaDb : 0.0f;
    r.lufsPass = (r.measuredLufs > -69.0f) && (std::abs(r.loudnessDeltaDb) <= 1.0f);
    r.truePeakPass = (r.measuredTruePeakDb <= r.targetTruePeakDb + 0.05f);
    return r;
}

juce::String Processor::exportHistoryCsv() const
{
    const uint32_t total = historyTotalWritten.load(std::memory_order_acquire);
    const uint32_t hw = historyWritePos.load(std::memory_order_acquire);
    const int count = static_cast<int>(std::min<uint32_t>(total, static_cast<uint32_t>(kHistoryPoints)));

    juce::String csv;
    csv.preallocateBytes(static_cast<size_t>(count * 40 + 64));
    csv << "Time_Sec,Momentary_LUFS,ShortTerm_LUFS,TruePeak_dBTP\n";
    for (int i = 0; i < count; ++i)
    {
        const uint32_t idx = (hw - static_cast<uint32_t>(count) + static_cast<uint32_t>(i)) & (kHistoryRingSize - 1u);
        const auto& hp = historyRing[idx];
        csv << juce::String(static_cast<double>(i) * 0.1, 1) << ","
            << juce::String(hp.momentaryLufs, 2) << ","
            << juce::String(hp.shortTermLufs, 2) << ","
            << juce::String(hp.truePeakDb, 2) << "\n";
    }
    return csv;
}
} // namespace NMeter

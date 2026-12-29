#include "NMBCompProcessor.h"
#include <algorithm>
#include <cmath>

namespace NMBComp
{
namespace
{
inline double smoothstep(double edge0, double edge1, double x) noexcept
{
    const double t = std::clamp((x - edge0) / std::max(1.0e-9, edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline void sanitizeCrossovers(double sr, double& f1, double& f2, double& f3) noexcept
{
    const double nyqLimit = std::min(14000.0, sr * 0.42);
    f1 = std::clamp(f1, 40.0, std::min(500.0, nyqLimit * 0.25));
    f2 = std::clamp(f2, std::max(250.0, f1 * 1.25), std::min(3500.0, nyqLimit * 0.55));
    f3 = std::clamp(f3, std::max(1500.0, f2 * 1.25), nyqLimit);
}
} // namespace

void Processor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    pPower.bind(apvts, params::kPower, 1.0f);
    pPhaseMode.bind(apvts, params::kPhaseMode, 0.0f);
    pXover1.bind(apvts, params::kXover1, 140.0f);
    pXover2.bind(apvts, params::kXover2, 1000.0f);
    pXover3.bind(apvts, params::kXover3, 5500.0f);
    pOtt.bind(apvts, params::kOtt, 0.0f);
    pAutoRel.bind(apvts, params::kAutoRel, 1.0f);
    pLookahead.bind(apvts, params::kLookahead, 0.0f);
    pStereoLink.bind(apvts, params::kStereoLink, 100.0f);
    pExtSc.bind(apvts, params::kExtSc, 0.0f);
    pMix.bind(apvts, params::kMix, 100.0f);
    pAutoGain.bind(apvts, params::kAutoGain, 0.0f);
    pInGain.bind(apvts, params::kInGain, 0.0f);
    pOutGain.bind(apvts, params::kOutGain, 0.0f);
    pDelta.bind(apvts, params::kDelta, 0.0f);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        const auto& ids = params::kBandIds[static_cast<size_t>(b)];
        auto& pb = pBands[static_cast<size_t>(b)];
        pb.thresh.bind(apvts, ids.thresh, -18.0f);
        pb.ratio.bind(apvts, ids.ratio, 2.5f);
        pb.knee.bind(apvts, ids.knee, 6.0f);
        pb.range.bind(apvts, ids.range, 18.0f);
        pb.upThresh.bind(apvts, ids.upThresh, -36.0f);
        pb.upAmount.bind(apvts, ids.upAmount, 0.0f);
        pb.attack.bind(apvts, ids.attack, params::kDefaultAttackMs[static_cast<size_t>(b)]);
        pb.release.bind(apvts, ids.release, params::kDefaultReleaseMs[static_cast<size_t>(b)]);
        pb.makeup.bind(apvts, ids.makeup, 0.0f);
        pb.solo.bind(apvts, ids.solo, 0.0f);
        pb.bypass.bind(apvts, ids.bypass, 0.0f);
        pb.mode.bind(apvts, ids.mode, 0.0f);
        pb.tube.bind(apvts, params::kTube[static_cast<size_t>(b)]);
    }

    paramsBound = true;
}

void Processor::prepare(double sr, int maxBlockSize)
{
    sampleRate = std::max(8000.0, sr);
    preparedBlockSize = std::max(1, std::min(maxBlockSize, kMaxInternalChunk));

    const int maxLookSamples = static_cast<int>(std::ceil(0.012 * sampleRate)) + 16;
    const int maxTotalDelay = maxLookSamples + kLinearPhaseLatency + 32;

    for (int ch = 0; ch < 2; ++ch)
    {
        dryDelay[static_cast<size_t>(ch)].prepare(maxTotalDelay);
        rawBypassDelay[static_cast<size_t>(ch)].prepare(maxTotalDelay);
        kwIn[static_cast<size_t>(ch)].prepare(sampleRate);
        kwWet[static_cast<size_t>(ch)].prepare(sampleRate);
    }

    for (int b = 0; b < params::kNumBands; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            bandState[static_cast<size_t>(b)].laSmoother[static_cast<size_t>(ch)].prepare(maxLookSamples);
            bandState[static_cast<size_t>(b)].bandDelay[static_cast<size_t>(ch)].prepare(maxLookSamples);
        }
    }

    reset();
}

void Processor::reset() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        lrMain[static_cast<size_t>(ch)].reset();
        lrSc[static_cast<size_t>(ch)].reset();
        linMain[static_cast<size_t>(ch)].reset();
        linSc[static_cast<size_t>(ch)].reset();
        dryPhaseMatch[static_cast<size_t>(ch)].reset();
        dryDelay[static_cast<size_t>(ch)].reset();
        rawBypassDelay[static_cast<size_t>(ch)].reset();
        kwIn[static_cast<size_t>(ch)].reset();
        kwWet[static_cast<size_t>(ch)].reset();
    }

    for (auto& bs : bandState)
        bs.reset(sampleRate);

    kwInEnergy = 1.0e-6;
    kwWetEnergy = 1.0e-6;
    smoothAutoGainDb = 0.0;
    smoothAutoGainMix = pAutoGain.loadBool() ? 1.0 : 0.0;

    smoothInGain = nbundle::dsp::dbToLin(static_cast<double>(pInGain.load()));
    smoothOutGain = nbundle::dsp::dbToLin(static_cast<double>(pOutGain.load()));
    smoothMix = std::clamp(static_cast<double>(pMix.load()) * 0.01, 0.0, 1.0);
    smoothDelta = pDelta.loadBool() ? 1.0 : 0.0;
    smoothPower = pPower.loadBool() ? 1.0 : 0.0;

    double f1 = static_cast<double>(pXover1.load());
    double f2 = static_cast<double>(pXover2.load());
    double f3 = static_cast<double>(pXover3.load());
    sanitizeCrossovers(sampleRate, f1, f2, f3);
    smoothX1 = f1;
    smoothX2 = f2;
    smoothX3 = f3;
    lastPhaseMode = pPhaseMode.loadInt();

    for (int ch = 0; ch < 2; ++ch)
    {
        lrMain[static_cast<size_t>(ch)].setCrossovers(sampleRate, f1, f2, f3);
        lrSc[static_cast<size_t>(ch)].setCrossovers(sampleRate, f1, f2, f3);
        linMain[static_cast<size_t>(ch)].setCrossovers(sampleRate, f1, f2, f3);
        linSc[static_cast<size_t>(ch)].setCrossovers(sampleRate, f1, f2, f3);
        dryPhaseMatch[static_cast<size_t>(ch)].setCrossovers(sampleRate, f1, f2, f3);
    }

    preSpecRing.fill(0.0f);
    postSpecRing.fill(0.0f);
    specWritePos.store(0, std::memory_order_relaxed);

    meterInL.store(-60.0f, std::memory_order_relaxed);
    meterInR.store(-60.0f, std::memory_order_relaxed);
    meterOutL.store(-60.0f, std::memory_order_relaxed);
    meterOutR.store(-60.0f, std::memory_order_relaxed);
    meterMaxGr.store(0.0f, std::memory_order_relaxed);
    meterAutoGain.store(0.0f, std::memory_order_relaxed);
    meterLatency.store(computeLatencySamples(), std::memory_order_relaxed);
    for (int b = 0; b < params::kNumBands; ++b)
    {
        meterBandDynDb[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        meterBandTotalDb[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        meterBandLevelDb[static_cast<size_t>(b)].store(-60.0f, std::memory_order_relaxed);
    }
}

int Processor::computeLatencySamples() const noexcept
{
    const double lookMs = std::clamp(static_cast<double>(pLookahead.load()), 0.0, 10.0);
    const int lookSamples = static_cast<int>(std::lround(lookMs * 0.001 * sampleRate));
    const bool isLin = (pPhaseMode.loadInt() == params::kLinPhase);
    return lookSamples + (isLin ? kLinearPhaseLatency : 0);
}

double Processor::computeBandStaticGainDb(double levelDb,
                                          double threshDb,
                                          double ratio,
                                          double kneeDb,
                                          double rangeDb,
                                          double upThreshDb,
                                          double upAmountPct,
                                          double ottPct,
                                          bool tubeMu,
                                          double feedbackDb,
                                          double tubeTran) noexcept
{
    const double ottFrac = std::clamp(ottPct * 0.01, 0.0, 1.0);
    const double baseUpFrac = std::clamp(upAmountPct * 0.01, 0.0, 1.0);

    // OTT macro blends per-band parameters toward authentic OTT punch when > 0%
    const double effUpFrac = std::clamp(baseUpFrac + ottFrac * (1.0 - baseUpFrac), 0.0, 1.0);
    const double effRatio = std::max(std::max(1.0, ratio), 1.0 + ottFrac * 7.0);
    const double effRange = std::max(std::clamp(rangeDb, 0.0, 36.0), ottFrac * 24.0);
    const double effThresh = threshDb + ottFrac * std::min(0.0, -20.0 - threshDb);
    const double effUpThresh = upThreshDb + ottFrac * std::max(0.0, -24.0 - upThreshDb);
    const double effKnee = std::max(0.0, kneeDb);

    // 1. Downward compression with C1 quadratic soft knee
    double downGr = 0.0;
    if (effRatio > 1.0001 && effRange > 0.0001)
    {
        const double slope = 1.0 - 1.0 / effRatio;
        const double over = levelDb + feedbackDb - effThresh;
        if (tubeMu)
            downGr = nbundle::tube::muReduction(over, effKnee, effRatio, tubeTran);
        else if (effKnee <= 0.01)
        {
            if (over > 0.0)
                downGr = over * slope;
        }
        else
        {
            const double halfK = 0.5 * effKnee;
            if (over <= -halfK)
            {
                downGr = 0.0;
            }
            else if (over < halfK)
            {
                const double d = over + halfK;
                downGr = slope * (d * d) / (2.0 * effKnee);
            }
            else
            {
                downGr = over * slope;
            }
        }
        downGr = std::min(downGr, effRange);
    }

    // 2. Upward compression (OTT lift below upThresh with smooth noise-floor gate)
    double upBoost = 0.0;
    if (effUpFrac > 0.0001)
    {
        const double under = effUpThresh - levelDb;
        if (under > -3.0)
        {
            const double floorGate = smoothstep(-72.0, -58.0, levelDb);
            if (floorGate > 0.0)
            {
                const double upSlope = effUpFrac * 0.78; // up to ~4.5:1 upward compression
                double shapedUnder = 0.0;
                if (under >= 3.0)
                    shapedUnder = under;
                else
                    shapedUnder = (under + 3.0) * (under + 3.0) / 12.0; // 6 dB soft knee

                upBoost = std::min(24.0, shapedUnder * upSlope) * floorGate;
            }
        }
    }

    return upBoost - downGr;
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        const juce::AudioBuffer<float>* externalSidechain) noexcept
{
    if (!paramsBound)
        bindParameters(apvts);

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() <= 0)
        return;

    // Oversized block chunking: process in chunks <= preparedBlockSize (never allocates)
    const int maxChunk = std::max(1, preparedBlockSize);
    int offset = 0;
    while (offset < numSamples)
    {
        const int chunk = std::min(maxChunk, numSamples - offset);
        processChunk(buffer, offset, chunk, externalSidechain);
        offset += chunk;
    }
}

void Processor::processChunk(juce::AudioBuffer<float>& buffer,
                             int startSample,
                             int numSamples,
                             const juce::AudioBuffer<float>* externalSidechain) noexcept
{
    const int numCh = buffer.getNumChannels();
    const bool isStereo = (numCh >= 2);
    float* ch0 = buffer.getWritePointer(0) + startSample;
    float* ch1 = isStereo ? (buffer.getWritePointer(1) + startSample) : nullptr;

    const bool hasExtSc = pExtSc.loadBool()
                       && externalSidechain != nullptr
                       && externalSidechain->getNumChannels() > 0
                       && externalSidechain->getNumSamples() >= startSample + numSamples;
    const float* sc0 = hasExtSc ? (externalSidechain->getReadPointer(0) + startSample) : nullptr;
    const float* sc1 = (hasExtSc && externalSidechain->getNumChannels() >= 2)
                           ? (externalSidechain->getReadPointer(1) + startSample)
                           : sc0;

    // Load global parameters
    const bool powerOn = pPower.loadBool();
    const bool isLinPhase = (pPhaseMode.loadInt() == params::kLinPhase);
    const double targetInGain = nbundle::dsp::dbToLin(static_cast<double>(pInGain.load()));
    const double targetOutGain = nbundle::dsp::dbToLin(static_cast<double>(pOutGain.load()));
    const double targetMix = std::clamp(static_cast<double>(pMix.load()) * 0.01, 0.0, 1.0);
    const double targetDelta = pDelta.loadBool() ? 1.0 : 0.0;
    const double targetPower = powerOn ? 1.0 : 0.0;
    const double targetAutoGainMix = pAutoGain.loadBool() ? 1.0 : 0.0;
    const double ottPct = std::clamp(static_cast<double>(pOtt.load()), 0.0, 100.0);
    const bool autoRelOn = pAutoRel.loadBool();
    const double stereoLink = std::clamp(static_cast<double>(pStereoLink.load()) * 0.01, 0.0, 1.0);

    const double lookMs = std::clamp(static_cast<double>(pLookahead.load()), 0.0, 10.0);
    const int lookSamples = static_cast<int>(std::lround(lookMs * 0.001 * sampleRate));
    const int totalDryDelay = lookSamples + (isLinPhase ? kLinearPhaseLatency : 0);
    const int laSmoothWin = (lookSamples > 2) ? std::max(1, lookSamples / 2) : 1;

    meterLatency.store(totalDryDelay, std::memory_order_relaxed);

    // Handle MIN <-> LIN phase switch cleanly
    if (static_cast<int>(isLinPhase) != lastPhaseMode)
    {
        lastPhaseMode = static_cast<int>(isLinPhase);
        for (int ch = 0; ch < 2; ++ch)
        {
            if (isLinPhase)
            {
                linMain[static_cast<size_t>(ch)].reset();
                linSc[static_cast<size_t>(ch)].reset();
            }
            else
            {
                lrMain[static_cast<size_t>(ch)].reset();
                lrSc[static_cast<size_t>(ch)].reset();
                dryPhaseMatch[static_cast<size_t>(ch)].reset();
            }
        }
    }

    double targetX1 = static_cast<double>(pXover1.load());
    double targetX2 = static_cast<double>(pXover2.load());
    double targetX3 = static_cast<double>(pXover3.load());
    sanitizeCrossovers(sampleRate, targetX1, targetX2, targetX3);

    // Update Linear-Phase FIR kernels once per chunk if needed
    if (isLinPhase)
    {
        smoothX1 = targetX1;
        smoothX2 = targetX2;
        smoothX3 = targetX3;
        for (int ch = 0; ch < 2; ++ch)
        {
            linMain[static_cast<size_t>(ch)].setCrossovers(sampleRate, smoothX1, smoothX2, smoothX3);
            if (hasExtSc)
                linSc[static_cast<size_t>(ch)].setCrossovers(sampleRate, smoothX1, smoothX2, smoothX3);
        }
    }

    // Load per-band parameters for this chunk
    struct BandRunParams
    {
        double thresh, ratio, knee, range;
        double upThresh, upAmount;
        double atkCoeff, relCoeff, relFastCoeff, relSlowCoeff;
        double makeupLin, makeupDb;
        double bypassTarget, soloTarget;
        double bandMix;
        double bandLinkOverride;
        int mode;
        bool tubeMu;
        double tubeTran;
        double rmsCoeff;
    };

    std::array<BandRunParams, params::kNumBands> bp {};
    bool anySolo = false;
    for (int b = 0; b < params::kNumBands; ++b)
    {
        if (pBands[static_cast<size_t>(b)].solo.loadBool())
        {
            anySolo = true;
            break;
        }
    }

    static constexpr std::array<double, params::kNumBands> kBandRmsMs { 15.0, 8.0, 4.0, 2.5 };

    for (int b = 0; b < params::kNumBands; ++b)
    {
        const auto& src = pBands[static_cast<size_t>(b)];
        auto& dst = bp[static_cast<size_t>(b)];
        dst.thresh = static_cast<double>(src.thresh.load());
        dst.ratio = static_cast<double>(src.ratio.load());
        dst.knee = static_cast<double>(src.knee.load());
        dst.range = static_cast<double>(src.range.load());
        dst.upThresh = static_cast<double>(src.upThresh.load());
        dst.upAmount = static_cast<double>(src.upAmount.load());
        const double atkMs = std::clamp(static_cast<double>(src.attack.load()), 0.1, 150.0);
        dst.atkCoeff = 1.0 - std::exp(-1.0 / (sampleRate * atkMs * 0.001));
        const double relMs = std::clamp(static_cast<double>(src.release.load()), 10.0, 1500.0);
        dst.relCoeff = 1.0 - std::exp(-1.0 / (sampleRate * relMs * 0.001));
        dst.relFastCoeff = 1.0 - std::exp(-1.0 / (sampleRate * (relMs * 0.40) * 0.001));
        dst.relSlowCoeff = 1.0 - std::exp(-1.0 / (sampleRate * (relMs * 1.80) * 0.001));
        dst.makeupDb = std::clamp(static_cast<double>(src.makeup.load()), -12.0, 18.0);
        dst.makeupLin = nbundle::dsp::dbToLin(dst.makeupDb);
        dst.bypassTarget = src.bypass.loadBool() ? 1.0 : 0.0;
        dst.soloTarget = (!anySolo || src.solo.loadBool()) ? 1.0 : 0.0;
        dst.bandMix = std::clamp(static_cast<double>(bandMixOverride[static_cast<size_t>(b)].load(std::memory_order_relaxed)), 0.0, 1.0);
        dst.bandLinkOverride = static_cast<double>(bandLinkOverride[static_cast<size_t>(b)].load(std::memory_order_relaxed));
        dst.mode = std::clamp(src.mode.loadInt(), 0, params::kBandModeCount - 1);
        dst.rmsCoeff = 1.0 - std::exp(-1.0 / (sampleRate * kBandRmsMs[static_cast<size_t>(b)] * 0.001));

        auto& st = bandState[static_cast<size_t>(b)];
        const auto settings = src.tube.load();
        dst.tubeMu = settings.mode == nbundle::tube::variMu;
        dst.tubeTran = dst.tubeMu ? settings.tran : 0.0;
        if (dst.tubeMu)
        {
            const double scaledAtkMs = std::clamp(atkMs * nbundle::tube::tranAttackScale(settings.tran), 0.03, 350.0);
            dst.atkCoeff = 1.0 - std::exp(-1.0 / (sampleRate * scaledAtkMs * 0.001));
        }
        const double dynamics = settings.mode == nbundle::tube::line ? 0.0 : 1.0;
        if (st.lastRouting < 0)
        {
            st.dynamicsMix.setCurrentAndTargetValue(dynamics);
            if (settings.mode != nbundle::tube::off)
                st.smoothBypass = dst.bypassTarget;
        }
        if (st.lastRouting != dst.mode)
            st.tube.reset();
        if (st.lastRouting != dst.mode || !dst.tubeMu)
            for (auto& r : st.recovery) r.charge = 0;
        st.lastRouting = dst.mode;
        st.dynamicsMix.setTargetValue(dynamics);
        st.tube.set(settings);
        for (auto& smoother : st.laSmoother)
            smoother.setWindowSamples(laSmoothWin);
    }

    const double fastPeakAtk = 1.0 - std::exp(-1.0 / (sampleRate * 0.00015)); // 0.15 ms
    const double fastPeakRel = 1.0 - std::exp(-1.0 / (sampleRate * 0.012));   // 12 ms
    const double slowGrCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.450));   // 450 ms auto-rel memory
    const double ctrlSmooth  = 1.0 - std::exp(-1.0 / (sampleRate * 0.015));   // 15 ms click-free smooth
    const double xoverSmooth = 1.0 - std::exp(-1.0 / (sampleRate * 0.010));   // 10 ms crossover smooth
    const double kwEnergyCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.300)); // 300 ms BS.1770 integration
    const double autoGainSmooth = 1.0 - std::exp(-1.0 / (sampleRate * 0.120));

    // Peak trackers for this chunk
    double inPeakL = 0.0, inPeakR = 0.0;
    double outPeakL = 0.0, outPeakR = 0.0;
    double chunkMaxGr = 0.0;
    std::array<double, params::kNumBands> chunkBandDyn { 0.0, 0.0, 0.0, 0.0 };
    std::array<double, params::kNumBands> chunkBandTotal { 0.0, 0.0, 0.0, 0.0 };
    std::array<double, params::kNumBands> chunkBandLvl { -60.0, -60.0, -60.0, -60.0 };

    int specPos = specWritePos.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        // Smooth scalar controls
        smoothInGain += ctrlSmooth * (targetInGain - smoothInGain);
        smoothOutGain += ctrlSmooth * (targetOutGain - smoothOutGain);
        smoothMix += ctrlSmooth * (targetMix - smoothMix);
        smoothDelta += ctrlSmooth * (targetDelta - smoothDelta);
        smoothPower += ctrlSmooth * (targetPower - smoothPower);
        smoothAutoGainMix += ctrlSmooth * (targetAutoGainMix - smoothAutoGainMix);

        // Smooth LR4 crossovers in minimum-phase mode (skip coefficient work when settled)
        if (!isLinPhase
            && (std::abs(targetX1 - smoothX1) > 1.0e-3
                || std::abs(targetX2 - smoothX2) > 1.0e-3
                || std::abs(targetX3 - smoothX3) > 1.0e-3))
        {
            smoothX1 += xoverSmooth * (targetX1 - smoothX1);
            smoothX2 += xoverSmooth * (targetX2 - smoothX2);
            smoothX3 += xoverSmooth * (targetX3 - smoothX3);
            double fx1 = smoothX1, fx2 = smoothX2, fx3 = smoothX3;
            sanitizeCrossovers(sampleRate, fx1, fx2, fx3);
            lrMain[0].setCrossovers(sampleRate, fx1, fx2, fx3);
            dryPhaseMatch[0].setCrossovers(sampleRate, fx1, fx2, fx3);
            if (isStereo)
            {
                lrMain[1].setCrossovers(sampleRate, fx1, fx2, fx3);
                dryPhaseMatch[1].setCrossovers(sampleRate, fx1, fx2, fx3);
            }
            if (hasExtSc)
            {
                lrSc[0].setCrossovers(sampleRate, fx1, fx2, fx3);
                if (isStereo)
                    lrSc[1].setCrossovers(sampleRate, fx1, fx2, fx3);
            }
        }

        const double rawL = static_cast<double>(ch0[i]);
        const double rawR = isStereo ? static_cast<double>(ch1[i]) : rawL;

        // Latency-aligned raw bypass path (true unity bypass when Power OFF)
        const double bypassRefL = rawBypassDelay[0].pushAndRead(rawL, totalDryDelay);
        const double bypassRefR = isStereo ? rawBypassDelay[1].pushAndRead(rawR, totalDryDelay) : bypassRefL;

        // Apply input gain
        const double xL = rawL * smoothInGain;
        const double xR = rawR * smoothInGain;

        inPeakL = std::max(inPeakL, std::abs(xL));
        inPeakR = std::max(inPeakR, std::abs(xR));

        // Pre-spectrum mono sample
        preSpecRing[static_cast<size_t>(specPos)] = static_cast<float>(0.5 * (xL + xR));

        // Phase-matched & latency-aligned dry reference
        double dryL = 0.0, dryR = 0.0;
        if (isLinPhase)
        {
            dryL = dryDelay[0].pushAndRead(xL, totalDryDelay);
            dryR = isStereo ? dryDelay[1].pushAndRead(xR, totalDryDelay) : dryL;
        }
        else
        {
            const double pmL = dryPhaseMatch[0].process(xL);
            const double pmR = isStereo ? dryPhaseMatch[1].process(xR) : pmL;
            dryL = dryDelay[0].pushAndRead(pmL, lookSamples);
            dryR = isStereo ? dryDelay[1].pushAndRead(pmR, lookSamples) : dryL;
        }

        // Split main audio into 4 phase-coherent bands
        std::array<double, params::kNumBands> bandL {}, bandR {};
        if (isLinPhase)
        {
            linMain[0].process(xL, bandL[0], bandL[1], bandL[2], bandL[3]);
            if (isStereo)
                linMain[1].process(xR, bandR[0], bandR[1], bandR[2], bandR[3]);
            else
                bandR = bandL;
        }
        else
        {
            lrMain[0].process(xL, bandL[0], bandL[1], bandL[2], bandL[3]);
            if (isStereo)
                lrMain[1].process(xR, bandR[0], bandR[1], bandR[2], bandR[3]);
            else
                bandR = bandL;
        }

        // Split external sidechain into 4 bands if enabled
        std::array<double, params::kNumBands> scBandL {}, scBandR {};
        if (hasExtSc)
        {
            const double sInL = static_cast<double>(sc0[i]);
            const double sInR = static_cast<double>(sc1[i]);
            if (isLinPhase)
            {
                linSc[0].process(sInL, scBandL[0], scBandL[1], scBandL[2], scBandL[3]);
                if (isStereo)
                    linSc[1].process(sInR, scBandR[0], scBandR[1], scBandR[2], scBandR[3]);
                else
                    scBandR = scBandL;
            }
            else
            {
                lrSc[0].process(sInL, scBandL[0], scBandL[1], scBandL[2], scBandL[3]);
                if (isStereo)
                    lrSc[1].process(sInR, scBandR[0], scBandR[1], scBandR[2], scBandR[3]);
                else
                    scBandR = scBandL;
            }
        }
        else
        {
            scBandL = bandL;
            scBandR = bandR;
        }

        // Process dynamics independently on each of the 4 bands
        double wetL = 0.0;
        double wetR = 0.0;
        const int scAudIdx = scAuditionBand.load(std::memory_order_relaxed);
        double scAudL = 0.0, scAudR = 0.0;

        for (int b = 0; b < params::kNumBands; ++b)
        {
            const auto& pb = bp[static_cast<size_t>(b)];
            auto& st = bandState[static_cast<size_t>(b)];

            st.smoothBypass += ctrlSmooth * (pb.bypassTarget - st.smoothBypass);
            st.smoothSoloGain += ctrlSmooth * (pb.soloTarget - st.smoothSoloGain);
            st.smoothMakeupLin += ctrlSmooth * (pb.makeupLin - st.smoothMakeupLin);

            // Delay audio band by lookahead while detector runs ahead
            const double audL = st.bandDelay[0].pushAndRead(bandL[static_cast<size_t>(b)], lookSamples);
            const double audR = isStereo ? st.bandDelay[1].pushAndRead(bandR[static_cast<size_t>(b)], lookSamples) : audL;

            const double detSrcL = scBandL[static_cast<size_t>(b)];
            const double detSrcR = scBandR[static_cast<size_t>(b)];

            const double dynamics = st.dynamicsMix.getNextValue();
            const double colour = st.tube.advance();
            auto processAudio = [&](double dry, double gain, int ch)
            {
                // Keep bypass outside the nonlinear stage. Only the selected
                // L/R or M/S component enters the two transformer cores.
                const double effLin = gain + st.smoothBypass * (1.0 - gain);
                const double original = dry * effLin;
                if (colour == 0.0)
                    return original;
                const double tube = st.tube.process(dry, gain, ch);
                return original + colour * (1.0 - st.smoothBypass) * (tube - dry * gain);
            };

            auto runDetector = [&](int chIdx, double xDet, double& outLevelDb) noexcept -> double
            {
                // Peak-calibrated RMS (2*x^2 mean == A^2 for sine wave) + fast transient peak
                st.rmsSq[static_cast<size_t>(chIdx)] += pb.rmsCoeff * (2.0 * xDet * xDet - st.rmsSq[static_cast<size_t>(chIdx)]);
                const double rmsCal = std::sqrt(std::max(0.0, st.rmsSq[static_cast<size_t>(chIdx)]));

                const double ax = std::abs(xDet);
                double& fp = st.fastPeak[static_cast<size_t>(chIdx)];
                fp += (ax > fp ? fastPeakAtk : fastPeakRel) * (ax - fp);

                const double pkBlend = pb.tubeMu
                    ? std::clamp(0.55 - 0.50 * (pb.tubeTran * 0.01), 0.05, 1.0)
                    : 1.0;
                const double envLin = rmsCal + pkBlend * std::max(0.0, fp - rmsCal);
                outLevelDb = nbundle::dsp::linToDb(envLin);

                double& eg = st.envGainDb[static_cast<size_t>(chIdx)];
                // Feed a fraction of the previous attenuation back to the
                // internal detector only. An external key stays independent.
                const double feedback = pb.tubeMu && !hasExtSc ? 0.40 * std::min(0.0, eg) : 0.0;
                double targetGainDb = computeBandStaticGainDb(
                    outLevelDb, pb.thresh, pb.ratio, pb.knee, pb.range,
                    pb.upThresh, pb.upAmount, ottPct, pb.tubeMu, feedback, pb.tubeTran);
                if (pb.tubeMu)
                {
                    const double down = std::max(0.0, -targetGainDb);
                    const double tail = st.recovery[static_cast<size_t>(chIdx)].process(down, autoRelOn);
                    const double limit = std::max(pb.range, ottPct * 0.24);
                    targetGainDb += down - std::min(limit, tail);
                }

                // Program-dependent Auto-Release memory
                const double instGr = std::max(0.0, -targetGainDb);
                st.slowGrDb[static_cast<size_t>(chIdx)] += slowGrCoeff * (instGr - st.slowGrDb[static_cast<size_t>(chIdx)]);

                double relCoeff = pb.relCoeff;
                if (autoRelOn)
                {
                    const double sustainFrac = std::clamp(st.slowGrDb[static_cast<size_t>(chIdx)] / 6.0, 0.0, 1.0);
                    relCoeff = pb.relFastCoeff + sustainFrac * (pb.relSlowCoeff - pb.relFastCoeff);
                }

                const double coeff = (targetGainDb < eg) ? pb.atkCoeff : relCoeff;
                eg += coeff * (targetGainDb - eg);

                // Lookahead raised-cosine smoothing (exact passthrough when lookSamples <= 2)
                return dynamics * st.laSmoother[static_cast<size_t>(chIdx)].process(eg);
            };

            double outBandL = audL;
            double outBandR = audR;
            double visDynDb = 0.0;
            double visLvlDb = -60.0;

            if (pb.mode == params::kStereo || !isStereo)
            {
                // Stereo Link: per-band override if >= 0, else global stereoLink
                const double effLink = (pb.bandLinkOverride >= 0.0) ? pb.bandLinkOverride : stereoLink;
                const double absL = std::abs(detSrcL);
                const double absR = std::abs(detSrcR);
                const double linked = std::max(absL, absR);
                const double d0 = absL + effLink * (linked - absL);
                const double d1 = absR + effLink * (linked - absR);

                double lvl0 = -60.0, lvl1 = -60.0;
                const double gDb0 = runDetector(0, d0, lvl0);
                const double gDb1 = isStereo ? runDetector(1, d1, lvl1) : gDb0;

                const double dynLin0 = nbundle::dsp::dbToLin(gDb0) * st.smoothMakeupLin;
                const double dynLin1 = nbundle::dsp::dbToLin(gDb1) * st.smoothMakeupLin;

                outBandL = processAudio(audL, dynLin0, 0);
                outBandR = isStereo ? processAudio(audR, dynLin1, 1) : outBandL;

                visDynDb = (1.0 - st.smoothBypass) * 0.5 * (gDb0 + gDb1);
                visLvlDb = std::max(lvl0, lvl1);
            }
            else if (pb.mode == params::kMid)
            {
                // M/S: process Mid ONLY, leave Side untouched
                const double audM = 0.5 * (audL + audR);
                const double audS = 0.5 * (audL - audR);
                const double detM = 0.5 * (detSrcL + detSrcR);

                double lvlM = -60.0;
                const double gDbM = runDetector(0, detM, lvlM);
                const double dynLinM = nbundle::dsp::dbToLin(gDbM) * st.smoothMakeupLin;
                const double outM = processAudio(audM, dynLinM, 0);
                outBandL = outM + audS;
                outBandR = outM - audS;

                visDynDb = (1.0 - st.smoothBypass) * gDbM;
                visLvlDb = lvlM;
            }
            else // params::kSide
            {
                // M/S: process Side ONLY, leave Mid untouched
                const double audM = 0.5 * (audL + audR);
                const double audS = 0.5 * (audL - audR);
                const double detS = 0.5 * (detSrcL - detSrcR);

                double lvlS = -60.0;
                const double gDbS = runDetector(1, detS, lvlS);
                const double dynLinS = nbundle::dsp::dbToLin(gDbS) * st.smoothMakeupLin;
                const double outS = processAudio(audS, dynLinS, 1);
                outBandL = audM + outS;
                outBandR = audM - outS;

                visDynDb = (1.0 - st.smoothBypass) * gDbS;
                visLvlDb = lvlS;
            }

            // Per-band parallel mix blend (default 1.0 = 100% wet, zero overhead when 1.0)
            if (pb.bandMix < 0.9999)
            {
                outBandL = audL + pb.bandMix * (outBandL - audL);
                outBandR = audR + pb.bandMix * (outBandR - audR);
            }
            if (scAudIdx == b)
            {
                scAudL = detSrcL;
                scAudR = detSrcR;
            }

            wetL += outBandL * st.smoothSoloGain;
            wetR += outBandR * st.smoothSoloGain;

            if (std::abs(visDynDb) > std::abs(chunkBandDyn[static_cast<size_t>(b)]))
                chunkBandDyn[static_cast<size_t>(b)] = visDynDb;
            chunkBandTotal[static_cast<size_t>(b)] = visDynDb + (1.0 - st.smoothBypass) * pb.makeupDb;
            chunkBandLvl[static_cast<size_t>(b)] = std::max(chunkBandLvl[static_cast<size_t>(b)], visLvlDb);
            if (-visDynDb > chunkMaxGr)
                chunkMaxGr = -visDynDb;
        }

        // BS.1770-4 K-Weighted 1:1 Auto-Gain
        const double kwInL = kwIn[0].process(dryL);
        const double kwInR = isStereo ? kwIn[1].process(dryR) : kwInL;
        const double kwWetL = kwWet[0].process(wetL);
        const double kwWetR = isStereo ? kwWet[1].process(wetR) : kwWetL;

        const double inSq = 0.5 * (kwInL * kwInL + kwInR * kwInR);
        const double wetSq = 0.5 * (kwWetL * kwWetL + kwWetR * kwWetR);
        if (inSq > 1.0e-5) // > -50 dBFS K-weighted active signal gate
        {
            kwInEnergy += kwEnergyCoeff * (inSq - kwInEnergy);
            kwWetEnergy += kwEnergyCoeff * (wetSq - kwWetEnergy);
            const double targetAgDb = std::clamp(
                4.342944819032518 * std::log(std::max(1.0e-12, kwInEnergy) / std::max(1.0e-12, kwWetEnergy)),
                -18.0, 18.0);
            smoothAutoGainDb += autoGainSmooth * (targetAgDb - smoothAutoGainDb);
        }
        else if (smoothAutoGainMix < 0.01)
        {
            smoothAutoGainDb += autoGainSmooth * (0.0 - smoothAutoGainDb);
        }

        const double agLin = nbundle::dsp::dbToLin(smoothAutoGainDb * smoothAutoGainMix);
        const double agWetL = wetL * agLin;
        const double agWetR = wetR * agLin;

        // Parallel Mix & Delta audition (both latency & phase aligned)
        const double mixedL = dryL + smoothMix * (agWetL - dryL);
        const double mixedR = dryR + smoothMix * (agWetR - dryR);

        const double deltaL = agWetL - dryL;
        const double deltaR = agWetR - dryR;

        const double procL = (scAudIdx >= 0) ? scAudL : ((mixedL + smoothDelta * (deltaL - mixedL)) * smoothOutGain);
        const double procR = (scAudIdx >= 0) ? scAudR : ((mixedR + smoothDelta * (deltaR - mixedR)) * smoothOutGain);

        // Smooth power crossfade
        const double outL = bypassRefL + smoothPower * (procL - bypassRefL);
        const double outR = bypassRefR + smoothPower * (procR - bypassRefR);

        ch0[i] = static_cast<float>(outL);
        if (isStereo)
            ch1[i] = static_cast<float>(outR);

        outPeakL = std::max(outPeakL, std::abs(outL));
        outPeakR = std::max(outPeakR, std::abs(outR));

        postSpecRing[static_cast<size_t>(specPos)] = static_cast<float>(0.5 * (outL + outR));
        if (++specPos >= kSpectrumSize)
            specPos = 0;
    }

    specWritePos.store(specPos, std::memory_order_release);

    // Update atomic meters with smooth fallback decay
    auto updateMeter = [](std::atomic<float>& dst, float newDb) noexcept
    {
        const float prev = dst.load(std::memory_order_relaxed);
        const float val = (newDb >= prev) ? newDb : std::max(newDb, prev - 2.2f);
        dst.store(std::clamp(val, -60.0f, 12.0f), std::memory_order_relaxed);
    };

    updateMeter(meterInL, static_cast<float>(nbundle::dsp::linToDb(inPeakL)));
    updateMeter(meterInR, static_cast<float>(nbundle::dsp::linToDb(inPeakR)));
    updateMeter(meterOutL, static_cast<float>(nbundle::dsp::linToDb(outPeakL)));
    updateMeter(meterOutR, static_cast<float>(nbundle::dsp::linToDb(outPeakR)));

    const float prevGr = meterMaxGr.load(std::memory_order_relaxed);
    const float curGr = static_cast<float>(chunkMaxGr);
    meterMaxGr.store(curGr >= prevGr ? curGr : std::max(curGr, prevGr * 0.85f), std::memory_order_relaxed);
    meterAutoGain.store(static_cast<float>(smoothAutoGainDb * smoothAutoGainMix), std::memory_order_relaxed);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        meterBandDynDb[static_cast<size_t>(b)].store(static_cast<float>(chunkBandDyn[static_cast<size_t>(b)]),
                                                     std::memory_order_relaxed);
        meterBandTotalDb[static_cast<size_t>(b)].store(static_cast<float>(chunkBandTotal[static_cast<size_t>(b)]),
                                                       std::memory_order_relaxed);
        updateMeter(meterBandLevelDb[static_cast<size_t>(b)],
                    static_cast<float>(chunkBandLvl[static_cast<size_t>(b)]));
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inLDb = meterInL.load(std::memory_order_relaxed);
    s.inRDb = meterInR.load(std::memory_order_relaxed);
    s.outLDb = meterOutL.load(std::memory_order_relaxed);
    s.outRDb = meterOutR.load(std::memory_order_relaxed);
    s.maxGrDb = meterMaxGr.load(std::memory_order_relaxed);
    s.autoGainDb = meterAutoGain.load(std::memory_order_relaxed);
    s.latencySamples = meterLatency.load(std::memory_order_relaxed);
    for (int b = 0; b < params::kNumBands; ++b)
    {
        s.bandDynGainDb[static_cast<size_t>(b)] = meterBandDynDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        s.bandTotalGainDb[static_cast<size_t>(b)] = meterBandTotalDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        s.bandLevelDb[static_cast<size_t>(b)] = meterBandLevelDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
    }
    return s;
}

void Processor::copySpectrumBuffers(std::array<float, kSpectrumSize>& preOut,
                                    std::array<float, kSpectrumSize>& postOut) const noexcept
{
    const int wp = specWritePos.load(std::memory_order_acquire);
    for (int i = 0; i < kSpectrumSize; ++i)
    {
        const int idx = (wp + i) & (kSpectrumSize - 1);
        preOut[static_cast<size_t>(i)] = preSpecRing[static_cast<size_t>(idx)];
        postOut[static_cast<size_t>(i)] = postSpecRing[static_cast<size_t>(idx)];
    }
}
} // namespace NMBComp

#include "NTraShaperProcessor.h"
#include <algorithm>

namespace NTraShaper
{
namespace
{
inline double msToCoeff(double ms, double sr) noexcept
{
    const double safeMs = std::max(0.05, ms);
    return std::exp(-1.0 / (safeMs * 0.001 * std::max(8000.0, sr)));
}
} // namespace

void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    pCache.power.bind(state, params::power, 1.0f);
    pCache.mode.bind(state, params::mode, 1.0f);
    pCache.channelMode.bind(state, params::channelMode, 0.0f);
    pCache.lowXover.bind(state, params::lowXover, 180.0f);
    pCache.highXover.bind(state, params::highXover, 3200.0f);
    pCache.speed.bind(state, params::speed, 55.0f);
    pCache.sustainSpeed.bind(state, params::sustainSpeed, 55.0f);
    pCache.extSc.bind(state, params::extSc, 0.0f);
    pCache.scHpf.bind(state, params::scHpf, 20.0f);
    pCache.scLpf.bind(state, params::scLpf, 20000.0f);
    pCache.lookahead.bind(state, params::lookahead, 1.0f);
    pCache.softClip.bind(state, params::softClip, 1.0f);
    pCache.clipCeiling.bind(state, params::clipCeiling, -0.3f);
    pCache.autoGain.bind(state, params::autoGain, 0.0f);
    pCache.delta.bind(state, params::delta, 0.0f);
    pCache.mix.bind(state, params::mix, 100.0f);
    pCache.output.bind(state, params::output, 0.0f);
    pCache.attTilt.bind(state, params::attTilt, 0.0f);
    pCache.susTilt.bind(state, params::susTilt, 0.0f);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        pCache.attack[ub].bind(state, params::kAttackIds[ub], 0.0f);
        pCache.sustain[ub].bind(state, params::kSustainIds[ub], 0.0f);
        pCache.gain[ub].bind(state, params::kGainIds[ub], 0.0f);
        pCache.solo[ub].bind(state, params::kSoloIds[ub], 0.0f);
        pCache.mute[ub].bind(state, params::kMuteIds[ub], 0.0f);
        pCache.shape[ub].bind(state, params::kShapeIds[ub], 1.0f);
    }

    boundState = &state;
}

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);

    smoothGainAttCoeff = msToCoeff(0.6, sr);
    smoothGainRelCoeff = msToCoeff(4.5, sr);
    kwRmsCoeff = msToCoeff(300.0, sr);
    autoGainSmoothCoeff = msToCoeff(150.0, sr);

    scopeHopSamples = std::max(64, static_cast<int>(std::round(sr * 0.00333))); // ~3.33 ms per column (~0.85 s history)

    const double rampSec = 0.015;
    const double fastRampSec = 0.010;
    powerSmooth.reset(sr, rampSec);
    modeBlendSmooth.reset(sr, rampSec);
    msBlendSmooth.reset(sr, fastRampSec);
    linkBlendSmooth.reset(sr, fastRampSec);
    lookaheadBlendSmooth.reset(sr, fastRampSec);
    lowXoverSmooth.reset(sr, 0.020);
    highXoverSmooth.reset(sr, 0.020);
    speedSmooth.reset(sr, rampSec);
    sustainSpeedSmooth.reset(sr, rampSec);
    extScBlendSmooth.reset(sr, fastRampSec);
    scHpfSmooth.reset(sr, 0.020);
    scLpfSmooth.reset(sr, 0.020);
    scHpfActiveSmooth.reset(sr, fastRampSec);
    scLpfActiveSmooth.reset(sr, fastRampSec);
    mixSmooth.reset(sr, rampSec);
    outputSmooth.reset(sr, rampSec);
    deltaSmooth.reset(sr, rampSec);
    softClipSmooth.reset(sr, rampSec);
    clipCeilingSmooth.reset(sr, rampSec);
    autoGainSmooth.reset(sr, rampSec);
    attTiltSmooth.reset(sr, rampSec);
    susTiltSmooth.reset(sr, rampSec);

    for (int b = 0; b < params::kNumBands; ++b)
    {
        attackSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        sustainSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        bandGainSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        bandActiveSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
        shapeScaleSmooth[static_cast<size_t>(b)].reset(sr, rampSec);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        tiltFilter[static_cast<size_t>(ch)].prepare(sr, 1200.0);
        dcBlocker[static_cast<size_t>(ch)].prepare(sr, 5.0);
        kwIn[static_cast<size_t>(ch)].prepare(sr);
        kwOut[static_cast<size_t>(ch)].prepare(sr);
    }

    clipOversampler.initProcessing(static_cast<size_t>(kOsChunkSize));
    clipOsBuffer.setSize(2, kOsChunkSize, false, true, true);
    clipOsLatencyExact = static_cast<double>(clipOversampler.getLatencyInSamples());
    clipOsLatencySamples = static_cast<int>(std::lround(clipOsLatencyExact));
    clipOsActiveLastChunk = false;
    clipGuardRelCoeff = 1.0 - msToCoeff(15.0, sr);

    lastLowXoverHz = -1.0;
    lastHighXoverHz = -1.0;
    lastSpeedVal = -1.0;
    lastSusSpeedVal = -1.0;
    lastShapeScale.fill(-1.0);
    lastScHpfHz = -1.0;
    lastScLpfHz = -1.0;

    lookaheadSamples = std::max(1, static_cast<int>(std::round(sr * 0.0015)));
    int cap = 1;
    while (cap <= lookaheadSamples + 4)
        cap <<= 1;
    delayCap = cap;
    delayMask = cap - 1;
    delayRing.assign(static_cast<size_t>(delayCap * kDelayChannels), 0.0);
    delayWritePos = 0;

    reset();
}

void Processor::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        const size_t uch = static_cast<size_t>(ch);
        xover[uch].reset();
        detXover[uch].reset();
        scHpfFilterA[uch].reset();
        scHpfFilterB[uch].reset();
        scLpfFilterA[uch].reset();
        scLpfFilterB[uch].reset();
        tiltFilter[uch].reset();
        softClipper[uch].reset();
        dcBlocker[uch].reset();
        kwIn[uch].reset();
        kwOut[uch].reset();

        for (auto& d : bandDet[uch])
            d.reset();
        fullbandDet[uch].reset();
    }

    clipOversampler.reset();
    clipOsBuffer.clear();
    clipOsActiveLastChunk = false;
    dryOsDelayBuf[0].fill(0.0);
    dryOsDelayBuf[1].fill(0.0);
    dryOsDelayWritePos = 0;
    clipGuardGain = 1.0;

    kwInMs = 1.0e-7;
    kwOutMs = 1.0e-7;
    currentAutoGainLin = 1.0;
    firstBlock = true;
    lastLowXoverHz = -1.0;
    lastHighXoverHz = -1.0;
    lastSpeedVal = -1.0;
    lastSusSpeedVal = -1.0;
    lastShapeScale.fill(-1.0);
    lastScHpfHz = -1.0;
    lastScLpfHz = -1.0;

    std::fill(delayRing.begin(), delayRing.end(), 0.0);
    delayWritePos = 0;

    scopeRing.fill(ScopeFrame {});
    scopeWritePos.store(0, std::memory_order_relaxed);
    scopeSampleCounter = 0;
    accumInPeak = accumOutPeak = 0.0f;
    accumAttDb = accumSusDb = accumTotalDb = 0.0f;

    meterInDbL.store(-60.0f, std::memory_order_relaxed);
    meterInDbR.store(-60.0f, std::memory_order_relaxed);
    meterOutDbL.store(-60.0f, std::memory_order_relaxed);
    meterOutDbR.store(-60.0f, std::memory_order_relaxed);
    meterGainModDb.store(0.0f, std::memory_order_relaxed);
    meterAutoGainDb.store(0.0f, std::memory_order_relaxed);
    for (auto& m : meterBandGainDb)
        m.store(0.0f, std::memory_order_relaxed);
    meterClipActive.store(false, std::memory_order_relaxed);
}

Processor::EnvCoeffs Processor::computeEnvCoeffs(double attSpeed01, double susSpeed01, int bandIndex, bool multiband, double shapeScale) const noexcept
{
    // Higher speed (1.0) -> tighter, faster tracking (0.5x time constants)
    // Lower speed  (0.0) -> broader, smoother tracking (1.8x time constants)
    const double attScale = 1.8 - 1.3 * std::clamp(attSpeed01, 0.0, 1.0);
    const double susScale = 1.8 - 1.3 * std::clamp(susSpeed01, 0.0, 1.0);
    double bandScale = 1.0;
    if (multiband)
    {
        if (bandIndex == 0) bandScale = 1.35;      // Low band: fuller weight
        else if (bandIndex == 2) bandScale = 0.72; // High band: crisp stick/air attack
    }

    const double safeShape = std::clamp(shapeScale, 0.4, 2.5);
    const double sAtt = attScale * bandScale * safeShape;
    const double sSus = susScale * bandScale * safeShape;
    EnvCoeffs c;
    c.fastAtt    = msToCoeff(0.45 * sAtt, sr);
    c.fastRel    = msToCoeff(16.0 * sAtt, sr);
    c.medAtt     = msToCoeff(16.0 * sAtt, sr);
    c.medRel     = msToCoeff(85.0 * sSus, sr);
    c.slowAtt    = msToCoeff(55.0 * sSus, sr);
    c.slowRel    = msToCoeff(280.0 * sSus, sr);
    c.susGainRel = msToCoeff(4.5 * susScale * safeShape, sr);
    return c;
}

double Processor::processBandDetector(BandDetector& det, const EnvCoeffs& c,
                                      double level,
                                      double attackPct, double sustainPct,
                                      double& outAttDb, double& outSusDb,
                                      double& outAttEnv, double& outSusEnv) noexcept
{
    // Three leaky envelopes: fast (transient), medium (body), slow (tail)
    det.envFast = (level > det.envFast)
        ? (c.fastAtt * det.envFast + (1.0 - c.fastAtt) * level)
        : (c.fastRel * det.envFast + (1.0 - c.fastRel) * level);

    det.envMed = (level > det.envMed)
        ? (c.medAtt * det.envMed + (1.0 - c.medAtt) * level)
        : (c.medRel * det.envMed + (1.0 - c.medRel) * level);

    det.envSlow = (level > det.envSlow)
        ? (c.slowAtt * det.envSlow + (1.0 - c.slowAtt) * level)
        : (c.slowRel * det.envSlow + (1.0 - c.slowRel) * level);

    constexpr double kFloor = 2.5e-4; // -72 dBFS noise floor guard
    const double fastDb = 20.0 * std::log10(std::max(det.envFast, kFloor));
    const double medDb  = 20.0 * std::log10(std::max(det.envMed,  kFloor));
    const double slowDb = 20.0 * std::log10(std::max(det.envSlow, kFloor));

    // Gentle gate near silence so noise floor isn't modulated
    const double envMaxDb = std::max(fastDb, slowDb);
    const double activity = std::clamp((envMaxDb - (-68.0)) / 10.0, 0.0, 1.0);

    // Differential transient extraction
    const double attDiff = std::max(0.0, fastDb - medDb);
    const double susDiff = 0.65 * std::max(0.0, slowDb - medDb)
                         + 0.35 * std::max(0.0, medDb - fastDb);

    const double attAmt = std::tanh(attDiff / 8.5) * activity;
    const double susAmt = std::tanh(susDiff / 8.5) * activity;

    const double targetAttDb = (attackPct * 0.01) * 15.0 * attAmt;
    const double targetSusDb = (sustainPct * 0.01) * 18.0 * susAmt;

    // Click-free gain & envelope smoothing (independent sustain release scaling)
    const double attCoeff = (std::abs(targetAttDb) > std::abs(det.smoothAttDb))
        ? smoothGainAttCoeff : smoothGainRelCoeff;
    det.smoothAttDb = attCoeff * det.smoothAttDb + (1.0 - attCoeff) * targetAttDb;

    const double susCoeff = (std::abs(targetSusDb) > std::abs(det.smoothSusDb))
        ? smoothGainAttCoeff : c.susGainRel;
    det.smoothSusDb = susCoeff * det.smoothSusDb + (1.0 - susCoeff) * targetSusDb;

    const double attEnvCoeff = (attAmt > det.smoothAttEnv) ? smoothGainAttCoeff : smoothGainRelCoeff;
    det.smoothAttEnv = attEnvCoeff * det.smoothAttEnv + (1.0 - attEnvCoeff) * attAmt;

    const double susEnvTarget = std::tanh(susDiff / 3.0) * activity;
    const double susEnvCoeff = (susEnvTarget > det.smoothSusEnv) ? smoothGainAttCoeff : c.susGainRel;
    det.smoothSusEnv = susEnvCoeff * det.smoothSusEnv + (1.0 - susEnvCoeff) * susEnvTarget;

    outAttDb = det.smoothAttDb;
    outSusDb = det.smoothSusDb;
    outAttEnv = det.smoothAttEnv;
    outSusEnv = det.smoothSusEnv;
    det.lastTotalDb = outAttDb + outSusDb;
    return det.lastTotalDb;
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        const juce::AudioBuffer<float>* sidechainBuffer)
{
    juce::ScopedNoDenormals noDenormals;

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    const bool isPowerOn = pCache.power.loadBool();
    const int modeIdx = pCache.mode.loadInt();
    const bool isMultiband = (modeIdx != 0);
    const int chModeIdx = std::clamp(pCache.channelMode.loadInt(), 0, params::kChannelModeCount - 1);
    const double lowXoverHz = static_cast<double>(pCache.lowXover.load());
    const double highXoverHz = static_cast<double>(pCache.highXover.load());
    const double speedVal = static_cast<double>(pCache.speed.load()) * 0.01;
    const double susSpeedVal = static_cast<double>(pCache.sustainSpeed.load()) * 0.01;

    const bool extScReq = pCache.extSc.loadBool();
    const double scHpfHz = static_cast<double>(pCache.scHpf.load());
    const double scLpfHz = static_cast<double>(pCache.scLpf.load());

    const bool lookaheadOn = pCache.lookahead.loadBool();
    const bool softClipOn = pCache.softClip.loadBool();
    const double clipCeilDb = static_cast<double>(pCache.clipCeiling.load());
    const bool autoGainOn = pCache.autoGain.loadBool();
    const bool deltaOn = pCache.delta.loadBool();
    const double mixVal = static_cast<double>(pCache.mix.load()) * 0.01;
    const double outDb = static_cast<double>(pCache.output.load());
    const double attTiltDb = static_cast<double>(pCache.attTilt.load());
    const double susTiltDb = static_cast<double>(pCache.susTilt.load());

    const bool hasExtScBus = (sidechainBuffer != nullptr
                              && sidechainBuffer->getNumChannels() > 0
                              && sidechainBuffer->getNumSamples() >= numSamples);
    const bool extScActive = extScReq && hasExtScBus;

    const int activeDelay = (lookaheadOn && delayCap > 0 ? lookaheadSamples : 0)
                          + (softClipOn ? clipOsLatencySamples : 0);
    currentLatencySamples.store(activeDelay, std::memory_order_relaxed);
    meterLookaheadActive.store(lookaheadOn, std::memory_order_relaxed);

    bool anySolo = false;
    std::array<bool, params::kNumBands> solo {};
    std::array<bool, params::kNumBands> mute {};
    for (int b = 0; b < params::kNumBands; ++b)
    {
        solo[static_cast<size_t>(b)] = pCache.solo[static_cast<size_t>(b)].loadBool();
        mute[static_cast<size_t>(b)] = pCache.mute[static_cast<size_t>(b)].loadBool();
        if (solo[static_cast<size_t>(b)])
            anySolo = true;
    }

    auto setSmooth = [&](juce::SmoothedValue<double>& sv, double val)
    {
        if (firstBlock) sv.setCurrentAndTargetValue(val);
        else sv.setTargetValue(val);
    };

    setSmooth(powerSmooth, isPowerOn ? 1.0 : 0.0);
    setSmooth(modeBlendSmooth, isMultiband ? 1.0 : 0.0);
    setSmooth(msBlendSmooth, (chModeIdx == 1) ? 1.0 : 0.0);
    setSmooth(linkBlendSmooth, (chModeIdx == 0) ? 1.0 : 0.0);
    setSmooth(lookaheadBlendSmooth, (lookaheadOn && delayCap > 0) ? 1.0 : 0.0);
    setSmooth(lowXoverSmooth, lowXoverHz);
    setSmooth(highXoverSmooth, highXoverHz);
    setSmooth(speedSmooth, speedVal);
    setSmooth(sustainSpeedSmooth, susSpeedVal);
    setSmooth(extScBlendSmooth, extScActive ? 1.0 : 0.0);
    setSmooth(scHpfSmooth, scHpfHz);
    setSmooth(scLpfSmooth, scLpfHz);
    setSmooth(scHpfActiveSmooth, (scHpfHz > 20.5) ? 1.0 : 0.0);
    setSmooth(scLpfActiveSmooth, (scLpfHz < 19950.0) ? 1.0 : 0.0);
    setSmooth(mixSmooth, mixVal);
    setSmooth(outputSmooth, nbundle::dsp::dbToLin(outDb));
    setSmooth(deltaSmooth, deltaOn ? 1.0 : 0.0);
    setSmooth(softClipSmooth, softClipOn ? 1.0 : 0.0);
    setSmooth(clipCeilingSmooth, nbundle::dsp::dbToLin(std::clamp(clipCeilDb, -12.0, 0.0)));
    setSmooth(autoGainSmooth, autoGainOn ? 1.0 : 0.0);
    setSmooth(attTiltSmooth, std::clamp(attTiltDb, -6.0, 6.0));
    setSmooth(susTiltSmooth, std::clamp(susTiltDb, -6.0, 6.0));

    std::array<double, params::kNumBands> targetShapeScales { 1.0, 1.0, 1.0 };
    for (int b = 0; b < params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        setSmooth(attackSmooth[ub], static_cast<double>(pCache.attack[ub].load()));
        setSmooth(sustainSmooth[ub], static_cast<double>(pCache.sustain[ub].load()));
        setSmooth(bandGainSmooth[ub], nbundle::dsp::dbToLin(static_cast<double>(pCache.gain[ub].load())));

        const bool active = anySolo ? solo[ub] : !mute[ub];
        setSmooth(bandActiveSmooth[ub], active ? 1.0 : 0.0);

        const int shapeIdx = std::clamp(pCache.shape[ub].loadInt(), 0, params::kShapeCount - 1);
        targetShapeScales[ub] = params::kShapeScales[static_cast<size_t>(shapeIdx)];
        setSmooth(shapeScaleSmooth[ub], targetShapeScales[ub]);
    }
    firstBlock = false;

    // Initialize crossovers, focus filters & envelope coefficients on first block
    if (lastLowXoverHz < 0.0)
    {
        lastLowXoverHz = lowXoverHz;
        lastHighXoverHz = highXoverHz;
        for (int ch = 0; ch < 2; ++ch)
        {
            xover[static_cast<size_t>(ch)].setCrossovers(sr, lastLowXoverHz, lastHighXoverHz);
            detXover[static_cast<size_t>(ch)].setCrossovers(sr, lastLowXoverHz, lastHighXoverHz);
        }
    }
    if (lastScHpfHz < 0.0)
    {
        lastScHpfHz = scHpfHz;
        lastScLpfHz = scLpfHz;
        for (int ch = 0; ch < 2; ++ch)
        {
            const size_t uch = static_cast<size_t>(ch);
            scHpfFilterA[uch].setHighpass(sr, lastScHpfHz, 0.70710678);
            scHpfFilterB[uch].setHighpass(sr, lastScHpfHz, 0.70710678);
            scLpfFilterA[uch].setLowpass(sr, lastScLpfHz, 0.70710678);
            scLpfFilterB[uch].setLowpass(sr, lastScLpfHz, 0.70710678);
        }
    }
    if (lastSpeedVal < 0.0)
    {
        lastSpeedVal = speedVal;
        lastSusSpeedVal = susSpeedVal;
        lastShapeScale = targetShapeScales;
        fbCoeffs = computeEnvCoeffs(lastSpeedVal, lastSusSpeedVal, 0, false, lastShapeScale[0]);
        for (int b = 0; b < params::kNumBands; ++b)
            mbCoeffs[static_cast<size_t>(b)] = computeEnvCoeffs(lastSpeedVal, lastSusSpeedVal, b, true, lastShapeScale[static_cast<size_t>(b)]);
    }

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;
    const float* scChL = extScActive ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* scChR = extScActive
        ? ((sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : scChL)
        : nullptr;

    double blockInPeakL = 0.0, blockInPeakR = 0.0;
    double blockOutPeakL = 0.0, blockOutPeakR = 0.0;
    double blockMaxGainModDb = 0.0;
    std::array<double, params::kNumBands> blockBandGainDb { 0.0, 0.0, 0.0 };
    bool blockClipped = false;

    auto maxAbsPair = [](double a, double b) noexcept -> double
    {
        return (std::abs(a) >= std::abs(b)) ? a : b;
    };

    for (int chunkStart = 0; chunkStart < numSamples; chunkStart += kOsChunkSize)
    {
        const int chunkLen = std::min(kOsChunkSize, numSamples - chunkStart);
        bool anyClipInChunk = softClipOn;

        for (int k = 0; k < chunkLen; ++k)
        {
            const int i = chunkStart + k;
            const size_t uk = static_cast<size_t>(k);

            const double inL = static_cast<double>(chL[i]);
            const double inR = chR ? static_cast<double>(chR[i]) : inL;
            const double rawScL = scChL ? static_cast<double>(scChL[i]) : inL;
            const double rawScR = scChR ? static_cast<double>(scChR[i]) : inR;

            const double pwr = powerSmooth.getNextValue();
            const double mbBlend = modeBlendSmooth.getNextValue();
            const double msBlend = msBlendSmooth.getNextValue();
            const double linkBlend = linkBlendSmooth.getNextValue();
            const double laBlend = lookaheadBlendSmooth.getNextValue();
            const double curLowX = lowXoverSmooth.getNextValue();
            const double curHighX = highXoverSmooth.getNextValue();
            const double curSpeed = speedSmooth.getNextValue();
            const double curSusSpeed = sustainSpeedSmooth.getNextValue();
            const double extBlend = extScBlendSmooth.getNextValue();
            const double curScHpf = scHpfSmooth.getNextValue();
            const double curScLpf = scLpfSmooth.getNextValue();
            const double hpfAct = scHpfActiveSmooth.getNextValue();
            const double lpfAct = scLpfActiveSmooth.getNextValue();
            const double mix = mixSmooth.getNextValue();
            const double outTrim = outputSmooth.getNextValue();
            const double deltaBlend = deltaSmooth.getNextValue();
            const double clipBlend = softClipSmooth.getNextValue();
            const double curClipCeil = clipCeilingSmooth.getNextValue();
            const double autoBlend = autoGainSmooth.getNextValue();
            const double curAttTilt = attTiltSmooth.getNextValue();
            const double curSusTilt = susTiltSmooth.getNextValue();

            std::array<double, params::kNumBands> attPct {};
            std::array<double, params::kNumBands> susPct {};
            std::array<double, params::kNumBands> bGain {};
            std::array<double, params::kNumBands> bAct {};
            std::array<double, params::kNumBands> bShape {};
            for (int b = 0; b < params::kNumBands; ++b)
            {
                const size_t ub = static_cast<size_t>(b);
                attPct[ub] = attackSmooth[ub].getNextValue();
                susPct[ub] = sustainSmooth[ub].getNextValue();
                bGain[ub]  = bandGainSmooth[ub].getNextValue();
                bAct[ub]   = bandActiveSmooth[ub].getNextValue();
                bShape[ub] = shapeScaleSmooth[ub].getNextValue();
            }

            // Smooth TPT SVF crossover & filter updates (every 4 samples when smoothing for zero-click live sweeps)
            if ((i & 3) == 0)
            {
                if (std::abs(curLowX - lastLowXoverHz) > 0.02 || std::abs(curHighX - lastHighXoverHz) > 0.05)
                {
                    lastLowXoverHz = curLowX;
                    lastHighXoverHz = curHighX;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        xover[static_cast<size_t>(ch)].setCrossovers(sr, lastLowXoverHz, lastHighXoverHz);
                        detXover[static_cast<size_t>(ch)].setCrossovers(sr, lastLowXoverHz, lastHighXoverHz);
                    }
                }
                if (std::abs(curScHpf - lastScHpfHz) > 0.05 || std::abs(curScLpf - lastScLpfHz) > 0.25)
                {
                    lastScHpfHz = curScHpf;
                    lastScLpfHz = curScLpf;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const size_t uch = static_cast<size_t>(ch);
                        scHpfFilterA[uch].setHighpass(sr, lastScHpfHz, 0.70710678);
                        scHpfFilterB[uch].setHighpass(sr, lastScHpfHz, 0.70710678);
                        scLpfFilterA[uch].setLowpass(sr, lastScLpfHz, 0.70710678);
                        scLpfFilterB[uch].setLowpass(sr, lastScLpfHz, 0.70710678);
                    }
                }
            }
            if ((i & 15) == 0)
            {
                bool envDirty = (std::abs(curSpeed - lastSpeedVal) > 1.0e-4
                              || std::abs(curSusSpeed - lastSusSpeedVal) > 1.0e-4);
                for (int b = 0; b < params::kNumBands; ++b)
                    if (std::abs(bShape[static_cast<size_t>(b)] - lastShapeScale[static_cast<size_t>(b)]) > 1.0e-4)
                        envDirty = true;

                if (envDirty)
                {
                    lastSpeedVal = curSpeed;
                    lastSusSpeedVal = curSusSpeed;
                    lastShapeScale = bShape;
                    fbCoeffs = computeEnvCoeffs(lastSpeedVal, lastSusSpeedVal, 0, false, lastShapeScale[0]);
                    for (int b = 0; b < params::kNumBands; ++b)
                        mbCoeffs[static_cast<size_t>(b)] = computeEnvCoeffs(lastSpeedVal, lastSusSpeedVal, b, true, lastShapeScale[static_cast<size_t>(b)]);
                }
            }

            // --- Detection source (Main vs External Sidechain) + Focus Filter (SC HPF/LPF) ---
            const double detSrcL = inL + extBlend * (rawScL - inL);
            const double detSrcR = inR + extBlend * (rawScR - inR);

            const double hpL = scHpfFilterB[0].process(scHpfFilterA[0].process(detSrcL));
            const double hpR = scHpfFilterB[1].process(scHpfFilterA[1].process(detSrcR));
            double detFiltL = detSrcL + hpfAct * (hpL - detSrcL);
            double detFiltR = detSrcR + hpfAct * (hpR - detSrcR);

            const double lpL = scLpfFilterB[0].process(scLpfFilterA[0].process(detFiltL));
            const double lpR = scLpfFilterB[1].process(scLpfFilterA[1].process(detFiltR));
            detFiltL = detFiltL + lpfAct * (lpL - detFiltL);
            detFiltR = detFiltR + lpfAct * (lpR - detFiltR);

            // Compute detector levels for Stereo / M-S / Dual-Mono
            auto computeDetLevels = [&](double dL, double dR, double& lvl0, double& lvl1) noexcept
            {
                const double aL = std::abs(dL);
                const double aR = std::abs(dR);
                const double linked = 0.75 * std::max(aL, aR) + 0.25 * 0.5 * (aL + aR);
                const double lr0 = aL + linkBlend * (linked - aL);
                const double lr1 = aR + linkBlend * (linked - aR);
                const double ms0 = std::abs(0.5 * (dL + dR));
                const double ms1 = std::abs(0.5 * (dL - dR));
                lvl0 = lr0 + msBlend * (ms0 - lr0);
                lvl1 = lr1 + msBlend * (ms1 - lr1);
            };

            // --- Fullband detectors (run ahead on un-delayed detection input) ---
            double fbLvl0 = 0.0, fbLvl1 = 0.0;
            computeDetLevels(detFiltL, detFiltR, fbLvl0, fbLvl1);
            double fbAttDb0 = 0.0, fbSusDb0 = 0.0, fbAttEnv0 = 0.0, fbSusEnv0 = 0.0;
            double fbAttDb1 = 0.0, fbSusDb1 = 0.0, fbAttEnv1 = 0.0, fbSusEnv1 = 0.0;
            const double fbTotalDb0 = processBandDetector(fullbandDet[0], fbCoeffs, fbLvl0, attPct[0], susPct[0], fbAttDb0, fbSusDb0, fbAttEnv0, fbSusEnv0);
            const double fbTotalDb1 = processBandDetector(fullbandDet[1], fbCoeffs, fbLvl1, attPct[0], susPct[0], fbAttDb1, fbSusDb1, fbAttEnv1, fbSusEnv1);
            const double fbLin0 = nbundle::dsp::dbToLin(fbTotalDb0) * bGain[0] * bAct[0];
            const double fbLin1 = nbundle::dsp::dbToLin(fbTotalDb1) * bGain[0] * bAct[0];
            const double fbAttDb = maxAbsPair(fbAttDb0, fbAttDb1);
            const double fbSusDb = maxAbsPair(fbSusDb0, fbSusDb1);

            // --- 3-Band LR4 crossovers (audio path + independent detection path) ---
            double loL = 0.0, midL = 0.0, hiL = 0.0;
            double loR = 0.0, midR = 0.0, hiR = 0.0;
            xover[0].process(inL, loL, midL, hiL);
            xover[1].process(inR, loR, midR, hiR);

            double detLoL = 0.0, detMidL = 0.0, detHiL = 0.0;
            double detLoR = 0.0, detMidR = 0.0, detHiR = 0.0;
            detXover[0].process(detFiltL, detLoL, detMidL, detHiL);
            detXover[1].process(detFiltR, detLoR, detMidR, detHiR);

            const std::array<double, params::kNumBands> bDetL { detLoL, detMidL, detHiL };
            const std::array<double, params::kNumBands> bDetR { detLoR, detMidR, detHiR };

            // --- Comb-free 1.5 ms Lookahead delay ring (single fractional read tap slews smoothly from 0 to lookaheadSamples) ---
            double dryL = inL;
            double dryR = inR;
            std::array<double, params::kNumBands> dInL { loL, midL, hiL };
            std::array<double, params::kNumBands> dInR { loR, midR, hiR };
            if (delayCap > 0)
            {
                const size_t wBase = static_cast<size_t>(delayWritePos * kDelayChannels);
                delayRing[wBase + 0] = inL;
                delayRing[wBase + 1] = inR;
                delayRing[wBase + 2] = loL;
                delayRing[wBase + 3] = loR;
                delayRing[wBase + 4] = midL;
                delayRing[wBase + 5] = midR;
                delayRing[wBase + 6] = hiL;
                delayRing[wBase + 7] = hiR;

                const double delayF = laBlend * static_cast<double>(lookaheadSamples);
                if (delayF <= 1.0e-4)
                {
                    // Zero-latency tap (exact passthrough)
                }
                else if (delayF >= static_cast<double>(lookaheadSamples) - 1.0e-4)
                {
                    const int rPos = (delayWritePos - lookaheadSamples) & delayMask;
                    const size_t rBase = static_cast<size_t>(rPos * kDelayChannels);
                    dryL    = delayRing[rBase + 0];
                    dryR    = delayRing[rBase + 1];
                    dInL[0] = delayRing[rBase + 2];
                    dInR[0] = delayRing[rBase + 3];
                    dInL[1] = delayRing[rBase + 4];
                    dInR[1] = delayRing[rBase + 5];
                    dInL[2] = delayRing[rBase + 6];
                    dInR[2] = delayRing[rBase + 7];
                }
                else
                {
                    // Single-tap linear fractional delay slew (zero comb-filtering during toggle!)
                    const int d0 = static_cast<int>(std::floor(delayF));
                    const int d1 = std::min(lookaheadSamples, d0 + 1);
                    const double frac = delayF - static_cast<double>(d0);
                    const size_t r0 = static_cast<size_t>(((delayWritePos - d0) & delayMask) * kDelayChannels);
                    const size_t r1 = static_cast<size_t>(((delayWritePos - d1) & delayMask) * kDelayChannels);
                    dryL    = delayRing[r0 + 0] + frac * (delayRing[r1 + 0] - delayRing[r0 + 0]);
                    dryR    = delayRing[r0 + 1] + frac * (delayRing[r1 + 1] - delayRing[r0 + 1]);
                    dInL[0] = delayRing[r0 + 2] + frac * (delayRing[r1 + 2] - delayRing[r0 + 2]);
                    dInR[0] = delayRing[r0 + 3] + frac * (delayRing[r1 + 3] - delayRing[r0 + 3]);
                    dInL[1] = delayRing[r0 + 4] + frac * (delayRing[r1 + 4] - delayRing[r0 + 4]);
                    dInR[1] = delayRing[r0 + 5] + frac * (delayRing[r1 + 5] - delayRing[r0 + 5]);
                    dInL[2] = delayRing[r0 + 6] + frac * (delayRing[r1 + 6] - delayRing[r0 + 6]);
                    dInR[2] = delayRing[r0 + 7] + frac * (delayRing[r1 + 7] - delayRing[r0 + 7]);
                }

                delayWritePos = (delayWritePos + 1) & delayMask;
            }

            blockInPeakL = std::max(blockInPeakL, std::abs(dryL));
            blockInPeakR = std::max(blockInPeakR, std::abs(dryR));

            auto applyChannelGain = [&](double aL, double aR, double g0, double g1, double& oL, double& oR) noexcept
            {
                const double lrL = aL * g0;
                const double lrR = aR * g1;
                const double aM = 0.5 * (aL + aR);
                const double aS = 0.5 * (aL - aR);
                const double msL = aM * g0 + aS * g1;
                const double msR = aM * g0 - aS * g1;
                oL = lrL + msBlend * (msL - lrL);
                oR = lrR + msBlend * (msR - lrR);
            };

            double fbL = 0.0, fbR = 0.0;
            applyChannelGain(dryL, dryR, fbLin0, fbLin1, fbL, fbR);

            double mbL = 0.0, mbR = 0.0;
            double mbWeightedAttDb = 0.0, mbWeightedSusDb = 0.0, mbWeightSum = 1.0e-6;
            double mbAttEnv0 = 0.0, mbSusEnv0 = 0.0;
            double mbAttEnv1 = 0.0, mbSusEnv1 = 0.0;

            for (int b = 0; b < params::kNumBands; ++b)
            {
                const size_t ub = static_cast<size_t>(b);
                double lvl0 = 0.0, lvl1 = 0.0;
                computeDetLevels(bDetL[ub], bDetR[ub], lvl0, lvl1);

                double aDb0 = 0.0, sDb0 = 0.0, aEnv0 = 0.0, sEnv0 = 0.0;
                double aDb1 = 0.0, sDb1 = 0.0, aEnv1 = 0.0, sEnv1 = 0.0;
                const double totDb0 = processBandDetector(bandDet[0][ub], mbCoeffs[ub], lvl0, attPct[ub], susPct[ub], aDb0, sDb0, aEnv0, sEnv0);
                const double totDb1 = processBandDetector(bandDet[1][ub], mbCoeffs[ub], lvl1, attPct[ub], susPct[ub], aDb1, sDb1, aEnv1, sEnv1);

                const double lin0 = nbundle::dsp::dbToLin(totDb0) * bGain[ub] * bAct[ub];
                const double lin1 = nbundle::dsp::dbToLin(totDb1) * bGain[ub] * bAct[ub];

                double bOutL = 0.0, bOutR = 0.0;
                applyChannelGain(dInL[ub], dInR[ub], lin0, lin1, bOutL, bOutR);
                mbL += bOutL;
                mbR += bOutR;

                const double aDb = maxAbsPair(aDb0, aDb1);
                const double sDb = maxAbsPair(sDb0, sDb1);
                const double totDb = maxAbsPair(totDb0, totDb1);

                // Energy-weighted aggregate curve for OLED display & dynamic tone tilt
                const double w = (std::abs(dInL[ub]) + std::abs(dInR[ub])) * 0.5 * bAct[ub] + 1.0e-5;
                mbWeightedAttDb += aDb * w;
                mbWeightedSusDb += sDb * w;
                mbAttEnv0 += aEnv0 * w;
                mbSusEnv0 += sEnv0 * w;
                mbAttEnv1 += aEnv1 * w;
                mbSusEnv1 += sEnv1 * w;
                mbWeightSum += w;

                if (std::abs(totDb) > std::abs(blockBandGainDb[ub]))
                    blockBandGainDb[ub] = totDb;
            }
            mbWeightedAttDb /= mbWeightSum;
            mbWeightedSusDb /= mbWeightSum;
            mbAttEnv0 /= mbWeightSum;
            mbSusEnv0 /= mbWeightSum;
            mbAttEnv1 /= mbWeightSum;
            mbSusEnv1 /= mbWeightSum;

            // Crossfade Single <-> 3-Band
            double wetL = fbL + mbBlend * (mbL - fbL);
            double wetR = fbR + mbBlend * (mbR - fbR);

            // Dynamic Attack / Sustain Spectral Tone Tilt (1st-order 1.2 kHz pivot, unity at 0 dB)
            const double attEnv0 = fbAttEnv0 + mbBlend * (mbAttEnv0 - fbAttEnv0);
            const double susEnv0 = fbSusEnv0 + mbBlend * (mbSusEnv0 - fbSusEnv0);
            const double attEnv1 = fbAttEnv1 + mbBlend * (mbAttEnv1 - fbAttEnv1);
            const double susEnv1 = fbSusEnv1 + mbBlend * (mbSusEnv1 - fbSusEnv1);

            const double attEnvL = attEnv0 + msBlend * (std::max(attEnv0, attEnv1) - attEnv0);
            const double susEnvL = susEnv0 + msBlend * (std::max(susEnv0, susEnv1) - susEnv0);
            const double attEnvR = attEnv1 + msBlend * (std::max(attEnv0, attEnv1) - attEnv1);
            const double susEnvR = susEnv1 + msBlend * (std::max(susEnv0, susEnv1) - susEnv1);

            const double tiltDbL = std::clamp(attEnvL * curAttTilt + susEnvL * curSusTilt, -9.0, 9.0);
            const double tiltDbR = std::clamp(attEnvR * curAttTilt + susEnvR * curSusTilt, -9.0, 9.0);
            wetL = tiltFilter[0].process(wetL, tiltDbL);
            wetR = tiltFilter[1].process(wetR, tiltDbR);

            const double visAttDb = fbAttDb + mbBlend * (mbWeightedAttDb - fbAttDb);
            const double visSusDb = fbSusDb + mbBlend * (mbWeightedSusDb - fbSusDb);
            const double visTotalDb = visAttDb + visSusDb;

            if (std::abs(visTotalDb) > std::abs(blockMaxGainModDb))
                blockMaxGainModDb = visTotalDb;

            // K-weighted 1:1 perceptual Auto-Gain (latency-aligned dry vs wet)
            const double kInL = kwIn[0].process(dryL);
            const double kInR = kwIn[1].process(dryR);
            const double kOutL = kwOut[0].process(wetL);
            const double kOutR = kwOut[1].process(wetR);

            const double inSq = 0.5 * (kInL * kInL + kInR * kInR);
            const double outSq = 0.5 * (kOutL * kOutL + kOutR * kOutR);
            kwInMs = kwRmsCoeff * kwInMs + (1.0 - kwRmsCoeff) * inSq;
            kwOutMs = kwRmsCoeff * kwOutMs + (1.0 - kwRmsCoeff) * outSq;

            double targetAutoLin = 1.0;
            if (kwInMs > 3.0e-6 && kwOutMs > 3.0e-6) // > -55 dBFS
            {
                targetAutoLin = std::sqrt(kwInMs / kwOutMs);
                targetAutoLin = std::clamp(targetAutoLin, 0.2511886, 3.9810717); // +/- 12 dB
            }
            currentAutoGainLin = autoGainSmoothCoeff * currentAutoGainLin
                               + (1.0 - autoGainSmoothCoeff) * targetAutoLin;

            const double appliedAutoGain = 1.0 + autoBlend * (currentAutoGainLin - 1.0);
            wetL *= appliedAutoGain;
            wetR *= appliedAutoGain;

            // Phase-matched dry reference (dIn[0]+dIn[1]+dIn[2] carries exact LR4 allpass phase in 3-Band mode)
            const double mbDryL = dInL[0] + dInL[1] + dInL[2];
            const double mbDryR = dInR[0] + dInR[1] + dInR[2];
            const double phaseDryL = dryL + mbBlend * (mbDryL - dryL);
            const double phaseDryR = dryR + mbBlend * (mbDryR - dryR);

            // Mix & Delta (latency- and phase-aligned dry reference)
            const double mixedL = phaseDryL + mix * (wetL - phaseDryL);
            const double mixedR = phaseDryR + mix * (wetR - phaseDryR);
            const double diffL = wetL - phaseDryL;
            const double diffR = wetR - phaseDryR;

            double stageL = (mixedL + deltaBlend * (diffL - mixedL)) * outTrim;
            double stageR = (mixedR + deltaBlend * (diffR - mixedR)) * outTrim;

            // DC blocker before final soft clipper so ceiling is strictly respected
            stageL = dcBlocker[0].process(stageL);
            stageR = dcBlocker[1].process(stageR);

            stageChunk[0][uk] = stageL;
            stageChunk[1][uk] = stageR;
            dryChunk[0][uk]   = dryL;
            dryChunk[1][uk]   = dryR;
            pwrChunk[uk]      = pwr;
            clipBlendChunk[uk] = clipBlend;
            clipCeilChunk[uk] = curClipCeil;
            visAttChunk[uk]   = visAttDb;
            visSusChunk[uk]   = visSusDb;
            if (clipBlend > 1.0e-5)
                anyClipInChunk = true;
        }

        // 2x Oversampled Polyphase Half-Band ADAA1 Soft Clip (phase-aligned clip crossfade INSIDE OS!)
        if (anyClipInChunk)
        {
            double* osInL = clipOsBuffer.getWritePointer(0);
            double* osInR = clipOsBuffer.getWritePointer(1);
            for (int k = 0; k < chunkLen; ++k)
            {
                osInL[k] = stageChunk[0][static_cast<size_t>(k)];
                osInR[k] = stageChunk[1][static_cast<size_t>(k)];
            }

            auto baseBlock = juce::dsp::AudioBlock<double>(clipOsBuffer).getSubBlock(0, static_cast<size_t>(chunkLen));
            auto osBlock = clipOversampler.processSamplesUp(baseBlock);
            const size_t osLen = osBlock.getNumSamples();
            double* upL = osBlock.getChannelPointer(0);
            double* upR = osBlock.getChannelPointer(1);

            for (size_t osIdx = 0; osIdx < osLen; ++osIdx)
            {
                const size_t baseIdx = std::min(static_cast<size_t>(chunkLen - 1), osIdx >> 1);
                const double safeCeil = std::max(0.05, clipCeilChunk[baseIdx]);
                const double driveCeil = safeCeil * 0.985;
                const double invDrive = 1.0 / driveCeil;
                const double cBlend = clipBlendChunk[baseIdx];

                const double xL = upL[osIdx];
                const double xR = upR[osIdx];
                const double yL = driveCeil * softClipper[0].process(xL * invDrive);
                const double yR = driveCeil * softClipper[1].process(xR * invDrive);

                // Phase-coherent clip blend inside oversampler (eliminates OS latency mismatch!)
                upL[osIdx] = xL + cBlend * (yL - xL);
                upR[osIdx] = xR + cBlend * (yR - xR);
            }

            clipOversampler.processSamplesDown(baseBlock);
            clipOsActiveLastChunk = true;
        }
        else if (clipOsActiveLastChunk)
        {
            clipOversampler.reset();
            softClipper[0].reset();
            softClipper[1].reset();
            clipGuardGain = 1.0;
            clipOsActiveLastChunk = false;
        }

        const double* clippedBufL = clipOsBuffer.getReadPointer(0);
        const double* clippedBufR = clipOsBuffer.getReadPointer(1);

        // Fractional delay helper to align Dry Bypass with 2x OS latency when Soft Clip is active
        const int osD0 = static_cast<int>(std::floor(clipOsLatencyExact));
        const int osD1 = osD0 + 1;
        const double osDFrac = clipOsLatencyExact - static_cast<double>(osD0);

        for (int k = 0; k < chunkLen; ++k)
        {
            const int i = chunkStart + k;
            const size_t uk = static_cast<size_t>(k);

            double stageL = stageChunk[0][uk];
            double stageR = stageChunk[1][uk];

            // Keep dry bypass ring always fed so Dry Bypass matches OS latency seamlessly
            dryOsDelayBuf[0][static_cast<size_t>(dryOsDelayWritePos)] = dryChunk[0][uk];
            dryOsDelayBuf[1][static_cast<size_t>(dryOsDelayWritePos)] = dryChunk[1][uk];
            double dryL = dryChunk[0][uk];
            double dryR = dryChunk[1][uk];

            if (anyClipInChunk)
            {
                const double safeClipCeil = std::max(0.05, clipCeilChunk[uk]);
                if (clipBlendChunk[uk] > 0.5 && (std::abs(stageL) > safeClipCeil * 0.78 || std::abs(stageR) > safeClipCeil * 0.78))
                    blockClipped = true;

                // Smooth micro-gain ceiling guard instead of un-antialiased 1x hard std::clamp
                const double outL2x = clippedBufL[k];
                const double outR2x = clippedBufR[k];
                const double pk = std::max(std::abs(outL2x), std::abs(outR2x));
                if (clipBlendChunk[uk] > 0.5 && pk > safeClipCeil)
                {
                    const double req = safeClipCeil / std::max(1.0e-7, pk);
                    if (req < clipGuardGain)
                        clipGuardGain = req;
                }
                else if (clipGuardGain < 1.0)
                {
                    clipGuardGain += clipGuardRelCoeff * (1.0 - clipGuardGain);
                    if (clipGuardGain > 0.99995)
                        clipGuardGain = 1.0;
                }
                stageL = outL2x * clipGuardGain;
                stageR = outR2x * clipGuardGain;

                // Delay-align dry bypass path to match 2x OS latency
                const int r0 = (dryOsDelayWritePos - osD0) & kDryOsDelayMask;
                const int r1 = (dryOsDelayWritePos - osD1) & kDryOsDelayMask;
                dryL = dryOsDelayBuf[0][static_cast<size_t>(r0)]
                     + osDFrac * (dryOsDelayBuf[0][static_cast<size_t>(r1)] - dryOsDelayBuf[0][static_cast<size_t>(r0)]);
                dryR = dryOsDelayBuf[1][static_cast<size_t>(r0)]
                     + osDFrac * (dryOsDelayBuf[1][static_cast<size_t>(r1)] - dryOsDelayBuf[1][static_cast<size_t>(r0)]);
            }
            dryOsDelayWritePos = (dryOsDelayWritePos + 1) & kDryOsDelayMask;

            // Power bypass crossfade (latency-aligned dry buffer)
            const double pwr = pwrChunk[uk];
            const double finalL = dryL + pwr * (stageL - dryL);
            const double finalR = dryR + pwr * (stageR - dryR);

            chL[i] = static_cast<float>(finalL);
            if (chR)
                chR[i] = static_cast<float>(finalR);

            blockOutPeakL = std::max(blockOutPeakL, std::abs(finalL));
            blockOutPeakR = std::max(blockOutPeakR, std::abs(finalR));

            // Accumulate OLED scrolling scope column (time-aligned dry vs out)
            const float curInPk = static_cast<float>(std::max(std::abs(dryL), std::abs(dryR)));
            const float curOutPk = static_cast<float>(std::max(std::abs(finalL), std::abs(finalR)));
            const double visAttDb = visAttChunk[uk];
            const double visSusDb = visSusChunk[uk];
            const double visTotalDb = visAttDb + visSusDb;
            accumInPeak = std::max(accumInPeak, curInPk);
            accumOutPeak = std::max(accumOutPeak, curOutPk);
            if (std::abs(visAttDb) > std::abs(accumAttDb)) accumAttDb = static_cast<float>(visAttDb);
            if (std::abs(visSusDb) > std::abs(accumSusDb)) accumSusDb = static_cast<float>(visSusDb);
            if (std::abs(visTotalDb) > std::abs(accumTotalDb)) accumTotalDb = static_cast<float>(visTotalDb);

            if (++scopeSampleCounter >= scopeHopSamples)
            {
                scopeSampleCounter = 0;
                const int wp = scopeWritePos.load(std::memory_order_relaxed);
                scopeRing[static_cast<size_t>(wp)] = ScopeFrame {
                    std::clamp(accumInPeak, 0.0f, 1.25f),
                    std::clamp(accumOutPeak, 0.0f, 1.25f),
                    static_cast<float>(std::clamp(accumAttDb, -18.0f, 18.0f)),
                    static_cast<float>(std::clamp(accumSusDb, -18.0f, 18.0f)),
                    static_cast<float>(std::clamp(accumTotalDb, -18.0f, 18.0f))
                };
                scopeWritePos.store((wp + 1) % kScopeSize, std::memory_order_release);

                accumInPeak = accumOutPeak = 0.0f;
                accumAttDb = accumSusDb = accumTotalDb = 0.0f;
            }
        }
    }

    // Update atomic meters
    auto smoothMeter = [](std::atomic<float>& atom, float targetDb)
    {
        const float prev = atom.load(std::memory_order_relaxed);
        const float next = (targetDb > prev) ? targetDb : (prev * 0.78f + targetDb * 0.22f);
        atom.store(next, std::memory_order_relaxed);
    };

    smoothMeter(meterInDbL,  static_cast<float>(nbundle::dsp::linToDb(blockInPeakL)));
    smoothMeter(meterInDbR,  static_cast<float>(nbundle::dsp::linToDb(blockInPeakR)));
    smoothMeter(meterOutDbL, static_cast<float>(nbundle::dsp::linToDb(blockOutPeakL)));
    smoothMeter(meterOutDbR, static_cast<float>(nbundle::dsp::linToDb(blockOutPeakR)));

    meterGainModDb.store(static_cast<float>(blockMaxGainModDb), std::memory_order_relaxed);
    meterAutoGainDb.store(static_cast<float>(nbundle::dsp::linToDb(currentAutoGainLin)), std::memory_order_relaxed);
    for (int b = 0; b < params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        const float val = isMultiband ? static_cast<float>(blockBandGainDb[ub])
                                      : (b == 0 ? static_cast<float>(blockMaxGainModDb) : 0.0f);
        meterBandGainDb[ub].store(val, std::memory_order_relaxed);
    }
    meterClipActive.store(blockClipped, std::memory_order_relaxed);
    meterIsMultiband.store(isMultiband, std::memory_order_relaxed);
    meterLowXoverHz.store(static_cast<float>(lowXoverHz), std::memory_order_relaxed);
    meterHighXoverHz.store(static_cast<float>(highXoverHz), std::memory_order_relaxed);
    meterChannelMode.store(chModeIdx, std::memory_order_relaxed);
    meterExtScActive.store(extScActive, std::memory_order_relaxed);
    meterScHpfHz.store(static_cast<float>(scHpfHz), std::memory_order_relaxed);
    meterScLpfHz.store(static_cast<float>(scLpfHz), std::memory_order_relaxed);
    meterClipCeilingDb.store(static_cast<float>(clipCeilDb), std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inDbL = meterInDbL.load(std::memory_order_relaxed);
    s.inDbR = meterInDbR.load(std::memory_order_relaxed);
    s.outDbL = meterOutDbL.load(std::memory_order_relaxed);
    s.outDbR = meterOutDbR.load(std::memory_order_relaxed);
    s.gainModDb = meterGainModDb.load(std::memory_order_relaxed);
    s.autoGainDb = meterAutoGainDb.load(std::memory_order_relaxed);
    for (int b = 0; b < params::kNumBands; ++b)
        s.bandGainDb[static_cast<size_t>(b)] = meterBandGainDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
    s.clipActive = meterClipActive.load(std::memory_order_relaxed);
    s.isMultiband = meterIsMultiband.load(std::memory_order_relaxed);
    s.lookaheadActive = meterLookaheadActive.load(std::memory_order_relaxed);
    s.latencySamples = currentLatencySamples.load(std::memory_order_relaxed);
    s.lowXoverHz = meterLowXoverHz.load(std::memory_order_relaxed);
    s.highXoverHz = meterHighXoverHz.load(std::memory_order_relaxed);
    s.channelMode = meterChannelMode.load(std::memory_order_relaxed);
    s.extScActive = meterExtScActive.load(std::memory_order_relaxed);
    s.scHpfHz = meterScHpfHz.load(std::memory_order_relaxed);
    s.scLpfHz = meterScLpfHz.load(std::memory_order_relaxed);
    s.clipCeilingDb = meterClipCeilingDb.load(std::memory_order_relaxed);
    return s;
}

void Processor::copyScopeHistory(ScopeFrame* dest, int count) const noexcept
{
    if (dest == nullptr || count <= 0)
        return;
    const int n = std::min(count, kScopeSize);
    const int wp = scopeWritePos.load(std::memory_order_acquire);
    const int start = (wp - n + kScopeSize) % kScopeSize;
    for (int i = 0; i < n; ++i)
        dest[i] = scopeRing[static_cast<size_t>((start + i) % kScopeSize)];
}
} // namespace NTraShaper

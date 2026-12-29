#include "NClipProcessor.h"
#include <algorithm>
#include <cmath>

namespace NClip
{
//==============================================================================
// Closed-form ADAA1 Clipper (HARD quadratic knee, SOFT C1 tanh, CUBIC C1)
//==============================================================================
double Processor::AdaaClipper::evalHard(double u, double kneeNorm) noexcept
{
    const double au = std::abs(u);
    const double w = kneeNorm * 0.50;
    if (w < 1.0e-4)
        return std::clamp(u, -1.0, 1.0);

    const double t = 1.0 - w;
    if (au <= t)
        return u;
    if (au >= 1.0 + w)
        return (u >= 0.0) ? 1.0 : -1.0;

    const double d = au - t;
    const double y = t + d - (d * d) / (4.0 * w);
    return (u >= 0.0) ? y : -y;
}

double Processor::AdaaClipper::antiHard(double u, double kneeNorm) noexcept
{
    const double au = std::abs(u);
    const double w = kneeNorm * 0.50;
    if (w < 1.0e-4)
        return (au <= 1.0) ? (0.5 * au * au) : (au - 0.5);

    const double t = 1.0 - w;
    if (au <= t)
        return 0.5 * au * au;
    if (au < 1.0 + w)
    {
        const double d = au - t;
        return 0.5 * au * au - (d * d * d) / (12.0 * w);
    }
    return au - 0.5 - (w * w) / 6.0;
}

double Processor::AdaaClipper::evalSoft(double u, double kneeNorm) noexcept
{
    const double au = std::abs(u);
    const double t = 1.0 - (0.18 + 0.72 * kneeNorm);
    if (au <= t)
        return u;

    const double span = std::max(1.0e-4, 1.0 - t);
    const double y = t + span * std::tanh((au - t) / span);
    return (u >= 0.0) ? y : -y;
}

double Processor::AdaaClipper::antiSoft(double u, double kneeNorm) noexcept
{
    const double au = std::abs(u);
    const double t = 1.0 - (0.18 + 0.72 * kneeNorm);
    if (au <= t)
        return 0.5 * au * au;

    const double span = std::max(1.0e-4, 1.0 - t);
    const double d = au - t;
    return 0.5 * t * t + t * d + span * span * nbundle::dsp::AdaaTanh::logCoshSafe(d / span);
}

double Processor::AdaaClipper::evalCubic(double u, double kneeNorm) noexcept
{
    const double au = std::abs(u);
    const double t = 0.75 * (1.0 - kneeNorm);
    if (au <= t)
        return u;

    const double span = std::max(1.0e-4, 1.0 - t);
    const double s = (au - t) / span;
    const double yNorm = (s < 1.5) ? (s - (4.0 / 27.0) * s * s * s) : 1.0;
    const double y = t + span * yNorm;
    return (u >= 0.0) ? y : -y;
}

double Processor::AdaaClipper::antiCubic(double u, double kneeNorm) noexcept
{
    const double au = std::abs(u);
    const double t = 0.75 * (1.0 - kneeNorm);
    if (au <= t)
        return 0.5 * au * au;

    const double span = std::max(1.0e-4, 1.0 - t);
    const double d = au - t;
    const double s = d / span;
    if (s < 1.5)
    {
        const double s2 = s * s;
        return 0.5 * t * t + t * d + span * span * (0.5 * s2 - (1.0 / 27.0) * s2 * s2);
    }

    const double fEdge = 0.5 * t * t + 1.5 * t * span + 0.9375 * span * span;
    return fEdge + (au - (t + 1.5 * span));
}

double Processor::AdaaClipper::process(double u, int curve, double kneeNorm) noexcept
{
    auto eval = [&](double v) noexcept -> double
    {
        if (curve == 1) return evalSoft(v, kneeNorm);
        if (curve == 3) return evalCubic(v, kneeNorm);
        return evalHard(v, kneeNorm);
    };
    auto anti = [&](double v) noexcept -> double
    {
        if (curve == 1) return antiSoft(v, kneeNorm);
        if (curve == 3) return antiCubic(v, kneeNorm);
        return antiHard(v, kneeNorm);
    };

    if (!initialized)
    {
        initialized = true;
        xPrev = u;
        return std::clamp(eval(u), -1.0, 1.0);
    }

    const double dx = u - xPrev;
    double y = 0.0;
    if (std::abs(dx) < 1.0e-4)
        y = eval(0.5 * (u + xPrev));
    else
        y = (anti(u) - anti(xPrev)) / dx;

    xPrev = u;
    return std::clamp(y, -1.0, 1.0);
}

//==============================================================================
// Processor
//==============================================================================
Processor::Processor()
{
    using FilterType = juce::dsp::Oversampling<double>::FilterType;
    os2x = std::make_unique<juce::dsp::Oversampling<double>>(2, 1, FilterType::filterHalfBandFIREquiripple, true, false);
    os4x = std::make_unique<juce::dsp::Oversampling<double>>(2, 2, FilterType::filterHalfBandFIREquiripple, true, false);
    os8x = std::make_unique<juce::dsp::Oversampling<double>>(2, 3, FilterType::filterHalfBandFIREquiripple, true, false);
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    pCache.bypass.bind(state, params::bypass, 0.0f);
    pCache.clipMode.bind(state, params::clipMode, 0.0f);
    pCache.oversampling.bind(state, params::oversampling, 2.0f);
    pCache.inputDrive.bind(state, params::inputDrive, 0.0f);
    pCache.ceiling.bind(state, params::ceiling, -0.3f);
    pCache.knee.bind(state, params::knee, 15.0f);
    pCache.lowDrive.bind(state, params::lowDrive, 0.0f);
    pCache.midDrive.bind(state, params::midDrive, 0.0f);
    pCache.highDrive.bind(state, params::highDrive, 0.0f);
    pCache.lowXover.bind(state, params::lowXover, 160.0f);
    pCache.highXover.bind(state, params::highXover, 3200.0f);
    pCache.mix.bind(state, params::mix, 100.0f);
    pCache.outputGain.bind(state, params::outputGain, 0.0f);
    pCache.autoGain.bind(state, params::autoGain, 0.0f);
    pCache.delta.bind(state, params::delta, 0.0f);
    pCache.strictCeiling.bind(state, params::strictCeiling, 1.0f);
    pCache.gainLink.bind(state, params::gainLink, 0.0f);
    pCache.stereoMode.bind(state, params::stereoMode, 0.0f);
    pCache.mbCurve.bind(state, params::mbCurve, 0.0f);
    pCache.lowSolo.bind(state, params::lowSolo, 0.0f);
    pCache.midSolo.bind(state, params::midSolo, 0.0f);
    pCache.highSolo.bind(state, params::highSolo, 0.0f);
    pCache.lowBypass.bind(state, params::lowBypass, 0.0f);
    pCache.midBypass.bind(state, params::midBypass, 0.0f);
    pCache.highBypass.bind(state, params::highBypass, 0.0f);
    boundState = &state;
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    maxBlockSize = static_cast<int>(std::max<juce::uint32>(64, spec.maximumBlockSize));

    os2x->initProcessing(static_cast<size_t>(maxBlockSize));
    os4x->initProcessing(static_cast<size_t>(maxBlockSize));
    os8x->initProcessing(static_cast<size_t>(maxBlockSize));

    workBuffer.setSize(2, maxBlockSize, false, true, true);

    // Power-of-2 delay buffer (plenty for 8x FIR latency)
    const int delaySize = 2048;
    delayMask = delaySize - 1;
    for (int ch = 0; ch < 2; ++ch)
    {
        dryDelayBuf[static_cast<size_t>(ch)].assign(static_cast<size_t>(delaySize), 0.0);
        preClipDelayBuf[static_cast<size_t>(ch)].assign(static_cast<size_t>(delaySize), 0.0);
        kWeightIn[static_cast<size_t>(ch)].prepare(sampleRate);
        kWeightOut[static_cast<size_t>(ch)].prepare(sampleRate);
    }

    bypassStep = 1.0 / std::max(1.0, 0.010 * sampleRate); // ~10 ms linear crossfade
    samplesPerFrame = std::max(64, static_cast<int>(std::round(sampleRate / 60.0)));

    // Initialize reported latency for the active oversampling factor
    juce::dsp::Oversampling<double>* initOs = nullptr;
    int initFactor = 1;
    if (activeOsIndex == 1)      { initOs = os2x.get(); initFactor = 2; }
    else if (activeOsIndex == 2) { initOs = os4x.get(); initFactor = 4; }
    else if (activeOsIndex == 3) { initOs = os8x.get(); initFactor = 8; }
    const double initLat = (initOs != nullptr ? static_cast<double>(initOs->getLatencyInSamples()) : 0.0)
                           + 0.5 / static_cast<double>(initFactor);
    currentLatency.store(static_cast<int>(std::lround(initLat)), std::memory_order_relaxed);

    reset();
}

void Processor::reset()
{
    os2x->reset();
    os4x->reset();
    os8x->reset();

    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill(dryDelayBuf[static_cast<size_t>(ch)].begin(), dryDelayBuf[static_cast<size_t>(ch)].end(), 0.0);
        std::fill(preClipDelayBuf[static_cast<size_t>(ch)].begin(), preClipDelayBuf[static_cast<size_t>(ch)].end(), 0.0);
        mainClip[static_cast<size_t>(ch)].reset();
        mainLinkedDelay[static_cast<size_t>(ch)].reset();
        mbSumClip[static_cast<size_t>(ch)].reset();
        for (int b = 0; b < 3; ++b)
        {
            mbClip[static_cast<size_t>(b)][static_cast<size_t>(ch)].reset();
            mbLinkedDelay[static_cast<size_t>(b)][static_cast<size_t>(ch)].reset();
        }
        crossover[static_cast<size_t>(ch)].reset();
        dryMbApLow[static_cast<size_t>(ch)].reset();
        dryMbApHigh[static_cast<size_t>(ch)].reset();
        preMbApLow[static_cast<size_t>(ch)].reset();
        preMbApHigh[static_cast<size_t>(ch)].reset();
        kWeightIn[static_cast<size_t>(ch)].reset();
        kWeightOut[static_cast<size_t>(ch)].reset();
        truePeakFir[static_cast<size_t>(ch)].reset();
    }

    mainPrevPeak = 0.0;
    mainLinkedInit = false;
    mbPrevPeak.fill(0.0);
    mbLinkedInit.fill(false);

    ispGain = 1.0;
    bypassMix = 0.0;
    delayWritePos = 0;
    lastOsSr = 0.0;
    lastLowXover = -1.0;
    lastHighXover = -1.0;
    lastBaseLowXover = -1.0;
    lastBaseHighXover = -1.0;

    autoInPower = 1.0e-6;
    autoOutPower = 1.0e-6;
    smoothAutoGainLin = 1.0;

    historyRing.fill(HistoryFrame {});
    historyWritePos.store(0, std::memory_order_relaxed);
    frameSampleCount = 0;
    accPrePeak = 0.0f;
    accPostPeak = 0.0f;
    accClipDb = 0.0f;

    atomInPeakDbL.store(-60.0f, std::memory_order_relaxed);
    atomInPeakDbR.store(-60.0f, std::memory_order_relaxed);
    atomOutPeakDbL.store(-60.0f, std::memory_order_relaxed);
    atomOutPeakDbR.store(-60.0f, std::memory_order_relaxed);
    atomClipDb.store(0.0f, std::memory_order_relaxed);
    atomMaxClipDb.store(0.0f, std::memory_order_relaxed);
    atomAutoGainDb.store(0.0f, std::memory_order_relaxed);
    atomLowClipDb.store(0.0f, std::memory_order_relaxed);
    atomMidClipDb.store(0.0f, std::memory_order_relaxed);
    atomHighClipDb.store(0.0f, std::memory_order_relaxed);
}

void Processor::resetPeakHold() noexcept
{
    atomMaxClipDb.store(0.0f, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inPeakDbL  = atomInPeakDbL.load(std::memory_order_relaxed);
    s.inPeakDbR  = atomInPeakDbR.load(std::memory_order_relaxed);
    s.outPeakDbL = atomOutPeakDbL.load(std::memory_order_relaxed);
    s.outPeakDbR = atomOutPeakDbR.load(std::memory_order_relaxed);
    s.clipDb     = atomClipDb.load(std::memory_order_relaxed);
    s.maxClipDb  = atomMaxClipDb.load(std::memory_order_relaxed);
    s.autoGainDb = atomAutoGainDb.load(std::memory_order_relaxed);
    s.lowClipDb  = atomLowClipDb.load(std::memory_order_relaxed);
    s.midClipDb  = atomMidClipDb.load(std::memory_order_relaxed);
    s.highClipDb = atomHighClipDb.load(std::memory_order_relaxed);
    s.latencySmp = currentLatency.load(std::memory_order_relaxed);
    return s;
}

void Processor::copyHistory(std::array<HistoryFrame, kHistorySize>& dest) const noexcept
{
    const int wp = historyWritePos.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
    {
        const int idx = (wp + i) % kHistorySize;
        dest[static_cast<size_t>(i)] = historyRing[static_cast<size_t>(idx)];
    }
}

void Processor::updateCrossoversIfNeeded(double osSr, double lowHz, double highHz) noexcept
{
    if (std::abs(osSr - lastOsSr) > 1.0 || std::abs(lowHz - lastLowXover) > 0.25 || std::abs(highHz - lastHighXover) > 1.0)
    {
        lastOsSr = osSr;
        lastLowXover = lowHz;
        lastHighXover = highHz;
        for (int ch = 0; ch < 2; ++ch)
        {
            crossover[static_cast<size_t>(ch)].setCrossovers(osSr, lowHz, highHz);
            mainClip[static_cast<size_t>(ch)].prepareDc(osSr);
            for (int b = 0; b < 3; ++b)
                mbClip[static_cast<size_t>(b)][static_cast<size_t>(ch)].prepareDc(osSr);
        }
    }
}

double Processor::clipHardKnee(double u, double kneeNorm) const noexcept
{
    return AdaaClipper::evalHard(u, kneeNorm);
}

double Processor::clipSoftKnee(double u, double kneeNorm) const noexcept
{
    return AdaaClipper::evalSoft(u, kneeNorm);
}

double Processor::clipCubicKnee(double u, double kneeNorm) const noexcept
{
    return AdaaClipper::evalCubic(u, kneeNorm);
}

double Processor::clipChannelCurve(double x, ChannelClipper& st, int curve, double ceilingLin, double kneeNorm) noexcept
{
    const double invCeil = 1.0 / std::max(1.0e-5, ceilingLin);
    const double u = x * invCeil;
    double y = u;

    if (curve == 2) // TUBE (asymmetric warm triode via ADAA1 tanh + DC blocker + safety catch)
    {
        const double bias = 0.10 + 0.18 * kneeNorm;
        const double drv = 1.0 + 0.35 * kneeNorm;
        const double tb = std::tanh(bias);
        const double sech2 = std::max(0.25, 1.0 - tb * tb);
        const double normScale = 1.0 / (drv * sech2);
        double raw = st.tubeSat.process(u * drv, bias) * normScale;
        raw = st.dcBlocker.process(raw);
        y = st.adaa.process(raw, 1, 0.25);
    }
    else
    {
        y = st.adaa.process(u, curve, kneeNorm);
    }

    return std::clamp(y, -1.0, 1.0) * ceilingLin;
}

void Processor::clipStereoPair(double xL, double xR, std::array<ChannelClipper, 2>& st,
                               std::array<nbundle::dsp::ThiranHalfSampleDelay, 2>& linkedDelay,
                               double& prevPeak, bool& linkedInit,
                               int curve, int stereoMode, double ceilingLin, double kneeNorm,
                               double& outL, double& outR) noexcept
{
    if (stereoMode == 1) // M/S
    {
        const double mid = 0.5 * (xL + xR);
        const double side = 0.5 * (xL - xR);
        const double mOut = clipChannelCurve(mid, st[0], curve, ceilingLin, kneeNorm);
        const double sOut = clipChannelCurve(side, st[1], curve, ceilingLin, kneeNorm);
        outL = mOut + sOut;
        outR = mOut - sOut;
        return;
    }

    if (stereoMode == 2) // LINKED (stereo-linked peak clipping with flat-magnitude Thiran 0.5-sample alignment)
    {
        const double peak = std::max(std::abs(xL), std::abs(xR));
        if (!linkedInit)
        {
            linkedInit = true;
            prevPeak = peak;
        }

        const double alignedL = linkedDelay[0].process(xL);
        const double alignedR = linkedDelay[1].process(xR);
        const double midPeak = 0.5 * (peak + prevPeak);
        prevPeak = peak;

        const double invCeil = 1.0 / std::max(1.0e-5, ceilingLin);
        double clippedPeak = 0.0;
        if (curve == 2) // TUBE symmetric envelope via ADAA1 tanh
        {
            const double drv = 1.0 + 0.35 * kneeNorm;
            const double raw = st[0].tubeSat.process((peak * invCeil) * drv, 0.0) / drv;
            clippedPeak = AdaaClipper::evalSoft(raw, 0.25) * ceilingLin;
        }
        else
        {
            clippedPeak = st[0].adaa.process(peak * invCeil, curve, kneeNorm) * ceilingLin;
        }

        const double g = (midPeak > 1.0e-9) ? std::min(1.0, std::abs(clippedPeak) / midPeak) : 1.0;
        outL = alignedL * g;
        outR = alignedR * g;
        return;
    }

    // Default: L/R independent
    outL = clipChannelCurve(xL, st[0], curve, ceilingLin, kneeNorm);
    outR = clipChannelCurve(xR, st[1], curve, ceilingLin, kneeNorm);
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    const int totalSamples = buffer.getNumSamples();
    const int numCh = std::min(2, buffer.getNumChannels());
    if (totalSamples <= 0 || numCh <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    // Chunk oversized host blocks to maxBlockSize so oversamplers NEVER overflow or reallocate on audio thread
    const int chunkMax = std::max(1, maxBlockSize);
    for (int offset = 0; offset < totalSamples; offset += chunkMax)
    {
        const int chunk = std::min(chunkMax, totalSamples - offset);
        processChunk(buffer, offset, chunk, numCh);
    }
}

void Processor::processChunk(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, int numCh)
{
    using namespace nbundle::dsp;

    const bool bypassed       = pCache.bypass.loadBool();
    const int  mode           = std::clamp(pCache.clipMode.loadInt(), 0, params::kModeCount - 1);
    const int  osIndex        = std::clamp(pCache.oversampling.loadInt(), 0, params::kOsCount - 1);
    const double driveDb      = static_cast<double>(pCache.inputDrive.load());
    const double ceilDb       = static_cast<double>(pCache.ceiling.load());
    const double kneePct      = static_cast<double>(pCache.knee.load());
    const double lowDrvDb     = static_cast<double>(pCache.lowDrive.load());
    const double midDrvDb     = static_cast<double>(pCache.midDrive.load());
    const double highDrvDb    = static_cast<double>(pCache.highDrive.load());
    const double lowXHz       = static_cast<double>(pCache.lowXover.load());
    const double highXHz      = static_cast<double>(pCache.highXover.load());
    const double mixVal       = std::clamp(static_cast<double>(pCache.mix.load()) * 0.01, 0.0, 1.0);
    const double outDb        = static_cast<double>(pCache.outputGain.load());
    const bool autoGainOn     = pCache.autoGain.loadBool();
    const bool deltaOn        = pCache.delta.loadBool();
    const bool strictCeilOn   = pCache.strictCeiling.loadBool();
    const bool gainLinkOn     = pCache.gainLink.loadBool();
    const int  stereoMode     = std::clamp(pCache.stereoMode.loadInt(), 0, params::kStereoModeCount - 1);
    const int  mbCurve        = std::clamp(pCache.mbCurve.loadInt(), 0, params::kMbCurveCount - 1);
    const bool lowSoloOn      = pCache.lowSolo.loadBool();
    const bool midSoloOn      = pCache.midSolo.loadBool();
    const bool highSoloOn     = pCache.highSolo.loadBool();
    const bool lowBypassOn    = pCache.lowBypass.loadBool();
    const bool midBypassOn    = pCache.midBypass.loadBool();
    const bool highBypassOn   = pCache.highBypass.loadBool();

    // Handle oversampling switch cleanly
    if (osIndex != activeOsIndex)
    {
        activeOsIndex = osIndex;
        os2x->reset();
        os4x->reset();
        os8x->reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            mainClip[static_cast<size_t>(ch)].reset();
            mainLinkedDelay[static_cast<size_t>(ch)].reset();
            mbSumClip[static_cast<size_t>(ch)].reset();
            for (int b = 0; b < 3; ++b)
            {
                mbClip[static_cast<size_t>(b)][static_cast<size_t>(ch)].reset();
                mbLinkedDelay[static_cast<size_t>(b)][static_cast<size_t>(ch)].reset();
            }
            crossover[static_cast<size_t>(ch)].reset();
            truePeakFir[static_cast<size_t>(ch)].reset();
        }
        mainLinkedInit = false;
        mbLinkedInit.fill(false);
        ispGain = 1.0;
    }

    juce::dsp::Oversampling<double>* activeOs = nullptr;
    int osFactor = 1;
    if (activeOsIndex == 1)      { activeOs = os2x.get(); osFactor = 2; }
    else if (activeOsIndex == 2) { activeOs = os4x.get(); osFactor = 4; }
    else if (activeOsIndex == 3) { activeOs = os8x.get(); osFactor = 8; }

    // Keep exactLatency constant across bypass so PDC never shifts and bypass stays phase/latency-aligned
    // Includes 5-sample TruePeak4xFir aligned delay when Strict Ceiling ISP guard is active
    const double osLatency = (activeOs != nullptr)
                                 ? static_cast<double>(activeOs->getLatencyInSamples())
                                 : 0.0;
    const double ispDelay = strictCeilOn ? static_cast<double>(TruePeak4xFir::kAlignedDelaySamples) : 0.0;
    const double exactLatency = osLatency + 0.5 / static_cast<double>(osFactor) + ispDelay;
    const int latencySamples = static_cast<int>(std::lround(exactLatency));
    currentLatency.store(latencySamples, std::memory_order_relaxed);

    double blkInPeakL = 0.0, blkInPeakR = 0.0;
    const double targetDriveLin = dbToLin(driveDb);
    const double targetCeilLin  = dbToLin(ceilDb);
    const double effectiveOutDb = outDb - ((gainLinkOn && !autoGainOn) ? driveDb : 0.0);
    const double targetOutLin   = dbToLin(effectiveOutDb);
    const double targetLowLin   = dbToLin(lowDrvDb);
    const double targetMidLin   = dbToLin(midDrvDb);
    const double targetHighLin  = dbToLin(highDrvDb);
    const double targetKneeNorm = std::clamp(kneePct * 0.01, 0.0, 1.0);
    const double smoothAlpha    = 1.0 - std::exp(-1.0 / (0.008 * sampleRate));

    const bool anySolo = lowSoloOn || midSoloOn || highSoloOn;
    const double targetLowSolo  = (!anySolo || lowSoloOn)  ? 1.0 : 0.0;
    const double targetMidSolo  = (!anySolo || midSoloOn)  ? 1.0 : 0.0;
    const double targetHighSolo = (!anySolo || highSoloOn) ? 1.0 : 0.0;
    const double targetLowByp   = lowBypassOn  ? 1.0 : 0.0;
    const double targetMidByp   = midBypassOn  ? 1.0 : 0.0;
    const double targetHighByp  = highBypassOn ? 1.0 : 0.0;

    // Populate workBuffer with driven signal and store dry + driven in delay buffers
    const int baseWritePos = delayWritePos;
    double* wL = workBuffer.getWritePointer(0);
    double* wR = workBuffer.getWritePointer(1);

    for (int i = 0; i < numSamples; ++i)
    {
        smoothDriveLin += smoothAlpha * (targetDriveLin - smoothDriveLin);
        const int srcIdx = startSample + i;
        const double inL = static_cast<double>(buffer.getSample(0, srcIdx));
        const double inR = (numCh > 1) ? static_cast<double>(buffer.getSample(1, srcIdx)) : inL;

        blkInPeakL = std::max(blkInPeakL, std::abs(inL));
        blkInPeakR = std::max(blkInPeakR, std::abs(inR));

        const double drvL = inL * smoothDriveLin;
        const double drvR = inR * smoothDriveLin;

        const int wp = (baseWritePos + i) & delayMask;
        dryDelayBuf[0][static_cast<size_t>(wp)] = inL;
        dryDelayBuf[1][static_cast<size_t>(wp)] = inR;
        preClipDelayBuf[0][static_cast<size_t>(wp)] = drvL;
        preClipDelayBuf[1][static_cast<size_t>(wp)] = drvR;

        wL[i] = drvL;
        wR[i] = drvR;
    }
    delayWritePos = (baseWritePos + numSamples) & delayMask;

    // Update crossovers / DC blockers for oversampled sample rate
    const double osSr = sampleRate * static_cast<double>(osFactor);
    updateCrossoversIfNeeded(osSr, lowXHz, highXHz);

    const double osSmoothAlpha = 1.0 - std::exp(-1.0 / (0.008 * osSr));
    double blkLowInPk = 0.0, blkLowOutPk = 0.0;
    double blkMidInPk = 0.0, blkMidOutPk = 0.0;
    double blkHighInPk = 0.0, blkHighOutPk = 0.0;

    auto processClipBlock = [&](juce::dsp::AudioBlock<double>& blk)
    {
        const size_t n = blk.getNumSamples();
        const size_t chs = std::min<size_t>(2, blk.getNumChannels());

        for (size_t i = 0; i < n; ++i)
        {
            smoothCeilingLin += osSmoothAlpha * (targetCeilLin - smoothCeilingLin);
            smoothKneeNorm   += osSmoothAlpha * (targetKneeNorm - smoothKneeNorm);
            smoothLowDrv     += osSmoothAlpha * (targetLowLin  - smoothLowDrv);
            smoothMidDrv     += osSmoothAlpha * (targetMidLin  - smoothMidDrv);
            smoothHighDrv    += osSmoothAlpha * (targetHighLin - smoothHighDrv);
            smoothLowSolo    += osSmoothAlpha * (targetLowSolo  - smoothLowSolo);
            smoothMidSolo    += osSmoothAlpha * (targetMidSolo  - smoothMidSolo);
            smoothHighSolo   += osSmoothAlpha * (targetHighSolo - smoothHighSolo);
            smoothLowBypass  += osSmoothAlpha * (targetLowByp   - smoothLowBypass);
            smoothMidBypass  += osSmoothAlpha * (targetMidByp   - smoothMidBypass);
            smoothHighBypass += osSmoothAlpha * (targetHighByp  - smoothHighBypass);

            const double xL = blk.getSample(0, static_cast<int>(i));
            const double xR = (chs > 1) ? blk.getSample(1, static_cast<int>(i)) : xL;
            double yL = xL;
            double yR = xR;

            if (mode == 4) // MULTIBAND 3-band LR4 with selectable curve & per-band Solo/Bypass
            {
                double loL = 0.0, miL = 0.0, hiL = 0.0;
                double loR = 0.0, miR = 0.0, hiR = 0.0;
                crossover[0].process(xL, loL, miL, hiL);
                crossover[1].process(xR, loR, miR, hiR);

                const double loInL = loL * smoothLowDrv,  loInR = loR * smoothLowDrv;
                const double miInL = miL * smoothMidDrv,  miInR = miR * smoothMidDrv;
                const double hiInL = hiL * smoothHighDrv, hiInR = hiR * smoothHighDrv;

                double loClipL = 0.0, loClipR = 0.0;
                double miClipL = 0.0, miClipR = 0.0;
                double hiClipL = 0.0, hiClipR = 0.0;

                clipStereoPair(loInL, loInR, mbClip[0], mbLinkedDelay[0], mbPrevPeak[0], mbLinkedInit[0],
                               mbCurve, stereoMode, smoothCeilingLin, smoothKneeNorm, loClipL, loClipR);
                clipStereoPair(miInL, miInR, mbClip[1], mbLinkedDelay[1], mbPrevPeak[1], mbLinkedInit[1],
                               mbCurve, stereoMode, smoothCeilingLin, smoothKneeNorm, miClipL, miClipR);
                clipStereoPair(hiInL, hiInR, mbClip[2], mbLinkedDelay[2], mbPrevPeak[2], mbLinkedInit[2],
                               mbCurve, stereoMode, smoothCeilingLin, smoothKneeNorm, hiClipL, hiClipR);

                // Phase-coherent 0.5-sample delayed unclipped pass for bypassed bands
                const double loPassL = mbClip[0][0].processHalfDelay(loL);
                const double loPassR = mbClip[0][1].processHalfDelay(loR);
                const double miPassL = mbClip[1][0].processHalfDelay(miL);
                const double miPassR = mbClip[1][1].processHalfDelay(miR);
                const double hiPassL = mbClip[2][0].processHalfDelay(hiL);
                const double hiPassR = mbClip[2][1].processHalfDelay(hiR);

                const double loOutL = loClipL * (1.0 - smoothLowBypass)  + loPassL * smoothLowBypass;
                const double loOutR = loClipR * (1.0 - smoothLowBypass)  + loPassR * smoothLowBypass;
                const double miOutL = miClipL * (1.0 - smoothMidBypass)  + miPassL * smoothMidBypass;
                const double miOutR = miClipR * (1.0 - smoothMidBypass)  + miPassR * smoothMidBypass;
                const double hiOutL = hiClipL * (1.0 - smoothHighBypass) + hiPassL * smoothHighBypass;
                const double hiOutR = hiClipR * (1.0 - smoothHighBypass) + hiPassR * smoothHighBypass;

                if (!lowBypassOn)
                {
                    blkLowInPk  = std::max({ blkLowInPk,  std::abs(loInL),  std::abs(loInR) });
                    blkLowOutPk = std::max({ blkLowOutPk, std::abs(loOutL), std::abs(loOutR) });
                }
                if (!midBypassOn)
                {
                    blkMidInPk  = std::max({ blkMidInPk,  std::abs(miInL),  std::abs(miInR) });
                    blkMidOutPk = std::max({ blkMidOutPk, std::abs(miOutL), std::abs(miOutR) });
                }
                if (!highBypassOn)
                {
                    blkHighInPk  = std::max({ blkHighInPk,  std::abs(hiInL),  std::abs(hiInR) });
                    blkHighOutPk = std::max({ blkHighOutPk, std::abs(hiOutL), std::abs(hiOutR) });
                }

                // Sum solo-weighted bands and apply ADAA1 anti-aliased safety catch at ceiling
                const double sumL = loOutL * smoothLowSolo + miOutL * smoothMidSolo + hiOutL * smoothHighSolo;
                const double sumR = loOutR * smoothLowSolo + miOutR * smoothMidSolo + hiOutR * smoothHighSolo;
                const double invC = 1.0 / std::max(1.0e-5, smoothCeilingLin);
                yL = mbSumClip[0].process(sumL * invC, 0, smoothKneeNorm * 0.35) * smoothCeilingLin;
                yR = mbSumClip[1].process(sumR * invC, 0, smoothKneeNorm * 0.35) * smoothCeilingLin;
            }
            else
            {
                clipStereoPair(xL, xR, mainClip, mainLinkedDelay, mainPrevPeak, mainLinkedInit,
                               mode, stereoMode, smoothCeilingLin, smoothKneeNorm, yL, yR);
            }

            blk.setSample(0, static_cast<int>(i), yL);
            if (chs > 1)
                blk.setSample(1, static_cast<int>(i), yR);
        }
    };

    juce::dsp::AudioBlock<double> baseBlock(workBuffer.getArrayOfWritePointers(), 2, static_cast<size_t>(numSamples));
    if (activeOs != nullptr)
    {
        auto osBlock = activeOs->processSamplesUp(baseBlock);
        processClipBlock(osBlock);
        activeOs->processSamplesDown(baseBlock);
    }
    else
    {
        processClipBlock(baseBlock);
    }

    // Post-clip stage: Strict Ceiling ISP Guard, Fractional-latency-aligned Delta/Mix,
    // K-Weighted Auto-Gain, Gain Link, Output Gain, Smooth Latency-Aligned Bypass & Metering
    const double kAlpha      = 1.0 - std::exp(-1.0 / (0.35 * sampleRate));
    const double agSlew      = 1.0 - std::exp(-1.0 / (0.06 * sampleRate));
    const double ispRelAlpha = 1.0 - std::exp(-1.0 / (0.025 * sampleRate));

    const int delayInt = static_cast<int>(std::floor(exactLatency));
    const double delayFrac = exactLatency - static_cast<double>(delayInt);
    auto readFracDelay = [&](const std::vector<double>& buf, int centerIdx) noexcept -> double
    {
        if (delayFrac < 1.0e-6)
            return buf[static_cast<size_t>(centerIdx & delayMask)];
        // 4-point Catmull-Rom cubic interpolation for exact fractional sample alignment
        const double y0 = buf[static_cast<size_t>((centerIdx + 1) & delayMask)];
        const double y1 = buf[static_cast<size_t>(centerIdx & delayMask)];
        const double y2 = buf[static_cast<size_t>((centerIdx - 1) & delayMask)];
        const double y3 = buf[static_cast<size_t>((centerIdx - 2) & delayMask)];
        const double t = delayFrac;
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    };

    // Keep base-rate LR4 allpass phase matchers in sync for phase-coherent Multiband Mix & Delta
    if (std::abs(lowXHz - lastBaseLowXover) > 0.5 || std::abs(highXHz - lastBaseHighXover) > 0.5)
    {
        lastBaseLowXover = lowXHz;
        lastBaseHighXover = highXHz;
        const double f1 = std::clamp(lowXHz, 40.0, std::min(1500.0, sampleRate * 0.35));
        const double f2 = std::clamp(highXHz, f1 * 1.6, std::min(14000.0, sampleRate * 0.42));
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto u = static_cast<size_t>(ch);
            dryMbApLow[u].setAllpass(sampleRate, f1, 0.70710678);
            dryMbApHigh[u].setAllpass(sampleRate, f2, 0.70710678);
            preMbApLow[u].setAllpass(sampleRate, f1, 0.70710678);
            preMbApHigh[u].setAllpass(sampleRate, f2, 0.70710678);
        }
    }

    double blkOutPeakL = 0.0, blkOutPeakR = 0.0;
    double blkPrePeak = 0.0, blkPostPeak = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        smoothMix    += smoothAlpha * (mixVal - smoothMix);
        smoothOutLin += smoothAlpha * (targetOutLin - smoothOutLin);

        // Smooth ~10 ms linear crossfade for bypass
        if (bypassed)
            bypassMix = std::min(1.0, bypassMix + bypassStep);
        else
            bypassMix = std::max(0.0, bypassMix - bypassStep);

        const int rpBase = baseWritePos + i - delayInt;
        const double rawDryL = readFracDelay(dryDelayBuf[0], rpBase);
        const double rawDryR = readFracDelay(dryDelayBuf[1], rpBase);
        const double rawPreL = readFracDelay(preClipDelayBuf[0], rpBase);
        const double rawPreR = readFracDelay(preClipDelayBuf[1], rpBase);

        // Run allpasses continuously to keep state warm; select phase-matched refs in Multiband mode
        const double apDryL = dryMbApHigh[0].process(dryMbApLow[0].process(rawDryL));
        const double apDryR = dryMbApHigh[1].process(dryMbApLow[1].process(rawDryR));
        const double apPreL = preMbApHigh[0].process(preMbApLow[0].process(rawPreL));
        const double apPreR = preMbApHigh[1].process(preMbApLow[1].process(rawPreR));

        const double dryL = (mode == 4) ? apDryL : rawDryL;
        const double dryR = (mode == 4) ? apDryR : rawDryR;
        const double preL = (mode == 4) ? apPreL : rawPreL;
        const double preR = (mode == 4) ? apPreR : rawPreR;

        double postL = wL[i];
        double postR = wR[i];

        // Post-OS Strict Ceiling ISP Guard: exact 5-sample time-aligned TruePeak4xFir micro-gain (zero 1x hard-clamp aliasing!)
        if (strictCeilOn)
        {
            double alignedL = 0.0, alignedR = 0.0;
            const double tpL = truePeakFir[0].processSampleAligned(postL, alignedL);
            const double tpR = truePeakFir[1].processSampleAligned(postR, alignedR);
            const double ceilLim = std::max(1.0e-5, smoothCeilingLin);
            const double tpMax = std::max({ tpL, tpR, std::abs(alignedL), std::abs(alignedR) });
            if (tpMax > ceilLim)
            {
                const double req = ceilLim / std::max(1.0e-6, tpMax);
                if (req < ispGain)
                    ispGain = req;
            }
            else if (ispGain < 1.0)
            {
                ispGain += ispRelAlpha * (1.0 - ispGain);
                if (ispGain > 0.9999)
                    ispGain = 1.0;
            }
            postL = alignedL * ispGain;
            postR = alignedR * ispGain;
        }
        else if (ispGain < 1.0)
        {
            ispGain += ispRelAlpha * (1.0 - ispGain);
            if (ispGain > 0.9999)
                ispGain = 1.0;
        }

        const double dryPk  = std::max(std::abs(dryL), std::abs(dryR));
        const double prePk  = bypassed ? dryPk : std::max(std::abs(preL), std::abs(preR));
        const double postPk = bypassed ? dryPk : std::max(std::abs(postL), std::abs(postR));
        blkPrePeak  = std::max(blkPrePeak, prePk);
        blkPostPeak = std::max(blkPostPeak, postPk);

        // K-weighted power tracking (dry aligned vs post-clip mixed)
        const double mixedL = dryL * (1.0 - smoothMix) + postL * smoothMix;
        const double mixedR = dryR * (1.0 - smoothMix) + postR * smoothMix;

        const double kwInL  = kWeightIn[0].process(dryL);
        const double kwInR  = kWeightIn[1].process(dryR);
        const double kwOutL = kWeightOut[0].process(mixedL);
        const double kwOutR = kWeightOut[1].process(mixedR);

        autoInPower  += kAlpha * (0.5 * (kwInL * kwInL + kwInR * kwInR) - autoInPower);
        autoOutPower += kAlpha * (0.5 * (kwOutL * kwOutL + kwOutR * kwOutR) - autoOutPower);

        double targetAgLin = 1.0;
        if (autoGainOn && autoInPower > 1.0e-6 && autoOutPower > 1.0e-7)
            targetAgLin = std::clamp(std::sqrt(autoInPower / autoOutPower), dbToLin(-24.0), dbToLin(12.0));
        smoothAutoGainLin += agSlew * (targetAgLin - smoothAutoGainLin);

        double wetL = 0.0, wetR = 0.0;
        if (deltaOn)
        {
            wetL = preL - postL;
            wetR = preR - postR;
        }
        else
        {
            const double gain = smoothOutLin * (autoGainOn ? smoothAutoGainLin : 1.0);
            wetL = mixedL * gain;
            wetR = mixedR * gain;
        }

        const double outL = wetL * (1.0 - bypassMix) + dryL * bypassMix;
        const double outR = wetR * (1.0 - bypassMix) + dryR * bypassMix;

        blkOutPeakL = std::max(blkOutPeakL, std::abs(outL));
        blkOutPeakR = std::max(blkOutPeakR, std::abs(outR));

        buffer.setSample(0, startSample + i, static_cast<float>(outL));
        if (numCh > 1)
            buffer.setSample(1, startSample + i, static_cast<float>(outR));

        // Accumulate OLED waveform history frame (~60 Hz)
        accPrePeak  = std::max(accPrePeak, static_cast<float>(prePk));
        accPostPeak = std::max(accPostPeak, static_cast<float>(postPk));

        if (++frameSampleCount >= samplesPerFrame)
        {
            const float frameClipDb = (!bypassed && accPrePeak > accPostPeak && accPrePeak > 1.0e-4f)
                                          ? static_cast<float>(std::max(0.0, linToDb(accPrePeak) - linToDb(std::max(1.0e-5f, accPostPeak))))
                                          : 0.0f;
            const int wp = historyWritePos.load(std::memory_order_relaxed);
            historyRing[static_cast<size_t>(wp)] = {
                accPrePeak,
                accPostPeak,
                frameClipDb,
                static_cast<float>(smoothCeilingLin)
            };
            historyWritePos.store((wp + 1) % kHistorySize, std::memory_order_release);
            frameSampleCount = 0;
            accPrePeak = 0.0f;
            accPostPeak = 0.0f;
            accClipDb = 0.0f;
        }
    }

    const double blkClipDb = (!bypassed && blkPrePeak > blkPostPeak && blkPrePeak > 1.0e-4)
                                 ? std::max(0.0, linToDb(blkPrePeak) - linToDb(std::max(1.0e-5, blkPostPeak)))
                                 : 0.0;
    const double blkLowClipDb  = (!bypassed && blkLowInPk  > blkLowOutPk  && blkLowInPk  > 1.0e-4) ? std::max(0.0, linToDb(blkLowInPk)  - linToDb(std::max(1.0e-5, blkLowOutPk)))  : 0.0;
    const double blkMidClipDb  = (!bypassed && blkMidInPk  > blkMidOutPk  && blkMidInPk  > 1.0e-4) ? std::max(0.0, linToDb(blkMidInPk)  - linToDb(std::max(1.0e-5, blkMidOutPk)))  : 0.0;
    const double blkHighClipDb = (!bypassed && blkHighInPk > blkHighOutPk && blkHighInPk > 1.0e-4) ? std::max(0.0, linToDb(blkHighInPk) - linToDb(std::max(1.0e-5, blkHighOutPk))) : 0.0;

    atomInPeakDbL.store(static_cast<float>(linToDb(blkInPeakL)), std::memory_order_relaxed);
    atomInPeakDbR.store(static_cast<float>(linToDb(blkInPeakR)), std::memory_order_relaxed);
    atomOutPeakDbL.store(static_cast<float>(linToDb(blkOutPeakL)), std::memory_order_relaxed);
    atomOutPeakDbR.store(static_cast<float>(linToDb(blkOutPeakR)), std::memory_order_relaxed);

    const float prevClip = atomClipDb.load(std::memory_order_relaxed);
    atomClipDb.store(bypassed ? 0.0f : std::max(static_cast<float>(blkClipDb), prevClip * 0.92f), std::memory_order_relaxed);

    const float prevMax = atomMaxClipDb.load(std::memory_order_relaxed);
    if (!bypassed && static_cast<float>(blkClipDb) > prevMax)
        atomMaxClipDb.store(static_cast<float>(blkClipDb), std::memory_order_relaxed);

    atomAutoGainDb.store(static_cast<float>((!bypassed && autoGainOn) ? linToDb(smoothAutoGainLin) : 0.0), std::memory_order_relaxed);
    atomLowClipDb.store(bypassed  ? 0.0f : std::max(static_cast<float>(blkLowClipDb),  atomLowClipDb.load(std::memory_order_relaxed)  * 0.93f), std::memory_order_relaxed);
    atomMidClipDb.store(bypassed  ? 0.0f : std::max(static_cast<float>(blkMidClipDb),  atomMidClipDb.load(std::memory_order_relaxed)  * 0.93f), std::memory_order_relaxed);
    atomHighClipDb.store(bypassed ? 0.0f : std::max(static_cast<float>(blkHighClipDb), atomHighClipDb.load(std::memory_order_relaxed) * 0.93f), std::memory_order_relaxed);
}
} // namespace NClip

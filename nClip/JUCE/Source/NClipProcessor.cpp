#include "NClipProcessor.h"
#include <algorithm>
#include <cmath>

namespace NClip
{
Processor::Processor()
{
    using FilterType = juce::dsp::Oversampling<double>::FilterType;
    os2x = std::make_unique<juce::dsp::Oversampling<double>>(2, 1, FilterType::filterHalfBandFIREquiripple, true, false);
    os4x = std::make_unique<juce::dsp::Oversampling<double>>(2, 2, FilterType::filterHalfBandFIREquiripple, true, false);
    os8x = std::make_unique<juce::dsp::Oversampling<double>>(2, 3, FilterType::filterHalfBandFIREquiripple, true, false);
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

    samplesPerFrame = std::max(64, static_cast<int>(std::round(sampleRate / 60.0)));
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
        tubeSat[static_cast<size_t>(ch)].reset();
        dcBlocker[static_cast<size_t>(ch)].reset();
        crossover[static_cast<size_t>(ch)].reset();
        kWeightIn[static_cast<size_t>(ch)].reset();
        kWeightOut[static_cast<size_t>(ch)].reset();
    }

    delayWritePos = 0;
    lastOsSr = 0.0;
    lastLowXover = -1.0;
    lastHighXover = -1.0;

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
            dcBlocker[static_cast<size_t>(ch)].prepare(osSr, 5.0);
        }
    }
}

double Processor::clipHardKnee(double u, double kneeNorm) const noexcept
{
    const double au = std::abs(u);
    const double w = kneeNorm * 0.50; // 0..0.50 knee width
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

double Processor::clipSoftKnee(double u, double kneeNorm) const noexcept
{
    const double au = std::abs(u);
    // Linear region shrinks as knee increases; smooth C1 tanh shoulder asymptotically approaches 1.0
    const double t = 1.0 - (0.18 + 0.72 * kneeNorm); // 0.82 down to 0.10
    if (au <= t)
        return u;

    const double span = std::max(1.0e-4, 1.0 - t);
    const double y = t + span * std::tanh((au - t) / span);
    return (u >= 0.0) ? y : -y;
}

double Processor::clipCubicKnee(double u, double kneeNorm) const noexcept
{
    const double au = std::abs(u);
    // Classic C1 cubic soft clipper: y = u - (4/27) u^3 for |u| < 1.5, clamped to 1.0 above.
    // Knee smoothly controls linear zone threshold t in [0.0 .. 0.75].
    const double t = 0.75 * (1.0 - kneeNorm);
    if (au <= t)
        return u;

    const double span = std::max(1.0e-4, 1.0 - t);
    const double s = (au - t) / span; // normalized excess above t
    double yNorm = 1.0;
    if (s < 1.5)
        yNorm = s - (4.0 / 27.0) * s * s * s;

    const double y = t + span * yNorm;
    return (u >= 0.0) ? y : -y;
}

double Processor::clipSampleSingle(double x, int ch, int mode, double ceilingLin, double kneeNorm) noexcept
{
    const double invCeil = 1.0 / std::max(1.0e-5, ceilingLin);
    const double u = x * invCeil;
    double y = u;

    switch (mode)
    {
        case 0: // HARD
            y = clipHardKnee(u, kneeNorm);
            break;

        case 1: // SOFT
            y = clipSoftKnee(u, kneeNorm);
            break;

        case 2: // TUBE (asymmetric warm triode via ADAA1 tanh + DC blocker + safety catch)
        {
            const double bias = 0.10 + 0.18 * kneeNorm;
            const double drv = 1.0 + 0.35 * kneeNorm;
            // Normalize small-signal slope: d/du [tanh(drv*u + bias)]|_{u=0} = drv * sech^2(bias)
            const double tb = std::tanh(bias);
            const double sech2 = std::max(0.25, 1.0 - tb * tb);
            const double normScale = 1.0 / (drv * sech2);
            double raw = tubeSat[static_cast<size_t>(ch)].process(u * drv, bias) * normScale;
            // Gentle asymmetric compression & DC removal
            raw = dcBlocker[static_cast<size_t>(ch)].process(raw);
            // Smooth ceiling catch so tube mode stays strictly within ceiling
            y = clipSoftKnee(raw, 0.25);
            break;
        }

        case 3: // CUBIC
            y = clipCubicKnee(u, kneeNorm);
            break;

        default:
            y = clipHardKnee(u, kneeNorm);
            break;
    }

    return std::clamp(y, -1.0, 1.0) * ceilingLin;
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    using namespace nbundle::dsp;

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(2, buffer.getNumChannels());
    if (numSamples <= 0 || numCh <= 0)
        return;

    const bool bypassed  = loadBool(state, params::bypass, false);
    const int  mode      = std::clamp(loadInt(state, params::clipMode, 0), 0, params::kModeCount - 1);
    const int  osIndex   = std::clamp(loadInt(state, params::oversampling, 2), 0, params::kOsCount - 1);
    const double driveDb = static_cast<double>(loadFloat(state, params::inputDrive, 0.0f));
    const double ceilDb  = static_cast<double>(loadFloat(state, params::ceiling, -0.3f));
    const double kneePct = static_cast<double>(loadFloat(state, params::knee, 15.0f));
    const double lowDrvDb  = static_cast<double>(loadFloat(state, params::lowDrive, 0.0f));
    const double midDrvDb  = static_cast<double>(loadFloat(state, params::midDrive, 0.0f));
    const double highDrvDb = static_cast<double>(loadFloat(state, params::highDrive, 0.0f));
    const double lowXHz    = static_cast<double>(loadFloat(state, params::lowXover, 160.0f));
    const double highXHz   = static_cast<double>(loadFloat(state, params::highXover, 3200.0f));
    const double mixVal    = std::clamp(static_cast<double>(loadFloat(state, params::mix, 100.0f)) * 0.01, 0.0, 1.0);
    const double outDb     = static_cast<double>(loadFloat(state, params::outputGain, 0.0f));
    const bool autoGainOn  = loadBool(state, params::autoGain, false);
    const bool deltaOn     = loadBool(state, params::delta, false);

    // Handle oversampling switch cleanly
    if (osIndex != activeOsIndex)
    {
        activeOsIndex = osIndex;
        os2x->reset();
        os4x->reset();
        os8x->reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            tubeSat[static_cast<size_t>(ch)].reset();
            dcBlocker[static_cast<size_t>(ch)].reset();
            crossover[static_cast<size_t>(ch)].reset();
        }
    }

    juce::dsp::Oversampling<double>* activeOs = nullptr;
    int osFactor = 1;
    if (activeOsIndex == 1)      { activeOs = os2x.get(); osFactor = 2; }
    else if (activeOsIndex == 2) { activeOs = os4x.get(); osFactor = 4; }
    else if (activeOsIndex == 3) { activeOs = os8x.get(); osFactor = 8; }

    const double exactLatency = (activeOs != nullptr && !bypassed)
                                    ? static_cast<double>(activeOs->getLatencyInSamples())
                                    : 0.0;
    const int latencySamples = static_cast<int>(std::lround(exactLatency));
    currentLatency.store(latencySamples, std::memory_order_relaxed);

    if (workBuffer.getNumSamples() < numSamples)
        workBuffer.setSize(2, numSamples, false, false, true);

    // Measure raw input peaks and copy into workBuffer (double) + fill dry/preClip delay lines
    double blkInPeakL = 0.0, blkInPeakR = 0.0;
    const double targetDriveLin = dbToLin(driveDb);
    const double targetCeilLin  = dbToLin(ceilDb);
    const double targetOutLin   = dbToLin(outDb);
    const double targetLowLin   = dbToLin(lowDrvDb);
    const double targetMidLin   = dbToLin(midDrvDb);
    const double targetHighLin  = dbToLin(highDrvDb);
    const double kneeNorm       = std::clamp(kneePct * 0.01, 0.0, 1.0);
    const double smoothAlpha    = 1.0 - std::exp(-1.0 / (0.008 * sampleRate));

    if (bypassed)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const double inL = static_cast<double>(buffer.getSample(0, i));
            const double inR = (numCh > 1) ? static_cast<double>(buffer.getSample(1, i)) : inL;
            blkInPeakL = std::max(blkInPeakL, std::abs(inL));
            blkInPeakR = std::max(blkInPeakR, std::abs(inR));

            const float pk = static_cast<float>(std::max(std::abs(inL), std::abs(inR)));
            accPrePeak = std::max(accPrePeak, pk);
            accPostPeak = std::max(accPostPeak, pk);
            if (++frameSampleCount >= samplesPerFrame)
            {
                const int wp = historyWritePos.load(std::memory_order_relaxed);
                historyRing[static_cast<size_t>(wp)] = { accPrePeak, accPostPeak, 0.0f, static_cast<float>(targetCeilLin) };
                historyWritePos.store((wp + 1) % kHistorySize, std::memory_order_release);
                frameSampleCount = 0;
                accPrePeak = 0.0f;
                accPostPeak = 0.0f;
                accClipDb = 0.0f;
            }
        }
        atomInPeakDbL.store(static_cast<float>(linToDb(blkInPeakL)), std::memory_order_relaxed);
        atomInPeakDbR.store(static_cast<float>(linToDb(blkInPeakR)), std::memory_order_relaxed);
        atomOutPeakDbL.store(static_cast<float>(linToDb(blkInPeakL)), std::memory_order_relaxed);
        atomOutPeakDbR.store(static_cast<float>(linToDb(blkInPeakR)), std::memory_order_relaxed);
        atomClipDb.store(0.0f, std::memory_order_relaxed);
        atomLowClipDb.store(0.0f, std::memory_order_relaxed);
        atomMidClipDb.store(0.0f, std::memory_order_relaxed);
        atomHighClipDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    // Populate workBuffer with driven signal and store dry + driven in delay buffers
    const int baseWritePos = delayWritePos;
    double* wL = workBuffer.getWritePointer(0);
    double* wR = workBuffer.getWritePointer(1);

    for (int i = 0; i < numSamples; ++i)
    {
        smoothDriveLin += smoothAlpha * (targetDriveLin - smoothDriveLin);
        const double inL = static_cast<double>(buffer.getSample(0, i));
        const double inR = (numCh > 1) ? static_cast<double>(buffer.getSample(1, i)) : inL;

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

    // Update crossovers / DC blocker for oversampled sample rate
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
            smoothLowDrv     += osSmoothAlpha * (targetLowLin  - smoothLowDrv);
            smoothMidDrv     += osSmoothAlpha * (targetMidLin  - smoothMidDrv);
            smoothHighDrv    += osSmoothAlpha * (targetHighLin - smoothHighDrv);

            for (size_t ch = 0; ch < chs; ++ch)
            {
                const double x = blk.getSample(static_cast<int>(ch), static_cast<int>(i));
                double y = x;

                if (mode == 4) // MULTIBAND 3-band LR4
                {
                    double lo = 0.0, mi = 0.0, hi = 0.0;
                    crossover[ch].process(x, lo, mi, hi);

                    const double loIn = lo * smoothLowDrv;
                    const double miIn = mi * smoothMidDrv;
                    const double hiIn = hi * smoothHighDrv;

                    // Independent per-band soft-knee clipping
                    const double invC = 1.0 / std::max(1.0e-5, smoothCeilingLin);
                    const double loOut = clipHardKnee(loIn * invC, kneeNorm) * smoothCeilingLin;
                    const double miOut = clipHardKnee(miIn * invC, kneeNorm) * smoothCeilingLin;
                    const double hiOut = clipHardKnee(hiIn * invC, kneeNorm) * smoothCeilingLin;

                    blkLowInPk   = std::max(blkLowInPk,   std::abs(loIn));
                    blkLowOutPk  = std::max(blkLowOutPk,  std::abs(loOut));
                    blkMidInPk   = std::max(blkMidInPk,   std::abs(miIn));
                    blkMidOutPk  = std::max(blkMidOutPk,  std::abs(miOut));
                    blkHighInPk  = std::max(blkHighInPk,  std::abs(hiIn));
                    blkHighOutPk = std::max(blkHighOutPk, std::abs(hiOut));

                    // Sum bands and apply transparent safety catch at ceiling
                    const double summed = loOut + miOut + hiOut;
                    y = clipHardKnee(summed * invC, kneeNorm * 0.35) * smoothCeilingLin;
                }
                else
                {
                    y = clipSampleSingle(x, static_cast<int>(ch), mode, smoothCeilingLin, kneeNorm);
                }

                blk.setSample(static_cast<int>(ch), static_cast<int>(i), y);
            }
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

    // Post-clip stage: Fractional-latency-aligned Delta / Mix / K-Weighted Auto-Gain / Output Gain / Metering & OLED History
    const double kAlpha = 1.0 - std::exp(-1.0 / (0.35 * sampleRate));
    const double agSlew = 1.0 - std::exp(-1.0 / (0.06 * sampleRate));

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

    double blkOutPeakL = 0.0, blkOutPeakR = 0.0;
    double blkPrePeak = 0.0, blkPostPeak = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        smoothMix    += smoothAlpha * (mixVal - smoothMix);
        smoothOutLin += smoothAlpha * (targetOutLin - smoothOutLin);

        const int rpBase = baseWritePos + i - delayInt;
        const double dryL = readFracDelay(dryDelayBuf[0], rpBase);
        const double dryR = readFracDelay(dryDelayBuf[1], rpBase);
        const double preL = readFracDelay(preClipDelayBuf[0], rpBase);
        const double preR = readFracDelay(preClipDelayBuf[1], rpBase);

        const double postL = wL[i];
        const double postR = wR[i];

        const double prePk  = std::max(std::abs(preL), std::abs(preR));
        const double postPk = std::max(std::abs(postL), std::abs(postR));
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

        double outL = 0.0, outR = 0.0;
        if (deltaOn)
        {
            // Clipped peaks only: difference between fractional-latency-aligned driven input and clipped output
            outL = preL - postL;
            outR = preR - postR;
        }
        else
        {
            const double gain = smoothOutLin * (autoGainOn ? smoothAutoGainLin : 1.0);
            outL = mixedL * gain;
            outR = mixedR * gain;
        }

        blkOutPeakL = std::max(blkOutPeakL, std::abs(outL));
        blkOutPeakR = std::max(blkOutPeakR, std::abs(outR));

        buffer.setSample(0, i, static_cast<float>(outL));
        if (numCh > 1)
            buffer.setSample(1, i, static_cast<float>(outR));

        // Accumulate OLED waveform history frame (~60 Hz)
        accPrePeak  = std::max(accPrePeak, static_cast<float>(prePk));
        accPostPeak = std::max(accPostPeak, static_cast<float>(postPk));

        if (++frameSampleCount >= samplesPerFrame)
        {
            const float frameClipDb = (accPrePeak > accPostPeak && accPrePeak > 1.0e-4f)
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

    const double blkClipDb = (blkPrePeak > blkPostPeak && blkPrePeak > 1.0e-4)
                                 ? std::max(0.0, linToDb(blkPrePeak) - linToDb(std::max(1.0e-5, blkPostPeak)))
                                 : 0.0;
    const double blkLowClipDb  = (blkLowInPk  > blkLowOutPk  && blkLowInPk  > 1.0e-4) ? std::max(0.0, linToDb(blkLowInPk)  - linToDb(std::max(1.0e-5, blkLowOutPk)))  : 0.0;
    const double blkMidClipDb  = (blkMidInPk  > blkMidOutPk  && blkMidInPk  > 1.0e-4) ? std::max(0.0, linToDb(blkMidInPk)  - linToDb(std::max(1.0e-5, blkMidOutPk)))  : 0.0;
    const double blkHighClipDb = (blkHighInPk > blkHighOutPk && blkHighInPk > 1.0e-4) ? std::max(0.0, linToDb(blkHighInPk) - linToDb(std::max(1.0e-5, blkHighOutPk))) : 0.0;

    atomInPeakDbL.store(static_cast<float>(linToDb(blkInPeakL)), std::memory_order_relaxed);
    atomInPeakDbR.store(static_cast<float>(linToDb(blkInPeakR)), std::memory_order_relaxed);
    atomOutPeakDbL.store(static_cast<float>(linToDb(blkOutPeakL)), std::memory_order_relaxed);
    atomOutPeakDbR.store(static_cast<float>(linToDb(blkOutPeakR)), std::memory_order_relaxed);

    // Smooth decay hold for live CLIP & per-band clip readouts so transient hits are clearly readable
    const float prevClip = atomClipDb.load(std::memory_order_relaxed);
    atomClipDb.store(std::max(static_cast<float>(blkClipDb), prevClip * 0.92f), std::memory_order_relaxed);

    const float prevMax = atomMaxClipDb.load(std::memory_order_relaxed);
    if (static_cast<float>(blkClipDb) > prevMax)
        atomMaxClipDb.store(static_cast<float>(blkClipDb), std::memory_order_relaxed);

    atomAutoGainDb.store(static_cast<float>(autoGainOn ? linToDb(smoothAutoGainLin) : 0.0), std::memory_order_relaxed);
    atomLowClipDb.store(std::max(static_cast<float>(blkLowClipDb),  atomLowClipDb.load(std::memory_order_relaxed)  * 0.93f), std::memory_order_relaxed);
    atomMidClipDb.store(std::max(static_cast<float>(blkMidClipDb),  atomMidClipDb.load(std::memory_order_relaxed)  * 0.93f), std::memory_order_relaxed);
    atomHighClipDb.store(std::max(static_cast<float>(blkHighClipDb), atomHighClipDb.load(std::memory_order_relaxed) * 0.93f), std::memory_order_relaxed);
}
} // namespace NClip

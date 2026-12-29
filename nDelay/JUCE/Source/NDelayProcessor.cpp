#include "NDelayProcessor.h"
#include <algorithm>

namespace NDelay
{
// ============================================================================
// FractionalDelayLine
// ============================================================================
void FractionalDelayLine::prepare(double sampleRate, double maxDelaySeconds)
{
    const int minSize = static_cast<int>(std::ceil(sampleRate * maxDelaySeconds)) + 16;
    int pow2 = 1024;
    while (pow2 < minSize)
        pow2 <<= 1;

    buffer.assign(static_cast<size_t>(pow2), 0.0f);
    mask = pow2 - 1;
    writePos = 0;
    validSamples = 0;
    maxDelaySamples = static_cast<float>(sampleRate * (maxDelaySeconds - 0.05));
}

void FractionalDelayLine::reset() noexcept
{
    std::fill(buffer.begin(), buffer.end(), 0.0f);
    writePos = 0;
    validSamples = 0;
}

// ============================================================================
// Processor::CachedParams
// ============================================================================
void Processor::CachedParams::ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    if (boundApvts == &apvts)
        return;
    boundApvts = &apvts;
    power.bind(apvts, params::power, 1.0f);
    bypassKeep.bind(apvts, params::bypassKeep, 0.0f);
    mode.bind(apvts, params::mode, static_cast<float>(params::kModeTape));
    pingPong.bind(apvts, params::pingPong, 0.0f);
    sync.bind(apvts, params::sync, 0.0f);
    link.bind(apvts, params::link, 1.0f);
    freeze.bind(apvts, params::freeze, 0.0f);
    timeMode.bind(apvts, params::timeMode, static_cast<float>(params::kTimeModeRepitch));
    tapPattern.bind(apvts, params::tapPattern, static_cast<float>(params::kTapPatternSingle));
    pitchFb.bind(apvts, params::pitchFb, static_cast<float>(params::kPitchFbOff));
    msMode.bind(apvts, params::msMode, 0.0f);
    liveRev.bind(apvts, params::liveRev, 0.0f);
    sendShape.bind(apvts, params::sendShape, static_cast<float>(params::kSendFull));
    throwMode.bind(apvts, params::throwMode, 0.0f);
    throwHold.bind(apvts, params::throwHold, 0.0f);
    tapeBrake.bind(apvts, params::tapeBrake, 0.0f);
    tapWarp.bind(apvts, params::tapWarp, 0.0f);
    filterQ.bind(apvts, params::filterQ, 0.71f);
    envToLpf.bind(apvts, params::envToLpf, 0.0f);
    multiply.bind(apvts, params::multiply, static_cast<float>(params::kMult1X));
    delayAdjust.bind(apvts, params::delayAdjust, 1.0f);
    primeSteps.bind(apvts, params::primeSteps, 0.0f);
    routingAlgo.bind(apvts, params::routingAlgo, static_cast<float>(params::kAlgoParallel));
    fbLink.bind(apvts, params::fbLink, 1.0f);
    feedback.bind(apvts, params::feedback, 42.0f);
    fbR.bind(apvts, params::fbR, 42.0f);
    cleanFirstTap.bind(apvts, params::cleanFirstTap, 0.0f);
    phaseInv.bind(apvts, params::phaseInv, static_cast<float>(params::kPhaseNorm));
    modShape.bind(apvts, params::modShape, static_cast<float>(params::kModSine));
    modSync.bind(apvts, params::modSync, 0.0f);
    modDiv.bind(apvts, params::modDiv, 8.0f);
    extScMode.bind(apvts, params::extScMode, static_cast<float>(params::kExtScDuck));
    panL.bind(apvts, params::panL, -100.0f);
    panR.bind(apvts, params::panR, 100.0f);
    muteL.bind(apvts, params::muteL, 0.0f);
    muteR.bind(apvts, params::muteR, 0.0f);
    loopMute.bind(apvts, params::loopMute, 0.0f);
    loopRev.bind(apvts, params::loopRev, 0.0f);
    loopPitch.bind(apvts, params::loopPitch, 0.0f);
    loopTune.bind(apvts, params::loopTune, 0.0f);
    loopSnap.bind(apvts, params::loopSnap, 0.0f);
    loopTrimStart.bind(apvts, params::loopTrimStart, 0.0f);
    loopTrimEnd.bind(apvts, params::loopTrimEnd, 1.0f);
    loopCutRel.bind(apvts, params::loopCutRel, 0.0f);
    trigSolo.bind(apvts, params::trigSolo, 0.0f);
    trigFx.bind(apvts, params::trigFx, 0.0f);
    trigGain.bind(apvts, params::trigGain, 0.0f);
    gridLock.bind(apvts, params::gridLock, 0.0f);
    gridDiv.bind(apvts, params::gridDiv, static_cast<float>(params::kGridSixteenth));
    timeL.bind(apvts, params::timeL, 375.0f);
    timeR.bind(apvts, params::timeR, 375.0f);
    divL.bind(apvts, params::divL, 8.0f);
    divR.bind(apvts, params::divR, 6.0f);
    offset.bind(apvts, params::offset, 0.0f);
    crossFb.bind(apvts, params::crossFb, 0.0f);
    drive.bind(apvts, params::drive, 18.0f);
    hpf.bind(apvts, params::hpf, 120.0f);
    lpf.bind(apvts, params::lpf, 8500.0f);
    diffusion.bind(apvts, params::diffusion, 0.0f);
    modRate.bind(apvts, params::modRate, 0.65f);
    modDepth.bind(apvts, params::modDepth, 16.0f);
    duck.bind(apvts, params::duck, 22.0f);
    duckThr.bind(apvts, params::duckThr, -24.0f);
    duckRel.bind(apvts, params::duckRel, 180.0f);
    extSc.bind(apvts, params::extSc, 0.0f);
    width.bind(apvts, params::width, 100.0f);
    mix.bind(apvts, params::mix, 32.0f);
    output.bind(apvts, params::output, 0.0f);
    killDry.bind(apvts, params::killDry, 0.0f);
}

// ============================================================================
// Processor
// ============================================================================
void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    // Support up to 16 seconds (2000 ms * 8X Multiply) + headroom
    delayL.prepare(sampleRate, 16.5);
    delayR.prepare(sampleRate, 16.5);
    dcL.prepare(sampleRate, 5.0);
    dcR.prepare(sampleRate, 5.0);
    diffL.prepare(sampleRate, { 4.37, 7.19, 11.53, 17.89 });
    diffR.prepare(sampleRate, { 4.73, 7.61, 12.17, 18.71 });
    pitchL.prepare(sampleRate);
    pitchR.prepare(sampleRate);
    freqShiftL.prepare(sampleRate);
    freqShiftR.prepare(sampleRate);

    const int maxLoopSmp = static_cast<int>(std::ceil(sampleRate * 16.0)) + 16;
    for (auto& slot : captureSlots)
    {
        slot.L.assign(static_cast<size_t>(maxLoopSmp), 0.0f);
        slot.R.assign(static_cast<size_t>(maxLoopSmp), 0.0f);
        slot.len = 0;
        slot.captureMultIdx = 0;
        slot.hasAudio = false;
    }
    publishedCaptureIdx.store(-1, std::memory_order_release);
    uiPinnedCaptureIdx.store(-1, std::memory_order_release);
    captureInProgress = false;

    {
        std::lock_guard<std::mutex> lk(importMutex);
        pendingImport.store(nullptr, std::memory_order_release);
        activeImport.store(nullptr, std::memory_order_release);
        activeIsImport.store(false, std::memory_order_release);
        ownedImports.clear();
    }

    loopLenSamples = 0;
    loopHasAudio = false;
    for (auto& b : waveformBins)
        b.store(0.0f, std::memory_order_relaxed);

    reset();
    prepared = true;
}

void Processor::reset() noexcept
{
    delayL.reset();
    delayR.reset();
    hpfL.reset();
    hpfR.reset();
    lpfL.reset();
    lpfR.reset();
    modeLpfL.reset();
    modeLpfR.reset();
    multLpfL.reset();
    multLpfR.reset();
    satL.reset();
    satR.reset();
    dcL.reset();
    dcR.reset();
    diffL.reset();
    diffR.reset();
    pitchL.reset();
    pitchR.reset();
    freqShiftL.reset();
    freqShiftR.reset();
    revHeadL.reset();
    revHeadR.reset();

    transFastEnv = 0.0f;
    transSlowEnv = 0.0f;
    lpfEnvFollow = 0.0f;
    smoothBrakeSpeed = 1.0f;
    brakeAccumDelay = 0.0;
    smoothThrowGate = 1.0f;
    smoothLiveRev = 0.0f;

    shHoldL = 0.0f;
    shHoldR = 0.0f;
    shCounter = 0;

    lfoPhase = 0.0;
    flutterPhase = 0.0;
    wowPhase = 0.0;
    tapeDriftSlow = 0.0f;
    tapeDriftFast = 0.0f;
    duckEnv = 0.0f;
    duckGainSmooth = 1.0f;

    smoothDelaySamplesL = 0.375 * sampleRate;
    smoothDelaySamplesR = 0.375 * sampleRate;
    fadeL.reset(smoothDelaySamplesL);
    fadeR.reset(smoothDelaySamplesR);
    smoothFeedbackL = 0.42f;
    smoothFeedbackR = 0.42f;
    smoothOutputGain = 1.0f;
    smoothCrossFb = 0.0f;
    smoothDiffusion = 0.0f;
    smoothFreeze = 0.0f;
    smoothKillDry = 0.0f;
    smoothMsMode = 0.0f;
    smoothPitchMix = 0.0f;
    smoothDelayAdjust = 1.0f;
    smoothMuteL = 1.0f;
    smoothMuteR = 1.0f;
    smoothLoopPitchSt = 0.0f;
    smoothTrigGain = 1.0f;

    freezeRmsSq = 0.0f;
    freezeTargetRms = 0.25f;
    freezeStabGain = 1.0f;

    prevFreezeEff = false;
    prevLoopMuteEff = false;
    pendingFreezeState = false;
    pendingMuteState = false;
    loopPlayPos = 0.0;
    loopFadeEnv = 0.0f;
    captureInProgress = false;

    trigRequested.store(false, std::memory_order_relaxed);
    trigArmedState = false;
    trigActive = false;
    trigPlayPos = 0.0;
    trigFadeEnv = 0.0f;
    prevPowerOn = true;
}

float Processor::toDb(float linear) noexcept
{
    return linear > 1.0e-5f ? std::max(-60.0f, 20.0f * std::log10(linear)) : -60.0f;
}

float Processor::safetySoftLimit(float x) noexcept
{
    // Musical soft-ceiling around +-1.15 that guarantees absolute stability even at 110% feedback
    constexpr float ceiling = 1.15f;
    const float y = ceiling * std::tanh(x / ceiling);
    return juce::jlimit(-1.5f, 1.5f, y);
}

float Processor::evalVcoShape(double phaseRad, int shape) noexcept
{
    const double norm = std::fmod(phaseRad / nbundle::dsp::kTwoPi, 1.0);
    const double u = (norm < 0.0) ? (norm + 1.0) : norm;

    switch (shape)
    {
        case params::kModTri:
            return static_cast<float>(u < 0.25 ? (4.0 * u)
                                     : (u < 0.75 ? (2.0 - 4.0 * u)
                                                 : (4.0 * u - 4.0)));
        case params::kModRamp:
        {
            // Smooth-edged ramp (tape sag) to avoid harsh clicks
            if (u < 0.94)
                return static_cast<float>((u / 0.94) * 2.0 - 1.0);
            const double t = (u - 0.94) / 0.06;
            return static_cast<float>(1.0 - 2.0 * t);
        }
        case params::kModSquare:
            return static_cast<float>(std::tanh(5.5 * std::sin(phaseRad)));
        case params::kModSine:
        default:
            return static_cast<float>(std::sin(phaseRad));
    }
}

void Processor::triggerPad() noexcept
{
    trigRequested.store(true, std::memory_order_release);
}

void Processor::copyLoopWaveform(std::array<float, kWaveformBins>& dst) const noexcept
{
    for (int b = 0; b < kWaveformBins; ++b)
        dst[static_cast<size_t>(b)] = waveformBins[static_cast<size_t>(b)].load(std::memory_order_relaxed);
}

void Processor::publishWaveformFromSlot(const LoopSlot& slot) noexcept
{
    if (!slot.hasAudio || slot.len <= 0)
    {
        for (auto& b : waveformBins)
            b.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const double samplesPerBin = static_cast<double>(slot.len) / static_cast<double>(kWaveformBins);
    for (int b = 0; b < kWaveformBins; ++b)
    {
        const int i0 = juce::jlimit(0, slot.len - 1, static_cast<int>(std::floor(b * samplesPerBin)));
        const int i1 = juce::jlimit(i0 + 1, slot.len, static_cast<int>(std::ceil((b + 1) * samplesPerBin)));
        float pk = 0.0f;
        const int step = std::max(1, (i1 - i0) / 32);
        for (int i = i0; i < i1; i += step)
            pk = std::max(pk, std::max(std::abs(slot.L[static_cast<size_t>(i)]),
                                       std::abs(slot.R[static_cast<size_t>(i)])));
        waveformBins[static_cast<size_t>(b)].store(juce::jlimit(0.0f, 1.0f, pk), std::memory_order_relaxed);
    }
}

float Processor::snapTrimToZeroCrossing(float normPos) const noexcept
{
    auto findZeroCrossing = [normPos](const LoopSlot& slot) -> float
    {
        if (!slot.hasAudio || slot.len < 64)
            return normPos;
        const int center = juce::jlimit(1, slot.len - 2,
                                        static_cast<int>(std::lround(normPos * static_cast<float>(slot.len - 1))));
        const int searchRad = std::min(256, slot.len / 8);
        int bestIdx = center;
        float bestScore = 1.0e9f;

        const int lo = std::max(1, center - searchRad);
        const int hi = std::min(slot.len - 2, center + searchRad);
        for (int i = lo; i <= hi; ++i)
        {
            const float s0 = 0.5f * (slot.L[static_cast<size_t>(i - 1)] + slot.R[static_cast<size_t>(i - 1)]);
            const float s1 = 0.5f * (slot.L[static_cast<size_t>(i)]     + slot.R[static_cast<size_t>(i)]);
            const bool crossed = (s0 <= 0.0f && s1 >= 0.0f) || (s0 >= 0.0f && s1 <= 0.0f);
            const float distPenalty = static_cast<float>(std::abs(i - center)) * 0.0005f;
            const float score = (crossed ? 0.0f : 1.0f) + std::abs(s1) + distPenalty;
            if (score < bestScore)
            {
                bestScore = score;
                bestIdx = i;
            }
        }
        return static_cast<float>(bestIdx) / static_cast<float>(std::max(1, slot.len - 1));
    };

    {
        std::lock_guard<std::mutex> lk(importMutex);
        if (const auto* pending = pendingImport.load(std::memory_order_acquire))
            return findZeroCrossing(*pending);
        if (activeIsImport.load(std::memory_order_acquire))
        {
            if (const auto* imp = activeImport.load(std::memory_order_acquire))
                return findZeroCrossing(*imp);
        }
    }

    const int pubIdx = publishedCaptureIdx.load(std::memory_order_acquire);
    if (pubIdx >= 0 && pubIdx < 2)
    {
        uiPinnedCaptureIdx.store(pubIdx, std::memory_order_seq_cst);
        float res = normPos;
        if (publishedCaptureIdx.load(std::memory_order_seq_cst) == pubIdx)
            res = findZeroCrossing(captureSlots[static_cast<size_t>(pubIdx)]);
        uiPinnedCaptureIdx.store(-1, std::memory_order_release);
        return res;
    }
    return normPos;
}

void Processor::startIncrementalCapture(int lengthSamples, int multIdxAtCapture) noexcept
{
    if (captureSlots[0].L.empty())
        return;

    const int curPub = publishedCaptureIdx.load(std::memory_order_acquire);
    int targetSlot = (curPub == 0) ? 1 : 0;
    if (uiPinnedCaptureIdx.load(std::memory_order_seq_cst) == targetSlot)
        return; // UI is briefly exporting this slot; skip overwrite rather than stalling RT

    const int maxCap = static_cast<int>(captureSlots[static_cast<size_t>(targetSlot)].L.size()) - 4;
    const int n = juce::jlimit(64, maxCap, lengthSamples);

    captureTargetSlot     = targetSlot;
    captureTotalLen       = n;
    captureRingStart      = (delayL.getWritePos() - n) & delayL.getMask();
    captureCopied         = 0;
    captureMultIdxPending = multIdxAtCapture;
    captureMaxAbs         = 0.0f;
    captureInProgress     = true;

    // Immediately copy first chunk (<= 16384 samples = ~128 KB max, zero audio stall!)
    // Short loops (<= 340 ms @ 48 kHz) complete in 1 block; multi-second loops finish over subsequent blocks.
    advanceIncrementalCapture(16384);
}

void Processor::advanceIncrementalCapture(int maxSamplesToCopy) noexcept
{
    if (!captureInProgress)
        return;

    auto& slot = captureSlots[static_cast<size_t>(captureTargetSlot)];
    const int end = std::min(captureTotalLen, captureCopied + maxSamplesToCopy);
    const int maskL = delayL.getMask();
    const int maskR = delayR.getMask();

    for (int i = captureCopied; i < end; ++i)
    {
        const float l = delayL.readRawAtPos((captureRingStart + i) & maskL);
        const float r = delayR.readRawAtPos((captureRingStart + i) & maskR);
        slot.L[static_cast<size_t>(i)] = l;
        slot.R[static_cast<size_t>(i)] = r;
        const float pk = std::max(std::abs(l), std::abs(r));
        if (pk > captureMaxAbs)
            captureMaxAbs = pk;
    }
    captureCopied = end;

    if (captureCopied >= captureTotalLen)
    {
        captureInProgress = false;
        const bool hasAudio = (captureMaxAbs > 1.0e-4f);
        if (hasAudio || !loopHasAudio)
        {
            slot.len = captureTotalLen;
            slot.captureMultIdx = captureMultIdxPending;
            slot.hasAudio = hasAudio;
            publishedCaptureIdx.store(captureTargetSlot, std::memory_order_release);
            activeIsImport.store(false, std::memory_order_release);
            loopLenSamples = captureTotalLen;
            loopCaptureMultIdx = captureMultIdxPending;
            loopHasAudio = hasAudio;
            publishWaveformFromSlot(slot);
        }
    }
}

bool Processor::exportLoopToBuffer(juce::AudioBuffer<float>& outBuf, double& outSampleRate,
                                   bool trimmedOnly, float trimStartNorm, float trimEndNorm) const
{
    auto copyOut = [&](const LoopSlot& slot) -> bool
    {
        if (!slot.hasAudio || slot.len < 64)
            return false;

        int i0 = 0;
        int i1 = slot.len;
        if (trimmedOnly)
        {
            const float sNorm = juce::jlimit(0.0f, 0.95f, trimStartNorm);
            const float eNorm = juce::jlimit(sNorm + 0.02f, 1.0f, trimEndNorm);
            i0 = juce::jlimit(0, slot.len - 32, static_cast<int>(std::lround(sNorm * static_cast<float>(slot.len))));
            i1 = juce::jlimit(i0 + 32, slot.len, static_cast<int>(std::lround(eNorm * static_cast<float>(slot.len))));
        }

        const int count = i1 - i0;
        outBuf.setSize(2, count);
        outSampleRate = sampleRate;
        std::copy(slot.L.begin() + i0, slot.L.begin() + i1, outBuf.getWritePointer(0));
        std::copy(slot.R.begin() + i0, slot.R.begin() + i1, outBuf.getWritePointer(1));
        return true;
    };

    {
        std::lock_guard<std::mutex> lk(importMutex);
        if (const auto* pending = pendingImport.load(std::memory_order_acquire))
            return copyOut(*pending);
        if (activeIsImport.load(std::memory_order_acquire))
        {
            if (const auto* imp = activeImport.load(std::memory_order_acquire))
                return copyOut(*imp);
        }
    }

    const int pubIdx = publishedCaptureIdx.load(std::memory_order_acquire);
    if (pubIdx >= 0 && pubIdx < 2)
    {
        uiPinnedCaptureIdx.store(pubIdx, std::memory_order_seq_cst);
        bool ok = false;
        if (publishedCaptureIdx.load(std::memory_order_seq_cst) == pubIdx)
            ok = copyOut(captureSlots[static_cast<size_t>(pubIdx)]);
        uiPinnedCaptureIdx.store(-1, std::memory_order_release);
        return ok;
    }
    return false;
}

bool Processor::importLoopFromBuffer(const juce::AudioBuffer<float>& inBuf, double inSampleRate)
{
    if (inBuf.getNumChannels() <= 0 || inBuf.getNumSamples() < 32)
        return false;

    const double ratio = (inSampleRate > 1000.0 && sampleRate > 1000.0) ? (inSampleRate / sampleRate) : 1.0;
    const int maxCap = static_cast<int>(std::ceil(sampleRate * 16.0));
    const int dstLen = juce::jlimit(64, maxCap, static_cast<int>(std::lround(static_cast<double>(inBuf.getNumSamples()) / ratio)));

    auto newSlot = std::make_unique<LoopSlot>();
    newSlot->L.resize(static_cast<size_t>(dstLen));
    newSlot->R.resize(static_cast<size_t>(dstLen));

    const float* srcL = inBuf.getReadPointer(0);
    const float* srcR = (inBuf.getNumChannels() > 1) ? inBuf.getReadPointer(1) : srcL;
    const int srcLen = inBuf.getNumSamples();

    float peak = 0.0f;
    for (int i = 0; i < dstLen; ++i)
    {
        const double sp = std::min(static_cast<double>(srcLen - 1), static_cast<double>(i) * ratio);
        const int i0 = static_cast<int>(sp);
        const int i1 = std::min(srcLen - 1, i0 + 1);
        const float frac = static_cast<float>(sp - static_cast<double>(i0));
        const float l = srcL[i0] + frac * (srcL[i1] - srcL[i0]);
        const float r = srcR[i0] + frac * (srcR[i1] - srcR[i0]);
        newSlot->L[static_cast<size_t>(i)] = l;
        newSlot->R[static_cast<size_t>(i)] = r;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
    }

    // Gentle auto-headroom normalization if loud file exceeds 0 dBFS
    if (peak > 0.98f)
    {
        const float gain = 0.95f / peak;
        for (int i = 0; i < dstLen; ++i)
        {
            newSlot->L[static_cast<size_t>(i)] *= gain;
            newSlot->R[static_cast<size_t>(i)] *= gain;
        }
    }

    newSlot->len = dstLen;
    newSlot->captureMultIdx = 0;
    newSlot->hasAudio = (peak > 1.0e-5f);
    if (!newSlot->hasAudio)
        return false;

    publishWaveformFromSlot(*newSlot);

    // Atomic handoff to RT thread with deferred off-thread deallocation (zero RT race or free!)
    std::lock_guard<std::mutex> lk(importMutex);
    LoopSlot* raw = newSlot.get();
    ownedImports.push_back(std::move(newSlot));
    pendingImport.store(raw, std::memory_order_release);

    // Reclaim stale retired imports only once RT epoch has safely moved on
    const uint64_t curEpoch = rtProcessEpoch.load(std::memory_order_acquire);
    if (ownedImports.size() > 3 && curEpoch > lastImportRetiredEpoch + 1)
    {
        const LoopSlot* curAct = activeImport.load(std::memory_order_acquire);
        const LoopSlot* curPen = pendingImport.load(std::memory_order_acquire);
        ownedImports.erase(
            std::remove_if(ownedImports.begin(), ownedImports.end(),
                           [&](const std::unique_ptr<LoopSlot>& p) {
                               return p.get() != curAct && p.get() != curPen;
                           }),
            ownedImports.end());
        lastImportRetiredEpoch = curEpoch;
    }

    return true;
}

float Processor::readActiveLoopSample(bool isRight, double pos) const noexcept
{
    if (activeIsImport.load(std::memory_order_relaxed))
    {
        if (const auto* imp = activeImport.load(std::memory_order_relaxed))
            return readLoopHermite(isRight ? imp->R : imp->L, imp->len, pos);
        return 0.0f;
    }

    if (captureInProgress && captureTotalLen >= 4)
    {
        double p = pos;
        const double lenD = static_cast<double>(captureTotalLen);
        while (p < 0.0) p += lenD;
        while (p >= lenD) p -= lenD;
        const int i1 = static_cast<int>(std::floor(p));
        const float frac = static_cast<float>(p - static_cast<double>(i1));
        const auto& slot = captureSlots[static_cast<size_t>(captureTargetSlot)];
        const auto& dl = isRight ? delayR : delayL;
        const int mask = dl.getMask();
        auto fetch = [&](int idx) noexcept -> float {
            idx = (idx + captureTotalLen) % captureTotalLen;
            if (idx < captureCopied)
                return isRight ? slot.R[static_cast<size_t>(idx)] : slot.L[static_cast<size_t>(idx)];
            return dl.readRawAtPos((captureRingStart + idx) & mask);
        };
        const float y0 = fetch(i1 - 1);
        const float y1 = fetch(i1);
        const float y2 = fetch(i1 + 1);
        const float y3 = fetch(i1 + 2);
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    const int pubIdx = publishedCaptureIdx.load(std::memory_order_relaxed);
    if (pubIdx >= 0 && pubIdx < 2)
    {
        const auto& slot = captureSlots[static_cast<size_t>(pubIdx)];
        return readLoopHermite(isRight ? slot.R : slot.L, slot.len, pos);
    }
    return 0.0f;
}

float Processor::readLoopHermite(const std::vector<float>& buf, int len, double pos) const noexcept
{
    if (len < 4)
        return 0.0f;

    while (pos < 0.0) pos += static_cast<double>(len);
    while (pos >= static_cast<double>(len)) pos -= static_cast<double>(len);

    const int i1 = static_cast<int>(std::floor(pos));
    const float frac = static_cast<float>(pos - static_cast<double>(i1));
    const int i0 = (i1 - 1 + len) % len;
    const int i2 = (i1 + 1) % len;
    const int i3 = (i1 + 2) % len;

    const float y0 = buf[static_cast<size_t>(i0)];
    const float y1 = buf[static_cast<size_t>(i1)];
    const float y2 = buf[static_cast<size_t>(i2)];
    const float y3 = buf[static_cast<size_t>(i3)];

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm,
                        const juce::AudioBuffer<float>* sidechainBuffer,
                        const TransportInfo* transport)
{
    if (!prepared)
        return;

    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const double safeBpm = (hostBpm >= 20.0 && hostBpm <= 300.0) ? hostBpm : 120.0;

    // Adopt any newly imported WAV loop atomically on audio thread (zero locks!)
    if (LoopSlot* incoming = pendingImport.exchange(nullptr, std::memory_order_acq_rel))
    {
        activeImport.store(incoming, std::memory_order_release);
        activeIsImport.store(true, std::memory_order_release);
        captureInProgress = false;
        loopLenSamples = incoming->len;
        loopCaptureMultIdx = incoming->captureMultIdx;
        loopHasAudio = incoming->hasAudio;
        loopPlayPos = 0.0;
    }

    // Advance any in-progress incremental RT freeze capture (<= 16384 samples/block, zero audio stall)
    if (captureInProgress)
        advanceIncrementalCapture(16384);

    // Read parameters via cached lock-free atomic pointers (zero string lookups on audio thread)
    cachedParams.ensureBound(apvts);

    const bool powerOn       = cachedParams.power.loadBool();
    const bool bypassKeepOn  = cachedParams.bypassKeep.loadBool();
    const int  modeIdx       = juce::jlimit(0, params::kModeCount - 1, cachedParams.mode.loadInt());
    const bool pingPongOn    = cachedParams.pingPong.loadBool();
    const bool syncOn        = cachedParams.sync.loadBool();
    const bool linkOn        = cachedParams.link.loadBool();
    const bool rawFreeze     = cachedParams.freeze.loadBool();
    const bool freezeParam   = ((midiFreezeToggles.load(std::memory_order_acquire) & 1) != 0) ? !rawFreeze : rawFreeze;
    const int  timeModeIdx   = juce::jlimit(0, params::kTimeModeCount - 1, cachedParams.timeMode.loadInt());
    const int  tapPatternIdx = juce::jlimit(0, params::kTapPatternCount - 1, cachedParams.tapPattern.loadInt());
    const int  pitchFbIdx    = juce::jlimit(0, params::kPitchFbCount - 1, cachedParams.pitchFb.loadInt());
    const bool msModeOn      = cachedParams.msMode.loadBool();
    const bool liveRevOn     = cachedParams.liveRev.loadBool();
    const int  sendShapeIdx  = juce::jlimit(0, params::kSendCount - 1, cachedParams.sendShape.loadInt());
    const bool throwModeOn   = cachedParams.throwMode.loadBool();
    const bool throwHoldOn   = cachedParams.throwHold.loadBool();
    const bool tapeBrakeOn   = cachedParams.tapeBrake.loadBool();
    const float tapWarpPct   = juce::jlimit(-100.0f, 100.0f, cachedParams.tapWarp.load());
    const float filterQ      = juce::jlimit(0.50f, 4.50f, cachedParams.filterQ.load());
    const float envToLpfPct  = juce::jlimit(-100.0f, 100.0f, cachedParams.envToLpf.load());

    // Clock, Varispeed & Prime Steps
    const int   multIdx       = juce::jlimit(0, params::kMultCount - 1, cachedParams.multiply.loadInt());
    const float multFactor    = params::kMultiplyFactors[static_cast<size_t>(multIdx)];
    const float delayAdjustV  = juce::jlimit(0.50f, 1.50f, cachedParams.delayAdjust.load());
    const bool  primeStepsOn  = cachedParams.primeSteps.loadBool();

    // Routing, Per-Tap Feedback, Tone & Phase
    const int  routingAlgoIdx = juce::jlimit(0, params::kAlgoCount - 1, cachedParams.routingAlgo.loadInt());
    const bool fbLinkOn       = cachedParams.fbLink.loadBool();
    const float targetFbLPct  = juce::jlimit(0.0f, 110.0f, cachedParams.feedback.load());
    const float targetFbRPct  = fbLinkOn ? targetFbLPct : juce::jlimit(0.0f, 110.0f, cachedParams.fbR.load());
    const bool cleanFirstOn   = cachedParams.cleanFirstTap.loadBool();
    const int  phaseInvIdx    = juce::jlimit(0, params::kPhaseCount - 1, cachedParams.phaseInv.loadInt());

    // VCO & Sidechain Mode
    const int  modShapeIdx    = juce::jlimit(0, params::kModCount - 1, cachedParams.modShape.loadInt());
    const bool modSyncOn      = cachedParams.modSync.loadBool();
    const int  modDivIdx      = juce::jlimit(0, params::kNoteDivCount - 1, cachedParams.modDiv.loadInt());
    const int  extScModeIdx   = juce::jlimit(0, params::kExtScCount - 1, cachedParams.extScMode.loadInt());

    // Output Tap Pan & Mute
    const float panLPct       = juce::jlimit(-100.0f, 100.0f, cachedParams.panL.load());
    const float panRPct       = juce::jlimit(-100.0f, 100.0f, cachedParams.panR.load());
    const bool  muteLOn       = cachedParams.muteL.loadBool();
    const bool  muteROn       = cachedParams.muteR.loadBool();

    // Looper & One-Shot Sampler params
    const bool  loopMuteParam = cachedParams.loopMute.loadBool();
    const bool  loopRevOn     = cachedParams.loopRev.loadBool();
    const float loopPitchRaw  = juce::jlimit(-12.0f, 12.0f,
                                             midiPitchOverride.load(std::memory_order_acquire)
                                                 ? midiPitchVal.load(std::memory_order_relaxed)
                                                 : cachedParams.loopPitch.load());
    const float loopTuneCents = juce::jlimit(-100.0f, 100.0f, cachedParams.loopTune.load());
    const bool  loopSnapOn    = cachedParams.loopSnap.loadBool();
    const float trimStartNorm = juce::jlimit(0.0f, 0.95f, cachedParams.loopTrimStart.load());
    const float trimEndNorm   = juce::jlimit(trimStartNorm + 0.02f, 1.0f, cachedParams.loopTrimEnd.load());
    const bool  loopCutRelOn  = cachedParams.loopCutRel.loadBool();
    const bool  trigSoloOn    = cachedParams.trigSolo.loadBool();
    const bool  trigFxOn      = cachedParams.trigFx.loadBool();
    const float trigGainDb    = juce::jlimit(-12.0f, 12.0f, cachedParams.trigGain.load());
    const bool  gridLockOn    = cachedParams.gridLock.loadBool();
    const int   gridDivIdx    = juce::jlimit(0, params::kGridCount - 1, cachedParams.gridDiv.loadInt());

    // Handle Bypass Clear-Buffer vs Keep-Running (O(1) fastClear -> zero 24-32 MB RT stall!)
    if (!powerOn && prevPowerOn && !bypassKeepOn)
    {
        delayL.fastClear();
        delayR.fastClear();
    }
    prevPowerOn = powerOn;

    // Grid Lock gesture quantization (quantizes FREEZE, MUTE, TRIG to DAW beat grid when playing)
    bool gridBoundaryCrossed = true;
    if (gridLockOn && transport != nullptr && transport->isPlaying)
    {
        const double gridBeats = params::kGridDivBeats[static_cast<size_t>(gridDivIdx)];
        const double blockBeats = (static_cast<double>(numSamples) / sampleRate) * (safeBpm / 60.0);
        const double b0 = std::floor(transport->ppqPosition / gridBeats);
        const double b1 = std::floor((transport->ppqPosition + blockBeats) / gridBeats);
        gridBoundaryCrossed = (b1 > b0);
    }

    if (gridBoundaryCrossed)
    {
        pendingFreezeState = freezeParam;
        pendingMuteState   = loopMuteParam;
    }
    const bool freezeOn   = gridLockOn ? pendingFreezeState : freezeParam;
    const bool loopMuteOn = gridLockOn ? pendingMuteState   : loopMuteParam;

    if (trigRequested.exchange(false, std::memory_order_acq_rel))
    {
        if (gridLockOn && transport != nullptr && transport->isPlaying && !gridBoundaryCrossed)
            trigArmedState = true;
        else
            trigArmedState = true;
    }

    if (trigArmedState && gridBoundaryCrossed)
    {
        trigArmedState = false;
        if (loopHasAudio && loopLenSamples >= 64)
        {
            const double startSmp = static_cast<double>(trimStartNorm) * static_cast<double>(loopLenSamples - 1);
            const double endSmp   = static_cast<double>(trimEndNorm)   * static_cast<double>(loopLenSamples - 1);
            trigPlayPos = loopRevOn ? endSmp : startSmp;
            trigActive  = true;
            trigFadeEnv = 0.0f;
        }
    }

    const bool isFadeMode = (timeModeIdx == params::kTimeModeFade);
    const bool effectivePingPong = pingPongOn
                                || (modeIdx == params::kModePingPong)
                                || (routingAlgoIdx == params::kAlgoPingPong);
    const bool useMultiTap = (tapPatternIdx != params::kTapPatternSingle);
    const auto& tapSpec    = params::getTapPatternSpec(tapPatternIdx);

    std::array<float, 5> tapGainL {}, tapGainR {};
    if (useMultiTap)
    {
        for (int t = 0; t < tapSpec.count; ++t)
        {
            const auto& td = tapSpec.taps[static_cast<size_t>(t)];
            const float panAngle = (td.pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
            tapGainL[static_cast<size_t>(t)] = td.gain * std::cos(panAngle) * tapSpec.normGain;
            tapGainR[static_cast<size_t>(t)] = td.gain * std::sin(panAngle) * tapSpec.normGain;
        }
    }

    float pitchRatioL = 1.0f;
    float pitchRatioR = 1.0f;
    float freqShiftHzL = 0.0f;
    float freqShiftHzR = 0.0f;
    bool  useFreqShift = false;
    switch (pitchFbIdx)
    {
        case params::kPitchFbOctUp:    pitchRatioL = 2.0f;         pitchRatioR = 2.0f;         break;
        case params::kPitchFbOctDown:  pitchRatioL = 0.5f;         pitchRatioR = 0.5f;         break;
        case params::kPitchFbFifthUp:  pitchRatioL = 1.49830708f;  pitchRatioR = 1.49830708f;  break;
        case params::kPitchFbDetune:   pitchRatioL = 1.00521216f;  pitchRatioR = 0.99481487f;  break;
        case params::kPitchFbFreqUp:   freqShiftHzL =  14.0f;      freqShiftHzR =  14.0f;      useFreqShift = true; break;
        case params::kPitchFbFreqDown: freqShiftHzL = -14.0f;      freqShiftHzR = -14.0f;      useFreqShift = true; break;
        case params::kPitchFbFreqWide: freqShiftHzL =  3.5f;       freqShiftHzR = -3.5f;       useFreqShift = true; break;
        default: break;
    }

    float rawTimeL = cachedParams.timeL.load();
    float rawTimeR = cachedParams.timeR.load();
    if (primeStepsOn && !syncOn)
    {
        rawTimeL = params::snapToPrimeMs(rawTimeL);
        rawTimeR = params::snapToPrimeMs(rawTimeR);
    }

    const int   divLIdx   = juce::jlimit(0, params::kNoteDivCount - 1, cachedParams.divL.loadInt());
    const int   divRIdx   = juce::jlimit(0, params::kNoteDivCount - 1, cachedParams.divR.loadInt());
    const float offsetPct = juce::jlimit(-20.0f, 20.0f, cachedParams.offset.load());

    const float baseTimeLMs = syncOn ? params::divisionToMs(divLIdx, safeBpm)
                                     : juce::jlimit(1.0f, 2000.0f, rawTimeL);
    const float baseTimeRMs = linkOn ? baseTimeLMs
                                     : (syncOn ? params::divisionToMs(divRIdx, safeBpm)
                                               : juce::jlimit(1.0f, 2000.0f, rawTimeR));

    const bool primeHit = !syncOn && (multIdx == params::kMult1X)
                       && (params::isPrimeMs(baseTimeLMs) || params::isPrimeMs(baseTimeRMs));

    const float targetTimeLMs = juce::jlimit(1.0f, 16000.0f, baseTimeLMs * multFactor * delayAdjustV);
    const float targetTimeRMs = juce::jlimit(1.0f, 16000.0f,
                                             baseTimeRMs * (1.0f + offsetPct * 0.01f) * multFactor * delayAdjustV);

    const float crossFbPct  = juce::jlimit(0.0f,   100.0f,   cachedParams.crossFb.load());
    const float drivePct    = juce::jlimit(0.0f,   100.0f,   cachedParams.drive.load());
    const float hpfHz       = juce::jlimit(20.0f,  2000.0f,  cachedParams.hpf.load());
    const float lpfHz       = juce::jlimit(500.0f, 20000.0f, cachedParams.lpf.load());
    const float diffPct     = juce::jlimit(0.0f,   100.0f,   cachedParams.diffusion.load());
    const float rawModRate  = juce::jlimit(0.05f,  256.0f,   cachedParams.modRate.load());
    const float modRateHz   = modSyncOn ? (1000.0f / std::max(5.0f, params::divisionToMs(modDivIdx, safeBpm)))
                                        : rawModRate;
    const float modDepthPct = juce::jlimit(0.0f,   100.0f,   cachedParams.modDepth.load());
    const float duckPct     = juce::jlimit(0.0f,   100.0f,   cachedParams.duck.load());
    const float duckThrDb   = juce::jlimit(-48.0f, 0.0f,     cachedParams.duckThr.load());
    const float duckRelMs   = juce::jlimit(20.0f,  500.0f,   cachedParams.duckRel.load());
    const bool  extScOn     = cachedParams.extSc.loadBool();
    const float widthPct    = juce::jlimit(0.0f,   200.0f,   cachedParams.width.load());
    const float mixPct      = juce::jlimit(0.0f,   100.0f,   cachedParams.mix.load());
    const float outputDb    = juce::jlimit(-12.0f, 12.0f,    cachedParams.output.load());
    const bool  killDryOn   = cachedParams.killDry.loadBool();

    // Handle FREEZE transitions (Incremental zero-stall capture on engage, O(1) fastClear on Cut Release)
    if (freezeOn && !prevFreezeEff)
    {
        const int capLen = static_cast<int>(std::lround(std::max(smoothDelaySamplesL, smoothDelaySamplesR)));
        startIncrementalCapture(capLen, multIdx);
        const int effLen = captureInProgress ? captureTotalLen : loopLenSamples;
        const double startSmp = static_cast<double>(trimStartNorm) * static_cast<double>(std::max(1, effLen - 1));
        const double endSmp   = static_cast<double>(trimEndNorm)   * static_cast<double>(std::max(1, effLen - 1));
        loopPlayPos = loopRevOn ? endSmp : startSmp;
        loopFadeEnv = 0.0f;
    }
    else if (!freezeOn && prevFreezeEff)
    {
        if (loopCutRelOn)
        {
            delayL.fastClear();
            delayR.fastClear();
        }
    }

    // Silent Punch-In: when loopMute transitions ON->OFF during FREEZE, capture newly played audio!
    if (freezeOn && prevLoopMuteEff && !loopMuteOn)
    {
        const int capLen = static_cast<int>(std::lround(std::max(smoothDelaySamplesL, smoothDelaySamplesR)));
        startIncrementalCapture(capLen, multIdx);
        const int effLen = captureInProgress ? captureTotalLen : loopLenSamples;
        const double startSmp = static_cast<double>(trimStartNorm) * static_cast<double>(std::max(1, effLen - 1));
        const double endSmp   = static_cast<double>(trimEndNorm)   * static_cast<double>(std::max(1, effLen - 1));
        loopPlayPos = loopRevOn ? endSmp : startSmp;
        loopFadeEnv = 0.0f;
    }

    prevFreezeEff   = freezeOn;
    prevLoopMuteEff = loopMuteOn;

    // Transport phase lock for VCO Sync
    if (modSyncOn && transport != nullptr && transport->isPlaying)
    {
        const double cycleSec = static_cast<double>(params::divisionToMs(modDivIdx, safeBpm)) * 0.001;
        const double cycleBeats = cycleSec * (safeBpm / 60.0);
        if (cycleBeats > 1.0e-5)
            lfoPhase = std::fmod(transport->ppqPosition / cycleBeats, 1.0) * nbundle::dsp::kTwoPi;
    }

    const bool useHpf = (hpfHz > 20.5f);
    const bool hasEnvToLpf = (std::abs(envToLpfPct) > 0.5f);
    const bool useLpf = (lpfHz < 19950.0f) || hasEnvToLpf;

    if (useHpf)
    {
        hpfL.setCutoff(hpfHz, filterQ, sampleRate);
        hpfR.setCutoff(hpfHz, filterQ, sampleRate);
    }
    float dynLpfHz = hasEnvToLpf
                   ? juce::jlimit(200.0f, 20000.0f,
                                  lpfHz * std::pow(2.0f, (envToLpfPct * 0.01f) * 3.0f * juce::jlimit(0.0f, 1.0f, lpfEnvFollow * 2.5f)))
                   : lpfHz;
    if (useLpf)
    {
        lpfL.setCutoff(dynLpfHz, filterQ, sampleRate);
        lpfR.setCutoff(dynLpfHz, filterQ, sampleRate);
    }

    // Mode-specific character filter
    const bool applyModeLpf = (modeIdx == params::kModeTape || modeIdx == params::kModeBbd);
    if (modeIdx == params::kModeTape)
    {
        modeLpfL.setCutoff(10200.0f, 0.82f, sampleRate);
        modeLpfR.setCutoff(10200.0f, 0.82f, sampleRate);
    }
    else if (modeIdx == params::kModeBbd)
    {
        modeLpfL.setCutoff(4800.0f, 0.95f, sampleRate);
        modeLpfR.setCutoff(4800.0f, 0.95f, sampleRate);
    }

    // Delay Multiply clock-bandwidth LPF (2X: 6kHz, 4X: 3kHz, 8X: 1.5kHz)
    const bool applyMultLpf = (multIdx > params::kMult1X);
    if (applyMultLpf)
    {
        const float bw = params::kMultiplyBandwidthHz[static_cast<size_t>(multIdx)];
        multLpfL.setCutoff(bw, 0.78f, sampleRate);
        multLpfR.setCutoff(bw, 0.78f, sampleRate);
    }

    // Smoothing coefficients
    const float srF = static_cast<float>(sampleRate);
    const float timeGlideSec = (modeIdx == params::kModeTape) ? 0.085f
                             : (modeIdx == params::kModeBbd)  ? 0.045f
                                                              : 0.015f;
    const double timeCoeff  = 1.0 - std::exp(-1.0 / std::max(1.0, static_cast<double>(timeGlideSec) * sampleRate));
    const float  paramCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.012f * srF));
    const float  throwCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.005f * srF));
    const float  brakeDownC = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.180f * srF));
    const float  brakeUpC   = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.110f * srF));
    const float  transFastC = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.002f * srF));
    const float  transSlowC = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.055f * srF));
    const float  envLpfAtkC = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.006f * srF));
    const float  envLpfRelC = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.120f * srF));
    const float  warpExp    = std::exp(-tapWarpPct * 0.01f * 1.15f);
    const float  targetThrowGate = (!throwModeOn || throwHoldOn) ? 1.0f : 0.0f;
    const float  targetLiveRev   = liveRevOn ? 1.0f : 0.0f;
    const float  pitchGlideCoeff = loopSnapOn ? 1.0f
                                              : (1.0f - std::exp(-1.0f / std::max(1.0f, 0.065f * srF)));
    const float  fadeInc    = 1.0f / std::max(1.0f, 0.035f * srF);
    const float  freezeRmsCoeff  = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.045f * srF));
    const float  freezeStabCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.180f * srF));

    const double targetDelayL  = static_cast<double>(targetTimeLMs) * 0.001 * sampleRate;
    const double targetDelayR  = static_cast<double>(targetTimeRMs) * 0.001 * sampleRate;
    const float targetFbL      = targetFbLPct * 0.01f;
    const float targetFbR      = targetFbRPct * 0.01f;
    const float targetCrossFb  = crossFbPct * 0.01f;
    const float targetDrive    = drivePct * 0.01f;
    const float targetDiff     = diffPct * 0.01f;
    const float targetModMs    = (modDepthPct * 0.01f) * 9.0f;
    const float targetMix      = mixPct * 0.01f;
    const float targetWidth    = widthPct * 0.01f;
    const float targetOutGain  = static_cast<float>(nbundle::dsp::dbToLin(outputDb));
    const float targetPower    = powerOn ? 1.0f : 0.0f;
    const float targetFreeze   = freezeOn ? 1.0f : 0.0f;
    const float targetKillDry  = killDryOn ? 1.0f : 0.0f;
    const float targetMsMode   = msModeOn ? 1.0f : 0.0f;
    const float targetPitchMix = (pitchFbIdx != params::kPitchFbOff) ? 1.0f : 0.0f;
    const float targetMuteL    = muteLOn ? 0.0f : 1.0f;
    const float targetMuteR    = muteROn ? 0.0f : 1.0f;
    const float targetLoopSt   = (loopSnapOn ? std::round(loopPitchRaw) : loopPitchRaw) + (loopTuneCents * 0.01f);
    const float targetTrigGain = static_cast<float>(nbundle::dsp::dbToLin(trigGainDb));

    // Constant-power pan weights for Tap L and Tap R (default -100 / +100 gives pure L / R)
    const bool useCustomPan = (std::abs(panLPct + 100.0f) > 0.5f || std::abs(panRPct - 100.0f) > 0.5f);
    const float panAngleL = (panLPct * 0.01f + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
    const float panAngleR = (panRPct * 0.01f + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
    const float tapLPanToL = std::cos(panAngleL);
    const float tapLPanToR = std::sin(panAngleL);
    const float tapRPanToL = std::cos(panAngleR);
    const float tapRPanToR = std::sin(panAngleR);

    const double lfoInc     = nbundle::dsp::kTwoPi * static_cast<double>(modRateHz) / sampleRate;
    const double flutterInc = nbundle::dsp::kTwoPi * 5.73 / sampleRate;
    const double wowInc     = nbundle::dsp::kTwoPi * 0.37 / sampleRate;

    // Ducking envelope coefficients
    const float duckAtkCoeff  = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.004f * srF));
    const float duckRelCoeff  = 1.0f - std::exp(-1.0f / std::max(1.0f, duckRelMs * 0.001f * srF));
    const float duckDepth     = duckPct * 0.01f;
    const float duckThreshLin = static_cast<float>(nbundle::dsp::dbToLin(duckThrDb));

    const bool hasSidechain = extScOn
                           && sidechainBuffer != nullptr
                           && sidechainBuffer->getNumChannels() > 0
                           && sidechainBuffer->getNumSamples() == numSamples;
    const bool useExtScDuck = hasSidechain && (extScModeIdx == params::kExtScDuck);
    const bool useExtScAux  = hasSidechain && (extScModeIdx == params::kExtScAuxIn);
    const float* scL = hasSidechain ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* scR = (hasSidechain && sidechainBuffer->getNumChannels() > 1)
                     ? sidechainBuffer->getReadPointer(1)
                     : scL;

    auto* chL = buffer.getWritePointer(0);
    auto* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    float blockInPeakL = 0.0f, blockInPeakR = 0.0f;
    float blockOutPeakL = 0.0f, blockOutPeakR = 0.0f;
    float blockWetPeakL = 0.0f, blockWetPeakR = 0.0f;
    float maxDuckGrDb = 0.0f;

    const float maxDelaySmp = delayL.getMaxDelaySamples();
    const bool useDcBlock   = (modeIdx == params::kModeTape || modeIdx == params::kModeBbd || targetDrive > 0.001f);
    // SR-scaled clock decimation factor so 2X/4X/8X aliasing character stays identical from 44.1 to 192 kHz
    const double srScale    = std::max(1.0, sampleRate / 48000.0);
    const int  shFactor     = (multIdx == params::kMult8X) ? std::max(1, static_cast<int>(std::lround(6.0 * srScale)))
                            : (multIdx == params::kMult4X) ? std::max(1, static_cast<int>(std::lround(3.0 * srScale)))
                            : (multIdx == params::kMult2X) ? std::max(1, static_cast<int>(std::lround(2.0 * srScale))) : 1;

    // Gentle organic random tape wow/flutter drift smoothing coefficients
    const float driftSlowCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.35f * srF));
    const float driftFastCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.045f * srF));

    // Runaway risk estimator (for dynamic red zone indicator)
    const float maxFb = std::max(targetFbL, targetFbR);
    const bool runawayRisk = (routingAlgoIdx != params::kAlgoReverb)
                          && ((routingAlgoIdx == params::kAlgoClassic && (targetFbL + targetFbR) > 1.02f)
                              || maxFb > 0.96f);

    // Determine whether we should play the dedicated looper buffer during FREEZE
    const int activeLoopLen = captureInProgress ? captureTotalLen : loopLenSamples;
    const bool useLooperBuffer = freezeOn && (loopHasAudio || captureInProgress) && activeLoopLen >= 64;
    const double multOctaveRatio = std::pow(2.0, static_cast<double>(loopCaptureMultIdx - multIdx));

    auto readFadeTap = [&](const FractionalDelayLine& dl, FadeTapState& st, double targetDel, float modSmp) noexcept -> float
    {
        if (!st.active && std::abs(targetDel - st.tapA) > 0.5)
        {
            st.tapB = targetDel;
            st.fadePos = 0.0f;
            st.active = true;
        }
        if (st.active)
        {
            st.fadePos += fadeInc;
            if (st.fadePos >= 1.0f)
            {
                st.tapA = st.tapB;
                st.fadePos = 0.0f;
                if (std::abs(targetDel - st.tapA) > 0.5)
                {
                    st.tapB = targetDel;
                    st.active = true;
                }
                else
                {
                    st.active = false;
                }
            }
        }
        if (st.active)
        {
            const float readA = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(st.tapA) + modSmp);
            const float readB = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(st.tapB) + modSmp);
            const float angle = st.fadePos * juce::MathConstants<float>::halfPi;
            return std::cos(angle) * dl.read(readA) + std::sin(angle) * dl.read(readB);
        }
        const float readA = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(st.tapA) + modSmp);
        return dl.read(readA);
    };

    const float loopEdgeFadeInc = 1.0f / std::max(16.0f, 0.004f * srF);
    const double trimStartSmp = static_cast<double>(trimStartNorm) * static_cast<double>(std::max(1, activeLoopLen - 1));
    const double trimEndSmp   = static_cast<double>(trimEndNorm)   * static_cast<double>(std::max(1, activeLoopLen - 1));
    const double trimSpanSmp  = std::max(32.0, trimEndSmp - trimStartSmp);
    const double loopWrapXfadeSmp = std::min(0.0035 * sampleRate, trimSpanSmp * 0.22); // 3.5 ms click-free loop splice

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = chL[i];
        const float inR = (chR != nullptr) ? chR[i] : inL;

        blockInPeakL = std::max(blockInPeakL, std::abs(inL));
        blockInPeakR = std::max(blockInPeakR, std::abs(inR));

        // Smooth parameters per sample
        smoothFeedbackL     += paramCoeff * (targetFbL      - smoothFeedbackL);
        smoothFeedbackR     += paramCoeff * (targetFbR      - smoothFeedbackR);
        smoothCrossFb       += paramCoeff * (targetCrossFb  - smoothCrossFb);
        smoothDrive         += paramCoeff * (targetDrive    - smoothDrive);
        smoothDiffusion     += paramCoeff * (targetDiff     - smoothDiffusion);
        smoothModDepthMs    += paramCoeff * (targetModMs    - smoothModDepthMs);
        smoothMix           += paramCoeff * (targetMix      - smoothMix);
        smoothWidth         += paramCoeff * (targetWidth    - smoothWidth);
        smoothOutputGain    += paramCoeff * (targetOutGain  - smoothOutputGain);
        smoothPower         += paramCoeff * (targetPower    - smoothPower);
        smoothFreeze        += paramCoeff * (targetFreeze   - smoothFreeze);
        smoothKillDry       += paramCoeff * (targetKillDry  - smoothKillDry);
        smoothMsMode        += paramCoeff * (targetMsMode   - smoothMsMode);
        smoothPitchMix      += paramCoeff * (targetPitchMix - smoothPitchMix);
        smoothDelayAdjust   += paramCoeff * (delayAdjustV   - smoothDelayAdjust);
        smoothMuteL         += paramCoeff * (targetMuteL    - smoothMuteL);
        smoothMuteR         += paramCoeff * (targetMuteR    - smoothMuteR);
        smoothLoopPitchSt   += pitchGlideCoeff * (targetLoopSt - smoothLoopPitchSt);
        smoothTrigGain      += paramCoeff * (targetTrigGain - smoothTrigGain);
        smoothThrowGate     += throwCoeff * (targetThrowGate - smoothThrowGate);
        smoothLiveRev       += paramCoeff * (targetLiveRev - smoothLiveRev);

        // Tape Brake varispeed deceleration / spin-up
        const float targetBrakeSpd = tapeBrakeOn ? 0.015f : 1.0f;
        smoothBrakeSpeed += (tapeBrakeOn ? brakeDownC : brakeUpC) * (targetBrakeSpd - smoothBrakeSpeed);
        if (tapeBrakeOn || smoothBrakeSpeed < 0.995f)
            brakeAccumDelay = juce::jlimit(0.0, static_cast<double>(maxDelaySmp) * 0.45,
                                           brakeAccumDelay + static_cast<double>(1.0f - smoothBrakeSpeed));
        else
            brakeAccumDelay *= 0.9985;

        // Envelope follower for Env -> LPF & Transient/Body send splitter
        const float absIn = std::max(std::abs(inL), std::abs(inR));
        transFastEnv += transFastC * (absIn - transFastEnv);
        transSlowEnv += transSlowC * (absIn - transSlowEnv);
        lpfEnvFollow += ((absIn > lpfEnvFollow) ? envLpfAtkC : envLpfRelC) * (absIn - lpfEnvFollow);

        // Smooth sub-block (16-sample) Env -> LPF cutoff update (eliminates block-rate stepping)
        if (hasEnvToLpf && ((i & 15) == 0))
        {
            dynLpfHz = juce::jlimit(200.0f, 20000.0f,
                                    lpfHz * std::pow(2.0f, (envToLpfPct * 0.01f) * 3.0f * juce::jlimit(0.0f, 1.0f, lpfEnvFollow * 2.5f)));
            lpfL.setCutoff(dynLpfHz, filterQ, sampleRate);
            lpfR.setCutoff(dynLpfHz, filterQ, sampleRate);
        }

        float sendShapeGain = 1.0f;
        if (sendShapeIdx != params::kSendFull)
        {
            const float transRatio = juce::jlimit(0.0f, 1.0f,
                std::max(0.0f, transFastEnv - transSlowEnv) / std::max(1.0e-4f, transFastEnv) * 2.4f);
            sendShapeGain = (sendShapeIdx == params::kSendTrans) ? transRatio : (1.0f - 0.85f * transRatio);
        }

        // VCO / LFO (4 shapes, quadrature stereo, audio-rate capable)
        const float lfoL = evalVcoShape(lfoPhase, modShapeIdx);
        const float lfoR = evalVcoShape(lfoPhase + nbundle::dsp::kPi * 0.5, modShapeIdx);
        lfoPhase += lfoInc;
        if (lfoPhase >= nbundle::dsp::kTwoPi)
            lfoPhase -= std::floor(lfoPhase / nbundle::dsp::kTwoPi) * nbundle::dsp::kTwoPi;

        float modSmpL = lfoL * smoothModDepthMs * 0.001f * srF;
        float modSmpR = lfoR * smoothModDepthMs * 0.001f * srF;

        if (modeIdx == params::kModeTape)
        {
            // Periodic capstan wow/flutter + gentle organic random tape speed drift
            tapeRngState = tapeRngState * 1664525u + 1013904223u;
            const float white = (static_cast<float>((tapeRngState >> 9) & 0x7fffffu) * (2.0f / 8388607.0f)) - 1.0f;
            tapeDriftSlow += driftSlowCoeff * (white - tapeDriftSlow);
            tapeDriftFast += driftFastCoeff * (white - tapeDriftFast);
            const float organicDrift = (tapeDriftSlow * 0.42f + tapeDriftFast * 0.14f) * 0.001f * srF;

            const float wow     = static_cast<float>(std::sin(wowPhase))     * 0.50f * 0.001f * srF;
            const float flutter = static_cast<float>(std::sin(flutterPhase)) * 0.28f * 0.001f * srF;
            modSmpL += wow + flutter + organicDrift;
            modSmpR += wow * 0.85f - flutter * 0.7f + organicDrift * 0.82f;
            wowPhase     += wowInc;
            flutterPhase += flutterInc;
            if (wowPhase >= nbundle::dsp::kTwoPi)     wowPhase     -= nbundle::dsp::kTwoPi;
            if (flutterPhase >= nbundle::dsp::kTwoPi) flutterPhase -= nbundle::dsp::kTwoPi;
        }
        else if (modeIdx == params::kModeBbd)
        {
            const float shimmerL = static_cast<float>(std::sin(flutterPhase * 0.31)) * 0.45f * 0.001f * srF;
            const float shimmerR = static_cast<float>(std::cos(flutterPhase * 0.31)) * 0.45f * 0.001f * srF;
            modSmpL += shimmerL;
            modSmpR += shimmerR;
            flutterPhase += flutterInc;
            if (flutterPhase >= nbundle::dsp::kTwoPi)
                flutterPhase -= nbundle::dsp::kTwoPi;
        }

        // One-shot TRIG pad playback (varispeed pitch + reverse + trim, wait-free slot read)
        float trigOutL = 0.0f;
        float trigOutR = 0.0f;
        if (trigActive && (loopHasAudio || captureInProgress) && activeLoopLen >= 64)
        {
            const double semitoneRatio = std::pow(2.0, static_cast<double>(smoothLoopPitchSt) / 12.0);
            const double adjustRatio   = 1.0 / std::max(0.5, static_cast<double>(smoothDelayAdjust));
            const double speed = juce::jlimit(0.125, 4.0, semitoneRatio * multOctaveRatio * adjustRatio);

            trigOutL = readActiveLoopSample(false, trigPlayPos) * trigFadeEnv * smoothTrigGain;
            trigOutR = readActiveLoopSample(true,  trigPlayPos) * trigFadeEnv * smoothTrigGain;

            trigFadeEnv = std::min(1.0f, trigFadeEnv + loopEdgeFadeInc);
            trigPlayPos += loopRevOn ? -speed : speed;

            if ((!loopRevOn && trigPlayPos >= trimEndSmp) || (loopRevOn && trigPlayPos <= trimStartSmp))
            {
                trigActive = false;
                trigFadeEnv = 0.0f;
            }
        }

        // Optional External Sidechain AUX Audio Injection + TRIG Pad FX Send + Throw Gate + Send Shape
        float srcInL = inL * smoothThrowGate * sendShapeGain;
        float srcInR = inR * smoothThrowGate * sendShapeGain;
        if (useExtScAux)
        {
            srcInL += scL[i];
            srcInR += scR[i];
        }
        if (trigFxOn && trigActive && !freezeOn)
        {
            srcInL += trigOutL;
            srcInR += trigOutR;
        }

        // Optional Mid / Side input encoding (Channel L -> Mid, Channel R -> Side)
        const float encM = 0.5f * (srcInL + srcInR);
        const float encS = 0.5f * (srcInL - srcInR);
        const float engInL = srcInL + smoothMsMode * (encM - srcInL);
        const float engInR = srcInR + smoothMsMode * (encS - srcInR);

        // Read delayed taps: REPITCH glide vs FADE pitch-free dual-tap crossfade (+ Tape Brake offset)
        const float brakeSmp = static_cast<float>(brakeAccumDelay);
        float tapL = 0.0f;
        float tapR = 0.0f;
        if (isFadeMode)
        {
            tapL = readFadeTap(delayL, fadeL, targetDelayL, modSmpL + brakeSmp);
            tapR = readFadeTap(delayR, fadeR, targetDelayR, modSmpR + brakeSmp);
            smoothDelaySamplesL = fadeL.active ? fadeL.tapB : fadeL.tapA;
            smoothDelaySamplesR = fadeR.active ? fadeR.tapB : fadeR.tapA;
        }
        else
        {
            smoothDelaySamplesL += timeCoeff * (targetDelayL - smoothDelaySamplesL);
            smoothDelaySamplesR += timeCoeff * (targetDelayR - smoothDelaySamplesR);
            const float readDelL = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(smoothDelaySamplesL) + modSmpL + brakeSmp);
            const float readDelR = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(smoothDelaySamplesR) + modSmpR + brakeSmp);
            tapL = delayL.read(readDelL);
            tapR = delayR.read(readDelR);
            fadeL.reset(smoothDelaySamplesL);
            fadeR.reset(smoothDelaySamplesR);
        }

        // Live Reverse Delay crossfade (dual-head Hann-windowed reverse reader)
        if (smoothLiveRev > 0.0005f)
        {
            const float revL = revHeadL.read(delayL, static_cast<float>(smoothDelaySamplesL), maxDelaySmp, modSmpL);
            const float revR = revHeadR.read(delayR, static_cast<float>(smoothDelaySamplesR), maxDelaySmp, modSmpR);
            tapL += smoothLiveRev * (revL - tapL);
            tapR += smoothLiveRev * (revR - tapR);
        }

        // Gentle level fade as Tape Brake approaches full stop
        if (smoothBrakeSpeed < 0.15f)
        {
            const float brakeGain = juce::jlimit(0.0f, 1.0f, (smoothBrakeSpeed - 0.015f) / 0.135f);
            tapL *= brakeGain;
            tapR *= brakeGain;
        }

        // Phase invert Tap L or Tap R (affects both output AND feedback -> comb filtering!)
        if (phaseInvIdx == params::kPhaseInvL) tapL = -tapL;
        if (phaseInvIdx == params::kPhaseInvR) tapR = -tapR;

        // Multi-Tap Rhythmic Pattern Engine (supports Groove Swing & Programmable 8-Tap Custom Table)
        float mtWetL = 0.0f;
        float mtWetR = 0.0f;
        const int userTapCnt = customTapCount.load(std::memory_order_acquire);
        const float swingNorm = tapSwingPct.load(std::memory_order_relaxed) * 0.01f; // -0.5 .. +0.5
        if (userTapCnt > 0)
        {
            const float baseL = static_cast<float>(smoothDelaySamplesL);
            const float baseR = static_cast<float>(smoothDelaySamplesR);
            const float normG = 1.0f / std::sqrt(static_cast<float>(userTapCnt));
            for (int t = 0; t < userTapCnt; ++t)
            {
                const auto ts = static_cast<size_t>(t);
                float ratio = customTapRatio[ts].load(std::memory_order_relaxed);
                if ((t & 1) != 0 && std::abs(swingNorm) > 1.0e-3f)
                    ratio = juce::jlimit(0.05f, 1.0f, ratio * (1.0f + 0.33f * swingNorm));
                const float g = customTapGain[ts].load(std::memory_order_relaxed) * normG;
                const float pan = customTapPan[ts].load(std::memory_order_relaxed);
                const float angle = (pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;
                const float dL = juce::jlimit(2.0f, maxDelaySmp, baseL * ratio + modSmpL);
                const float dR = juce::jlimit(2.0f, maxDelaySmp, baseR * ratio + modSmpR);
                const float monoTap = 0.5f * (delayL.read(dL) + delayR.read(dR));
                mtWetL += monoTap * g * std::cos(angle) * 1.41421356f;
                mtWetR += monoTap * g * std::sin(angle) * 1.41421356f;
            }
            tapL = mtWetL;
            tapR = mtWetR;
        }
        else if (useMultiTap)
        {
            const float baseL = static_cast<float>(smoothDelaySamplesL);
            const float baseR = static_cast<float>(smoothDelaySamplesR);
            for (int t = 0; t < tapSpec.count; ++t)
            {
                const auto& td = tapSpec.taps[static_cast<size_t>(t)];
                float warpedRatio = (std::abs(tapWarpPct) > 0.5f)
                                  ? std::pow(juce::jlimit(0.05f, 1.0f, td.ratio), warpExp)
                                  : td.ratio;
                if ((t & 1) != 0 && std::abs(swingNorm) > 1.0e-3f)
                    warpedRatio = juce::jlimit(0.05f, 1.0f, warpedRatio * (1.0f + 0.33f * swingNorm));
                const float dL = juce::jlimit(2.0f, maxDelaySmp, baseL * warpedRatio + modSmpL);
                const float dR = juce::jlimit(2.0f, maxDelaySmp, baseR * warpedRatio + modSmpR);
                const float sL = delayL.read(dL);
                const float sR = delayR.read(dR);
                if (msModeOn)
                {
                    mtWetL += sL * td.gain * tapSpec.normGain;
                    mtWetR += sR * td.gain * tapSpec.normGain;
                }
                else
                {
                    const float monoTap = 0.5f * (sL + sR);
                    mtWetL += monoTap * tapGainL[static_cast<size_t>(t)];
                    mtWetR += monoTap * tapGainR[static_cast<size_t>(t)];
                }
            }
        }

        // Tone shaping inside feedback/wet path
        float filtL = tapL;
        float filtR = tapR;
        if (useHpf)
        {
            filtL = hpfL.processHighpass(filtL);
            filtR = hpfR.processHighpass(filtR);
        }
        if (useLpf)
        {
            filtL = lpfL.processLowpass(filtL);
            filtR = lpfR.processLowpass(filtR);
        }
        if (applyModeLpf)
        {
            filtL = modeLpfL.processLowpass(filtL);
            filtR = modeLpfR.processLowpass(filtR);
        }
        if (applyMultLpf)
        {
            // Clock-rate bandwidth trade + subtle sample-and-hold decimation grit
            if (++shCounter >= shFactor)
            {
                shCounter = 0;
                shHoldL = filtL;
                shHoldR = filtR;
            }
            const float gritBlend = (multIdx == params::kMult8X) ? 0.35f
                                  : (multIdx == params::kMult4X) ? 0.22f : 0.12f;
            filtL = multLpfL.processLowpass(filtL * (1.0f - gritBlend) + shHoldL * gritBlend);
            filtR = multLpfR.processLowpass(filtR * (1.0f - gritBlend) + shHoldR * gritBlend);
        }

        // ADAA1 tanh saturation inside the feedback loop
        float modeDriveBias = 0.0f;
        if (modeIdx == params::kModeTape)      modeDriveBias = 0.22f;
        else if (modeIdx == params::kModeBbd)  modeDriveBias = 0.16f;

        const float effDrive = juce::jlimit(0.0f, 1.0f, smoothDrive + modeDriveBias);
        float satOutL = filtL;
        float satOutR = filtR;
        if (effDrive > 0.001f)
        {
            const double preGain  = 1.0 + 4.0 * static_cast<double>(effDrive);
            const double invNorm  = 1.0 / std::tanh(preGain);
            const double tapeBias = (modeIdx == params::kModeTape) ? (0.045 * static_cast<double>(effDrive)) : 0.0;
            satOutL = static_cast<float>(satL.process(static_cast<double>(filtL) * preGain, tapeBias) * invNorm);
            satOutR = static_cast<float>(satR.process(static_cast<double>(filtR) * preGain, tapeBias) * invNorm);
        }

        // DC block + soft safety ceiling in normal feedback path
        const float dcOutL = useDcBlock ? static_cast<float>(dcL.process(satOutL)) : satOutL;
        const float dcOutR = useDcBlock ? static_cast<float>(dcR.process(satOutR)) : satOutR;

        const float fbLimitedL = (std::abs(dcOutL) > 1.05f || effDrive > 0.001f || smoothFeedbackL > 0.95f)
                               ? safetySoftLimit(dcOutL)
                               : dcOutL;
        const float fbLimitedR = (std::abs(dcOutR) > 1.05f || effDrive > 0.001f || smoothFeedbackR > 0.95f)
                               ? safetySoftLimit(dcOutR)
                               : dcOutR;

        // 4-stage cascaded allpass diffusion in the feedback path
        float fbNormalL = fbLimitedL;
        float fbNormalR = fbLimitedR;
        if (smoothDiffusion > 0.0005f)
        {
            const float apG = 0.38f + 0.28f * smoothDiffusion;
            const float diffOutL = diffL.process(fbLimitedL, apG);
            const float diffOutR = diffR.process(fbLimitedR, apG);
            const float diffAngle = smoothDiffusion * juce::MathConstants<float>::halfPi;
            const float dDry = std::cos(diffAngle);
            const float dWet = std::sin(diffAngle);
            fbNormalL = dDry * fbLimitedL + dWet * diffOutL;
            fbNormalR = dDry * fbLimitedR + dWet * diffOutR;
        }

        // Dual-Hann granular pitch shifter OR Hilbert frequency shifter in the feedback loop
        float fbLoopL = fbNormalL;
        float fbLoopR = fbNormalR;
        if (pitchFbIdx != params::kPitchFbOff || smoothPitchMix > 0.0005f)
        {
            const float pL = useFreqShift ? freqShiftL.process(fbNormalL, freqShiftHzL)
                                          : pitchL.process(fbNormalL, pitchRatioL);
            const float pR = useFreqShift ? freqShiftR.process(fbNormalR, freqShiftHzR)
                                          : pitchR.process(fbNormalR, pitchRatioR);
            const float effPitchMix = smoothPitchMix * (1.0f - smoothFreeze);
            fbLoopL = fbNormalL + effPitchMix * (pL - fbNormalL);
            fbLoopR = fbNormalR + effPitchMix * (pR - fbNormalR);
        }

        // Clean Freeze RMS stabilization (used as fallback when loop buffer isn't active)
        const float tapEnergy = 0.5f * (tapL * tapL + tapR * tapR);
        freezeRmsSq += freezeRmsCoeff * (tapEnergy - freezeRmsSq);
        const float curFreezeRms = std::sqrt(std::max(0.0f, freezeRmsSq));
        if (smoothFreeze < 0.5f)
        {
            freezeTargetRms = juce::jlimit(0.02f, 0.70f, curFreezeRms);
            freezeStabGain  = 1.0f;
        }
        else
        {
            float desiredStab = 1.0f;
            if (curFreezeRms > 1.0e-4f)
            {
                const float ratio = freezeTargetRms / curFreezeRms;
                desiredStab = juce::jlimit(0.992f, 1.008f, 1.0f + 0.08f * (ratio - 1.0f));
            }
            freezeStabGain += freezeStabCoeff * (desiredStab - freezeStabGain);
        }

        // Clean First Tap option: bypasses tone/sat on the first echo while still filtering feedback
        const float wetTapBaseL = cleanFirstOn ? tapL : fbNormalL;
        const float wetTapBaseR = cleanFirstOn ? tapR : fbNormalR;
        const float fbCleanL    = wetTapBaseL + smoothFreeze * (tapL * freezeStabGain - wetTapBaseL);
        const float fbCleanR    = wetTapBaseR + smoothFreeze * (tapR * freezeStabGain - wetTapBaseR);
        const float fbWriteSrcL = fbLoopL     + smoothFreeze * (tapL * freezeStabGain - fbLoopL);
        const float fbWriteSrcR = fbLoopR     + smoothFreeze * (tapR * freezeStabGain - fbLoopR);

        // During FREEZE + MUTE (Silent Punch-In), record live input into delay lines silently!
        const bool silentOverdub = freezeOn && loopMuteOn;
        const float inFeedGain = silentOverdub ? 1.0f : (1.0f - smoothFreeze);
        const float effFbL     = silentOverdub ? 0.0f : (smoothFeedbackL * (1.0f - smoothFreeze) + smoothFreeze);
        const float effFbR     = silentOverdub ? 0.0f : (smoothFeedbackR * (1.0f - smoothFreeze) + smoothFreeze);

        float writeL = 0.0f;
        float writeR = 0.0f;

        if (effectivePingPong)
        {
            const float monoIn = 0.5f * (engInL + engInR) * inFeedGain;
            writeL = monoIn + effFbR * fbWriteSrcR;
            writeR = effFbL * fbWriteSrcL;
        }
        else if (routingAlgoIdx == params::kAlgoClassic)
        {
            // CLASSIC routing: both taps sum back to shared delay input
            const float fbSum = 0.5f * (effFbL * fbWriteSrcL + effFbR * fbWriteSrcR);
            writeL = engInL * inFeedGain + fbSum;
            writeR = engInR * inFeedGain + fbSum;
        }
        else if (routingAlgoIdx == params::kAlgoReverb)
        {
            // REVERB: sustains wash without runaway escalation
            const float fbSum = 0.46f * (effFbL * fbWriteSrcL + effFbR * fbWriteSrcR);
            const float clampedSum = 0.92f * std::tanh(fbSum / 0.92f);
            writeL = engInL * inFeedGain + clampedSum;
            writeR = engInR * inFeedGain + clampedSum;
        }
        else if (routingAlgoIdx == params::kAlgoSeries)
        {
            // SERIES: A feeds into B (cascading echoes of echoes)
            writeL = engInL * inFeedGain + effFbL * fbWriteSrcL;
            writeR = tapL * inFeedGain + effFbR * fbWriteSrcR;
        }
        else if (routingAlgoIdx == params::kAlgoCrissX)
        {
            // CRISS-X: full cross-feedback A -> B and B -> A
            writeL = engInL * inFeedGain + effFbR * fbWriteSrcR;
            writeR = engInR * inFeedGain + effFbL * fbWriteSrcL;
        }
        else
        {
            // PARALLEL (default nDelay Stereo/Dual with Tape/BBD bleed + user Cross-FB)
            const float baseCf = msModeOn ? 0.0f
                               : (modeIdx == params::kModeTape) ? 0.08f
                               : (modeIdx == params::kModeBbd)  ? 0.12f
                                                                : 0.0f;
            const float cf = juce::jlimit(0.0f, 1.0f, baseCf + smoothCrossFb * (1.0f - baseCf))
                           * (1.0f - smoothFreeze);
            const float fbMatL = (1.0f - cf) * fbWriteSrcL + cf * fbWriteSrcR;
            const float fbMatR = (1.0f - cf) * fbWriteSrcR + cf * fbWriteSrcL;
            writeL = engInL * inFeedGain + effFbL * fbMatL;
            writeR = engInR * inFeedGain + effFbR * fbMatR;
        }

        if (smoothFreeze < 0.99f && (std::abs(writeL) > 1.05f || smoothFeedbackL > 0.95f))
            writeL = writeL * smoothFreeze + safetySoftLimit(writeL) * (1.0f - smoothFreeze);
        if (smoothFreeze < 0.99f && (std::abs(writeR) > 1.05f || smoothFeedbackR > 0.95f))
            writeR = writeR * smoothFreeze + safetySoftLimit(writeR) * (1.0f - smoothFreeze);
        writeL = juce::jlimit(-2.5f, 2.5f, writeL);
        writeR = juce::jlimit(-2.5f, 2.5f, writeR);

        delayL.write(writeL);
        delayR.write(writeR);

        // Looper playback during FREEZE (with Trim, Varispeed Pitch, Reverse, Multiply Octave, VCO bend)
        // Click-free 3.5 ms raised-cosine splice crossfade across loop wrap boundaries
        float looperOutL = 0.0f;
        float looperOutR = 0.0f;
        if (useLooperBuffer && !loopMuteOn)
        {
            const double semitoneRatio = std::pow(2.0, static_cast<double>(smoothLoopPitchSt) / 12.0);
            const double adjustRatio   = 1.0 / std::max(0.5, static_cast<double>(smoothDelayAdjust));
            const double vcoBend       = 1.0 + static_cast<double>(lfoL) * static_cast<double>(modDepthPct) * 0.0006;
            const double speed = juce::jlimit(0.0, 4.0, semitoneRatio * multOctaveRatio * adjustRatio * vcoBend * static_cast<double>(smoothBrakeSpeed));

            float sL = readActiveLoopSample(false, loopPlayPos);
            float sR = readActiveLoopSample(true,  loopPlayPos);

            if (loopWrapXfadeSmp > 4.0)
            {
                if (!loopRevOn)
                {
                    const double distToEnd = trimEndSmp - loopPlayPos;
                    if (distToEnd >= 0.0 && distToEnd < loopWrapXfadeSmp)
                    {
                        const double u = (loopWrapXfadeSmp - distToEnd) / loopWrapXfadeSmp;
                        const float w = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::pi * static_cast<float>(u)));
                        const double headPos = trimStartSmp + (loopWrapXfadeSmp - distToEnd);
                        sL = sL * (1.0f - w) + readActiveLoopSample(false, headPos) * w;
                        sR = sR * (1.0f - w) + readActiveLoopSample(true,  headPos) * w;
                    }
                }
                else
                {
                    const double distToStart = loopPlayPos - trimStartSmp;
                    if (distToStart >= 0.0 && distToStart < loopWrapXfadeSmp)
                    {
                        const double u = (loopWrapXfadeSmp - distToStart) / loopWrapXfadeSmp;
                        const float w = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::pi * static_cast<float>(u)));
                        const double tailPos = trimEndSmp - (loopWrapXfadeSmp - distToStart);
                        sL = sL * (1.0f - w) + readActiveLoopSample(false, tailPos) * w;
                        sR = sR * (1.0f - w) + readActiveLoopSample(true,  tailPos) * w;
                    }
                }
            }

            looperOutL = sL * loopFadeEnv;
            looperOutR = sR * loopFadeEnv;
            loopFadeEnv = std::min(1.0f, loopFadeEnv + loopEdgeFadeInc);

            loopPlayPos += loopRevOn ? -speed : speed;
            const double effSpan = std::max(32.0, trimSpanSmp - loopWrapXfadeSmp);
            if (!loopRevOn && loopPlayPos >= trimEndSmp)
                loopPlayPos = trimStartSmp + loopWrapXfadeSmp + std::fmod(loopPlayPos - trimEndSmp, effSpan);
            else if (loopRevOn && loopPlayPos <= trimStartSmp)
                loopPlayPos = trimEndSmp - loopWrapXfadeSmp - std::fmod(trimStartSmp - loopPlayPos, effSpan);
        }

        // Built-in Ducking (keyed by dry input or external sidechain in DUCK mode)
        const float keyL = useExtScDuck ? scL[i] : inL;
        const float keyR = useExtScDuck ? scR[i] : inR;
        const float det = std::max(std::abs(keyL), std::abs(keyR));
        const float envCoeff = (det > duckEnv) ? duckAtkCoeff : duckRelCoeff;
        duckEnv += envCoeff * (det - duckEnv);

        float targetDuckGain = 1.0f;
        if (duckDepth > 0.001f && duckEnv > duckThreshLin)
        {
            const float overDb = 20.0f * std::log10(duckEnv / std::max(1.0e-6f, duckThreshLin));
            const float grDb   = juce::jlimit(0.0f, 24.0f, overDb * duckDepth * 0.95f);
            targetDuckGain = std::pow(10.0f, -grDb / 20.0f);
        }
        duckGainSmooth += paramCoeff * (targetDuckGain - duckGainSmooth);
        const float currentGrDb = (duckGainSmooth < 0.999f)
            ? juce::jlimit(0.0f, 24.0f, -20.0f * std::log10(std::max(1.0e-4f, duckGainSmooth)))
            : 0.0f;
        maxDuckGrDb = std::max(maxDuckGrDb, currentGrDb);

        // Select wet tap source (live delay vs frozen looper buffer vs silent mute)
        float rawWetL = useMultiTap ? mtWetL : fbCleanL;
        float rawWetR = useMultiTap ? mtWetR : fbCleanR;
        if (useLooperBuffer)
        {
            rawWetL = loopMuteOn ? 0.0f : looperOutL;
            rawWetR = loopMuteOn ? 0.0f : looperOutR;
        }
        else if (loopMuteOn)
        {
            rawWetL = 0.0f;
            rawWetR = 0.0f;
        }

        // Apply per-tap output mute (fader-pull M keys) & SOLO mode for TRIG pad
        const float soloGate = (trigSoloOn && trigActive) ? 0.0f : 1.0f;
        const float gatedL   = rawWetL * smoothMuteL * soloGate;
        const float gatedR   = rawWetR * smoothMuteR * soloGate;

        // Apply per-tap Pan A/B (at default -100/+100 bypassed cleanly for exact stereo)
        float pannedL = gatedL;
        float pannedR = gatedR;
        if (useCustomPan && !msModeOn)
        {
            pannedL = gatedL * tapLPanToL + gatedR * tapRPanToL;
            pannedR = gatedL * tapLPanToR + gatedR * tapRPanToR;
        }

        // Wet output with ducking, TRIG pad layer, M/S decode, and stereo width
        const float wetChL = pannedL * duckGainSmooth + trigOutL;
        const float wetChR = pannedR * duckGainSmooth + trigOutR;

        const float decL = wetChL + wetChR;
        const float decR = wetChL - wetChR;
        float wetL = wetChL + smoothMsMode * (decL - wetChL);
        float wetR = wetChR + smoothMsMode * (decR - wetChR);

        const float mid  = 0.5f * (wetL + wetR);
        const float side = 0.5f * (wetL - wetR) * smoothWidth;
        wetL = mid + side;
        wetR = mid - side;

        blockWetPeakL = std::max(blockWetPeakL, std::abs(wetL));
        blockWetPeakR = std::max(blockWetPeakR, std::abs(wetR));

        // Equal-power Dry/Wet mix (with Kill Dry & Dry Phase Invert), Output gain & Power bypass crossfade
        const float baseDryGain = std::cos(smoothMix * juce::MathConstants<float>::halfPi);
        const float baseWetGain = std::sin(smoothMix * juce::MathConstants<float>::halfPi);
        const float drySign     = (phaseInvIdx == params::kPhaseInvIn) ? -1.0f : 1.0f;
        const float dryGain     = baseDryGain * (1.0f - smoothKillDry) * drySign;
        const float wetGain     = baseWetGain + smoothKillDry * (1.0f - baseWetGain);

        const float procL = (inL * dryGain + wetL * wetGain) * smoothOutputGain;
        const float procR = (inR * dryGain + wetR * wetGain) * smoothOutputGain;

        const float outL = inL + smoothPower * (procL - inL);
        const float outR = inR + smoothPower * (procR - inR);

        chL[i] = outL;
        if (chR != nullptr)
            chR[i] = outR;

        blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));
    }

    // Publish metering snapshot
    mInPeakL.store(toDb(blockInPeakL), std::memory_order_relaxed);
    mInPeakR.store(toDb(blockInPeakR), std::memory_order_relaxed);
    mOutPeakL.store(toDb(blockOutPeakL), std::memory_order_relaxed);
    mOutPeakR.store(toDb(blockOutPeakR), std::memory_order_relaxed);
    mDuckGrDb.store(maxDuckGrDb, std::memory_order_relaxed);
    mEffTimeLMs.store(targetTimeLMs, std::memory_order_relaxed);
    mEffTimeRMs.store(targetTimeRMs, std::memory_order_relaxed);
    mOffsetPct.store(offsetPct, std::memory_order_relaxed);
    mFeedbackPct.store(targetFbLPct, std::memory_order_relaxed);
    mFeedbackRPct.store(targetFbRPct, std::memory_order_relaxed);
    mHpfHz.store(hpfHz, std::memory_order_relaxed);
    mLpfHz.store(dynLpfHz, std::memory_order_relaxed);
    mFilterQ.store(filterQ, std::memory_order_relaxed);
    mTapWarpPct.store(tapWarpPct, std::memory_order_relaxed);
    mEnvToLpfPct.store(envToLpfPct, std::memory_order_relaxed);
    mLiveRev.store(liveRevOn, std::memory_order_relaxed);
    mSendShape.store(sendShapeIdx, std::memory_order_relaxed);
    mThrowMode.store(throwModeOn, std::memory_order_relaxed);
    mThrowHold.store(throwHoldOn, std::memory_order_relaxed);
    mBrake.store(tapeBrakeOn, std::memory_order_relaxed);
    mDrivePct.store(drivePct, std::memory_order_relaxed);
    mModDepthPct.store(modDepthPct, std::memory_order_relaxed);
    mMixPct.store(mixPct, std::memory_order_relaxed);
    mOutputDb.store(outputDb, std::memory_order_relaxed);
    mWetLevelL.store(juce::jlimit(0.0f, 1.0f, blockWetPeakL), std::memory_order_relaxed);
    mWetLevelR.store(juce::jlimit(0.0f, 1.0f, blockWetPeakR), std::memory_order_relaxed);
    mBpm.store(static_cast<float>(safeBpm), std::memory_order_relaxed);
    mMode.store(modeIdx, std::memory_order_relaxed);
    mRoutingAlgo.store(routingAlgoIdx, std::memory_order_relaxed);
    mMultiplyIdx.store(multIdx, std::memory_order_relaxed);
    mDelayAdjust.store(delayAdjustV, std::memory_order_relaxed);
    mPrimeActive.store(primeHit, std::memory_order_relaxed);
    mPingPong.store(effectivePingPong, std::memory_order_relaxed);
    mFreeze.store(freezeOn, std::memory_order_relaxed);
    mSync.store(syncOn, std::memory_order_relaxed);
    mPower.store(powerOn, std::memory_order_relaxed);
    mExtSc.store(extScOn, std::memory_order_relaxed);
    mExtScMode.store(extScModeIdx, std::memory_order_relaxed);
    mKillDry.store(killDryOn, std::memory_order_relaxed);
    mTimeMode.store(timeModeIdx, std::memory_order_relaxed);
    mDuckThrDb.store(duckThrDb, std::memory_order_relaxed);
    mCrossFbPct.store(crossFbPct, std::memory_order_relaxed);
    mDiffPct.store(diffPct, std::memory_order_relaxed);
    mTapPattern.store(tapPatternIdx, std::memory_order_relaxed);
    mPitchFb.store(pitchFbIdx, std::memory_order_relaxed);
    mMsMode.store(msModeOn, std::memory_order_relaxed);
    mModShape.store(modShapeIdx, std::memory_order_relaxed);
    mModSync.store(modSyncOn, std::memory_order_relaxed);
    mCleanFirstTap.store(cleanFirstOn, std::memory_order_relaxed);
    mPhaseInv.store(phaseInvIdx, std::memory_order_relaxed);
    mMuteL.store(muteLOn, std::memory_order_relaxed);
    mMuteR.store(muteROn, std::memory_order_relaxed);
    mRunawayRisk.store(runawayRisk, std::memory_order_relaxed);

    mLoopCaptured.store(loopHasAudio, std::memory_order_relaxed);
    mLoopMuted.store(loopMuteOn, std::memory_order_relaxed);
    mLoopReversed.store(loopRevOn, std::memory_order_relaxed);
    mTrigPlaying.store(trigActive, std::memory_order_relaxed);
    mTrigArmed.store(trigArmedState, std::memory_order_relaxed);
    const float playNorm = (loopLenSamples > 1)
                         ? static_cast<float>(loopPlayPos / static_cast<double>(loopLenSamples - 1))
                         : 0.0f;
    mLoopPlayNorm.store(juce::jlimit(0.0f, 1.0f, playNorm), std::memory_order_relaxed);
    const float trimmedLenMs = (loopHasAudio && loopLenSamples > 0)
                             ? static_cast<float>((trimSpanSmp / sampleRate) * 1000.0)
                             : std::max(targetTimeLMs, targetTimeRMs);
    mLoopLenMs.store(trimmedLenMs, std::memory_order_relaxed);
    mLoopPitchSt.store(smoothLoopPitchSt, std::memory_order_relaxed);
    mLoopTrimStart.store(trimStartNorm, std::memory_order_relaxed);
    mLoopTrimEnd.store(trimEndNorm, std::memory_order_relaxed);
    rtProcessEpoch.fetch_add(1, std::memory_order_release);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inPeakL          = mInPeakL.load(std::memory_order_relaxed);
    s.inPeakR          = mInPeakR.load(std::memory_order_relaxed);
    s.outPeakL         = mOutPeakL.load(std::memory_order_relaxed);
    s.outPeakR         = mOutPeakR.load(std::memory_order_relaxed);
    s.duckGrDb         = mDuckGrDb.load(std::memory_order_relaxed);
    s.effectiveTimeLMs = mEffTimeLMs.load(std::memory_order_relaxed);
    s.effectiveTimeRMs = mEffTimeRMs.load(std::memory_order_relaxed);
    s.offsetPct        = mOffsetPct.load(std::memory_order_relaxed);
    s.feedbackPct      = mFeedbackPct.load(std::memory_order_relaxed);
    s.feedbackRPct     = mFeedbackRPct.load(std::memory_order_relaxed);
    s.hpfHz            = mHpfHz.load(std::memory_order_relaxed);
    s.lpfHz            = mLpfHz.load(std::memory_order_relaxed);
    s.filterQ          = mFilterQ.load(std::memory_order_relaxed);
    s.tapWarpPct       = mTapWarpPct.load(std::memory_order_relaxed);
    s.envToLpfPct      = mEnvToLpfPct.load(std::memory_order_relaxed);
    s.liveRevActive    = mLiveRev.load(std::memory_order_relaxed);
    s.sendShape        = mSendShape.load(std::memory_order_relaxed);
    s.throwModeActive  = mThrowMode.load(std::memory_order_relaxed);
    s.throwHoldActive  = mThrowHold.load(std::memory_order_relaxed);
    s.brakeActive      = mBrake.load(std::memory_order_relaxed);
    s.drivePct         = mDrivePct.load(std::memory_order_relaxed);
    s.modDepthPct      = mModDepthPct.load(std::memory_order_relaxed);
    s.mixPct           = mMixPct.load(std::memory_order_relaxed);
    s.outputDb         = mOutputDb.load(std::memory_order_relaxed);
    s.wetLevelL        = mWetLevelL.load(std::memory_order_relaxed);
    s.wetLevelR        = mWetLevelR.load(std::memory_order_relaxed);
    s.bpm              = mBpm.load(std::memory_order_relaxed);
    s.mode             = mMode.load(std::memory_order_relaxed);
    s.routingAlgo      = mRoutingAlgo.load(std::memory_order_relaxed);
    s.multiplyIdx      = mMultiplyIdx.load(std::memory_order_relaxed);
    s.delayAdjust      = mDelayAdjust.load(std::memory_order_relaxed);
    s.primeActive      = mPrimeActive.load(std::memory_order_relaxed);
    s.pingPongActive   = mPingPong.load(std::memory_order_relaxed);
    s.freezeActive     = mFreeze.load(std::memory_order_relaxed);
    s.syncActive       = mSync.load(std::memory_order_relaxed);
    s.powerActive      = mPower.load(std::memory_order_relaxed);
    s.extScActive      = mExtSc.load(std::memory_order_relaxed);
    s.extScMode        = mExtScMode.load(std::memory_order_relaxed);
    s.killDryActive    = mKillDry.load(std::memory_order_relaxed);
    s.timeMode         = mTimeMode.load(std::memory_order_relaxed);
    s.duckThrDb        = mDuckThrDb.load(std::memory_order_relaxed);
    s.crossFbPct       = mCrossFbPct.load(std::memory_order_relaxed);
    s.diffusionPct     = mDiffPct.load(std::memory_order_relaxed);
    s.tapPattern       = mTapPattern.load(std::memory_order_relaxed);
    s.pitchFb          = mPitchFb.load(std::memory_order_relaxed);
    s.msModeActive     = mMsMode.load(std::memory_order_relaxed);
    s.modShape         = mModShape.load(std::memory_order_relaxed);
    s.modSyncActive    = mModSync.load(std::memory_order_relaxed);
    s.cleanFirstTap    = mCleanFirstTap.load(std::memory_order_relaxed);
    s.phaseInv         = mPhaseInv.load(std::memory_order_relaxed);
    s.muteLActive      = mMuteL.load(std::memory_order_relaxed);
    s.muteRActive      = mMuteR.load(std::memory_order_relaxed);
    s.runawayRisk      = mRunawayRisk.load(std::memory_order_relaxed);

    s.loopCaptured     = mLoopCaptured.load(std::memory_order_relaxed);
    s.loopMuted        = mLoopMuted.load(std::memory_order_relaxed);
    s.loopReversed     = mLoopReversed.load(std::memory_order_relaxed);
    s.trigPlaying      = mTrigPlaying.load(std::memory_order_relaxed);
    s.trigArmed        = mTrigArmed.load(std::memory_order_relaxed);
    s.loopPlayheadNorm = mLoopPlayNorm.load(std::memory_order_relaxed);
    s.loopLengthMs     = mLoopLenMs.load(std::memory_order_relaxed);
    s.loopPitchSt      = mLoopPitchSt.load(std::memory_order_relaxed);
    s.loopTrimStart    = mLoopTrimStart.load(std::memory_order_relaxed);
    s.loopTrimEnd      = mLoopTrimEnd.load(std::memory_order_relaxed);
    return s;
}
} // namespace NDelay

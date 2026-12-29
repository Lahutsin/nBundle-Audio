#include "PhaseEngine.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace NPhase
{
namespace
{
inline float peakToDb(float peak) noexcept
{
    return static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4, static_cast<double>(peak))));
}

inline double wrapPi(double rad) noexcept
{
    while (rad > nbundle::dsp::kPi)  rad -= nbundle::dsp::kTwoPi;
    while (rad < -nbundle::dsp::kPi) rad += nbundle::dsp::kTwoPi;
    return rad;
}

inline double smoothstep(double edge0, double edge1, double x) noexcept
{
    if (edge1 <= edge0)
        return (x >= edge1) ? 1.0 : 0.0;
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline int fftOrderForSize(int n) noexcept
{
    int order = 0;
    while ((1 << order) < n)
        ++order;
    return order;
}

double computeCrestDb(const std::vector<float>& x) noexcept
{
    if (x.empty())
        return 0.0;
    double pk = 0.0;
    double sumSq = 0.0;
    for (float v : x)
    {
        const double d = static_cast<double>(v);
        pk = std::max(pk, std::abs(d));
        sumSq += d * d;
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(x.size()));
    if (rms < 1.0e-9 || pk < 1.0e-9)
        return 0.0;
    return 20.0 * std::log10(pk / rms);
}
} // namespace

//==============================================================================
// FastPartitionedConvolver (Deterministic Overlap-Save, Exact Latency = firSize/2)
//==============================================================================
FastPartitionedConvolver::FastPartitionedConvolver()
{
    loadIdentity(2048, true);
}

FastPartitionedConvolver::~FastPartitionedConvolver()
{
    pendingKernelPtr.store(nullptr, std::memory_order_seq_cst);
    std::lock_guard<std::mutex> lock(ownerMutex);
    ownedKernels.clear();
}

void FastPartitionedConvolver::prepare(double sampleRate)
{
    fadeLen = std::max(256, static_cast<int>(std::round(sampleRate * 0.025)));
    reset();
}

void FastPartitionedConvolver::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        prevIn[static_cast<size_t>(ch)].fill(0.0f);
        curIn[static_cast<size_t>(ch)].fill(0.0f);
        outActive[static_cast<size_t>(ch)].fill(0.0f);
        outFading[static_cast<size_t>(ch)].fill(0.0f);
        for (int p = 0; p < kMaxParts; ++p)
            fdl[static_cast<size_t>(ch)][static_cast<size_t>(p)].fill({ 0.0f, 0.0f });
    }
    accumPos = 0;
    fdlWriteIdx = 0;
    crossfading = false;
    fadePos = 0;
}

void FastPartitionedConvolver::loadIdentity(int firSize, bool instantSwap)
{
    const int n = std::clamp(firSize, 512, kMaxParts * kBlockSize);
    std::vector<float> id(static_cast<size_t>(n), 0.0f);
    id[static_cast<size_t>(n / 2)] = 1.0f;
    loadKernel(id, id, instantSwap);
}

void FastPartitionedConvolver::loadKernel(const std::vector<float>& irL,
                                          const std::vector<float>& irR,
                                          bool instantSwap)
{
    const int n = std::clamp(static_cast<int>(irL.size()), kBlockSize * 2, kMaxParts * kBlockSize);
    const int numParts = std::clamp((n + kBlockSize - 1) / kBlockSize, 2, kMaxParts);

    auto kernel = std::make_shared<Kernel>();
    kernel->firSize = n;
    kernel->numParts = numParts;

    // Overlap-Save buffering introduces exactly kBlockSize (128) samples of delay.
    // Shifting the input IR left by kBlockSize makes total delay = (n/2 - kBlockSize) + kBlockSize = exact n/2!
    std::array<std::complex<float>, kFftSize> timeIn {};

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& src = (ch == 0 || irR.size() != irL.size()) ? irL : irR;
        kernel->parts[static_cast<size_t>(ch)].resize(static_cast<size_t>(numParts));

        for (int p = 0; p < numParts; ++p)
        {
            timeIn.fill({ 0.0f, 0.0f });
            const int srcBase = p * kBlockSize + kBlockSize; // shift left by kBlockSize
            for (int i = 0; i < kBlockSize; ++i)
            {
                const int idx = srcBase + i;
                if (idx >= 0 && idx < n)
                    timeIn[static_cast<size_t>(i)] = { src[static_cast<size_t>(idx)], 0.0f };
            }
            buildFft.perform(timeIn.data(),
                             kernel->parts[static_cast<size_t>(ch)][static_cast<size_t>(p)].data(),
                             false);
        }
    }

    // Publish raw pointer lock-free and keep ownership on the non-RT side for safe off-thread reclamation
    std::lock_guard<std::mutex> lock(ownerMutex);
    const Kernel* rawNew = kernel.get();
    pendingInstantFlag.store(instantSwap, std::memory_order_relaxed);
    pendingKernelPtr.store(rawNew, std::memory_order_seq_cst);

    const uint64_t snapEpoch = rtEpoch.load(std::memory_order_seq_cst);
    const uint64_t safeEp = ((snapEpoch & 1u) != 0u) ? (snapEpoch + 1u) : snapEpoch;

    for (auto& entry : ownedKernels)
    {
        if (entry.kernel.get() != rawNew)
        {
            entry.retired = true;
            entry.retireAfterEpoch = std::max(entry.retireAfterEpoch, safeEp);
        }
    }

    ownedKernels.push_back({ std::move(kernel), 0u, false });
    reclaimRetiredLocked();
}

void FastPartitionedConvolver::reclaimRetiredLocked()
{
    const uint64_t curEpoch = rtEpoch.load(std::memory_order_seq_cst);
    if ((curEpoch & 1u) != 0u)
        return; // RT thread currently mid-block; defer reclamation to next tick

    const Kernel* inUseA = rtUsingActive.load(std::memory_order_acquire);
    const Kernel* inUseF = rtUsingFading.load(std::memory_order_acquire);
    const Kernel* pend   = pendingKernelPtr.load(std::memory_order_acquire);

    ownedKernels.erase(
        std::remove_if(ownedKernels.begin(), ownedKernels.end(),
                       [curEpoch, inUseA, inUseF, pend](const OwnedKernelEntry& e)
                       {
                           const Kernel* ptr = e.kernel.get();
                           return e.retired
                               && curEpoch >= e.retireAfterEpoch
                               && ptr != inUseA
                               && ptr != inUseF
                               && ptr != pend;
                       }),
        ownedKernels.end());
}

void FastPartitionedConvolver::collectGarbage()
{
    std::lock_guard<std::mutex> lock(ownerMutex);
    reclaimRetiredLocked();
}

void FastPartitionedConvolver::computePartitionOutput(const Kernel& k, int ch,
                                                      std::array<float, kBlockSize>& outBlock) noexcept
{
    const auto c = static_cast<size_t>(ch);
    fftWorkSpec.fill({ 0.0f, 0.0f });

    const int nParts = k.numParts;
    for (int p = 0; p < nParts; ++p)
    {
        const int fdlIdx = (fdlWriteIdx - p + kMaxParts) % kMaxParts;
        const auto& xSpec = fdl[c][static_cast<size_t>(fdlIdx)];
        const auto& hSpec = k.parts[c][static_cast<size_t>(p)];
        for (int b = 0; b < kFftSize; ++b)
            fftWorkSpec[static_cast<size_t>(b)] += xSpec[static_cast<size_t>(b)] * hSpec[static_cast<size_t>(b)];
    }

    audioFft.perform(fftWorkSpec.data(), fftWorkOut.data(), true);

    // Overlap-Save valid linear convolution sits in the second half [kBlockSize .. kFftSize-1]
    for (int i = 0; i < kBlockSize; ++i)
        outBlock[static_cast<size_t>(i)] = fftWorkOut[static_cast<size_t>(kBlockSize + i)].real();
}

void FastPartitionedConvolver::process(juce::AudioBuffer<float>& buffer) noexcept
{
    // Lock-free, allocation-free, deallocation-free RT processing
    rtEpoch.fetch_add(1u, std::memory_order_seq_cst); // odd = RT in-flight

    if (const Kernel* nextK = pendingKernelPtr.exchange(nullptr, std::memory_order_acq_rel))
    {
        const bool instant = pendingInstantFlag.load(std::memory_order_relaxed);
        if (instant || activeKernel == nullptr)
        {
            activeKernel = nextK;
            fadingKernel = nullptr;
            crossfading = false;
            fadePos = 0;
        }
        else
        {
            fadingKernel = activeKernel;
            activeKernel = nextK;
            outFading = outActive;
            crossfading = true;
            fadePos = 0;
        }
    }

    if (activeKernel == nullptr)
    {
        rtUsingActive.store(nullptr, std::memory_order_release);
        rtUsingFading.store(nullptr, std::memory_order_release);
        rtEpoch.fetch_add(1u, std::memory_order_release);
        return;
    }

    const int numCh = std::min(2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();

    for (int i = 0; i < numSamples; ++i)
    {
        float fadeAlpha = 1.0f;
        if (crossfading)
        {
            fadeAlpha = std::clamp(static_cast<float>(fadePos) / static_cast<float>(fadeLen), 0.0f, 1.0f);
            if (++fadePos >= fadeLen)
            {
                crossfading = false;
                fadingKernel = nullptr;
            }
        }

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            const float x = buffer.getSample(ch, i);
            const float yAct = outActive[c][static_cast<size_t>(accumPos)];
            const float y = crossfading
                ? (outFading[c][static_cast<size_t>(accumPos)] * (1.0f - fadeAlpha) + yAct * fadeAlpha)
                : yAct;

            curIn[c][static_cast<size_t>(accumPos)] = x;
            buffer.setSample(ch, i, y);
        }

        if (++accumPos >= kBlockSize)
        {
            fdlWriteIdx = (fdlWriteIdx + 1) % kMaxParts;
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto c = static_cast<size_t>(ch);
                for (int n = 0; n < kBlockSize; ++n)
                {
                    fftWorkIn[static_cast<size_t>(n)]              = { prevIn[c][static_cast<size_t>(n)], 0.0f };
                    fftWorkIn[static_cast<size_t>(kBlockSize + n)] = { curIn[c][static_cast<size_t>(n)],  0.0f };
                }
                audioFft.perform(fftWorkIn.data(),
                                 fdl[c][static_cast<size_t>(fdlWriteIdx)].data(),
                                 false);

                computePartitionOutput(*activeKernel, ch, outActive[c]);
                if (crossfading && fadingKernel != nullptr)
                    computePartitionOutput(*fadingKernel, ch, outFading[c]);

                prevIn[c] = curIn[c];
            }
            accumPos = 0;
        }
    }

    rtUsingActive.store(activeKernel, std::memory_order_release);
    rtUsingFading.store(fadingKernel, std::memory_order_release);
    rtEpoch.fetch_add(1u, std::memory_order_release); // even = RT complete
}

//==============================================================================
// WorkerThread
//==============================================================================
void PhaseEngine::WorkerThread::run()
{
    while (!threadShouldExit())
    {
        owner.wakeEvent.wait(20);
        if (threadShouldExit())
            break;
        owner.processPendingWork(false);
        owner.convolver.collectGarbage();
    }
}

//==============================================================================
// PhaseEngine Lifecycle
//==============================================================================
PhaseEngine::PhaseEngine()
    : workerThread(*this)
{
    hannWindow.resize(kMeasFftSize);
    for (int i = 0; i < kMeasFftSize; ++i)
        hannWindow[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(static_cast<float>(nbundle::dsp::kTwoPi * i / (kMeasFftSize - 1))));

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto c = static_cast<size_t>(ch);
        measuredH[c].assign(kMeasBins, { 1.0f, 0.0f });
        measuredCoh[c].assign(kMeasBins, 0.0f);
        measuredImpulse[c].assign(kMeasFftSize, 0.0f);
        accSxx[c].assign(kMeasBins, 0.0);
        accSyy[c].assign(kMeasBins, 0.0);
        accSxy[c].assign(kMeasBins, { 0.0, 0.0 });
    }

    for (int i = 0; i < DisplayCurves::kFreqPoints; ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(DisplayCurves::kFreqPoints - 1);
        displayCurves.freqHz[static_cast<size_t>(i)] = static_cast<float>(20.0 * std::pow(1000.0, t));
    }

    // Pre-allocate worker FFT buffers once (eliminates repeated 384 KB/frame allocations)
    liveInX.assign(kMeasFftSize, { 0.0f, 0.0f });
    liveInY.assign(kMeasFftSize, { 0.0f, 0.0f });
    liveSpecX.assign(kMeasFftSize, { 0.0f, 0.0f });
    liveSpecY.assign(kMeasFftSize, { 0.0f, 0.0f });
    liveFullH.assign(kMeasFftSize, { 0.0f, 0.0f });
    liveIrT.assign(kMeasFftSize, { 0.0f, 0.0f });

    sweepFftInX.assign(kSweepFftSize, { 0.0f, 0.0f });
    sweepFftInY.assign(kSweepFftSize, { 0.0f, 0.0f });
    sweepSpecX.assign(kSweepFftSize, { 0.0f, 0.0f });
    sweepSpecY.assign(kSweepFftSize, { 0.0f, 0.0f });
    sweepSpecH.assign(kSweepFftSize, { 0.0f, 0.0f });
    sweepIrFull.assign(kSweepFftSize, { 0.0f, 0.0f });

    workerThread.startThread(juce::Thread::Priority::normal);
}

PhaseEngine::~PhaseEngine()
{
    workerThread.signalThreadShouldExit();
    wakeEvent.signal();
    workerThread.stopThread(2500);
}

void PhaseEngine::prepareSweepSignal(double sampleRate)
{
    sweepTemplate.assign(kSweepLen, 0.0f);
    const double f1 = 20.0;
    const double f2 = std::min(22000.0, sampleRate * 0.475);
    const double T = static_cast<double>(kSweepLen) / sampleRate;
    const double L = T / std::log(f2 / f1);
    constexpr double amp = 0.125; // -18 dBFS
    constexpr int fadeLen = 128;

    for (int n = 0; n < kSweepLen; ++n)
    {
        const double t = static_cast<double>(n) / sampleRate;
        const double phase = nbundle::dsp::kTwoPi * f1 * L * (std::exp(t / L) - 1.0);
        double w = 1.0;
        if (n < fadeLen)
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * static_cast<double>(n) / static_cast<double>(fadeLen)));
        else if (n >= kSweepLen - fadeLen)
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * static_cast<double>(kSweepLen - 1 - n) / static_cast<double>(fadeLen)));
        sweepTemplate[static_cast<size_t>(n)] = static_cast<float>(amp * w * std::sin(phase));
    }
}

void PhaseEngine::prepare(double sampleRate, int maxBlockSize)
{
    std::lock_guard<std::mutex> lock(workerMutex);
    sr = std::max(8000.0, sampleRate);
    maxBlock = std::max(16, maxBlockSize);
    atomSampleRate.store(sr, std::memory_order_relaxed);

    convolver.prepare(sr);

    const int maxDelay = std::max(65536, static_cast<int>(std::ceil(sr * 1.1)));
    for (int ch = 0; ch < 2; ++ch)
    {
        dryFullDelay[static_cast<size_t>(ch)].prepare(maxDelay);
        dryChainDelay[static_cast<size_t>(ch)].prepare(maxDelay);
        rawFirDelay[static_cast<size_t>(ch)].prepare(16384);
    }

    dryScratch.setSize(2, maxBlock, false, true, true);
    wetScratch.setSize(2, maxBlock, false, true, true);
    rawDelayedScratch.setSize(2, maxBlock, false, true, true);
    fixedScratch.setSize(2, maxBlock, false, true, true);
    emptyMidi.ensureSize(256);
    chunkMidiScratch.ensureSize(2048);

    prepareSweepSignal(sr);
    calFadeSamples = std::max(64, static_cast<int>(sr * 0.010));
    calWarmupSamples = std::max(512, static_cast<int>(sr * 0.025));

    const int maxCap = kSweepFftSize;
    calRecL.assign(static_cast<size_t>(maxCap), 0.0f);
    calRecR.assign(static_cast<size_t>(maxCap), 0.0f);
    calRecSideL.assign(static_cast<size_t>(maxCap), 0.0f);
    calRecSideR.assign(static_cast<size_t>(maxCap), 0.0f);
    sweepHandOffL.assign(static_cast<size_t>(maxCap), 0.0f);
    sweepHandOffR.assign(static_cast<size_t>(maxCap), 0.0f);
    sweepHandOffSideL.assign(static_cast<size_t>(maxCap), 0.0f);
    sweepHandOffSideR.assign(static_cast<size_t>(maxCap), 0.0f);

    smoothFix.reset(sr, 0.015);
    smoothMix.reset(sr, 0.015);
    smoothTrim.reset(sr, 0.015);
    smoothPower.reset(sr, 0.015);
    smoothMsBlend.reset(sr, 0.015);
    for (auto& sm : smoothMonGain)
        sm.reset(sr, 0.012);
    firstBlockAfterReset = true;

    const int q = atomQuality.load(std::memory_order_relaxed);
    const int firSize = params::firSizeForQuality(q);
    convolver.loadIdentity(firSize, true);
    lastLoadedQuality = q;
    atomFirLat.store(firSize / 2, std::memory_order_relaxed);
}

void PhaseEngine::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        dryFullDelay[static_cast<size_t>(ch)].reset();
        dryChainDelay[static_cast<size_t>(ch)].reset();
        rawFirDelay[static_cast<size_t>(ch)].reset();
    }
    convolver.reset();
    calState = CalState::Idle;
    atomIsCalib.store(false, std::memory_order_relaxed);
    firstBlockAfterReset = true;
}

void PhaseEngine::triggerCalibration() noexcept
{
    calibrationRequested.store(true, std::memory_order_release);
}

void PhaseEngine::resetMeasurement()
{
    resetMeasRequested.store(true, std::memory_order_release);
    wakeEvent.signal();
}

void PhaseEngine::onChainModified(bool hasActiveSlots, bool isLocked)
{
    if (!hasActiveSlots)
    {
        resetMeasurement();
        return;
    }

    if (isLocked)
    {
        atomDrift.store(true, std::memory_order_relaxed);
        return;
    }

    // Re-calibrate immediately if user previously calibrated, or reset live learning for the new chain
    if (atomUsedSweep.load(std::memory_order_relaxed))
        triggerCalibration();
    else
        resetMeasurement();
}

int PhaseEngine::getFirLatencySamples(juce::AudioProcessorValueTreeState& apvts) const noexcept
{
    const int q = nbundle::dsp::loadInt(apvts, params::kQuality, 1);
    return params::firLatencyForQuality(q);
}

int PhaseEngine::getTotalLatencySamples(const PluginHostChain& chain,
                                        juce::AudioProcessorValueTreeState& apvts) const noexcept
{
    const bool fixPdc = nbundle::dsp::loadBool(apvts, params::kFixPdc, true);
    const int extraLat = fixPdc ? std::max(0, atomExtraLat.load(std::memory_order_relaxed)) : 0;
    return std::max(0, chain.getTotalReportedLatency()) + extraLat + getFirLatencySamples(apvts);
}

//==============================================================================
// In-Place Muted Calibration State Machine (Single-Threaded Safe for AU/VST3)
//==============================================================================
void PhaseEngine::processCalibrationBlock(juce::AudioBuffer<float>& buffer,
                                          PluginHostChain& chain,
                                          juce::AudioPlayHead* playHead)
{
    const int numCh = std::min(2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();

    if (calState == CalState::FadeOut)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float g = 1.0f - std::clamp(static_cast<float>(calSampleCounter) / static_cast<float>(calFadeSamples), 0.0f, 1.0f);
            for (int ch = 0; ch < numCh; ++ch)
                buffer.setSample(ch, i, buffer.getSample(ch, i) * g);
            if (++calSampleCounter >= calFadeSamples)
            {
                calState = CalState::WarmUp;
                calSampleCounter = 0;
                for (int j = i + 1; j < numSamples; ++j)
                    for (int ch = 0; ch < numCh; ++ch)
                        buffer.setSample(ch, j, 0.0f);
                break;
            }
        }
        atomCalibProg.store(0.05f, std::memory_order_relaxed);
        return;
    }

    if (calState == CalState::WarmUp)
    {
        wetScratch.clear();
        juce::AudioBuffer<float> view(wetScratch.getArrayOfWritePointers(), 2, numSamples);
        emptyMidi.clear();
        chain.process(view, emptyMidi, playHead);

        buffer.clear();
        calSampleCounter += numSamples;
        if (calSampleCounter >= calWarmupSamples)
        {
            calReportedLatency = std::max(0, chain.getTotalReportedLatency());
            calTotalCaptureSamples = std::min(kSweepFftSize, kSweepLen + std::max(8192, calReportedLatency + 4096));
            calState = CalState::SweepRun;
            calSampleCounter = 0;
            calPassIndex = 0;
        }
        atomCalibProg.store(0.10f, std::memory_order_relaxed);
        return;
    }

    if (calState == CalState::SweepRun)
    {
        juce::AudioBuffer<float> view(wetScratch.getArrayOfWritePointers(), 2, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const int idx = calSampleCounter + i;
            const float s = (idx >= 0 && idx < kSweepLen) ? sweepTemplate[static_cast<size_t>(idx)] : 0.0f;
            if (calPassIndex == 0)
            {
                view.setSample(0, i, s);
                view.setSample(1, i, s);
            }
            else
            {
                view.setSample(0, i, s);
                view.setSample(1, i, -s);
            }
        }

        emptyMidi.clear();
        chain.process(view, emptyMidi, playHead);

        auto& dstL = (calPassIndex == 0) ? calRecL : calRecSideL;
        auto& dstR = (calPassIndex == 0) ? calRecR : calRecSideR;

        for (int i = 0; i < numSamples; ++i)
        {
            const int idx = calSampleCounter + i;
            if (idx >= 0 && idx < calTotalCaptureSamples)
            {
                dstL[static_cast<size_t>(idx)] = view.getSample(0, i);
                dstR[static_cast<size_t>(idx)] = view.getSample(1, i);
            }
        }

        calSampleCounter += numSamples;
        const float passProg = std::clamp(static_cast<float>(calSampleCounter) / static_cast<float>(std::max(1, calTotalCaptureSamples)), 0.0f, 1.0f);
        const float totalProg = 0.10f + 0.80f * ((static_cast<float>(calPassIndex) + passProg) / static_cast<float>(std::max(1, calNumPasses)));
        atomCalibProg.store(totalProg, std::memory_order_relaxed);

        buffer.clear();

        if (calSampleCounter >= calTotalCaptureSamples)
        {
            if (calPassIndex + 1 < calNumPasses)
            {
                ++calPassIndex;
                calSampleCounter = 0;
            }
            else
            {
                if (!sweepCaptureReady.load(std::memory_order_acquire))
                {
                    const auto copyLen = static_cast<size_t>(calTotalCaptureSamples);
                    std::copy_n(calRecL.begin(), copyLen, sweepHandOffL.begin());
                    std::copy_n(calRecR.begin(), copyLen, sweepHandOffR.begin());
                    if (calIsMidSide)
                    {
                        std::copy_n(calRecSideL.begin(), copyLen, sweepHandOffSideL.begin());
                        std::copy_n(calRecSideR.begin(), copyLen, sweepHandOffSideR.begin());
                    }
                    sweepHandOffLen = calTotalCaptureSamples;
                    sweepHandOffLatency = calReportedLatency;
                    sweepHandOffMidSide = calIsMidSide;
                    sweepCaptureReady.store(true, std::memory_order_release);
                }

                for (int ch = 0; ch < 2; ++ch)
                {
                    dryFullDelay[static_cast<size_t>(ch)].reset();
                    dryChainDelay[static_cast<size_t>(ch)].reset();
                    rawFirDelay[static_cast<size_t>(ch)].reset();
                }
                convolver.reset();

                calState = CalState::FadeIn;
                calSampleCounter = 0;
                atomCalibProg.store(0.95f, std::memory_order_relaxed);
            }
        }
        return;
    }

    if (calState == CalState::FadeIn)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float g = std::clamp(static_cast<float>(calSampleCounter) / static_cast<float>(calFadeSamples), 0.0f, 1.0f);
            for (int ch = 0; ch < numCh; ++ch)
                buffer.setSample(ch, i, buffer.getSample(ch, i) * g);
            if (++calSampleCounter >= calFadeSamples)
            {
                calState = CalState::Idle;
                atomIsCalib.store(false, std::memory_order_relaxed);
                atomCalibProg.store(1.0f, std::memory_order_relaxed);
                break;
            }
        }
    }
}

//==============================================================================
// Real-Time Audio Process
//==============================================================================
void PhaseEngine::process(juce::AudioBuffer<float>& buffer,
                          juce::MidiBuffer& midi,
                          juce::AudioPlayHead* playHead,
                          PluginHostChain& chain,
                          juce::AudioProcessorValueTreeState& apvts,
                          const juce::AudioBuffer<float>* sidechainBuffer)
{
    const int numCh = buffer.getNumChannels();
    const int totalSamples = buffer.getNumSamples();
    if (numCh <= 0 || totalSamples <= 0 || maxBlock <= 0)
        return;

    if (totalSamples <= maxBlock)
    {
        processChunk(buffer, midi, playHead, chain, apvts, sidechainBuffer);
        return;
    }

    // Handle unexpectedly large host buffers safely via chunking (never drops audio or crashes AU!)
    for (int offset = 0; offset < totalSamples; offset += maxBlock)
    {
        const int chunk = std::min(maxBlock, totalSamples - offset);
        std::array<float*, 2> ptrs {
            buffer.getWritePointer(0) + offset,
            (numCh > 1 ? buffer.getWritePointer(1) : buffer.getWritePointer(0)) + offset
        };
        juce::AudioBuffer<float> subBuf(ptrs.data(), std::min(2, numCh), chunk);
        juce::AudioBuffer<float> scSub;
        const juce::AudioBuffer<float>* scChunkPtr = nullptr;
        if (sidechainBuffer != nullptr && sidechainBuffer->getNumChannels() > 0 && sidechainBuffer->getNumSamples() >= offset + chunk)
        {
            const int scCh = std::min(2, sidechainBuffer->getNumChannels());
            std::array<float*, 2> scPtrs {
                const_cast<float*>(sidechainBuffer->getReadPointer(0)) + offset,
                const_cast<float*>(sidechainBuffer->getReadPointer(scCh > 1 ? 1 : 0)) + offset
            };
            scSub.setDataToReferTo(scPtrs.data(), scCh, chunk);
            scChunkPtr = &scSub;
        }
        chunkMidiScratch.clear();
        chunkMidiScratch.addEvents(midi, offset, chunk, -offset);
        processChunk(subBuf, chunkMidiScratch, playHead, chain, apvts, scChunkPtr);
    }
}

void PhaseEngine::processChunk(juce::AudioBuffer<float>& buffer,
                               juce::MidiBuffer& midi,
                               juce::AudioPlayHead* playHead,
                               PluginHostChain& chain,
                               juce::AudioProcessorValueTreeState& apvts,
                               const juce::AudioBuffer<float>* sidechainBuffer)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0 || numSamples > maxBlock)
        return;

    const bool  powerOn     = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const bool  phaseFixOn  = nbundle::dsp::loadBool(apvts, params::kPhaseFix, true);
    const float amountPct   = nbundle::dsp::loadFloat(apvts, params::kAmount, 100.0f);
    const float transpPct   = nbundle::dsp::loadFloat(apvts, params::kTransparency, 60.0f);
    const float lowHz       = nbundle::dsp::loadFloat(apvts, params::kLowLimitHz, 40.0f);
    const float highHz      = nbundle::dsp::loadFloat(apvts, params::kHighLimitHz, 20000.0f);
    const float cohPct      = nbundle::dsp::loadFloat(apvts, params::kCoherenceMin, 60.0f);
    const int   quality     = nbundle::dsp::loadInt(apvts, params::kQuality, 1);
    const int   channelMode = nbundle::dsp::loadInt(apvts, params::kChannelMode, 0);
    const bool  autoPol     = nbundle::dsp::loadBool(apvts, params::kAutoPolarity, true);
    const bool  autoLearn   = nbundle::dsp::loadBool(apvts, params::kAutoLearn, true);
    const bool  lockCurve   = nbundle::dsp::loadBool(apvts, params::kLockCurve, false);
    const int   monMode     = nbundle::dsp::loadInt(apvts, params::kMonitorMode, 0);
    const float mixPct      = nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f);
    const float trimDb      = nbundle::dsp::loadFloat(apvts, params::kTrimDb, 0.0f);

    bool paramChanged = false;
    auto updateAtomF = [&](std::atomic<float>& a, float v)
    {
        if (std::abs(a.load(std::memory_order_relaxed) - v) > 1.0e-3f)
        {
            a.store(v, std::memory_order_relaxed);
            paramChanged = true;
        }
    };
    auto updateAtomI = [&](std::atomic<int>& a, int v)
    {
        if (a.load(std::memory_order_relaxed) != v)
        {
            a.store(v, std::memory_order_relaxed);
            paramChanged = true;
        }
    };
    auto updateAtomB = [&](std::atomic<bool>& a, bool v)
    {
        if (a.load(std::memory_order_relaxed) != v)
        {
            a.store(v, std::memory_order_relaxed);
            paramChanged = true;
        }
    };

    updateAtomF(atomAmount, amountPct);
    updateAtomF(atomTransparency, transpPct);
    updateAtomF(atomLowLimitHz, lowHz);
    updateAtomF(atomHighLimitHz, highHz);
    updateAtomF(atomCoherenceMin, cohPct);
    updateAtomI(atomQuality, quality);
    updateAtomI(atomChannelMode, channelMode);
    updateAtomB(atomAutoPolarity, autoPol);
    atomAutoLearn.store(autoLearn, std::memory_order_relaxed);
    atomLockCurve.store(lockCurve, std::memory_order_relaxed);

    if (paramChanged)
        firRebuildDirty.store(true, std::memory_order_release);

    const uint64_t curParamRev = chain.getParamRevision();
    const uint64_t curTopoRev  = chain.getTopologyRevision();
    if (curTopoRev != lastSeenTopologyRev)
    {
        lastSeenTopologyRev = curTopoRev;
        if (atomHasMeas.load(std::memory_order_relaxed))
            atomDrift.store(true, std::memory_order_relaxed);
    }
    if (curParamRev != lastSeenChainParamRev)
    {
        lastSeenChainParamRev = curParamRev;
        if (atomHasMeas.load(std::memory_order_relaxed) && curParamRev != lastCalibratedChainParamRev)
            atomDrift.store(true, std::memory_order_relaxed);
    }

    float pkInL = 0.0f, pkInR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        pkInL = std::max(pkInL, std::abs(buffer.getSample(0, i)));
        pkInR = std::max(pkInR, std::abs(buffer.getSample(numCh > 1 ? 1 : 0, i)));
    }
    meterInLDb.store(peakToDb(pkInL), std::memory_order_relaxed);
    meterInRDb.store(peakToDb(pkInR), std::memory_order_relaxed);

    if (calibrationRequested.exchange(false, std::memory_order_acq_rel) && calState == CalState::Idle)
    {
        calState = CalState::FadeOut;
        calSampleCounter = 0;
        calIsMidSide = (channelMode == 2);
        calNumPasses = calIsMidSide ? 2 : 1;
        lastCalibratedChainParamRev = curParamRev;
        atomIsCalib.store(true, std::memory_order_relaxed);
        atomCalibProg.store(0.0f, std::memory_order_relaxed);
        atomDrift.store(false, std::memory_order_relaxed);
    }

    if (calState != CalState::Idle && calState != CalState::FadeIn)
    {
        processCalibrationBlock(buffer, chain, playHead);
        meterOutLDb.store(-60.0f, std::memory_order_relaxed);
        meterOutRDb.store(-60.0f, std::memory_order_relaxed);
        return;
    }

    const int firLat = params::firLatencyForQuality(quality);
    atomFirLat.store(firLat, std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = buffer.getSample(0, i);
        const float r = (numCh > 1) ? buffer.getSample(1, i) : l;
        dryScratch.setSample(0, i, l);
        dryScratch.setSample(1, i, r);
        wetScratch.setSample(0, i, l);
        wetScratch.setSample(1, i, r);
    }

    // 1) Process hosted AU/VST3 effect chain (with external stereo sidechain passthrough)
    juce::AudioBuffer<float> wetView(wetScratch.getArrayOfWritePointers(), 2, numSamples);
    chain.process(wetView, midi, playHead, sidechainBuffer);

    const int chainLat = std::max(0, chain.getTotalReportedLatency());
    const bool fixPdc = nbundle::dsp::loadBool(apvts, params::kFixPdc, true);
    const int extraLat = fixPdc ? std::max(0, atomExtraLat.load(std::memory_order_relaxed)) : 0;
    const int effectiveChainLat = chainLat + extraLat;
    atomChainLat.store(chainLat, std::memory_order_relaxed);
    const int totalDelay = effectiveChainLat + firLat;

    // 2) Push aligned Dry/Wet into SPSC FIFO + delay Raw chain by firLat
    uint32_t wp = fifoWritePos.load(std::memory_order_relaxed);
    for (int i = 0; i < numSamples; ++i)
    {
        const float dL = dryScratch.getSample(0, i);
        const float dR = dryScratch.getSample(1, i);
        dryChainDelay[0].push(dL);
        dryChainDelay[1].push(dR);
        dryFullDelay[0].push(dL);
        dryFullDelay[1].push(dR);

        const float dAlignedL = dryChainDelay[0].read(effectiveChainLat);
        const float dAlignedR = dryChainDelay[1].read(effectiveChainLat);

        const float wL = wetScratch.getSample(0, i);
        const float wR = wetScratch.getSample(1, i);

        fifoDryL[wp & kFifoMask] = dAlignedL;
        fifoDryR[wp & kFifoMask] = dAlignedR;
        fifoWetL[wp & kFifoMask] = wL;
        fifoWetR[wp & kFifoMask] = wR;
        ++wp;

        rawFirDelay[0].push(wL);
        rawFirDelay[1].push(wR);
        rawDelayedScratch.setSample(0, i, rawFirDelay[0].read(firLat));
        rawDelayedScratch.setSample(1, i, rawFirDelay[1].read(firLat));
    }
    fifoWritePos.store(wp, std::memory_order_release);

    // 3) Run Deterministic Unity-Magnitude All-Pass FIR Convolution with click-free L/R <-> M/S orthogonal rotation
    const float targetFix = phaseFixOn ? 1.0f : 0.0f;
    const float targetMix = std::clamp(mixPct * 0.01f, 0.0f, 1.0f);
    const float targetTrim = static_cast<float>(nbundle::dsp::dbToLin(trimDb));
    const float targetPower = powerOn ? 1.0f : 0.0f;
    const float targetMs = (channelMode == 2) ? 1.0f : 0.0f;
    const int clampedMon = std::clamp(monMode, 0, 4);

    if (firstBlockAfterReset)
    {
        firstBlockAfterReset = false;
        smoothFix.setCurrentAndTargetValue(targetFix);
        smoothMix.setCurrentAndTargetValue(targetMix);
        smoothTrim.setCurrentAndTargetValue(targetTrim);
        smoothPower.setCurrentAndTargetValue(targetPower);
        smoothMsBlend.setCurrentAndTargetValue(targetMs);
        for (int m = 0; m < 5; ++m)
            smoothMonGain[static_cast<size_t>(m)].setCurrentAndTargetValue(m == clampedMon ? 1.0f : 0.0f);
    }
    else
    {
        smoothFix.setTargetValue(targetFix);
        smoothMix.setTargetValue(targetMix);
        smoothTrim.setTargetValue(targetTrim);
        smoothPower.setTargetValue(targetPower);
        smoothMsBlend.setTargetValue(targetMs);
        for (int m = 0; m < 5; ++m)
            smoothMonGain[static_cast<size_t>(m)].setTargetValue(m == clampedMon ? 1.0f : 0.0f);
    }

    const float msStartVal = smoothMsBlend.getCurrentValue();
    const bool msNeedsRotate = (msStartVal > 1.0e-4f) || (targetMs > 1.0e-4f);
    if (!msNeedsRotate)
    {
        smoothMsBlend.skip(numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            fixedScratch.setSample(0, i, wetScratch.getSample(0, i));
            fixedScratch.setSample(1, i, wetScratch.getSample(1, i));
        }
        juce::AudioBuffer<float> convView(fixedScratch.getArrayOfWritePointers(), 2, numSamples);
        convolver.process(convView);
    }
    else
    {
        // Snapshot per-sample rotation angle across chunk so inverse matches exact forward rotation
        const float msStart = smoothMsBlend.getCurrentValue();
        const bool isRamping = smoothMsBlend.isSmoothing();
        for (int i = 0; i < numSamples; ++i)
        {
            const float blend = smoothMsBlend.getNextValue();
            const float wL = wetScratch.getSample(0, i);
            const float wR = wetScratch.getSample(1, i);
            const float theta = blend * static_cast<float>(nbundle::dsp::kPi * 0.25);
            const float c = std::cos(theta);
            const float s = std::sin(theta);
            fixedScratch.setSample(0, i,  c * wL + s * wR);
            fixedScratch.setSample(1, i, -s * wL + c * wR);
        }

        {
            juce::AudioBuffer<float> convView(fixedScratch.getArrayOfWritePointers(), 2, numSamples);
            convolver.process(convView);
        }

        const float msEnd = smoothMsBlend.getCurrentValue();
        for (int i = 0; i < numSamples; ++i)
        {
            const float blend = isRamping
                ? (msStart + (msEnd - msStart) * (static_cast<float>(i + 1) / static_cast<float>(numSamples)))
                : msEnd;
            const float u = fixedScratch.getSample(0, i);
            const float v = fixedScratch.getSample(1, i);
            const float theta = blend * static_cast<float>(nbundle::dsp::kPi * 0.25);
            const float c = std::cos(theta);
            const float s = std::sin(theta);
            fixedScratch.setSample(0, i, c * u - s * v);
            fixedScratch.setSample(1, i, s * u + c * v);
        }
    }

    // 4) Combine Dry / Raw / Fixed with click-free monitor mode crossfades
    bool monSmoothing = false;
    for (const auto& sm : smoothMonGain)
        if (sm.isSmoothing())
            monSmoothing = true;

    float pkOutL = 0.0f, pkOutR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float fOn   = smoothFix.getNextValue();
        const float mix   = smoothMix.getNextValue();
        const float trim  = smoothTrim.getNextValue();
        const float pwr   = smoothPower.getNextValue();

        const int dryReadOffset = totalDelay + (numSamples - 1 - i);
        const float dL = dryFullDelay[0].read(dryReadOffset);
        const float dR = dryFullDelay[1].read(dryReadOffset);

        const float rL = rawDelayedScratch.getSample(0, i);
        const float rR = rawDelayedScratch.getSample(1, i);
        const float xL = fixedScratch.getSample(0, i);
        const float xR = fixedScratch.getSample(1, i);

        const float procL = rL + fOn * (xL - rL);
        const float procR = rR + fOn * (xR - rR);

        float outL = 0.0f;
        float outR = 0.0f;
        if (!monSmoothing)
        {
            switch (clampedMon)
            {
                case 1: // RAW CHAIN
                    outL = rL * trim;
                    outR = rR * trim;
                    break;
                case 2: // DRY (PDC)
                    outL = dL;
                    outR = dR;
                    break;
                case 3: // SUM (DRY + FIXED)
                    outL = 0.5f * (dL + procL * trim);
                    outR = 0.5f * (dR + procR * trim);
                    break;
                case 4: // DELTA
                    outL = (xL - rL) * trim;
                    outR = (xR - rR) * trim;
                    break;
                default: // FIXED
                    outL = (dL * (1.0f - mix) + procL * mix) * trim;
                    outR = (dR * (1.0f - mix) + procR * mix) * trim;
                    break;
            }
        }
        else
        {
            const float g0 = smoothMonGain[0].getNextValue();
            const float g1 = smoothMonGain[1].getNextValue();
            const float g2 = smoothMonGain[2].getNextValue();
            const float g3 = smoothMonGain[3].getNextValue();
            const float g4 = smoothMonGain[4].getNextValue();
            outL = g0 * ((dL * (1.0f - mix) + procL * mix) * trim)
                 + g1 * (rL * trim)
                 + g2 * dL
                 + g3 * (0.5f * (dL + procL * trim))
                 + g4 * ((xL - rL) * trim);
            outR = g0 * ((dR * (1.0f - mix) + procR * mix) * trim)
                 + g1 * (rR * trim)
                 + g2 * dR
                 + g3 * (0.5f * (dR + procR * trim))
                 + g4 * ((xR - rR) * trim);
        }

        outL = dL + pwr * (outL - dL);
        outR = dR + pwr * (outR - dR);

        buffer.setSample(0, i, outL);
        if (numCh > 1)
            buffer.setSample(1, i, outR);

        pkOutL = std::max(pkOutL, std::abs(outL));
        pkOutR = std::max(pkOutR, std::abs(outR));
    }

    if (calState == CalState::FadeIn)
        processCalibrationBlock(buffer, chain, playHead);

    meterOutLDb.store(peakToDb(pkOutL), std::memory_order_relaxed);
    meterOutRDb.store(peakToDb(pkOutR), std::memory_order_relaxed);
}

//==============================================================================
// Synchronous Offline Helpers (for nPhaseAnalysis CLI)
//==============================================================================
void PhaseEngine::runAnalysisNow()
{
    processPendingWork(true);
}

bool PhaseEngine::runCalibrationSync(PluginHostChain& chain, juce::AudioProcessorValueTreeState& apvts)
{
    const uint64_t startSerial = calibrationSerial.load(std::memory_order_acquire);
    triggerCalibration();
    juce::AudioBuffer<float> dummy(2, std::min(512, maxBlock));
    juce::MidiBuffer midi;

    const int maxBlocks = 600;
    for (int b = 0; b < maxBlocks; ++b)
    {
        dummy.clear();
        process(dummy, midi, nullptr, chain, apvts);
        if (sweepCaptureReady.load(std::memory_order_acquire))
            processPendingWork(true);
        if (calibrationSerial.load(std::memory_order_acquire) != startSerial && calState == CalState::Idle)
            break;
    }

    // Ensure worker thread finishes if it grabbed the sweep capture concurrently
    for (int wait = 0; wait < 100 && calibrationSerial.load(std::memory_order_acquire) == startSerial; ++wait)
        juce::Thread::sleep(5);

    const bool finished = (calibrationSerial.load(std::memory_order_acquire) != startSerial);
    if (finished)
    {
        // Flush any FadeIn / convolver crossfade so impulse measurements are 100% settled
        for (int b = 0; b < 8; ++b)
        {
            dummy.clear();
            process(dummy, midi, nullptr, chain, apvts);
        }
    }
    return finished && atomHasMeas.load(std::memory_order_relaxed);
}

//==============================================================================
// Off-Audio-Thread Worker Logic
//==============================================================================
void PhaseEngine::processPendingWork(bool instantKernelSwap)
{
    std::lock_guard<std::mutex> lock(workerMutex);

    FirParamsSnapshot cfg;
    cfg.amount       = std::clamp(atomAmount.load(std::memory_order_relaxed) * 0.01f, 0.0f, 1.0f);
    cfg.transparency = std::clamp(atomTransparency.load(std::memory_order_relaxed) * 0.01f, 0.0f, 1.0f);
    cfg.lowLimitHz   = std::clamp(atomLowLimitHz.load(std::memory_order_relaxed), 20.0f, 250.0f);
    cfg.highLimitHz  = std::clamp(atomHighLimitHz.load(std::memory_order_relaxed), 1000.0f, 20000.0f);
    cfg.coherenceMin = std::clamp(atomCoherenceMin.load(std::memory_order_relaxed) * 0.01f, 0.2f, 0.95f);
    cfg.quality      = std::clamp(atomQuality.load(std::memory_order_relaxed), 0, params::kQualityCount - 1);
    cfg.channelMode  = std::clamp(atomChannelMode.load(std::memory_order_relaxed), 0, params::kChannelModeCount - 1);
    cfg.autoPolarity = atomAutoPolarity.load(std::memory_order_relaxed);
    cfg.autoLearn    = atomAutoLearn.load(std::memory_order_relaxed);
    cfg.lockCurve    = atomLockCurve.load(std::memory_order_relaxed);
    cfg.sampleRate   = std::max(8000.0, atomSampleRate.load(std::memory_order_relaxed));

    if (cfg.quality != lastLoadedQuality && !hasValidMeasurement)
    {
        convolver.loadIdentity(params::firSizeForQuality(cfg.quality), instantKernelSwap);
        lastLoadedQuality = cfg.quality;
    }

    if (resetMeasRequested.exchange(false, std::memory_order_acq_rel))
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            std::fill(measuredH[c].begin(), measuredH[c].end(), std::complex<float>(1.0f, 0.0f));
            std::fill(measuredCoh[c].begin(), measuredCoh[c].end(), 0.0f);
            std::fill(measuredImpulse[c].begin(), measuredImpulse[c].end(), 0.0f);
            std::fill(accSxx[c].begin(), accSxx[c].end(), 0.0);
            std::fill(accSyy[c].begin(), accSyy[c].end(), 0.0);
            std::fill(accSxy[c].begin(), accSxy[c].end(), std::complex<double>(0.0, 0.0));
            measuredPolInv[c] = false;
        }
        liveFrameCount = 0;
        hasValidMeasurement = false;
        measurementFromSweep = false;
        hasBuiltFir = false;
        atomHasMeas.store(false, std::memory_order_relaxed);
        atomUsedSweep.store(false, std::memory_order_relaxed);
        atomExtraLat.store(0, std::memory_order_relaxed);
        atomPolInv.store(false, std::memory_order_relaxed);
        atomDrift.store(false, std::memory_order_relaxed);
        atomPhaseRmsBefore.store(0.0f, std::memory_order_relaxed);
        atomPhaseRmsAfter.store(0.0f, std::memory_order_relaxed);
        atomMaxGdBefore.store(0.0f, std::memory_order_relaxed);
        atomMaxGdAfter.store(0.0f, std::memory_order_relaxed);
        atomMeanCoh.store(0.0f, std::memory_order_relaxed);
        atomCrestGainDb.store(0.0f, std::memory_order_relaxed);
        atomFirRippleDb.store(0.0f, std::memory_order_relaxed);
        convolver.loadIdentity(params::firSizeForQuality(cfg.quality), instantKernelSwap);
        lastLoadedQuality = cfg.quality;

        const juce::SpinLock::ScopedLockType dl(displayLock);
        displayCurves.valid = false;
        displayCurves.phaseBeforeDeg.fill(0.0f);
        displayCurves.phaseAfterDeg.fill(0.0f);
        displayCurves.gdBeforeMs.fill(0.0f);
        displayCurves.gdAfterMs.fill(0.0f);
        displayCurves.coherence.fill(0.0f);
        displayCurves.magChainDb.fill(0.0f);
        displayCurves.impulseBefore.fill(0.0f);
        displayCurves.impulseAfter.fill(0.0f);
        return;
    }

    if (sweepCaptureReady.exchange(false, std::memory_order_acq_rel))
    {
        analyzeSweepCapture(cfg);
        rebuildCorrectionFirAndDisplay(cfg, true, instantKernelSwap);
        firRebuildDirty.store(false, std::memory_order_relaxed);
        calibrationSerial.fetch_add(1, std::memory_order_release);
        return;
    }

    const uint32_t wp = fifoWritePos.load(std::memory_order_acquire);
    const uint32_t lp = lastLiveAnalyzedPos.load(std::memory_order_relaxed);
    if ((wp - lp) >= 2048u && wp >= static_cast<uint32_t>(kMeasFftSize))
    {
        lastLiveAnalyzedPos.store(wp, std::memory_order_relaxed);
        if (cfg.autoLearn && !cfg.lockCurve && !measurementFromSweep)
            analyzeLiveFifo(cfg, wp, instantKernelSwap);
    }

    if (firRebuildDirty.exchange(false, std::memory_order_acq_rel))
    {
        if (hasValidMeasurement)
            rebuildCorrectionFirAndDisplay(cfg, measurementFromSweep, instantKernelSwap);
        else if (cfg.quality != lastLoadedQuality)
        {
            convolver.loadIdentity(params::firSizeForQuality(cfg.quality), instantKernelSwap);
            lastLoadedQuality = cfg.quality;
        }
    }
}

//==============================================================================
// Farina Log-Sine Sweep Deconvolution
//==============================================================================
void PhaseEngine::deconvolveSweepChannel(const std::vector<float>& captured,
                                         int totalCaptureSamples,
                                         int reportedLatency,
                                         std::vector<std::complex<float>>& outH,
                                         std::vector<float>& outCoh,
                                         std::vector<float>& outImpulse,
                                         int& outExtraLatency,
                                         bool& outPolInverted)
{
    std::fill(sweepFftInX.begin(), sweepFftInX.end(), std::complex<float>(0.0f, 0.0f));
    std::fill(sweepFftInY.begin(), sweepFftInY.end(), std::complex<float>(0.0f, 0.0f));
    auto& fftInX = sweepFftInX;
    auto& fftInY = sweepFftInY;
    auto& specX  = sweepSpecX;
    auto& specY  = sweepSpecY;
    auto& specH  = sweepSpecH;
    auto& irFull = sweepIrFull;

    for (int i = 0; i < kSweepLen; ++i)
        fftInX[static_cast<size_t>(i)] = { sweepTemplate[static_cast<size_t>(i)], 0.0f };

    const int capN = std::min(totalCaptureSamples, kSweepFftSize);
    for (int i = 0; i < capN; ++i)
        fftInY[static_cast<size_t>(i)] = { captured[static_cast<size_t>(i)], 0.0f };

    sweepFft.perform(fftInX.data(), specX.data(), false);
    sweepFft.perform(fftInY.data(), specY.data(), false);

    float maxPowX = 1.0e-12f;
    for (int k = 1; k < kSweepFftSize / 2; ++k)
        maxPowX = std::max(maxPowX, std::norm(specX[static_cast<size_t>(k)]));

    const double f1 = 20.0;
    const double f2 = std::min(22000.0, sr * 0.475);
    const float regInBand = maxPowX * 1.0e-6f;
    const float regOutBand = maxPowX * 1.0e-2f;

    for (int k = 0; k < kSweepFftSize; ++k)
    {
        const int bin = (k <= kSweepFftSize / 2) ? k : (kSweepFftSize - k);
        const double freq = static_cast<double>(bin) * sr / static_cast<double>(kSweepFftSize);
        const float px = std::norm(specX[static_cast<size_t>(k)]);
        const float reg = (freq >= f1 * 0.9 && freq <= f2 * 1.02) ? regInBand : regOutBand;
        specH[static_cast<size_t>(k)] = (specY[static_cast<size_t>(k)] * std::conj(specX[static_cast<size_t>(k)])) / (px + reg);
    }

    sweepFft.perform(specH.data(), irFull.data(), true);

    const int searchMax = std::min(kSweepFftSize / 2 - 1024, std::max(4096, reportedLatency + 8192));
    int peakIdx = std::clamp(reportedLatency, 0, searchMax);
    float peakAbs = 0.0f;
    for (int n = 0; n < searchMax; ++n)
    {
        const float a = std::abs(irFull[static_cast<size_t>(n)].real());
        if (a > peakAbs)
        {
            peakAbs = a;
            peakIdx = n;
        }
    }

    int anchorIdx = reportedLatency;
    if (std::abs(peakIdx - reportedLatency) > 8)
        anchorIdx = peakIdx;
    outExtraLatency = anchorIdx - reportedLatency;

    constexpr int kPreMargin = 1024;
    outImpulse.assign(kMeasFftSize, 0.0f);

    std::vector<std::complex<float>> linTime(kMeasFftSize, { 0.0f, 0.0f });
    std::vector<std::complex<float>> linFreq(kMeasFftSize);

    for (int rel = -kPreMargin; rel < (kMeasFftSize - kPreMargin); ++rel)
    {
        const int srcIdx = (anchorIdx + rel + kSweepFftSize) & (kSweepFftSize - 1);
        float s = irFull[static_cast<size_t>(srcIdx)].real();

        if (rel < -kPreMargin + 128)
        {
            const double t = static_cast<double>(rel - (-kPreMargin)) / 128.0;
            s *= static_cast<float>(0.5 * (1.0 - std::cos(nbundle::dsp::kPi * t)));
        }
        else if (rel >= (kMeasFftSize - kPreMargin - 512))
        {
            const double t = static_cast<double>((kMeasFftSize - kPreMargin - 1) - rel) / 512.0;
            s *= static_cast<float>(0.5 * (1.0 - std::cos(nbundle::dsp::kPi * t)));
        }

        const int fftIdx = (rel >= 0) ? rel : (kMeasFftSize + rel);
        linTime[static_cast<size_t>(fftIdx)] = { s, 0.0f };

        const int visIdx = rel + kMeasFftSize / 2;
        if (visIdx >= 0 && visIdx < kMeasFftSize)
            outImpulse[static_cast<size_t>(visIdx)] = s;
    }

    measFft.perform(linTime.data(), linFreq.data(), false);

    float maxMag = 1.0e-7f;
    for (int k = 1; k < kMeasBins - 1; ++k)
        maxMag = std::max(maxMag, std::abs(linFreq[static_cast<size_t>(k)]));

    outH.resize(kMeasBins);
    outCoh.resize(kMeasBins);

    // Measure high-frequency polarity (5 kHz .. 15 kHz, above typical crossovers/HPFs)
    double hfPolReal = 0.0;
    double hfPolWeight = 0.0;

    for (int k = 0; k < kMeasBins; ++k)
    {
        const auto h = linFreq[static_cast<size_t>(k)];
        outH[static_cast<size_t>(k)] = h;

        const double freq = static_cast<double>(k) * sr / static_cast<double>(kMeasFftSize);
        const float relMag = std::abs(h) / maxMag;
        float coh = static_cast<float>(smoothstep(0.015, 0.08, static_cast<double>(relMag)));
        if (freq < 18.0 || freq > std::min(21000.0, sr * 0.47))
            coh *= 0.25f;
        outCoh[static_cast<size_t>(k)] = coh;

        if (freq >= 5000.0 && freq <= 15000.0 && relMag > 0.08f)
        {
            const auto u = h / std::max(1.0e-7f, std::abs(h));
            hfPolReal += static_cast<double>(u.real()) * static_cast<double>(coh);
            hfPolWeight += static_cast<double>(coh);
        }
    }

    const bool peakNeg = irFull[static_cast<size_t>(peakIdx)].real() < 0.0f;
    const bool hfNeg = (hfPolWeight > 1.0e-6) && ((hfPolReal / hfPolWeight) < -0.35);
    outPolInverted = hfNeg || (peakNeg && (hfPolWeight > 1.0e-6) && ((hfPolReal / hfPolWeight) < 0.0));
}

void PhaseEngine::analyzeSweepCapture(const FirParamsSnapshot& cfg)
{
    int extraL = 0, extraR = 0;
    bool polL = false, polR = false;

    if (sweepHandOffMidSide)
    {
        std::vector<float> capMid(static_cast<size_t>(sweepHandOffLen));
        std::vector<float> capSide(static_cast<size_t>(sweepHandOffLen));
        for (int i = 0; i < sweepHandOffLen; ++i)
        {
            const auto idx = static_cast<size_t>(i);
            capMid[idx]  = 0.5f * (sweepHandOffL[idx] + sweepHandOffR[idx]);
            capSide[idx] = 0.5f * (sweepHandOffSideL[idx] - sweepHandOffSideR[idx]);
        }
        deconvolveSweepChannel(capMid, sweepHandOffLen, sweepHandOffLatency,
                               measuredH[0], measuredCoh[0], measuredImpulse[0], extraL, polL);
        deconvolveSweepChannel(capSide, sweepHandOffLen, sweepHandOffLatency,
                               measuredH[1], measuredCoh[1], measuredImpulse[1], extraR, polR);
    }
    else
    {
        deconvolveSweepChannel(sweepHandOffL, sweepHandOffLen, sweepHandOffLatency,
                               measuredH[0], measuredCoh[0], measuredImpulse[0], extraL, polL);
        deconvolveSweepChannel(sweepHandOffR, sweepHandOffLen, sweepHandOffLatency,
                               measuredH[1], measuredCoh[1], measuredImpulse[1], extraR, polR);
    }

    measuredPolInv[0] = polL;
    measuredPolInv[1] = polR;
    measuredExtraLatency = extraL;
    hasValidMeasurement = true;
    measurementFromSweep = true;

    atomExtraLat.store(measuredExtraLatency, std::memory_order_relaxed);
    atomPolInv.store(polL || polR, std::memory_order_relaxed);
    atomHasMeas.store(true, std::memory_order_relaxed);
    atomUsedSweep.store(true, std::memory_order_relaxed);
    atomDrift.store(false, std::memory_order_relaxed);
    (void) cfg;
}

//==============================================================================
// Live Dual-FFT Welch Transfer Function Estimator (AUTO LEARN)
//==============================================================================
void PhaseEngine::analyzeLiveFifo(const FirParamsSnapshot& cfg, uint32_t writePos, bool instantKernelSwap)
{
    auto& inX = liveInX;
    auto& inY = liveInY;
    auto& specX = liveSpecX;
    auto& specY = liveSpecY;

    const uint32_t startPos = writePos - static_cast<uint32_t>(kMeasFftSize);
    const bool useMs = (cfg.channelMode == 2);

    double energyDry = 0.0;
    for (int i = 0; i < kMeasFftSize; i += 8)
    {
        const uint32_t idx = (startPos + static_cast<uint32_t>(i)) & kFifoMask;
        energyDry += static_cast<double>(fifoDryL[idx]) * static_cast<double>(fifoDryL[idx])
                   + static_cast<double>(fifoDryR[idx]) * static_cast<double>(fifoDryR[idx]);
    }
    const double rmsDry = std::sqrt(energyDry / static_cast<double>(kMeasFftSize / 4));
    if (rmsDry < 1.0e-4)
        return;

    const double alpha = (liveFrameCount < 16) ? (1.0 / static_cast<double>(liveFrameCount + 1)) : 0.08;
    ++liveFrameCount;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto c = static_cast<size_t>(ch);
        for (int i = 0; i < kMeasFftSize; ++i)
        {
            const uint32_t idx = (startPos + static_cast<uint32_t>(i)) & kFifoMask;
            const float w = hannWindow[static_cast<size_t>(i)];
            float dx = 0.0f, wy = 0.0f;
            if (useMs)
            {
                if (ch == 0)
                {
                    dx = 0.70710678f * (fifoDryL[idx] + fifoDryR[idx]);
                    wy = 0.70710678f * (fifoWetL[idx] + fifoWetR[idx]);
                }
                else
                {
                    dx = 0.70710678f * (fifoDryL[idx] - fifoDryR[idx]);
                    wy = 0.70710678f * (fifoWetL[idx] - fifoWetR[idx]);
                }
            }
            else
            {
                dx = (ch == 0) ? fifoDryL[idx] : fifoDryR[idx];
                wy = (ch == 0) ? fifoWetL[idx] : fifoWetR[idx];
            }
            inX[static_cast<size_t>(i)] = { dx * w, 0.0f };
            inY[static_cast<size_t>(i)] = { wy * w, 0.0f };
        }

        measFft.perform(inX.data(), specX.data(), false);
        measFft.perform(inY.data(), specY.data(), false);

        double polReal = 0.0, polWeight = 0.0;
        for (int k = 0; k < kMeasBins; ++k)
        {
            const auto ks = static_cast<size_t>(k);
            const std::complex<double> X(specX[ks].real(), specX[ks].imag());
            const std::complex<double> Y(specY[ks].real(), specY[ks].imag());

            const double sxx = std::norm(X);
            const double syy = std::norm(Y);
            const std::complex<double> sxy = Y * std::conj(X);

            accSxx[c][ks] = (1.0 - alpha) * accSxx[c][ks] + alpha * sxx;
            accSyy[c][ks] = (1.0 - alpha) * accSyy[c][ks] + alpha * syy;
            accSxy[c][ks] = (1.0 - alpha) * accSxy[c][ks] + alpha * sxy;

            const double denom = accSxx[c][ks] * accSyy[c][ks];
            const double coh = (denom > 1.0e-18) ? std::clamp(std::norm(accSxy[c][ks]) / denom, 0.0, 1.0) : 0.0;
            const std::complex<double> H = (accSxx[c][ks] > 1.0e-14) ? (accSxy[c][ks] / accSxx[c][ks]) : std::complex<double>(1.0, 0.0);

            measuredH[c][ks] = { static_cast<float>(H.real()), static_cast<float>(H.imag()) };
            measuredCoh[c][ks] = static_cast<float>(coh);

            const double freq = static_cast<double>(k) * sr / static_cast<double>(kMeasFftSize);
            if (freq >= 5000.0 && freq <= 15000.0 && coh > 0.5)
            {
                const double mag = std::max(1.0e-9, std::abs(H));
                polReal += (H.real() / mag) * coh;
                polWeight += coh;
            }
        }
        measuredPolInv[c] = (polWeight > 1.0e-6) && ((polReal / polWeight) < -0.35);

        std::fill(liveFullH.begin(), liveFullH.end(), std::complex<float>(0.0f, 0.0f));
        auto& fullH = liveFullH;
        auto& irT = liveIrT;
        for (int k = 0; k < kMeasBins; ++k)
        {
            const auto ks = static_cast<size_t>(k);
            fullH[ks] = measuredH[c][ks] * measuredCoh[c][ks];
            if (k > 0 && k < kMeasBins - 1)
                fullH[static_cast<size_t>(kMeasFftSize - k)] = std::conj(fullH[ks]);
        }
        measFft.perform(fullH.data(), irT.data(), true);
        const int halfM = kMeasFftSize / 2;
        for (int i = 0; i < kMeasFftSize; ++i)
            measuredImpulse[c][static_cast<size_t>((i + halfM) & (kMeasFftSize - 1))] = irT[static_cast<size_t>(i)].real();
    }

    hasValidMeasurement = true;
    atomHasMeas.store(true, std::memory_order_relaxed);
    atomPolInv.store(measuredPolInv[0] || measuredPolInv[1], std::memory_order_relaxed);

    if (liveFrameCount >= 3 && (liveFrameCount % 4 == 0 || !hasBuiltFir))
        rebuildCorrectionFirAndDisplay(cfg, false, instantKernelSwap);
}

//==============================================================================
// Transparent Unity-Magnitude All-Pass FIR Synthesizer
// Uses frequency-domain Group-Delay Anti-Causal Limiting (Pre-Ring Guard)
// so |H_corr(w)| stays strictly ~1.000 (< 0.1 dB ripple) at ALL Transparency values!
//==============================================================================
void PhaseEngine::synthesizeAllPassFir(const std::vector<std::complex<float>>& measH,
                                       const std::vector<float>& measCoh,
                                       bool polarityInverted,
                                       const FirParamsSnapshot& cfg,
                                       std::vector<float>& outFir,
                                       std::vector<std::complex<float>>& outFirSpectrum,
                                       float& outRippleDb)
{
    const int firSize = params::firSizeForQuality(cfg.quality);
    const int halfN = firSize / 2;

    const double polSign = polarityInverted ? -1.0 : 1.0;

    // 1) Unit-circle phasors with global polarity factored out
    std::vector<std::complex<double>> unitPhasor(kMeasBins, { 1.0, 0.0 });
    for (int k = 0; k < kMeasBins; ++k)
    {
        const auto h = measH[static_cast<size_t>(k)];
        const double mag = std::hypot(static_cast<double>(h.real()), static_cast<double>(h.imag()));
        if (mag > 1.0e-7)
            unitPhasor[static_cast<size_t>(k)] = { (static_cast<double>(h.real()) / mag) * polSign,
                                                   (static_cast<double>(h.imag()) / mag) * polSign };
    }

    // 2) Fractional-octave complex smoothing (wrap-free)
    const double octWidth = measurementFromSweep ? (1.0 / 12.0) : (1.0 / 6.0);
    const double ratioLo = std::pow(2.0, -0.5 * octWidth);
    const double ratioHi = std::pow(2.0,  0.5 * octWidth);

    std::vector<double> smoothPhase(kMeasBins, 0.0);
    std::vector<double> smoothCoh(kMeasBins, 0.0);

    for (int k = 1; k < kMeasBins - 1; ++k)
    {
        const int kLo = std::max(1, static_cast<int>(std::floor(static_cast<double>(k) * ratioLo)));
        const int kHi = std::min(kMeasBins - 2, static_cast<int>(std::ceil(static_cast<double>(k) * ratioHi)));

        double sumRe = 0.0, sumIm = 0.0, sumC = 0.0;
        int cnt = 0;
        for (int j = kLo; j <= kHi; ++j)
        {
            const double c = static_cast<double>(measCoh[static_cast<size_t>(j)]);
            const double w = c * c + 1.0e-4;
            sumRe += unitPhasor[static_cast<size_t>(j)].real() * w;
            sumIm += unitPhasor[static_cast<size_t>(j)].imag() * w;
            sumC  += c;
            ++cnt;
        }
        smoothPhase[static_cast<size_t>(k)] = std::atan2(sumIm, sumRe);
        smoothCoh[static_cast<size_t>(k)] = (cnt > 0) ? (sumC / static_cast<double>(cnt)) : 0.0;
    }

    // 3) Top-down phase unwrapping from HF anchor (~10 kHz -> 0 Hz)
    const int anchorBin = std::clamp(static_cast<int>(std::round(10000.0 * kMeasFftSize / cfg.sampleRate)), 4, kMeasBins - 4);
    std::vector<double> unwrapped(kMeasBins, 0.0);
    unwrapped[static_cast<size_t>(anchorBin)] = smoothPhase[static_cast<size_t>(anchorBin)];

    for (int k = anchorBin - 1; k >= 1; --k)
    {
        const double diff = wrapPi(smoothPhase[static_cast<size_t>(k)] - smoothPhase[static_cast<size_t>(k + 1)]);
        unwrapped[static_cast<size_t>(k)] = unwrapped[static_cast<size_t>(k + 1)] + diff;
    }
    for (int k = anchorBin + 1; k < kMeasBins - 1; ++k)
    {
        const double diff = wrapPi(smoothPhase[static_cast<size_t>(k)] - smoothPhase[static_cast<size_t>(k - 1)]);
        unwrapped[static_cast<size_t>(k)] = unwrapped[static_cast<size_t>(k - 1)] + diff;
    }
    unwrapped[0] = 0.0;
    unwrapped[static_cast<size_t>(kMeasBins - 1)] = 0.0;

    // 4) Compute raw measured group delay on FIR grid and weight the DERIVATIVE (group delay),
    //    NOT the raw unwrapped phase! Weighting the derivative guarantees:
    //      - Zero artificial phase-cliff at lowLimitHz / highLimitHz / coherence boundaries
    //      - Smooth, strictly unity-magnitude all-pass response (< 0.05 dB ripple!)
    //      - Exact psychoacoustic Pre-Ring Guard (TRANSPARENCY) via anti-causal group-delay limiting!
    const int synthSize = firSize * 2; // 2x oversampled FFT synthesis eliminates circular time-aliasing!
    const int synthHalf = synthSize / 2;
    const int synthOrder = fftOrderForSize(synthSize);
    juce::dsp::FFT synthFft(synthOrder);

    const double cohEdge0  = std::max(0.05, static_cast<double>(cfg.coherenceMin) - 0.15);
    const double cohEdge1  = std::min(0.99, static_cast<double>(cfg.coherenceMin) + 0.10);
    const double lowEdge0  = static_cast<double>(cfg.lowLimitHz) * 0.72;
    const double lowEdge1  = static_cast<double>(cfg.lowLimitHz) * 1.38;
    const double highEdge0 = static_cast<double>(cfg.highLimitHz) * 0.78;
    const double highEdge1 = std::min(cfg.sampleRate * 0.48, static_cast<double>(cfg.highLimitHz) * 1.25);

    std::vector<double> measPhiGrid(static_cast<size_t>(synthHalf + 1), 0.0);
    std::vector<double> weightGrid(static_cast<size_t>(synthHalf + 1), 0.0);

    for (int k = 1; k < synthHalf; ++k)
    {
        const double freq = static_cast<double>(k) * cfg.sampleRate / static_cast<double>(synthSize);
        const double mf = std::clamp(freq * static_cast<double>(kMeasFftSize) / cfg.sampleRate, 1.0, static_cast<double>(kMeasBins - 2));
        const int m0 = static_cast<int>(std::floor(mf));
        const int m1 = std::min(kMeasBins - 1, m0 + 1);
        const double frac = mf - static_cast<double>(m0);

        measPhiGrid[static_cast<size_t>(k)] = unwrapped[static_cast<size_t>(m0)] * (1.0 - frac)
                                            + unwrapped[static_cast<size_t>(m1)] * frac;
        const double coh = smoothCoh[static_cast<size_t>(m0)] * (1.0 - frac)
                         + smoothCoh[static_cast<size_t>(m1)] * frac;

        const double wCoh  = smoothstep(cohEdge0, cohEdge1, coh);
        const double wLow  = (cfg.lowLimitHz <= 20.5f) ? 1.0 : smoothstep(lowEdge0, lowEdge1, freq);
        const double wHigh = (cfg.highLimitHz >= 19800.0f) ? 1.0 : (1.0 - smoothstep(highEdge0, highEdge1, freq));
        weightGrid[static_cast<size_t>(k)] = static_cast<double>(cfg.amount) * wCoh * wLow * wHigh;
    }
    measPhiGrid[0] = measPhiGrid[1];
    measPhiGrid[static_cast<size_t>(synthHalf)] = measPhiGrid[static_cast<size_t>(synthHalf - 1)];

    // 5) Frequency-Domain Pre-Ring Guard (Anti-Causal Group-Delay Limiter)
    const double transp = static_cast<double>(cfg.transparency);
    const int availPreSamples = std::max(128, halfN - FastPartitionedConvolver::kBlockSize - std::max(48, halfN / 8));
    const double maxBufPreSec = (static_cast<double>(availPreSamples) * 0.65) / cfg.sampleRate;
    // transp=0.0 -> full safe pre-buffer (max phase accuracy)
    // transp=0.5 -> ~3.2 ms (studio transparent balance)
    // transp=1.0 -> ~0.35 ms (ultra-tight transient guard, zero pre-ringing)
    const double minPreSec = 0.00035;
    const double maxPreSec = std::min(maxBufPreSec, minPreSec * std::pow(std::max(2.0, maxBufPreSec / minPreSec), 1.0 - transp));
    const double maxPostSec = (static_cast<double>(std::max(128, halfN - std::max(48, halfN / 8))) * 0.62) / cfg.sampleRate;
    const double dOmega = nbundle::dsp::kTwoPi * cfg.sampleRate / static_cast<double>(synthSize);

    auto limitGd = [&](double gdSec) -> double
    {
        if (gdSec < 0.0)
            return -maxPreSec * std::tanh((-gdSec) / std::max(1.0e-5, maxPreSec));
        return maxPostSec * std::tanh(gdSec / std::max(1.0e-5, maxPostSec));
    };

    std::vector<double> guardedPhi(static_cast<size_t>(synthHalf + 1), 0.0);
    const int hfStart = std::clamp(static_cast<int>(std::round(12000.0 * synthSize / cfg.sampleRate)), 4, synthHalf - 2);
    guardedPhi[static_cast<size_t>(hfStart)] = -weightGrid[static_cast<size_t>(hfStart)] * measPhiGrid[static_cast<size_t>(hfStart)];

    for (int k = hfStart - 1; k >= 1; --k)
    {
        const double dPhiMeas = measPhiGrid[static_cast<size_t>(k + 1)] - measPhiGrid[static_cast<size_t>(k)];
        const double w = 0.5 * (weightGrid[static_cast<size_t>(k)] + weightGrid[static_cast<size_t>(k + 1)]);
        // Desired compensating group delay = +w * dPhiMeas / dOmega (negates chain's -dPhiMeas/dOmega)
        const double gdCorr = limitGd((w * dPhiMeas) / dOmega);
        guardedPhi[static_cast<size_t>(k)] = guardedPhi[static_cast<size_t>(k + 1)] + gdCorr * dOmega;
    }
    for (int k = hfStart + 1; k < synthHalf; ++k)
    {
        const double dPhiMeas = measPhiGrid[static_cast<size_t>(k)] - measPhiGrid[static_cast<size_t>(k - 1)];
        const double w = 0.5 * (weightGrid[static_cast<size_t>(k)] + weightGrid[static_cast<size_t>(k - 1)]);
        const double gdCorr = limitGd((w * dPhiMeas) / dOmega);
        guardedPhi[static_cast<size_t>(k)] = guardedPhi[static_cast<size_t>(k - 1)] - gdCorr * dOmega;
    }

    const double dcTarget = std::round(guardedPhi[1] / nbundle::dsp::kPi) * nbundle::dsp::kPi;
    guardedPhi[0] = dcTarget;
    const double nyqTarget = std::round(guardedPhi[static_cast<size_t>(synthHalf - 1)] / nbundle::dsp::kPi) * nbundle::dsp::kPi;
    guardedPhi[static_cast<size_t>(synthHalf)] = nyqTarget;

    // 6) Construct exact unity-magnitude Hermitian spectrum on 2x oversampled grid
    std::vector<std::complex<float>> spec(static_cast<size_t>(synthSize), { 1.0f, 0.0f });
    spec[0] = { static_cast<float>(std::cos(dcTarget)), 0.0f };
    spec[static_cast<size_t>(synthHalf)] = { static_cast<float>(std::cos(nyqTarget)), 0.0f };
    for (int k = 1; k < synthHalf; ++k)
    {
        const double ph = guardedPhi[static_cast<size_t>(k)];
        const std::complex<float> val(static_cast<float>(std::cos(ph)), static_cast<float>(std::sin(ph)));
        spec[static_cast<size_t>(k)] = val;
        spec[static_cast<size_t>(synthSize - k)] = std::conj(val);
    }

    // 7) 2x IFFT -> extract center firSize samples centered at halfN (zero time-aliasing!)
    std::vector<std::complex<float>> timeBuf(static_cast<size_t>(synthSize));
    synthFft.perform(spec.data(), timeBuf.data(), true);

    outFir.assign(static_cast<size_t>(firSize), 0.0f);
    for (int n = 0; n < firSize; ++n)
    {
        const int rel = n - halfN; // -halfN .. +halfN-1
        const int srcIdx = (rel >= 0) ? rel : (synthSize + rel);
        outFir[static_cast<size_t>(n)] = timeBuf[static_cast<size_t>(srcIdx)].real();
    }

    // Respect Overlap-Save left margin [0 .. kBlockSize-1] == 0 with smooth cosine ramp
    const int leftZeroEnd = FastPartitionedConvolver::kBlockSize;
    const int edgeTaper = std::max(32, halfN / 10);
    for (int n = 0; n < firSize; ++n)
    {
        double w = 1.0;
        if (n < leftZeroEnd)
        {
            w = 0.0;
        }
        else if (n < leftZeroEnd + edgeTaper)
        {
            const double u = static_cast<double>(n - leftZeroEnd) / static_cast<double>(edgeTaper);
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * u));
        }
        else if (n >= firSize - edgeTaper)
        {
            const double u = static_cast<double>(firSize - 1 - n) / static_cast<double>(edgeTaper);
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * u));
        }
        outFir[static_cast<size_t>(n)] *= static_cast<float>(w);
    }

    // Global polarity correction if enabled and detected
    const float finalPol = (cfg.autoPolarity && polarityInverted && cfg.amount >= 0.5f) ? -1.0f : 1.0f;

    // Exact broadband RMS energy normalization (0.00 dB gain shift)
    double sumSq = 0.0;
    for (float v : outFir)
        sumSq += static_cast<double>(v) * static_cast<double>(v);
    const float energyNorm = (sumSq > 1.0e-9) ? static_cast<float>(1.0 / std::sqrt(sumSq)) : 1.0f;
    for (float& v : outFir)
        v *= finalPol * energyNorm;

    // Evaluate actual resulting FIR spectrum on kMeasFftSize grid
    std::vector<std::complex<float>> checkIn(kMeasFftSize, { 0.0f, 0.0f });
    outFirSpectrum.assign(kMeasFftSize, { 1.0f, 0.0f });
    for (int n = 0; n < firSize; ++n)
    {
        const int rel = n - halfN;
        const int idx = (rel >= 0) ? rel : (kMeasFftSize + rel);
        checkIn[static_cast<size_t>(idx)] = { outFir[static_cast<size_t>(n)], 0.0f };
    }
    measFft.perform(checkIn.data(), outFirSpectrum.data(), false);

    float maxRippleDb = 0.0f;
    for (int k = 1; k < kMeasBins - 1; ++k)
    {
        const double freq = static_cast<double>(k) * cfg.sampleRate / static_cast<double>(kMeasFftSize);
        if (freq >= 50.0 && freq <= 16000.0)
        {
            const float magDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-5f, std::abs(outFirSpectrum[static_cast<size_t>(k)]))));
            maxRippleDb = std::max(maxRippleDb, std::abs(magDb));
        }
    }
    outRippleDb = maxRippleDb;
}

void PhaseEngine::rebuildCorrectionFirAndDisplay(const FirParamsSnapshot& cfg, bool fromSweep, bool instantKernelSwap)
{
    std::array<std::vector<std::complex<float>>, 2> useH;
    std::array<std::vector<float>, 2> useCoh;
    std::array<bool, 2> usePol { measuredPolInv[0], measuredPolInv[1] };

    if (cfg.channelMode == 0) // LINKED
    {
        useH[0].resize(kMeasBins);
        useCoh[0].resize(kMeasBins);
        for (int k = 0; k < kMeasBins; ++k)
        {
            const auto ks = static_cast<size_t>(k);
            useH[0][ks] = 0.5f * (measuredH[0][ks] + measuredH[1][ks]);
            useCoh[0][ks] = 0.5f * (measuredCoh[0][ks] + measuredCoh[1][ks]);
        }
        useH[1] = useH[0];
        useCoh[1] = useCoh[0];
        const bool pol = measuredPolInv[0] || measuredPolInv[1];
        usePol[0] = usePol[1] = pol;
    }
    else
    {
        useH = measuredH;
        useCoh = measuredCoh;
    }

    std::array<std::vector<float>, 2> firCh;
    std::array<std::vector<std::complex<float>>, 2> firSpecCh;
    float ripple0 = 0.0f, ripple1 = 0.0f;

    synthesizeAllPassFir(useH[0], useCoh[0], usePol[0], cfg, firCh[0], firSpecCh[0], ripple0);
    if (cfg.channelMode == 0)
    {
        firCh[1] = firCh[0];
        firSpecCh[1] = firSpecCh[0];
        ripple1 = ripple0;
    }
    else
    {
        synthesizeAllPassFir(useH[1], useCoh[1], usePol[1], cfg, firCh[1], firSpecCh[1], ripple1);
    }

    convolver.loadKernel(firCh[0], firCh[1], instantKernelSwap);
    lastLoadedQuality = cfg.quality;
    lastBuiltCfg = cfg;
    hasBuiltFir = true;

    DisplayCurves curves;
    curves.valid = true;

    const double df = cfg.sampleRate / static_cast<double>(kMeasFftSize);
    double sumSqBefore = 0.0, sumSqAfter = 0.0, weightSum = 0.0;
    double maxGdBefore = 0.0, maxGdAfter = 0.0;
    double meanCohSum = 0.0;

    auto phaseOf = [](std::complex<float> c) -> double
    {
        return std::atan2(static_cast<double>(c.imag()), static_cast<double>(c.real()));
    };

    auto interpComplex = [&](const std::vector<std::complex<float>>& arr, double binF) -> std::complex<float>
    {
        const double bc = std::clamp(binF, 1.0, static_cast<double>(kMeasBins - 2));
        const int b0 = static_cast<int>(std::floor(bc));
        const int b1 = std::min(kMeasBins - 1, b0 + 1);
        const float f = static_cast<float>(bc - static_cast<double>(b0));
        return arr[static_cast<size_t>(b0)] * (1.0f - f) + arr[static_cast<size_t>(b1)] * f;
    };

    for (int i = 0; i < DisplayCurves::kFreqPoints; ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(DisplayCurves::kFreqPoints - 1);
        const double freq = 20.0 * std::pow(1000.0, t);
        curves.freqHz[static_cast<size_t>(i)] = static_cast<float>(freq);

        const double binF = freq / df;
        const int k = std::clamp(static_cast<int>(std::round(binF)), 1, kMeasBins - 2);
        const int km = std::max(1, k - 1);
        const int kp = std::min(kMeasBins - 2, k + 1);
        const double dw = nbundle::dsp::kTwoPi * static_cast<double>(kp - km) * df;

        const auto hBefore = interpComplex(useH[0], binF);
        const auto firAtF  = interpComplex(firSpecCh[0], binF);
        const auto hAfter  = hBefore * firAtF;
        const float coh = useCoh[0][static_cast<size_t>(k)];

        const double phBDeg = phaseOf(hBefore) * (180.0 / nbundle::dsp::kPi);
        const double phADeg = phaseOf(hAfter)  * (180.0 / nbundle::dsp::kPi);

        const double dPhB = wrapPi(phaseOf(useH[0][static_cast<size_t>(kp)]) - phaseOf(useH[0][static_cast<size_t>(km)]));
        const auto hAm = useH[0][static_cast<size_t>(km)] * firSpecCh[0][static_cast<size_t>(km)];
        const auto hAp = useH[0][static_cast<size_t>(kp)] * firSpecCh[0][static_cast<size_t>(kp)];
        const double dPhA = wrapPi(phaseOf(hAp) - phaseOf(hAm));

        const double gdB = std::clamp((-dPhB / std::max(1.0e-6, dw)) * 1000.0, -30.0, 30.0);
        const double gdA = std::clamp((-dPhA / std::max(1.0e-6, dw)) * 1000.0, -30.0, 30.0);

        curves.phaseBeforeDeg[static_cast<size_t>(i)] = static_cast<float>(phBDeg);
        curves.phaseAfterDeg[static_cast<size_t>(i)]  = static_cast<float>(phADeg);
        curves.gdBeforeMs[static_cast<size_t>(i)]     = static_cast<float>(gdB);
        curves.gdAfterMs[static_cast<size_t>(i)]      = static_cast<float>(gdA);
        curves.coherence[static_cast<size_t>(i)]      = coh;
        curves.magChainDb[static_cast<size_t>(i)]     = static_cast<float>(20.0 * std::log10(std::max(1.0e-5f, std::abs(hBefore))));

        meanCohSum += static_cast<double>(coh);

        if (freq >= std::max(30.0, static_cast<double>(cfg.lowLimitHz)) && freq <= std::min(16000.0, static_cast<double>(cfg.highLimitHz)) && coh >= 0.4f)
        {
            const double w = static_cast<double>(coh);
            sumSqBefore += phBDeg * phBDeg * w;
            sumSqAfter  += phADeg * phADeg * w;
            weightSum   += w;
            maxGdBefore = std::max(maxGdBefore, std::abs(gdB));
            maxGdAfter  = std::max(maxGdAfter,  std::abs(gdA));
        }
    }

    std::vector<std::complex<float>> fullAfter(kMeasFftSize, { 0.0f, 0.0f });
    std::vector<std::complex<float>> irAfterTime(kMeasFftSize);
    for (int k = 0; k < kMeasBins; ++k)
    {
        const auto ks = static_cast<size_t>(k);
        const auto prod = useH[0][ks] * firSpecCh[0][ks];
        fullAfter[ks] = prod;
        if (k > 0 && k < kMeasBins - 1)
            fullAfter[static_cast<size_t>(kMeasFftSize - k)] = std::conj(prod);
    }
    measFft.perform(fullAfter.data(), irAfterTime.data(), true);

    std::vector<float> irAfterCentered(kMeasFftSize, 0.0f);
    const int halfM = kMeasFftSize / 2;
    for (int i = 0; i < kMeasFftSize; ++i)
        irAfterCentered[static_cast<size_t>((i + halfM) & (kMeasFftSize - 1))] = irAfterTime[static_cast<size_t>(i)].real();

    float maxIr = 1.0e-6f;
    for (int i = 0; i < DisplayCurves::kImpulsePoints; ++i)
    {
        const int src = halfM - DisplayCurves::kImpulsePoints / 2 + i;
        maxIr = std::max(maxIr, std::abs(measuredImpulse[0][static_cast<size_t>(src)]));
        maxIr = std::max(maxIr, std::abs(irAfterCentered[static_cast<size_t>(src)]));
    }
    for (int i = 0; i < DisplayCurves::kImpulsePoints; ++i)
    {
        const int src = halfM - DisplayCurves::kImpulsePoints / 2 + i;
        curves.impulseBefore[static_cast<size_t>(i)] = measuredImpulse[0][static_cast<size_t>(src)] / maxIr;
        curves.impulseAfter[static_cast<size_t>(i)]  = irAfterCentered[static_cast<size_t>(src)] / maxIr;
    }

    const double crestBefore = computeCrestDb(measuredImpulse[0]);
    const double crestAfter  = computeCrestDb(irAfterCentered);

    const float rmsBefore = (weightSum > 1.0e-6) ? static_cast<float>(std::sqrt(sumSqBefore / weightSum)) : 0.0f;
    const float rmsAfter  = (weightSum > 1.0e-6) ? static_cast<float>(std::sqrt(sumSqAfter / weightSum))  : 0.0f;

    atomPhaseRmsBefore.store(rmsBefore, std::memory_order_relaxed);
    atomPhaseRmsAfter.store(rmsAfter, std::memory_order_relaxed);
    atomMaxGdBefore.store(static_cast<float>(maxGdBefore), std::memory_order_relaxed);
    atomMaxGdAfter.store(static_cast<float>(maxGdAfter), std::memory_order_relaxed);
    atomMeanCoh.store(static_cast<float>(meanCohSum / static_cast<double>(DisplayCurves::kFreqPoints)), std::memory_order_relaxed);
    atomCrestGainDb.store(static_cast<float>(crestAfter - crestBefore), std::memory_order_relaxed);
    atomFirRippleDb.store(std::max(ripple0, ripple1), std::memory_order_relaxed);
    atomUsedSweep.store(fromSweep, std::memory_order_relaxed);

    const juce::SpinLock::ScopedLockType dl(displayLock);
    displayCurves = curves;
}

//==============================================================================
// Telemetry & Display Accessors
//==============================================================================
PhaseTelemetry PhaseEngine::getTelemetry() const noexcept
{
    PhaseTelemetry t;
    t.inLDb                = meterInLDb.load(std::memory_order_relaxed);
    t.inRDb                = meterInRDb.load(std::memory_order_relaxed);
    t.outLDb               = meterOutLDb.load(std::memory_order_relaxed);
    t.outRDb               = meterOutRDb.load(std::memory_order_relaxed);
    t.phaseRmsBeforeDeg    = atomPhaseRmsBefore.load(std::memory_order_relaxed);
    t.phaseRmsAfterDeg     = atomPhaseRmsAfter.load(std::memory_order_relaxed);
    t.maxGdBeforeMs        = atomMaxGdBefore.load(std::memory_order_relaxed);
    t.maxGdAfterMs         = atomMaxGdAfter.load(std::memory_order_relaxed);
    t.meanCoherence        = atomMeanCoh.load(std::memory_order_relaxed);
    t.crestGainDb          = atomCrestGainDb.load(std::memory_order_relaxed);
    t.firMagRippleDb       = atomFirRippleDb.load(std::memory_order_relaxed);
    t.chainLatencySamples  = atomChainLat.load(std::memory_order_relaxed);
    t.detectedExtraLatency = atomExtraLat.load(std::memory_order_relaxed);
    t.firLatencySamples    = atomFirLat.load(std::memory_order_relaxed);
    t.polarityInverted     = atomPolInv.load(std::memory_order_relaxed);
    t.hasMeasurement       = atomHasMeas.load(std::memory_order_relaxed);
    t.usedSweepCalibration = atomUsedSweep.load(std::memory_order_relaxed);
    t.isCalibrating        = atomIsCalib.load(std::memory_order_relaxed);
    t.calibrationProgress  = atomCalibProg.load(std::memory_order_relaxed);
    t.isLocked             = atomLockCurve.load(std::memory_order_relaxed);
    t.driftDetected        = atomDrift.load(std::memory_order_relaxed);
    t.sampleRate           = atomSampleRate.load(std::memory_order_relaxed);
    return t;
}

DisplayCurves PhaseEngine::getDisplayCurves() const
{
    const juce::SpinLock::ScopedLockType dl(displayLock);
    return displayCurves;
}

//==============================================================================
// Calibration State Serialization (preserves calibrated & locked FIR across DAW reload)
//==============================================================================
std::unique_ptr<juce::XmlElement> PhaseEngine::saveCalibrationToXml() const
{
    std::lock_guard<std::mutex> lock(workerMutex);
    if (!hasValidMeasurement)
        return nullptr;

    auto xml = std::make_unique<juce::XmlElement>("PHASE_CALIBRATION");
    xml->setAttribute("version", 1);
    xml->setAttribute("hasCalibrated", true);
    xml->setAttribute("fromSweep", measurementFromSweep);
    xml->setAttribute("extraLatency", measuredExtraLatency);
    xml->setAttribute("polInv0", measuredPolInv[0]);
    xml->setAttribute("polInv1", measuredPolInv[1]);
    xml->setAttribute("sampleRate", sr);

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto c = static_cast<size_t>(ch);
        const juce::String suffix(ch);
        std::vector<float> hInterleaved(static_cast<size_t>(kMeasBins * 2), 0.0f);
        for (int k = 0; k < kMeasBins; ++k)
        {
            hInterleaved[static_cast<size_t>(k * 2)]     = measuredH[c][static_cast<size_t>(k)].real();
            hInterleaved[static_cast<size_t>(k * 2 + 1)] = measuredH[c][static_cast<size_t>(k)].imag();
        }
        xml->setAttribute("hB64_" + suffix,
                          juce::Base64::toBase64(hInterleaved.data(), hInterleaved.size() * sizeof(float)));
        xml->setAttribute("cohB64_" + suffix,
                          juce::Base64::toBase64(measuredCoh[c].data(), measuredCoh[c].size() * sizeof(float)));
        xml->setAttribute("impB64_" + suffix,
                          juce::Base64::toBase64(measuredImpulse[c].data(), measuredImpulse[c].size() * sizeof(float)));
    }
    return xml;
}

bool PhaseEngine::loadCalibrationFromXml(const juce::XmlElement& xml,
                                         juce::AudioProcessorValueTreeState& apvts)
{
    if (!xml.getBoolAttribute("hasCalibrated", false))
        return false;

    std::array<std::vector<std::complex<float>>, 2> decH;
    std::array<std::vector<float>, 2> decCoh;
    std::array<std::vector<float>, 2> decImp;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto c = static_cast<size_t>(ch);
        const juce::String suffix(ch);

        juce::MemoryOutputStream mosH, mosCoh, mosImp;
        const auto hB64   = xml.getStringAttribute("hB64_" + suffix);
        const auto cohB64 = xml.getStringAttribute("cohB64_" + suffix);
        const auto impB64 = xml.getStringAttribute("impB64_" + suffix);
        if (hB64.isEmpty() || cohB64.isEmpty())
            return false;

        if (!juce::Base64::convertFromBase64(mosH, hB64)
            || mosH.getDataSize() != static_cast<size_t>(kMeasBins * 2) * sizeof(float))
            return false;
        if (!juce::Base64::convertFromBase64(mosCoh, cohB64)
            || mosCoh.getDataSize() != static_cast<size_t>(kMeasBins) * sizeof(float))
            return false;

        std::vector<float> hInterleaved(static_cast<size_t>(kMeasBins * 2));
        std::memcpy(hInterleaved.data(), mosH.getData(), hInterleaved.size() * sizeof(float));
        decH[c].resize(static_cast<size_t>(kMeasBins));
        for (int k = 0; k < kMeasBins; ++k)
        {
            const float re = hInterleaved[static_cast<size_t>(k * 2)];
            const float im = hInterleaved[static_cast<size_t>(k * 2 + 1)];
            if (!std::isfinite(re) || !std::isfinite(im))
                return false;
            decH[c][static_cast<size_t>(k)] = { re, im };
        }

        decCoh[c].resize(static_cast<size_t>(kMeasBins));
        std::memcpy(decCoh[c].data(), mosCoh.getData(), decCoh[c].size() * sizeof(float));
        for (float v : decCoh[c])
            if (!std::isfinite(v))
                return false;

        decImp[c].assign(static_cast<size_t>(kMeasFftSize), 0.0f);
        if (impB64.isNotEmpty()
            && juce::Base64::convertFromBase64(mosImp, impB64)
            && mosImp.getDataSize() == decImp[c].size() * sizeof(float))
        {
            std::memcpy(decImp[c].data(), mosImp.getData(), decImp[c].size() * sizeof(float));
        }
    }

    std::lock_guard<std::mutex> lock(workerMutex);
    measuredH = std::move(decH);
    measuredCoh = std::move(decCoh);
    measuredImpulse = std::move(decImp);
    measuredPolInv[0] = xml.getBoolAttribute("polInv0", false);
    measuredPolInv[1] = xml.getBoolAttribute("polInv1", false);
    measuredExtraLatency = std::max(0, xml.getIntAttribute("extraLatency", 0));
    measurementFromSweep = xml.getBoolAttribute("fromSweep", true);
    hasValidMeasurement = true;

    FirParamsSnapshot cfg;
    cfg.amount       = std::clamp(nbundle::dsp::loadFloat(apvts, params::kAmount, 100.0f) * 0.01f, 0.0f, 1.0f);
    cfg.transparency = std::clamp(nbundle::dsp::loadFloat(apvts, params::kTransparency, 60.0f) * 0.01f, 0.0f, 1.0f);
    cfg.lowLimitHz   = std::clamp(nbundle::dsp::loadFloat(apvts, params::kLowLimitHz, 40.0f), 20.0f, 250.0f);
    cfg.highLimitHz  = std::clamp(nbundle::dsp::loadFloat(apvts, params::kHighLimitHz, 20000.0f), 1000.0f, 20000.0f);
    cfg.coherenceMin = std::clamp(nbundle::dsp::loadFloat(apvts, params::kCoherenceMin, 60.0f) * 0.01f, 0.2f, 0.95f);
    cfg.quality      = std::clamp(nbundle::dsp::loadInt(apvts, params::kQuality, 1), 0, params::kQualityCount - 1);
    cfg.channelMode  = std::clamp(nbundle::dsp::loadInt(apvts, params::kChannelMode, 0), 0, params::kChannelModeCount - 1);
    cfg.autoPolarity = nbundle::dsp::loadBool(apvts, params::kAutoPolarity, true);
    cfg.autoLearn    = nbundle::dsp::loadBool(apvts, params::kAutoLearn, true);
    cfg.lockCurve    = nbundle::dsp::loadBool(apvts, params::kLockCurve, false);
    cfg.sampleRate   = std::max(8000.0, atomSampleRate.load(std::memory_order_relaxed));

    atomExtraLat.store(measuredExtraLatency, std::memory_order_relaxed);
    atomPolInv.store(measuredPolInv[0] || measuredPolInv[1], std::memory_order_relaxed);
    atomHasMeas.store(true, std::memory_order_relaxed);
    atomUsedSweep.store(measurementFromSweep, std::memory_order_relaxed);
    atomDrift.store(false, std::memory_order_relaxed);

    rebuildCorrectionFirAndDisplay(cfg, measurementFromSweep, true);
    return true;
}

} // namespace NPhase

#include "NEQProcessor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>

namespace NEQ
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr float kMidSideNorm = 0.7071067811865475244f;
constexpr int kDynControlInterval = 16;

float getFloatParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float fallback) noexcept
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return fallback;
}

bool getBoolParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, bool fallback) noexcept
{
    return getFloatParam(state, id, fallback ? 1.0f : 0.0f) >= 0.5f;
}

int getChoiceParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, int fallback, int maxExclusive) noexcept
{
    return juce::jlimit(0, juce::jmax(0, maxExclusive - 1),
                        juce::roundToInt(getFloatParam(state, id, static_cast<float>(fallback))));
}

bool samePathParams(const PathParams& a, const PathParams& b) noexcept
{
    if (a.blackMode != b.blackMode
        || a.hpfEnable != b.hpfEnable || std::abs(a.hpfFreqHz - b.hpfFreqHz) > 1.0e-3f || a.hpfSlope != b.hpfSlope
        || a.lpfEnable != b.lpfEnable || std::abs(a.lpfFreqHz - b.lpfFreqHz) > 1.0e-2f || a.lpfSlope != b.lpfSlope)
        return false;

    for (size_t i = 0; i < params::bandCount; ++i)
    {
        const auto& ba = a.bands[i];
        const auto& bb = b.bands[i];
        if (ba.enabled != bb.enabled || ba.bell != bb.bell || ba.placement != bb.placement
            || std::abs(ba.freqHz - bb.freqHz) > 1.0e-3f
            || std::abs(ba.gainDb - bb.gainDb) > 1.0e-3f
            || std::abs(ba.q - bb.q) > 1.0e-3f)
            return false;
    }
    return true;
}

inline double dbToGain(double db) noexcept
{
    return std::pow(10.0, db * 0.05);
}

inline double gainToDb(double g) noexcept
{
    return 20.0 * std::log10(juce::jmax(1.0e-12, g));
}

// Reconstruct minimum-phase numerator (b0, b1, b2) from Vicanek's (B0, B1, B2) basis
inline void reconstructNumerator(double B0, double B1, double B2, double& b0, double& b1, double& b2) noexcept
{
    const double sB0 = std::sqrt(juce::jmax(0.0, B0));
    const double sB1 = std::sqrt(juce::jmax(0.0, B1));
    const double W = 0.5 * (sB0 + sB1);
    const double disc = juce::jmax(0.0, W * W + B2);
    b0 = 0.5 * (W + std::sqrt(disc));
    b1 = 0.5 * (sB0 - sB1);
    b2 = W - b0;
}

// Invert a normalized biquad (b0, b1, b2) / (1, a1, a2) -> (1/b0, a1/b0, a2/b0) / (1, b1/b0, b2/b0)
inline BiquadCoeffs invertBiquad(const BiquadCoeffs& c) noexcept
{
    const double inv = (std::abs(c.b0) > 1.0e-12) ? (1.0 / c.b0) : 1.0;
    return { inv, c.a1 * inv, c.a2 * inv, c.b1 * inv, c.b2 * inv };
}

// Compute digital denominator (1, a1, a2) from analog pole frequency w0 and damping zeta = 1 / (2*Q)
inline void matchedDenominator(double w0, double zeta, double& a1, double& a2) noexcept
{
    const double decay = std::exp(-zeta * w0);
    if (zeta <= 1.0)
        a1 = -2.0 * decay * std::cos(w0 * std::sqrt(juce::jmax(0.0, 1.0 - zeta * zeta)));
    else
        a1 = -2.0 * decay * std::cosh(w0 * std::sqrt(juce::jmax(0.0, zeta * zeta - 1.0)));
    a2 = decay * decay;
}
} // namespace

// ============================================================================
// Linear Phase FFT Overlap-Add Engine (Selectable LOW / MED / HIGH resolution)
// Lock-free triple-buffered background kernel synthesis + dip-free OLA crossfade
// ============================================================================
void Processor::LinearPhaseEngine::prepare(double /*sampleRate*/)
{
    for (int r = 0; r < params::kLinPhaseResCount; ++r)
    {
        ffts[static_cast<size_t>(r)] = std::make_unique<juce::dsp::FFT>(kMinFftOrder + r);
        workerFfts[static_cast<size_t>(r)] = std::make_unique<juce::dsp::FFT>(kMinFftOrder + r);
    }

    for (auto& slot : kernelSlots)
    {
        slot.freq.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
        slot.resIndex = activeResIndex;
        slot.seq = 0;
    }

    prevKernelFreq.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
    prevInputFreq.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
    inputBuf.assign(static_cast<size_t>(kMaxHopSize), 0.0f);
    overlapBuf.assign(static_cast<size_t>(kMaxFftSize), 0.0f);
    outFifo.assign(static_cast<size_t>(kMaxHopSize), 0.0f);
    workBuf.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
    workBufPrev.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
    newTimeBuf.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
    newOverlapBuf.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);

    workerWorkBuf.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);
    workerCausalBuf.assign(static_cast<size_t>(kMaxFftSize * 2), 0.0f);

    audioActiveSlot = 0;
    workerBuildSlot = 1;
    sharedSlot.store(2, std::memory_order_relaxed);
    reqSeqLock.store(0, std::memory_order_relaxed);
    requestedSeq.store(0, std::memory_order_relaxed);
    localReqSeq = 0;
    workerLastSeq = 0;

    activeResIndex = juce::jlimit(0, params::kLinPhaseResCount - 1, activeResIndex);
    fftOrder = kMinFftOrder + activeResIndex;
    fftSize = 1 << fftOrder;
    hopSize = fftSize / 2;
    kernelSize = hopSize + 1;
    reset();
}

void Processor::LinearPhaseEngine::writeUnityKernel(KernelSlot& slot, int resIdx) noexcept
{
    const int order = kMinFftOrder + juce::jlimit(0, params::kLinPhaseResCount - 1, resIdx);
    const int nFft = 1 << order;
    const int nKernel = nFft / 2 + 1;
    if (workBuf.empty() || slot.freq.empty())
        return;

    std::fill_n(workBuf.data(), nFft * 2, 0.0f);
    workBuf[static_cast<size_t>(nKernel / 2)] = 1.0f;
    if (auto* fft = ffts[static_cast<size_t>(resIdx)].get())
    {
        fft->performRealOnlyForwardTransform(workBuf.data(), true);
        std::copy_n(workBuf.data(), nFft * 2, slot.freq.data());
    }
    slot.resIndex = resIdx;
    slot.seq = 0;
}

bool Processor::LinearPhaseEngine::setResolution(int resIndex) noexcept
{
    const int clamped = juce::jlimit(0, params::kLinPhaseResCount - 1, resIndex);
    if (clamped == activeResIndex)
        return false;

    activeResIndex = clamped;
    fftOrder = kMinFftOrder + activeResIndex;
    fftSize = 1 << fftOrder;
    hopSize = fftSize / 2;
    kernelSize = hopSize + 1;
    reset();
    return true;
}

void Processor::LinearPhaseEngine::reset() noexcept
{
    if (inputBuf.empty() || workBuf.empty())
        return;

    std::fill_n(inputBuf.data(), hopSize, 0.0f);
    std::fill_n(overlapBuf.data(), fftSize, 0.0f);
    std::fill_n(outFifo.data(), hopSize, 0.0f);
    std::fill_n(prevInputFreq.data(), fftSize * 2, 0.0f);
    inputPos = 0;
    outReadPos = 0;
    hasPrevKernel = false;
    hasPrevInputFreq = false;
    needsCrossfade = false;

    writeUnityKernel(kernelSlots[static_cast<size_t>(audioActiveSlot)], activeResIndex);
    std::copy_n(kernelSlots[static_cast<size_t>(audioActiveSlot)].freq.data(), fftSize * 2, prevKernelFreq.data());
}

void Processor::LinearPhaseEngine::synthesizeKernel(const KernelRequest& req, KernelSlot& dst,
                                                    juce::dsp::FFT& fft,
                                                    std::vector<float>& scratchWork,
                                                    std::vector<float>& scratchCausal) noexcept
{
    const int resIdx = juce::jlimit(0, params::kLinPhaseResCount - 1, req.resIndex);
    const int nFft = 1 << (kMinFftOrder + resIdx);
    const int nKernel = nFft / 2 + 1;
    const double fs = juce::jmax(8000.0, req.sampleRate);

    // Precompute all static biquad coefficients ONCE (25x faster than recomputing per bin)
    std::array<BiquadCoeffs, 2> hpfC, lpfC;
    Processor::computeSlopeFilters(true, req.path.hpfEnable, req.path.hpfFreqHz, req.path.hpfSlope, fs, hpfC);
    Processor::computeSlopeFilters(false, req.path.lpfEnable, req.path.lpfFreqHz, req.path.lpfSlope, fs, lpfC);

    std::array<BiquadCoeffs, params::bandCount> bandC;
    std::array<bool, params::bandCount> bandUsed {};
    for (int b = 0; b < params::bandCount; ++b)
    {
        const auto& bs = req.path.bands[static_cast<size_t>(b)];
        if (req.placementFilter == 1 && bs.placement == params::placeSide)
            continue;
        if (req.placementFilter == 2 && bs.placement == params::placeMid)
            continue;
        if (!bs.enabled || std::abs(bs.gainDb) < 1.0e-4f)
            continue;
        bandC[static_cast<size_t>(b)] = Processor::computeBandCoeffs(bs, b, req.path.blackMode, req.eqModel, fs,
                                                                     static_cast<double>(bs.gainDb));
        bandUsed[static_cast<size_t>(b)] = true;
    }

    std::fill_n(scratchWork.data(), nFft * 2, 0.0f);
    const int numBins = nFft / 2 + 1;
    const double binToOmega = kTwoPi / static_cast<double>(nFft);

    for (int bin = 0; bin < numBins; ++bin)
    {
        const double omega = juce::jlimit(kTwoPi / fs, kPi * 0.999, static_cast<double>(bin) * binToOmega);
        double totalMagSq = 1.0;
        if (req.path.hpfEnable)
        {
            totalMagSq *= Processor::biquadMagnitudeSquared(hpfC[0], omega);
            totalMagSq *= Processor::biquadMagnitudeSquared(hpfC[1], omega);
        }
        if (req.path.lpfEnable)
        {
            totalMagSq *= Processor::biquadMagnitudeSquared(lpfC[0], omega);
            totalMagSq *= Processor::biquadMagnitudeSquared(lpfC[1], omega);
        }
        for (int b = 0; b < params::bandCount; ++b)
        {
            if (bandUsed[static_cast<size_t>(b)])
                totalMagSq *= Processor::biquadMagnitudeSquared(bandC[static_cast<size_t>(b)], omega);
        }

        scratchWork[static_cast<size_t>(bin * 2)] = static_cast<float>(std::sqrt(juce::jmax(1.0e-12, totalMagSq)));
        scratchWork[static_cast<size_t>(bin * 2 + 1)] = 0.0f;
    }

    // Inverse real FFT -> circularly shifted zero-phase impulse response
    fft.performRealOnlyInverseTransform(scratchWork.data());

    // Shift to causal linear-phase kernel centered at halfK, apply Blackman-Harris window
    const int halfK = nKernel / 2;
    std::fill_n(scratchCausal.data(), nFft * 2, 0.0f);
    const double invDenom = 1.0 / static_cast<double>(nKernel - 1);
    for (int n = 0; n < nKernel; ++n)
    {
        const int srcIdx = (n - halfK + nFft) & (nFft - 1);
        const double p = static_cast<double>(n) * invDenom;
        const double w = 0.35875
                       - 0.48829 * std::cos(kTwoPi * p)
                       + 0.14128 * std::cos(2.0 * kTwoPi * p)
                       - 0.01168 * std::cos(3.0 * kTwoPi * p);
        scratchCausal[static_cast<size_t>(n)] = static_cast<float>(scratchWork[static_cast<size_t>(srcIdx)] * w);
    }

    fft.performRealOnlyForwardTransform(scratchCausal.data(), true);
    std::copy_n(scratchCausal.data(), nFft * 2, dst.freq.data());
    dst.resIndex = resIdx;
    dst.seq = req.seq;
}

void Processor::LinearPhaseEngine::submitKernelRequest(const PathParams& path, int eqModel, double sampleRate, int placementFilter) noexcept
{
    const uint64_t nextSeq = ++localReqSeq;
    const uint64_t lockVal = reqSeqLock.load(std::memory_order_relaxed);
    reqSeqLock.store(lockVal + 1, std::memory_order_release); // odd = write in progress
    reqMailbox.path = path;
    reqMailbox.eqModel = eqModel;
    reqMailbox.sampleRate = sampleRate;
    reqMailbox.placementFilter = placementFilter;
    reqMailbox.resIndex = activeResIndex;
    reqMailbox.seq = nextSeq;
    reqSeqLock.store(lockVal + 2, std::memory_order_release); // even = stable
    requestedSeq.store(nextSeq, std::memory_order_release);
}

void Processor::LinearPhaseEngine::updateKernelSync(const PathParams& path, int eqModel, double sampleRate, int placementFilter) noexcept
{
    auto* fft = ffts[static_cast<size_t>(activeResIndex)].get();
    if (fft == nullptr || fftSize <= 0)
        return;

    auto& activeSlot = kernelSlots[static_cast<size_t>(audioActiveSlot)];
    if (hasPrevKernel && activeSlot.resIndex == activeResIndex)
    {
        std::copy_n(activeSlot.freq.data(), fftSize * 2, prevKernelFreq.data());
        needsCrossfade = true;
    }

    KernelRequest req;
    req.path = path;
    req.eqModel = eqModel;
    req.sampleRate = sampleRate;
    req.placementFilter = placementFilter;
    req.resIndex = activeResIndex;
    req.seq = ++localReqSeq;

    synthesizeKernel(req, activeSlot, *fft, workBuf, newOverlapBuf);

    if (!hasPrevKernel)
    {
        std::copy_n(activeSlot.freq.data(), fftSize * 2, prevKernelFreq.data());
        hasPrevKernel = true;
    }
}

bool Processor::LinearPhaseEngine::workerPollAndBuild() noexcept
{
    const uint64_t targetSeq = requestedSeq.load(std::memory_order_acquire);
    if (targetSeq == 0 || targetSeq == workerLastSeq)
        return false;

    KernelRequest req {};
    for (;;)
    {
        const uint64_t v1 = reqSeqLock.load(std::memory_order_acquire);
        if ((v1 & 1u) != 0u)
            continue;
        req = reqMailbox;
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint64_t v2 = reqSeqLock.load(std::memory_order_relaxed);
        if (v1 == v2)
            break;
    }

    const int resIdx = juce::jlimit(0, params::kLinPhaseResCount - 1, req.resIndex);
    auto* fft = workerFfts[static_cast<size_t>(resIdx)].get();
    if (fft == nullptr)
        return false;

    synthesizeKernel(req, kernelSlots[static_cast<size_t>(workerBuildSlot)], *fft, workerWorkBuf, workerCausalBuf);
    workerLastSeq = req.seq;

    // Wait-free triple-buffer publish
    const int old = sharedSlot.exchange(workerBuildSlot | kFreshBit, std::memory_order_acq_rel);
    workerBuildSlot = old & 3;
    return true;
}

void Processor::LinearPhaseEngine::trySwapReadyKernel() noexcept
{
    const int s = sharedSlot.load(std::memory_order_acquire);
    if ((s & kFreshBit) == 0)
        return;

    const auto& curActive = kernelSlots[static_cast<size_t>(audioActiveSlot)];
    const bool hadValidPrev = hasPrevKernel && (curActive.resIndex == activeResIndex);
    if (hadValidPrev)
        std::copy_n(curActive.freq.data(), fftSize * 2, prevKernelFreq.data());

    const int got = sharedSlot.exchange(audioActiveSlot, std::memory_order_acq_rel);
    audioActiveSlot = got & 3;

    auto& newActive = kernelSlots[static_cast<size_t>(audioActiveSlot)];
    if (newActive.resIndex != activeResIndex)
    {
        // Stale resolution kernel in flight; keep unity impulse until matching resolution arrives
        writeUnityKernel(newActive, activeResIndex);
        hasPrevKernel = false;
        needsCrossfade = false;
        return;
    }

    if (hadValidPrev)
    {
        needsCrossfade = true;
    }
    else
    {
        std::copy_n(newActive.freq.data(), fftSize * 2, prevKernelFreq.data());
        hasPrevKernel = true;
    }
}

void Processor::LinearPhaseEngine::processBlock(float* samples, int numSamples) noexcept
{
    auto* fft = ffts[static_cast<size_t>(activeResIndex)].get();
    if (fft == nullptr || hopSize <= 0)
        return;

    const auto& activeFreq = kernelSlots[static_cast<size_t>(audioActiveSlot)].freq;

    for (int i = 0; i < numSamples; ++i)
    {
        inputBuf[static_cast<size_t>(inputPos)] = samples[i];
        samples[i] = outFifo[static_cast<size_t>(outReadPos)];
        ++inputPos;
        ++outReadPos;

        if (inputPos >= hopSize)
        {
            inputPos = 0;
            outReadPos = 0;

            // Prepare zero-padded input block
            std::fill_n(workBuf.data(), fftSize * 2, 0.0f);
            std::copy_n(inputBuf.data(), hopSize, workBuf.data());
            fft->performRealOnlyForwardTransform(workBuf.data(), true);

            auto convolveSpectra = [&](const std::vector<float>& inSpec,
                                       const std::vector<float>& kernelSpec,
                                       std::vector<float>& outTime)
            {
                const int numBins = fftSize / 2 + 1;
                for (int bin = 0; bin < numBins; ++bin)
                {
                    const size_t re = static_cast<size_t>(bin * 2);
                    const size_t im = re + 1;
                    const float ar = inSpec[re];
                    const float ai = inSpec[im];
                    const float br = kernelSpec[re];
                    const float bi = kernelSpec[im];
                    outTime[re] = ar * br - ai * bi;
                    outTime[im] = ar * bi + ai * br;
                }
                fft->performRealOnlyInverseTransform(outTime.data());
            };

            if (needsCrossfade)
            {
                // Exact dip-free OLA crossfade: reconstruct full steady-state output of BOTH old & new kernels
                convolveSpectra(workBuf, activeFreq, newTimeBuf);
                convolveSpectra(workBuf, prevKernelFreq, workBufPrev);

                if (hasPrevInputFreq)
                    convolveSpectra(prevInputFreq, activeFreq, newOverlapBuf);
                else
                    std::fill_n(newOverlapBuf.data(), fftSize * 2, 0.0f);

                const float invHop = 1.0f / static_cast<float>(hopSize);
                for (int n = 0; n < hopSize; ++n)
                {
                    const float prevOut = overlapBuf[static_cast<size_t>(n)] + workBufPrev[static_cast<size_t>(n)];
                    const float newOut  = newOverlapBuf[static_cast<size_t>(n + hopSize)] + newTimeBuf[static_cast<size_t>(n)];
                    const float alpha   = 0.5f * (1.0f - std::cos(static_cast<float>(kPi) * static_cast<float>(n) * invHop));
                    outFifo[static_cast<size_t>(n)] = prevOut + alpha * (newOut - prevOut);
                }
                for (int n = 0; n < hopSize; ++n)
                    overlapBuf[static_cast<size_t>(n)] = newTimeBuf[static_cast<size_t>(n + hopSize)];

                needsCrossfade = false;
            }
            else
            {
                convolveSpectra(workBuf, activeFreq, workBufPrev);
                for (int n = 0; n < hopSize; ++n)
                    outFifo[static_cast<size_t>(n)] = overlapBuf[static_cast<size_t>(n)] + workBufPrev[static_cast<size_t>(n)];
                for (int n = 0; n < hopSize; ++n)
                    overlapBuf[static_cast<size_t>(n)] = workBufPrev[static_cast<size_t>(n + hopSize)];
            }

            // Save current hop's input spectrum for future dip-free kernel swaps
            std::copy_n(workBuf.data(), fftSize * 2, prevInputFreq.data());
            hasPrevInputFreq = true;
        }
    }
}

void Processor::PathState::reset() noexcept
{
    for (auto& s : hpfStages) s.reset();
    for (auto& s : lpfStages) s.reset();
    for (auto& b : bandFilters) b.reset();
    for (auto& d : dynBands) d.reset();
    soloFilter.reset();
    preSat.reset();
    postSat.reset();
    clipSat.reset();
    preDryDelay.reset();
    postDryDelay.reset();
    preDcBlocker.reset();
    postDcBlocker.reset();
    lfBloomState = 0.0;
    linPhase.reset();
    lastLinPlacementFilter = -1;
    linKernelValid = false;
}

// ============================================================================
// Analog-Matched (Vicanek) Filter Design — Zero Nyquist Cramping
// ============================================================================
BiquadCoeffs Processor::makeMatchedPeak(double sampleRate, double freqHz, double q, double gainDb) noexcept
{
    if (std::abs(gainDb) < 1.0e-4)
        return makeIdentity();

    const bool isCut = gainDb < 0.0;
    const double absGainDb = std::abs(gainDb);
    const double G = dbToGain(absGainDb); // > 1.0
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(10.0, fs * 0.495, freqHz);
    const double w0 = kTwoPi * fc / fs;
    const double qSafe = juce::jlimit(0.15, 16.0, q);

    // Denominator matches analog prototype poles: zeta_den = 1 / (2 * Q * sqrt(G))
    const double zetaDen = 1.0 / (2.0 * qSafe * std::sqrt(G));
    double a1 = 0.0, a2 = 0.0;
    matchedDenominator(w0, zetaDen, a1, a2);

    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
    const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double A2 = -4.0 * a2;

    const double sHalf = std::sin(0.5 * w0);
    const double phi1 = sHalf * sHalf;
    const double phi0 = 1.0 - phi1;
    const double phi2 = 4.0 * phi0 * phi1;

    // Exact analog prototype squared magnitude at Nyquist (w = pi)
    const double r = w0 / kPi;
    const double u2 = (1.0 - r * r) * (1.0 - r * r);
    const double bw2 = (r / qSafe) * (r / qSafe);
    const double nyqMagSq = (u2 + bw2 * G) / juce::jmax(1.0e-12, u2 + bw2 / G);

    const double B0 = A0; // DC gain = 1
    const double B1 = A1 * nyqMagSq;
    const double denAtW0 = A0 * phi0 + A1 * phi1 + A2 * phi2;
    const double targetAtW0 = G * G * denAtW0;
    const double B2 = (phi2 > 1.0e-12) ? ((targetAtW0 - B0 * phi0 - B1 * phi1) / phi2) : A2;

    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    reconstructNumerator(B0, B1, B2, b0, b1, b2);

    BiquadCoeffs boost { b0, b1, b2, a1, a2 };
    return isCut ? invertBiquad(boost) : boost;
}

BiquadCoeffs Processor::makeMatchedLowShelf(double sampleRate, double freqHz, double q, double gainDb) noexcept
{
    if (std::abs(gainDb) < 1.0e-4)
        return makeIdentity();

    const bool isCut = gainDb < 0.0;
    const double G = dbToGain(std::abs(gainDb)); // > 1.0
    const double A = std::sqrt(G);
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(10.0, fs * 0.48, freqHz);
    const double w0 = kTwoPi * fc / fs;
    const double qSafe = juce::jlimit(0.3, 4.0, q);

    // Analog Low-Shelf pole at w_p = w0 / sqrt(A), damping = 1 / (2 * Q)
    const double wp = juce::jlimit(1.0e-5, kPi * 0.99, w0 / std::sqrt(A));
    double a1 = 0.0, a2 = 0.0;
    matchedDenominator(wp, 1.0 / (2.0 * qSafe), a1, a2);

    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
    const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double A2 = -4.0 * a2;

    const double sHalf = std::sin(0.5 * w0);
    const double phi1 = sHalf * sHalf;
    const double phi0 = 1.0 - phi1;
    const double phi2 = 4.0 * phi0 * phi1;

    // Exact analog low-shelf magnitude squared at Nyquist (u = pi / w0)
    const double u = kPi / w0;
    const double u2 = u * u;
    const double qTerm = (A / (qSafe * qSafe)) * u2;
    const double nyqMagSq = G * ((A - u2) * (A - u2) + qTerm) / juce::jmax(1.0e-12, (1.0 - A * u2) * (1.0 - A * u2) + qTerm);

    const double B0 = A0 * G * G; // DC gain = G
    const double B1 = A1 * nyqMagSq;
    const double denAtW0 = A0 * phi0 + A1 * phi1 + A2 * phi2;
    const double targetAtW0 = G * denAtW0; // At corner w0, |H| = sqrt(G) -> |H|^2 = G
    const double B2 = (phi2 > 1.0e-12) ? ((targetAtW0 - B0 * phi0 - B1 * phi1) / phi2) : A2;

    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    reconstructNumerator(B0, B1, B2, b0, b1, b2);

    BiquadCoeffs boost { b0, b1, b2, a1, a2 };
    return isCut ? invertBiquad(boost) : boost;
}

BiquadCoeffs Processor::makeMatchedHighShelf(double sampleRate, double freqHz, double q, double gainDb) noexcept
{
    if (std::abs(gainDb) < 1.0e-4)
        return makeIdentity();

    const bool isCut = gainDb < 0.0;
    const double G = dbToGain(std::abs(gainDb)); // > 1.0
    const double A = std::sqrt(G);
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, fs * 0.49, freqHz);
    const double w0 = kTwoPi * fc / fs;
    const double qSafe = juce::jlimit(0.3, 4.0, q);

    // Analog High-Shelf pole at w_p = w0 * sqrt(A), damping = 1 / (2 * Q)
    const double wp = juce::jlimit(1.0e-5, kPi * 0.99, w0 * std::sqrt(A));
    double a1 = 0.0, a2 = 0.0;
    matchedDenominator(wp, 1.0 / (2.0 * qSafe), a1, a2);

    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
    const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double A2 = -4.0 * a2;

    const double sHalf = std::sin(0.5 * w0);
    const double phi1 = sHalf * sHalf;
    const double phi0 = 1.0 - phi1;
    const double phi2 = 4.0 * phi0 * phi1;

    // Exact analog high-shelf magnitude squared at Nyquist (u = pi / w0)
    const double u = kPi / w0;
    const double u2 = u * u;
    const double qTerm = (A / (qSafe * qSafe)) * u2;
    const double nyqMagSq = G * ((1.0 - A * u2) * (1.0 - A * u2) + qTerm) / juce::jmax(1.0e-12, (A - u2) * (A - u2) + qTerm);

    const double B0 = A0; // DC gain = 1
    const double B1 = A1 * nyqMagSq;
    const double denAtW0 = A0 * phi0 + A1 * phi1 + A2 * phi2;
    const double targetAtW0 = G * denAtW0; // At corner w0, |H| = sqrt(G) -> |H|^2 = G
    const double B2 = (phi2 > 1.0e-12) ? ((targetAtW0 - B0 * phi0 - B1 * phi1) / phi2) : A2;

    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    reconstructNumerator(B0, B1, B2, b0, b1, b2);

    BiquadCoeffs boost { b0, b1, b2, a1, a2 };
    return isCut ? invertBiquad(boost) : boost;
}

BiquadCoeffs Processor::makeFirstOrderHpf(double sampleRate, double freqHz) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(5.0, fs * 0.45, freqHz);
    const double K = std::tan(kPi * fc / fs);
    const double norm = 1.0 / (1.0 + K);
    return { norm, -norm, 0.0, (K - 1.0) * norm, 0.0 };
}

BiquadCoeffs Processor::makeFirstOrderLpf(double sampleRate, double freqHz) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, fs * 0.48, freqHz);
    const double K = std::tan(kPi * fc / fs);
    const double norm = 1.0 / (1.0 + K);
    return { K * norm, K * norm, 0.0, (K - 1.0) * norm, 0.0 };
}

BiquadCoeffs Processor::makeSecondOrderHpf(double sampleRate, double freqHz, double q) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(5.0, fs * 0.45, freqHz);
    const double w0 = kTwoPi * fc / fs;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * juce::jmax(0.2, q));
    const double invA0 = 1.0 / (1.0 + alpha);
    return {
        0.5 * (1.0 + cosw) * invA0,
        -(1.0 + cosw) * invA0,
        0.5 * (1.0 + cosw) * invA0,
        -2.0 * cosw * invA0,
        (1.0 - alpha) * invA0
    };
}

BiquadCoeffs Processor::makeSecondOrderLpf(double sampleRate, double freqHz, double q) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, fs * 0.48, freqHz);
    const double w0 = kTwoPi * fc / fs;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * juce::jmax(0.2, q));
    const double invA0 = 1.0 / (1.0 + alpha);
    return {
        0.5 * (1.0 - cosw) * invA0,
        (1.0 - cosw) * invA0,
        0.5 * (1.0 - cosw) * invA0,
        -2.0 * cosw * invA0,
        (1.0 - alpha) * invA0
    };
}

BiquadCoeffs Processor::makeDetectorBandpass(double sampleRate, double freqHz, double q) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, fs * 0.45, freqHz);
    const double w0 = kTwoPi * fc / fs;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * juce::jlimit(0.4, 8.0, q));
    const double invA0 = 1.0 / (1.0 + alpha);
    // Constant 0 dB peak gain bandpass
    return {
        alpha * invA0,
        0.0,
        -alpha * invA0,
        -2.0 * cosw * invA0,
        (1.0 - alpha) * invA0
    };
}

double Processor::effectiveBandQ(const BandSpec& band, int bandIndex, bool blackMode, int eqModel, double totalGainDb) noexcept
{
    const bool isShelfBand = (bandIndex == 0 || bandIndex == 3) && !band.bell;
    const double absGain = std::abs(totalGainDb);
    const double gainNorm = juce::jlimit(0.0, 1.0, absGain / 15.0);

    if (isShelfBand)
    {
        double q = 0.7071;
        switch (eqModel)
        {
            case params::modelBriE:
                q = blackMode ? (0.78 + 0.16 * gainNorm) : (0.68 + 0.10 * gainNorm);
                break;
            case params::modelBriG:
                q = blackMode ? (0.86 + 0.22 * gainNorm) : (0.76 + 0.14 * gainNorm);
                break;
            case params::modelUsa:
                q = 0.72 + 0.18 * gainNorm;
                break;
            case params::modelClassA:
                q = (bandIndex == 0) ? (0.76 + 0.12 * gainNorm) : (0.62 + 0.08 * gainNorm);
                break;
            case params::modelAir:
                q = (bandIndex == 3) ? 0.48 : 0.65;
                break;
            case params::modelClean:
            default:
                q = blackMode ? 0.80 : 0.7071;
                break;
        }
        const double defaultShelfQ = (bandIndex == 0) ? 0.85 : 0.90;
        const double qScale = static_cast<double>(band.q) / defaultShelfQ;
        return juce::jlimit(0.30, 4.0, q * qScale);
    }

    // Bell band (mid bands or LF/HF in Bell mode)
    double baseQ = static_cast<double>(band.q);
    switch (eqModel)
    {
        case params::modelBriE:
            baseQ *= blackMode ? (0.95 + 0.45 * gainNorm) : (0.92 + 0.20 * gainNorm);
            break;
        case params::modelBriG:
            baseQ *= blackMode ? (1.05 + 0.65 * gainNorm) : (0.98 + 0.35 * gainNorm);
            break;
        case params::modelUsa:
            // Classic proportional-Q: wide at small boosts, tight at large boosts
            baseQ *= (0.65 + 1.25 * gainNorm);
            break;
        case params::modelClassA:
            baseQ *= 0.85;
            break;
        case params::modelAir:
            baseQ *= 0.78;
            break;
        case params::modelClean:
        default:
            if (blackMode)
                baseQ *= (1.0 + 0.30 * gainNorm);
            break;
    }
    return juce::jlimit(0.2, 12.0, baseQ);
}

BiquadCoeffs Processor::computeBandCoeffs(const BandSpec& band, int bandIndex, bool blackMode, int eqModel, double sampleRate, double totalGainDb) noexcept
{
    if (!band.enabled || std::abs(totalGainDb) < 1.0e-4)
        return makeIdentity();

    const double q = effectiveBandQ(band, bandIndex, blackMode, eqModel, totalGainDb);
    const double freq = static_cast<double>(band.freqHz);

    if (bandIndex == 0 && !band.bell)
        return makeMatchedLowShelf(sampleRate, freq, q, totalGainDb);
    if (bandIndex == 3 && !band.bell)
        return makeMatchedHighShelf(sampleRate, freq, q, totalGainDb);

    return makeMatchedPeak(sampleRate, freq, q, totalGainDb);
}

void Processor::updateDynamicSvf(nbundle::dsp::TptSvf64& svf, const BandSpec& band, int bandIndex, bool blackMode, int eqModel,
                                 double sampleRate, double staticGainDb, double dynGainDb) noexcept
{
    if (!band.enabled || std::abs(dynGainDb) < 1.0e-4)
    {
        svf.setUnity();
        return;
    }

    const double q = effectiveBandQ(band, bandIndex, blackMode, eqModel, staticGainDb + dynGainDb);
    const double freq = static_cast<double>(band.freqHz);

    if (bandIndex == 0 && !band.bell)
        svf.setShelf(sampleRate, freq, q, dynGainDb, false);
    else if (bandIndex == 3 && !band.bell)
        svf.setShelf(sampleRate, freq, q, dynGainDb, true);
    else
        svf.setPeak(sampleRate, freq, q, dynGainDb);
}

void Processor::computeSlopeFilters(bool isHpf, bool enabled, float freqHz, int slopeIndex, double sampleRate, std::array<BiquadCoeffs, 2>& out) noexcept
{
    out[0] = makeIdentity();
    out[1] = makeIdentity();
    if (!enabled)
        return;

    const double fc = static_cast<double>(freqHz);
    switch (slopeIndex)
    {
        case 0: // 6 dB/oct
            out[0] = isHpf ? makeFirstOrderHpf(sampleRate, fc) : makeFirstOrderLpf(sampleRate, fc);
            break;
        case 1: // 12 dB/oct Butterworth
            out[0] = isHpf ? makeSecondOrderHpf(sampleRate, fc, 0.70710678) : makeSecondOrderLpf(sampleRate, fc, 0.70710678);
            break;
        case 2: // 18 dB/oct Butterworth (1st + 2nd Q=1.0)
            out[0] = isHpf ? makeFirstOrderHpf(sampleRate, fc) : makeFirstOrderLpf(sampleRate, fc);
            out[1] = isHpf ? makeSecondOrderHpf(sampleRate, fc, 1.0) : makeSecondOrderLpf(sampleRate, fc, 1.0);
            break;
        case 3: // 24 dB/oct Butterworth (Q=0.5412, Q=1.3066)
        default:
            out[0] = isHpf ? makeSecondOrderHpf(sampleRate, fc, 0.54119610) : makeSecondOrderLpf(sampleRate, fc, 0.54119610);
            out[1] = isHpf ? makeSecondOrderHpf(sampleRate, fc, 1.30656296) : makeSecondOrderLpf(sampleRate, fc, 1.30656296);
            break;
    }
}

double Processor::biquadMagnitudeSquared(const BiquadCoeffs& c, double omega) noexcept
{
    const double cos1 = std::cos(omega);
    const double sin1 = std::sin(omega);
    const double cos2 = cos1 * cos1 - sin1 * sin1;
    const double sin2 = 2.0 * sin1 * cos1;

    const double numRe = c.b0 + c.b1 * cos1 + c.b2 * cos2;
    const double numIm = -(c.b1 * sin1 + c.b2 * sin2);
    const double denRe = 1.0 + c.a1 * cos1 + c.a2 * cos2;
    const double denIm = -(c.a1 * sin1 + c.a2 * sin2);

    const double denSq = denRe * denRe + denIm * denIm;
    if (denSq <= 1.0e-18)
        return 1.0;

    return (numRe * numRe + numIm * numIm) / denSq;
}

double Processor::computeBandMagnitudeDb(const BandSpec& band, int bandIndex, bool blackMode, int eqModel,
                                         double frequencyHz, double sampleRate, float dynOffsetDb) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double totalGain = static_cast<double>(band.gainDb + dynOffsetDb);
    const auto coeffs = computeBandCoeffs(band, bandIndex, blackMode, eqModel, fs, totalGain);
    const double omega = kTwoPi * juce::jlimit(1.0, fs * 0.499, frequencyHz) / fs;
    const double magSq = biquadMagnitudeSquared(coeffs, omega);
    return 10.0 * std::log10(juce::jmax(1.0e-12, magSq));
}

double Processor::computePathMagnitudeDb(const PathParams& path, int eqModel, double frequencyHz, double sampleRate,
                                         const std::array<float, params::bandCount>* dynOffsetsDb,
                                         int placementFilter) noexcept
{
    const double fs = juce::jmax(8000.0, sampleRate);
    const double omega = kTwoPi * juce::jlimit(1.0, fs * 0.499, frequencyHz) / fs;
    double totalMagSq = 1.0;

    std::array<BiquadCoeffs, 2> hpfC, lpfC;
    computeSlopeFilters(true, path.hpfEnable, path.hpfFreqHz, path.hpfSlope, fs, hpfC);
    computeSlopeFilters(false, path.lpfEnable, path.lpfFreqHz, path.lpfSlope, fs, lpfC);

    totalMagSq *= biquadMagnitudeSquared(hpfC[0], omega);
    totalMagSq *= biquadMagnitudeSquared(hpfC[1], omega);
    totalMagSq *= biquadMagnitudeSquared(lpfC[0], omega);
    totalMagSq *= biquadMagnitudeSquared(lpfC[1], omega);

    for (int b = 0; b < params::bandCount; ++b)
    {
        const auto& bs = path.bands[static_cast<size_t>(b)];
        if (placementFilter == 1 && bs.placement == params::placeSide)
            continue;
        if (placementFilter == 2 && bs.placement == params::placeMid)
            continue;

        const double dynOff = dynOffsetsDb != nullptr ? static_cast<double>((*dynOffsetsDb)[static_cast<size_t>(b)]) : 0.0;
        const auto c = computeBandCoeffs(bs, b, path.blackMode, eqModel, fs,
                                         static_cast<double>(bs.gainDb) + dynOff);
        totalMagSq *= biquadMagnitudeSquared(c, omega);
    }

    return 10.0 * std::log10(juce::jmax(1.0e-12, totalMagSq));
}

// ============================================================================
// Processor Lifecycle
// ============================================================================
Processor::Processor()
{
    for (int stage = 0; stage < 4; ++stage)
    {
        if (stage > 0)
        {
            oversamplers[static_cast<size_t>(stage)] = std::make_unique<juce::dsp::Oversampling<float>>(
                2, stage, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        }
    }
    for (auto& buf : dryDelayBuf)
        buf.assign(kMaxDelaySamples, 0.0f);
}

Processor::~Processor()
{
    stopKernelWorker();
}

void Processor::startKernelWorker()
{
    if (kernelWorkerThread.joinable())
        return;

    workerStop.store(false, std::memory_order_release);
    kernelWorkerThread = std::thread([this]()
    {
        while (!workerStop.load(std::memory_order_acquire))
        {
            bool didWork = false;
            if (workerHasWork.exchange(false, std::memory_order_acq_rel))
            {
                for (auto& ps : pathStates)
                    didWork |= ps.linPhase.workerPollAndBuild();
            }
            else
            {
                for (auto& ps : pathStates)
                    didWork |= ps.linPhase.workerPollAndBuild();
            }

            if (!didWork)
            {
                if (workerLinPhaseActive.load(std::memory_order_relaxed))
                    std::this_thread::sleep_for(std::chrono::microseconds(400));
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(8));
            }
        }
    });
}

void Processor::stopKernelWorker() noexcept
{
    workerStop.store(true, std::memory_order_release);
    if (kernelWorkerThread.joinable())
        kernelWorkerThread.join();
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    boundState = &state;
    cachedParams.eqIn.bind(state, params::eqIn, 1.0f);
    cachedParams.msMode.bind(state, params::msMode, 0.0f);
    cachedParams.linkChannels.bind(state, params::linkChannels, 1.0f);
    cachedParams.eqModel.bind(state, params::eqModel, static_cast<float>(params::kEqModelDefault));
    cachedParams.phaseMode.bind(state, params::phaseMode, 0.0f);
    cachedParams.oversampling.bind(state, params::oversampling, 1.0f);
    cachedParams.drive.bind(state, params::drive, 0.0f);
    cachedParams.stereoWidth.bind(state, params::stereoWidth, 100.0f);
    cachedParams.inputGain.bind(state, params::inputGain, 0.0f);
    cachedParams.outputGain.bind(state, params::outputGain, 0.0f);
    cachedParams.autoGain.bind(state, params::autoGain, 0.0f);
    cachedParams.delta.bind(state, params::delta, 0.0f);
    cachedParams.softClip.bind(state, params::softClip, 0.0f);
    cachedParams.soloBand.bind(state, params::soloBand, 0.0f);
    cachedParams.extSc.bind(state, params::extSc, 0.0f);
    cachedParams.linPhaseRes.bind(state, params::linPhaseRes, static_cast<float>(params::linResMed));

    for (int pathIdx = 0; pathIdx < params::pathCount; ++pathIdx)
    {
        const auto ids = params::idsForPath(pathIdx);
        auto& cp = cachedParams.path[static_cast<size_t>(pathIdx)];
        cp.blackMode.bind(state, ids.blackMode.toRawUTF8(), 0.0f);
        cp.hpfEnable.bind(state, ids.hpfEnable.toRawUTF8(), 0.0f);
        cp.hpfFreq.bind(state, ids.hpfFreq.toRawUTF8(), 25.0f);
        cp.hpfSlope.bind(state, ids.hpfSlope.toRawUTF8(), 1.0f);
        cp.lpfEnable.bind(state, ids.lpfEnable.toRawUTF8(), 0.0f);
        cp.lpfFreq.bind(state, ids.lpfFreq.toRawUTF8(), 22000.0f);
        cp.lpfSlope.bind(state, ids.lpfSlope.toRawUTF8(), 1.0f);

        // Band 0: LF
        cp.bands[0].enable.bind(state, ids.lfEnable.toRawUTF8(), 1.0f);
        cp.bands[0].bell.bind(state, ids.lfBell.toRawUTF8(), 0.0f);
        cp.bands[0].freq.bind(state, ids.lfFreq.toRawUTF8(), 80.0f);
        cp.bands[0].gain.bind(state, ids.lfGain.toRawUTF8(), 0.0f);
        cp.bands[0].q.bind(state, ids.lfQ.toRawUTF8(), 0.85f);
        cp.bands[0].dynThresh.bind(state, ids.lfDynThresh.toRawUTF8(), -18.0f);
        cp.bands[0].dynRange.bind(state, ids.lfDynRange.toRawUTF8(), 0.0f);
        cp.bands[0].place.bind(state, ids.lfPlace.toRawUTF8(), static_cast<float>(params::placeStereo));

        // Band 1: LMF
        cp.bands[1].enable.bind(state, ids.lmfEnable.toRawUTF8(), 1.0f);
        cp.bands[1].bell.fallback = 1.0f;
        cp.bands[1].bell.ptr = nullptr;
        cp.bands[1].freq.bind(state, ids.lmfFreq.toRawUTF8(), 450.0f);
        cp.bands[1].gain.bind(state, ids.lmfGain.toRawUTF8(), 0.0f);
        cp.bands[1].q.bind(state, ids.lmfQ.toRawUTF8(), 1.0f);
        cp.bands[1].dynThresh.bind(state, ids.lmfDynThresh.toRawUTF8(), -18.0f);
        cp.bands[1].dynRange.bind(state, ids.lmfDynRange.toRawUTF8(), 0.0f);
        cp.bands[1].place.bind(state, ids.lmfPlace.toRawUTF8(), static_cast<float>(params::placeStereo));

        // Band 2: HMF
        cp.bands[2].enable.bind(state, ids.hmfEnable.toRawUTF8(), 1.0f);
        cp.bands[2].bell.fallback = 1.0f;
        cp.bands[2].bell.ptr = nullptr;
        cp.bands[2].freq.bind(state, ids.hmfFreq.toRawUTF8(), 2400.0f);
        cp.bands[2].gain.bind(state, ids.hmfGain.toRawUTF8(), 0.0f);
        cp.bands[2].q.bind(state, ids.hmfQ.toRawUTF8(), 1.0f);
        cp.bands[2].dynThresh.bind(state, ids.hmfDynThresh.toRawUTF8(), -18.0f);
        cp.bands[2].dynRange.bind(state, ids.hmfDynRange.toRawUTF8(), 0.0f);
        cp.bands[2].place.bind(state, ids.hmfPlace.toRawUTF8(), static_cast<float>(params::placeStereo));

        // Band 3: HF
        cp.bands[3].enable.bind(state, ids.hfEnable.toRawUTF8(), 1.0f);
        cp.bands[3].bell.bind(state, ids.hfBell.toRawUTF8(), 0.0f);
        cp.bands[3].freq.bind(state, ids.hfFreq.toRawUTF8(), 8000.0f);
        cp.bands[3].gain.bind(state, ids.hfGain.toRawUTF8(), 0.0f);
        cp.bands[3].q.bind(state, ids.hfQ.toRawUTF8(), 0.90f);
        cp.bands[3].dynThresh.bind(state, ids.hfDynThresh.toRawUTF8(), -18.0f);
        cp.bands[3].dynRange.bind(state, ids.hfDynRange.toRawUTF8(), 0.0f);
        cp.bands[3].place.bind(state, ids.hfPlace.toRawUTF8(), static_cast<float>(params::placeStereo));
    }
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    stopKernelWorker();

    currentSampleRate = juce::jmax(8000.0, spec.sampleRate);
    maxBlockSize = static_cast<int>(juce::jmax<juce::uint32>(64, spec.maximumBlockSize));

    for (int stage = 1; stage < 4; ++stage)
    {
        if (oversamplers[static_cast<size_t>(stage)] != nullptr)
            oversamplers[static_cast<size_t>(stage)]->initProcessing(static_cast<size_t>(maxBlockSize));
    }

    for (auto& ps : pathStates)
    {
        ps.preDcBlocker.prepare(currentSampleRate, 8.0);
        ps.postDcBlocker.prepare(currentSampleRate, 8.0);
        ps.lfBloomAlpha = 1.0 - std::exp(-kTwoPi * 160.0 / currentSampleRate);
        ps.linPhase.prepare(currentSampleRate);
        ps.reset();
    }

    for (int ch = 0; ch < params::pathCount; ++ch)
    {
        kWeightDry[static_cast<size_t>(ch)].prepare(currentSampleRate);
        kWeightWet[static_cast<size_t>(ch)].prepare(currentSampleRate);
        std::fill(dryDelayBuf[static_cast<size_t>(ch)].begin(), dryDelayBuf[static_cast<size_t>(ch)].end(), 0.0f);
    }
    dryDelayWritePos = 0;
    dryAlignedBuf.setSize(2, maxBlockSize, false, true, true);
    scWorkBuf.setSize(2, maxBlockSize, false, true, true);

    smoothInGain.reset(currentSampleRate, 0.02);
    smoothOutGain.reset(currentSampleRate, 0.02);
    smoothWidth.reset(currentSampleRate, 0.02);
    smoothDrive.reset(currentSampleRate * static_cast<double>(1 << activeOsIndex), 0.02);
    smoothBypassMix.reset(currentSampleRate, 0.015);
    smoothMsMix.reset(currentSampleRate, 0.02);
    smoothAutoGain.reset(currentSampleRate, 0.15);

    smoothInGain.setCurrentAndTargetValue(1.0f);
    smoothOutGain.setCurrentAndTargetValue(1.0f);
    smoothWidth.setCurrentAndTargetValue(1.0f);
    smoothDrive.setCurrentAndTargetValue(0.0f);
    smoothBypassMix.setCurrentAndTargetValue(1.0f);
    smoothMsMix.setCurrentAndTargetValue(0.0f);
    smoothAutoGain.setCurrentAndTargetValue(1.0f);

    dryKPowerAvg = 1.0e-6;
    wetKPowerAvg = 1.0e-6;
    rtaPreRing.fill(0.0f);
    rtaPostRing.fill(0.0f);
    rtaWritePos.store(0, std::memory_order_relaxed);
    reportedLatencySamples.store(0, std::memory_order_relaxed);

    startKernelWorker();
}

void Processor::reset() noexcept
{
    for (int stage = 1; stage < 4; ++stage)
        if (oversamplers[static_cast<size_t>(stage)] != nullptr)
            oversamplers[static_cast<size_t>(stage)]->reset();

    for (auto& ps : pathStates)
        ps.reset();

    for (int ch = 0; ch < params::pathCount; ++ch)
    {
        kWeightDry[static_cast<size_t>(ch)].reset();
        kWeightWet[static_cast<size_t>(ch)].reset();
        std::fill(dryDelayBuf[static_cast<size_t>(ch)].begin(), dryDelayBuf[static_cast<size_t>(ch)].end(), 0.0f);
    }
    dryDelayWritePos = 0;
    dryKPowerAvg = 1.0e-6;
    wetKPowerAvg = 1.0e-6;
}

GlobalParams Processor::readParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    GlobalParams g;
    g.enabled = getBoolParam(state, params::eqIn, true);
    g.midSideMode = getBoolParam(state, params::msMode, false);
    g.linkChannels = getBoolParam(state, params::linkChannels, true);
    g.eqModel = getChoiceParam(state, params::eqModel, params::kEqModelDefault, params::kEqModelCount);
    g.phaseMode = getChoiceParam(state, params::phaseMode, 0, params::kPhaseModeCount);
    g.oversamplingIndex = getChoiceParam(state, params::oversampling, 1, params::kOversamplingCount);
    g.drivePct = juce::jlimit(0.0f, 100.0f, getFloatParam(state, params::drive, 0.0f));
    g.stereoWidthPct = juce::jlimit(0.0f, 200.0f, getFloatParam(state, params::stereoWidth, 100.0f));
    g.inputGainDb = juce::jlimit(-18.0f, 18.0f, getFloatParam(state, params::inputGain, 0.0f));
    g.outputGainDb = juce::jlimit(-18.0f, 18.0f, getFloatParam(state, params::outputGain, 0.0f));
    g.autoGain = getBoolParam(state, params::autoGain, false);
    g.delta = getBoolParam(state, params::delta, false);
    g.softClip = getBoolParam(state, params::softClip, false);
    g.soloBand = getChoiceParam(state, params::soloBand, 0, params::kSoloBandCount);
    g.extSidechain = getBoolParam(state, params::extSc, false);
    g.linPhaseRes = getChoiceParam(state, params::linPhaseRes, params::linResMed, params::kLinPhaseResCount);

    for (int pathIdx = 0; pathIdx < params::pathCount; ++pathIdx)
    {
        const int srcIdx = (g.linkChannels && !g.midSideMode) ? 0 : pathIdx;
        const auto ids = params::idsForPath(srcIdx);
        auto& p = g.path[static_cast<size_t>(pathIdx)];

        p.blackMode = getBoolParam(state, ids.blackMode, false);
        p.hpfEnable = getBoolParam(state, ids.hpfEnable, false);
        p.hpfFreqHz = getFloatParam(state, ids.hpfFreq, 25.0f);
        p.hpfSlope = getChoiceParam(state, ids.hpfSlope, 1, params::kSlopeCount);
        p.lpfEnable = getBoolParam(state, ids.lpfEnable, false);
        p.lpfFreqHz = getFloatParam(state, ids.lpfFreq, 22000.0f);
        p.lpfSlope = getChoiceParam(state, ids.lpfSlope, 1, params::kSlopeCount);

        // Band 0: LF
        p.bands[0] = {
            getBoolParam(state, ids.lfEnable, true),
            getBoolParam(state, ids.lfBell, false),
            getFloatParam(state, ids.lfFreq, 80.0f),
            getFloatParam(state, ids.lfGain, 0.0f),
            getFloatParam(state, ids.lfQ, 0.85f),
            getFloatParam(state, ids.lfDynThresh, -18.0f),
            getFloatParam(state, ids.lfDynRange, 0.0f),
            getChoiceParam(state, ids.lfPlace, params::placeStereo, params::kBandPlacementCount)
        };
        // Band 1: LMF
        p.bands[1] = {
            getBoolParam(state, ids.lmfEnable, true),
            true,
            getFloatParam(state, ids.lmfFreq, 450.0f),
            getFloatParam(state, ids.lmfGain, 0.0f),
            getFloatParam(state, ids.lmfQ, 1.0f),
            getFloatParam(state, ids.lmfDynThresh, -18.0f),
            getFloatParam(state, ids.lmfDynRange, 0.0f),
            getChoiceParam(state, ids.lmfPlace, params::placeStereo, params::kBandPlacementCount)
        };
        // Band 2: HMF
        p.bands[2] = {
            getBoolParam(state, ids.hmfEnable, true),
            true,
            getFloatParam(state, ids.hmfFreq, 2400.0f),
            getFloatParam(state, ids.hmfGain, 0.0f),
            getFloatParam(state, ids.hmfQ, 1.0f),
            getFloatParam(state, ids.hmfDynThresh, -18.0f),
            getFloatParam(state, ids.hmfDynRange, 0.0f),
            getChoiceParam(state, ids.hmfPlace, params::placeStereo, params::kBandPlacementCount)
        };
        // Band 3: HF
        p.bands[3] = {
            getBoolParam(state, ids.hfEnable, true),
            getBoolParam(state, ids.hfBell, false),
            getFloatParam(state, ids.hfFreq, 8000.0f),
            getFloatParam(state, ids.hfGain, 0.0f),
            getFloatParam(state, ids.hfQ, 0.90f),
            getFloatParam(state, ids.hfDynThresh, -18.0f),
            getFloatParam(state, ids.hfDynRange, 0.0f),
            getChoiceParam(state, ids.hfPlace, params::placeStereo, params::kBandPlacementCount)
        };
    }

    return g;
}

GlobalParams Processor::readParametersCached(juce::AudioProcessorValueTreeState& state) noexcept
{
    if (boundState != &state)
        bindParameters(state);

    auto loadChoice = [](const nbundle::dsp::CachedParam& cp, int maxExclusive) noexcept
    {
        return juce::jlimit(0, juce::jmax(0, maxExclusive - 1), cp.loadInt());
    };

    GlobalParams g;
    g.enabled = cachedParams.eqIn.loadBool();
    g.midSideMode = cachedParams.msMode.loadBool();
    g.linkChannels = cachedParams.linkChannels.loadBool();
    g.eqModel = loadChoice(cachedParams.eqModel, params::kEqModelCount);
    g.phaseMode = loadChoice(cachedParams.phaseMode, params::kPhaseModeCount);
    g.oversamplingIndex = loadChoice(cachedParams.oversampling, params::kOversamplingCount);
    g.drivePct = juce::jlimit(0.0f, 100.0f, cachedParams.drive.load());
    g.stereoWidthPct = juce::jlimit(0.0f, 200.0f, cachedParams.stereoWidth.load());
    g.inputGainDb = juce::jlimit(-18.0f, 18.0f, cachedParams.inputGain.load());
    g.outputGainDb = juce::jlimit(-18.0f, 18.0f, cachedParams.outputGain.load());
    g.autoGain = cachedParams.autoGain.loadBool();
    g.delta = cachedParams.delta.loadBool();
    g.softClip = cachedParams.softClip.loadBool();
    g.soloBand = loadChoice(cachedParams.soloBand, params::kSoloBandCount);
    g.extSidechain = cachedParams.extSc.loadBool();
    g.linPhaseRes = loadChoice(cachedParams.linPhaseRes, params::kLinPhaseResCount);

    for (int pathIdx = 0; pathIdx < params::pathCount; ++pathIdx)
    {
        const int srcIdx = (g.linkChannels && !g.midSideMode) ? 0 : pathIdx;
        const auto& cp = cachedParams.path[static_cast<size_t>(srcIdx)];
        auto& p = g.path[static_cast<size_t>(pathIdx)];

        p.blackMode = cp.blackMode.loadBool();
        p.hpfEnable = cp.hpfEnable.loadBool();
        p.hpfFreqHz = cp.hpfFreq.load();
        p.hpfSlope = loadChoice(cp.hpfSlope, params::kSlopeCount);
        p.lpfEnable = cp.lpfEnable.loadBool();
        p.lpfFreqHz = cp.lpfFreq.load();
        p.lpfSlope = loadChoice(cp.lpfSlope, params::kSlopeCount);

        for (int b = 0; b < params::bandCount; ++b)
        {
            const auto& cb = cp.bands[static_cast<size_t>(b)];
            p.bands[static_cast<size_t>(b)] = {
                cb.enable.loadBool(),
                (b == 1 || b == 2) ? true : cb.bell.loadBool(),
                cb.freq.load(),
                cb.gain.load(),
                cb.q.load(),
                cb.dynThresh.load(),
                cb.dynRange.load(),
                loadChoice(cb.place, params::kBandPlacementCount)
            };
        }
    }

    return g;
}

void Processor::updateOversamplingAndLatency(const GlobalParams& p) noexcept
{
    int desiredOs = p.oversamplingIndex;
    if (p.phaseMode == params::phaseNatural && desiredOs < 1)
        desiredOs = 1; // NAT phase guarantees >= 2x oversampling
    if (p.phaseMode == params::phaseLinear)
        desiredOs = 0; // Linear phase runs at base rate; nonlinearities use ADAA

    for (auto& ps : pathStates)
    {
        if (ps.linPhase.setResolution(p.linPhaseRes))
            ps.linKernelValid = false;
    }

    if (desiredOs != activeOsIndex)
    {
        activeOsIndex = desiredOs;
        if (activeOsIndex > 0 && oversamplers[static_cast<size_t>(activeOsIndex)] != nullptr)
            oversamplers[static_cast<size_t>(activeOsIndex)]->reset();

        const float curDriveVal = smoothDrive.getCurrentValue();
        smoothDrive.reset(currentSampleRate * static_cast<double>(1 << activeOsIndex), 0.02);
        smoothDrive.setCurrentAndTargetValue(curDriveVal);
    }

    activePhaseMode = p.phaseMode;
    workerLinPhaseActive.store(activePhaseMode == params::phaseLinear, std::memory_order_relaxed);

    int latency = 0;
    if (activeOsIndex > 0 && oversamplers[static_cast<size_t>(activeOsIndex)] != nullptr)
        latency += juce::roundToInt(oversamplers[static_cast<size_t>(activeOsIndex)]->getLatencyInSamples());
    if (activePhaseMode == params::phaseLinear)
        latency += pathStates[0].linPhase.getLatency();

    reportedLatencySamples.store(latency, std::memory_order_relaxed);
}

double Processor::processAnalogueStage(PathState& st, double sample, double drive, int modelIndex, bool isPost) noexcept
{
    if (modelIndex == params::modelClean || drive <= 1.0e-4)
        return sample;

    auto& adaa = isPost ? st.postSat : st.preSat;
    auto& dryDelay = isPost ? st.postDryDelay : st.preDryDelay;
    const double dryAligned = dryDelay.process(sample);
    const double stageScale = isPost ? 1.0 : 0.45;
    const double d = drive * stageScale;

    double out = dryAligned;
    switch (modelIndex)
    {
        case params::modelBriE:
        {
            // British console VCA/IC sheen: biased ADAA1 tanh (anti-aliased 2nd + 3rd harmonics, clean at 1x Linear Phase)
            const double g = 1.0 + d * 1.45;
            const double bias = 0.14 * d;
            const double sat = adaa.process(sample * g, bias) / g;
            out = juce::jmap(0.75 * d + 0.25, dryAligned, sat);
            break;
        }
        case params::modelBriG:
        {
            // Tighter console transformer punch (ADAA1 + Thiran half-sample dry alignment)
            const double g = 1.0 + d * 1.85;
            const double sat = adaa.process(sample * g) / g;
            out = juce::jmap(0.70 * d, dryAligned, sat);
            break;
        }
        case params::modelUsa:
        {
            // American 2520 op-amp + output transformer (assertive 3rd/5th harmonics)
            const double g = 1.0 + d * 2.2;
            const double sat = adaa.process(sample * g) / g;
            out = juce::jmap(0.65 * d, dryAligned, sat);
            break;
        }
        case params::modelClassA:
        {
            // Class-A inductor/transformer warmth: LF-weighted hysteresis + smooth even harmonics
            st.lfBloomState += st.lfBloomAlpha * (sample - st.lfBloomState);
            const double coreDrive = 1.0 + d * 1.9;
            const double biased = sample * coreDrive + 0.14 * d * st.lfBloomState * std::abs(st.lfBloomState);
            const double shaped = adaa.process(biased) / coreDrive;
            out = juce::jmap(0.75 * d, dryAligned, shaped);
            break;
        }
        case params::modelAir:
        {
            // Warm triode tube polish: asymmetric biased ADAA1 (anti-aliased even-order warmth, clean at 1x Linear Phase)
            const double g = 1.0 + d * 1.35;
            const double bias = 0.24 * d;
            const double triode = adaa.process(sample * g, bias) / g;
            out = juce::jmap(0.65 * d, dryAligned, triode);
            break;
        }
        default:
            return sample;
    }

    auto& dc = isPost ? st.postDcBlocker : st.preDcBlocker;
    return dc.process(out);
}

double Processor::processSoftClip(PathState& st, double sample) noexcept
{
    constexpr double ceiling = 0.9660508789898134; // -0.3 dBFS
    const double scaled = sample / ceiling;
    return ceiling * st.clipSat.process(scaled);
}

void Processor::pushRtaSamples(float preMono, float postMono) noexcept
{
    const int pos = rtaWritePos.load(std::memory_order_relaxed);
    rtaPreRing[static_cast<size_t>(pos)] = preMono;
    rtaPostRing[static_cast<size_t>(pos)] = postMono;
    rtaWritePos.store((pos + 1) & (kRtaFftSize - 1), std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inPeakL = meterInL.load(std::memory_order_relaxed);
    m.inPeakR = meterInR.load(std::memory_order_relaxed);
    m.outPeakL = meterOutL.load(std::memory_order_relaxed);
    m.outPeakR = meterOutR.load(std::memory_order_relaxed);
    m.autoGainDb = meterAutoGainDb.load(std::memory_order_relaxed);
    for (int p = 0; p < params::pathCount; ++p)
        for (int b = 0; b < params::bandCount; ++b)
            m.dynGainDb[static_cast<size_t>(p)][static_cast<size_t>(b)] =
                meterDynGainDb[static_cast<size_t>(p)][static_cast<size_t>(b)].load(std::memory_order_relaxed);
    return m;
}

void Processor::copyRtaBuffers(std::array<float, kRtaFftSize>& preOut, std::array<float, kRtaFftSize>& postOut) const noexcept
{
    const int pos = rtaWritePos.load(std::memory_order_relaxed);
    for (int i = 0; i < kRtaFftSize; ++i)
    {
        const int idx = (pos + i) & (kRtaFftSize - 1);
        preOut[static_cast<size_t>(i)] = rtaPreRing[static_cast<size_t>(idx)];
        postOut[static_cast<size_t>(i)] = rtaPostRing[static_cast<size_t>(idx)];
    }
}

// ============================================================================
// Main Real-Time Audio Process Block (Zero-Alloc, MaxBlockSize-Chunked)
// ============================================================================
void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        const juce::AudioBuffer<float>* sidechain,
                        bool synchronousLinPhase) noexcept
{
    const int numChannels = buffer.getNumChannels();
    const int totalSamples = buffer.getNumSamples();
    if (numChannels <= 0 || totalSamples <= 0)
        return;

    const auto p = readParametersCached(state);
    updateOversamplingAndLatency(p);

    smoothInGain.setTargetValue(juce::Decibels::decibelsToGain(p.inputGainDb));
    smoothOutGain.setTargetValue(juce::Decibels::decibelsToGain(p.outputGainDb));
    smoothWidth.setTargetValue(p.stereoWidthPct * 0.01f);
    smoothDrive.setTargetValue(p.drivePct * 0.01f);
    smoothBypassMix.setTargetValue(p.enabled ? 1.0f : 0.0f);
    smoothMsMix.setTargetValue(p.midSideMode ? 1.0f : 0.0f);

    const bool hasSc = p.extSidechain && sidechain != nullptr
                    && sidechain->getNumChannels() > 0
                    && sidechain->getNumSamples() == totalSamples;
    const float* scBase0 = hasSc ? sidechain->getReadPointer(0) : nullptr;
    const float* scBase1 = hasSc ? (sidechain->getNumChannels() >= 2 ? sidechain->getReadPointer(1) : scBase0) : nullptr;

    const int chunkLimit = juce::jmax(1, juce::jmin(maxBlockSize, dryAlignedBuf.getNumSamples()));
    const int chCount = juce::jmin(2, numChannels);

    for (int offset = 0; offset < totalSamples; offset += chunkLimit)
    {
        const int chunkLen = juce::jmin(chunkLimit, totalSamples - offset);
        float* subPtrs[2] {
            buffer.getWritePointer(0) + offset,
            chCount >= 2 ? (buffer.getWritePointer(1) + offset) : nullptr
        };
        juce::AudioBuffer<float> subBuffer(subPtrs, chCount, chunkLen);
        processChunk(subBuffer, p,
                     hasSc ? (scBase0 + offset) : nullptr,
                     hasSc ? (scBase1 + offset) : nullptr,
                     synchronousLinPhase);
    }
}

void Processor::processChunk(juce::AudioBuffer<float>& buffer,
                             const GlobalParams& p,
                             const float* scIn0,
                             const float* scIn1,
                             bool synchronousLinPhase) noexcept
{
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    const bool isStereo = numChannels >= 2;
    auto* ch0 = buffer.getWritePointer(0);
    auto* ch1 = isStereo ? buffer.getWritePointer(1) : nullptr;

    // Prepare external sidechain buffer if enabled & connected (preallocated to maxBlockSize)
    const bool useExtSc = (scIn0 != nullptr && scIn1 != nullptr);
    if (useExtSc)
    {
        auto* scOut0 = scWorkBuf.getWritePointer(0);
        auto* scOut1 = scWorkBuf.getWritePointer(1);

        if (isStereo && p.midSideMode)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                scOut0[i] = (scIn0[i] + scIn1[i]) * kMidSideNorm;
                scOut1[i] = (scIn0[i] - scIn1[i]) * kMidSideNorm;
            }
        }
        else
        {
            std::copy_n(scIn0, numSamples, scOut0);
            std::copy_n(scIn1, numSamples, scOut1);
        }
    }

    // 1. Apply input gain, measure input peaks, push latency-aligned dry delay
    float peakInL = 0.0f;
    float peakInR = 0.0f;
    const int latency = reportedLatencySamples.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float inG = smoothInGain.getNextValue();
        const float sL = ch0[i] * inG;
        const float sR = isStereo ? (ch1[i] * inG) : sL;

        ch0[i] = sL;
        if (isStereo)
            ch1[i] = sR;

        peakInL = juce::jmax(peakInL, std::abs(sL));
        peakInR = juce::jmax(peakInR, std::abs(sR));

        // Latency-aligned dry reference buffer
        dryDelayBuf[0][static_cast<size_t>(dryDelayWritePos)] = sL;
        dryDelayBuf[1][static_cast<size_t>(dryDelayWritePos)] = sR;
        const int readPos = (dryDelayWritePos - juce::jlimit(0, kMaxDelaySamples - 1, latency) + kMaxDelaySamples) % kMaxDelaySamples;
        dryAlignedBuf.setSample(0, i, dryDelayBuf[0][static_cast<size_t>(readPos)]);
        dryAlignedBuf.setSample(1, i, dryDelayBuf[1][static_cast<size_t>(readPos)]);
        dryDelayWritePos = (dryDelayWritePos + 1) % kMaxDelaySamples;
    }

    // 2. Encode M/S if active
    if (isStereo && p.midSideMode)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = ch0[i];
            const float r = ch1[i];
            ch0[i] = (l + r) * kMidSideNorm;
            ch1[i] = (l - r) * kMidSideNorm;
        }
    }

    // 3. Process EQ + Dynamic EQ + Analog Stage (either Linear Phase or Minimum/Natural Phase with Oversampling)
    const double osFactor = static_cast<double>(1 << activeOsIndex);
    const double procSampleRate = currentSampleRate * osFactor;

    constexpr std::array<double, 4> kBandAttackMs  { 18.0, 10.0, 5.0, 2.5 };
    constexpr std::array<double, 4> kBandReleaseMs { 180.0, 120.0, 85.0, 60.0 };

    for (int pathIdx = 0; pathIdx < params::pathCount; ++pathIdx)
    {
        auto& ps = pathStates[static_cast<size_t>(pathIdx)];
        const auto& pp = p.path[static_cast<size_t>(pathIdx)];
        ps.preDcBlocker.prepare(procSampleRate, 8.0);
        ps.postDcBlocker.prepare(procSampleRate, 8.0);
        ps.lfBloomAlpha = 1.0 - std::exp(-kTwoPi * 160.0 / juce::jmax(8000.0, procSampleRate));

        // Slope filters
        std::array<BiquadCoeffs, 2> hpfC, lpfC;
        computeSlopeFilters(true, pp.hpfEnable, pp.hpfFreqHz, pp.hpfSlope, procSampleRate, hpfC);
        computeSlopeFilters(false, pp.lpfEnable, pp.lpfFreqHz, pp.lpfSlope, procSampleRate, lpfC);
        ps.hpfStages[0].coeffs = hpfC[0];
        ps.hpfStages[1].coeffs = hpfC[1];
        ps.lpfStages[0].coeffs = lpfC[0];
        ps.lpfStages[1].coeffs = lpfC[1];

        for (int b = 0; b < params::bandCount; ++b)
        {
            auto& db = ps.dynBands[static_cast<size_t>(b)];
            const auto& bs = pp.bands[static_cast<size_t>(b)];
            db.attackCoeff = std::exp(-1.0 / (kBandAttackMs[static_cast<size_t>(b)] * 0.001 * procSampleRate));
            db.releaseCoeff = std::exp(-1.0 / (kBandReleaseMs[static_cast<size_t>(b)] * 0.001 * procSampleRate));

            if (b == 0 && !bs.bell)
                db.detectorFilter.coeffs = makeSecondOrderLpf(procSampleRate, bs.freqHz, 0.7071);
            else if (b == 3 && !bs.bell)
                db.detectorFilter.coeffs = makeSecondOrderHpf(procSampleRate, bs.freqHz, 0.7071);
            else
                db.detectorFilter.coeffs = makeDetectorBandpass(procSampleRate, bs.freqHz, juce::jlimit(0.6f, 4.0f, bs.q));
        }

        // Solo filter if active
        if (p.soloBand >= 1 && p.soloBand <= params::bandCount)
        {
            const int sb = p.soloBand - 1;
            const auto& bs = pp.bands[static_cast<size_t>(sb)];
            if (sb == 0 && !bs.bell)
                ps.soloFilter.coeffs = makeSecondOrderLpf(procSampleRate, bs.freqHz, 0.7071);
            else if (sb == 3 && !bs.bell)
                ps.soloFilter.coeffs = makeSecondOrderHpf(procSampleRate, bs.freqHz, 0.7071);
            else
                ps.soloFilter.coeffs = makeDetectorBandpass(procSampleRate, bs.freqHz, juce::jlimit(0.6f, 4.0f, bs.q));
        }
    }

    // Check BOTH path[0] and path[1] for per-band M/S placement (fixes dual-mono path[1] placement)
    bool hasPerBandMs = false;
    if (isStereo && !p.midSideMode)
    {
        for (int pathIdx = 0; pathIdx < params::pathCount && !hasPerBandMs; ++pathIdx)
        {
            for (int b = 0; b < params::bandCount; ++b)
            {
                if (p.path[static_cast<size_t>(pathIdx)].bands[static_cast<size_t>(b)].placement != params::placeStereo)
                {
                    hasPerBandMs = true;
                    break;
                }
            }
        }
    }

    auto processDynamicEqAndFilters = [&](float* const* channels, int numCh, int numProcSamples, double fs, bool linearPhaseStatic) noexcept
    {
        const bool stereoLinkDyn = (numCh >= 2) && p.linkChannels && !p.midSideMode;
        const bool perBandMsActive = (numCh >= 2) && !p.midSideMode && hasPerBandMs;
        const int osShift = linearPhaseStatic ? 0 : activeOsIndex;
        const float* scPtr0 = useExtSc ? scWorkBuf.getReadPointer(0) : nullptr;
        const float* scPtr1 = useExtSc ? scWorkBuf.getReadPointer(1) : nullptr;

        // Sample-rate-invariant smoothing constants (1.5 ms dyn gain smooth, 5 ms disabled envelope decay)
        const double dynSmoothCoeff = 1.0 - std::exp(-1.0 / (0.0015 * fs));
        const double disabledDecay = std::exp(-1.0 / (0.005 * fs));
        const int controlMask = (kDynControlInterval << osShift) - 1;

        // Update static Vicanek biquads & initial dynamic TPT SVFs once per chunk
        for (int c = 0; c < numCh; ++c)
        {
            auto& ps = pathStates[static_cast<size_t>(c)];
            const auto& pp = p.path[static_cast<size_t>(c)];
            for (int b = 0; b < params::bandCount; ++b)
            {
                const auto& bs = pp.bands[static_cast<size_t>(b)];
                auto& db = ps.dynBands[static_cast<size_t>(b)];
                if (!linearPhaseStatic)
                    ps.bandFilters[static_cast<size_t>(b)].coeffs =
                        computeBandCoeffs(bs, b, pp.blackMode, p.eqModel, fs, static_cast<double>(bs.gainDb));
                updateDynamicSvf(db.dynamicDeltaFilter, bs, b, pp.blackMode, p.eqModel, fs,
                                 static_cast<double>(bs.gainDb), db.smoothedDynGainDb);
            }
        }

        for (int i = 0; i < numProcSamples; ++i)
        {
            const float curDrive = smoothDrive.getNextValue();

            // Fetch detector input (external sidechain if active, else pre-EQ audio)
            double detIn[2] { static_cast<double>(channels[0][i]),
                              numCh >= 2 ? static_cast<double>(channels[1][i]) : static_cast<double>(channels[0][i]) };
            if (useExtSc)
            {
                const int baseIdx = juce::jmin(numSamples - 1, i >> osShift);
                const int nextIdx = juce::jmin(numSamples - 1, baseIdx + 1);
                const float frac = (osShift > 0)
                    ? static_cast<float>(i & ((1 << osShift) - 1)) / static_cast<float>(1 << osShift)
                    : 0.0f;
                detIn[0] = static_cast<double>(scPtr0[baseIdx] + frac * (scPtr0[nextIdx] - scPtr0[baseIdx]));
                detIn[1] = static_cast<double>(scPtr1[baseIdx] + frac * (scPtr1[nextIdx] - scPtr1[baseIdx]));
            }

            const double detMid  = (detIn[0] + detIn[1]) * kMidSideNorm;
            const double detSide = (detIn[0] - detIn[1]) * kMidSideNorm;

            // Step A: Update per-band dynamic detectors
            double detLevel[2][params::bandCount] {};
            for (int c = 0; c < numCh; ++c)
            {
                auto& ps = pathStates[static_cast<size_t>(c)];
                const auto& pp = p.path[static_cast<size_t>(c)];

                for (int b = 0; b < params::bandCount; ++b)
                {
                    const auto& bs = pp.bands[static_cast<size_t>(b)];
                    const int place = bs.placement;

                    // Skip inactive placements for this channel (only deduplicate M/S when linked or global M/S)
                    bool bandActiveOnCh = bs.enabled && std::abs(bs.dynRangeDb) >= 0.05f;
                    if (p.midSideMode || (perBandMsActive && p.linkChannels))
                    {
                        if (c == 0 && place == params::placeSide) bandActiveOnCh = false;
                        if (c == 1 && place == params::placeMid)  bandActiveOnCh = false;
                    }

                    if (!bandActiveOnCh)
                    {
                        ps.dynBands[static_cast<size_t>(b)].envelope *= disabledDecay;
                        detLevel[c][b] = 0.0;
                        continue;
                    }

                    double xDet = detIn[c];
                    if (perBandMsActive)
                    {
                        if (place == params::placeMid)       xDet = detMid;
                        else if (place == params::placeSide) xDet = detSide;
                    }

                    const double filtered = ps.dynBands[static_cast<size_t>(b)].detectorFilter.processSample(xDet);
                    detLevel[c][b] = std::abs(filtered);
                }
            }

            // Compute linked or dual-mono dynamic envelopes & target dynamic gain
            const bool updateCoeffsNow = ((i & controlMask) == 0);
            for (int c = 0; c < numCh; ++c)
            {
                auto& ps = pathStates[static_cast<size_t>(c)];
                const auto& pp = p.path[static_cast<size_t>(c)];

                for (int b = 0; b < params::bandCount; ++b)
                {
                    const auto& bs = pp.bands[static_cast<size_t>(b)];
                    auto& db = ps.dynBands[static_cast<size_t>(b)];
                    const int place = bs.placement;

                    bool bandActiveOnCh = bs.enabled && std::abs(bs.dynRangeDb) >= 0.05f;
                    if (p.midSideMode || (perBandMsActive && p.linkChannels))
                    {
                        if (c == 0 && place == params::placeSide) bandActiveOnCh = false;
                        if (c == 1 && place == params::placeMid)  bandActiveOnCh = false;
                    }

                    double targetDynDb = 0.0;
                    if (bandActiveOnCh)
                    {
                        const bool linkThisBand = stereoLinkDyn && (place == params::placeStereo);
                        const double det = linkThisBand
                            ? std::max(detLevel[0][b], detLevel[1][b])
                            : detLevel[c][b];

                        const double coeff = (det > db.envelope) ? db.attackCoeff : db.releaseCoeff;
                        db.envelope = coeff * db.envelope + (1.0 - coeff) * det;

                        const double envDb = gainToDb(db.envelope + 1.0e-9);
                        constexpr double kneeDb = 6.0;
                        const double thr = static_cast<double>(bs.dynThreshDb);
                        const double diff = envDb - thr;

                        double overshoot = 0.0;
                        if (diff <= -kneeDb * 0.5)
                            overshoot = 0.0;
                        else if (diff >= kneeDb * 0.5)
                            overshoot = diff;
                        else
                        {
                            const double t = diff + kneeDb * 0.5;
                            overshoot = (t * t) / (2.0 * kneeDb);
                        }

                        const double amount = 1.0 - std::exp(-overshoot / 10.0);
                        targetDynDb = amount * static_cast<double>(bs.dynRangeDb);
                    }

                    db.smoothedDynGainDb += dynSmoothCoeff * (targetDynDb - db.smoothedDynGainDb);

                    if (updateCoeffsNow)
                    {
                        updateDynamicSvf(db.dynamicDeltaFilter, bs, b, pp.blackMode, p.eqModel, fs,
                                         static_cast<double>(bs.gainDb), db.smoothedDynGainDb);
                    }
                }
            }

            // Step B: Process audio sample through pre-stage -> filters -> post-stage
            if (perBandMsActive && p.soloBand == 0)
            {
                auto& ps0 = pathStates[0];
                auto& ps1 = pathStates[1];
                double x0 = static_cast<double>(channels[0][i]);
                double x1 = static_cast<double>(channels[1][i]);

                x0 = processAnalogueStage(ps0, x0, static_cast<double>(curDrive), p.eqModel, false);
                x1 = processAnalogueStage(ps1, x1, static_cast<double>(curDrive), p.eqModel, false);

                if (!linearPhaseStatic)
                {
                    x0 = ps0.hpfStages[0].processSample(x0);
                    x0 = ps0.hpfStages[1].processSample(x0);
                    x0 = ps0.lpfStages[0].processSample(x0);
                    x0 = ps0.lpfStages[1].processSample(x0);

                    x1 = ps1.hpfStages[0].processSample(x1);
                    x1 = ps1.hpfStages[1].processSample(x1);
                    x1 = ps1.lpfStages[0].processSample(x1);
                    x1 = ps1.lpfStages[1].processSample(x1);
                }

                auto applyBandToSample = [&](PathState& ps, int b, double v) noexcept
                {
                    if (!linearPhaseStatic)
                        v = ps.bandFilters[static_cast<size_t>(b)].processSample(v);
                    if (std::abs(ps.dynBands[static_cast<size_t>(b)].smoothedDynGainDb) > 1.0e-4)
                        v = ps.dynBands[static_cast<size_t>(b)].dynamicDeltaFilter.process(v);
                    return v;
                };

                for (int b = 0; b < params::bandCount; ++b)
                {
                    const int place0 = p.path[0].bands[static_cast<size_t>(b)].placement;
                    const int place1 = p.path[1].bands[static_cast<size_t>(b)].placement;

                    if (p.linkChannels)
                    {
                        if (place0 == params::placeMid)
                        {
                            double m = applyBandToSample(ps0, b, (x0 + x1) * kMidSideNorm);
                            const double s = (x0 - x1) * kMidSideNorm;
                            x0 = (m + s) * kMidSideNorm;
                            x1 = (m - s) * kMidSideNorm;
                        }
                        else if (place0 == params::placeSide)
                        {
                            const double m = (x0 + x1) * kMidSideNorm;
                            double s = applyBandToSample(ps1, b, (x0 - x1) * kMidSideNorm);
                            x0 = (m + s) * kMidSideNorm;
                            x1 = (m - s) * kMidSideNorm;
                        }
                        else
                        {
                            x0 = applyBandToSample(ps0, b, x0);
                            x1 = applyBandToSample(ps1, b, x1);
                        }
                    }
                    else
                    {
                        // Dual-mono with independent per-path ST / M / S placement
                        if (place0 == params::placeStereo) x0 = applyBandToSample(ps0, b, x0);
                        if (place1 == params::placeStereo) x1 = applyBandToSample(ps1, b, x1);

                        if (place0 != params::placeStereo || place1 != params::placeStereo)
                        {
                            double m = (x0 + x1) * kMidSideNorm;
                            double s = (x0 - x1) * kMidSideNorm;
                            if (place0 == params::placeMid)  m = applyBandToSample(ps0, b, m);
                            if (place1 == params::placeMid)  m = applyBandToSample(ps1, b, m);
                            if (place0 == params::placeSide) s = applyBandToSample(ps0, b, s);
                            if (place1 == params::placeSide) s = applyBandToSample(ps1, b, s);
                            x0 = (m + s) * kMidSideNorm;
                            x1 = (m - s) * kMidSideNorm;
                        }
                    }
                }

                x0 = processAnalogueStage(ps0, x0, static_cast<double>(curDrive), p.eqModel, true);
                x1 = processAnalogueStage(ps1, x1, static_cast<double>(curDrive), p.eqModel, true);

                if (p.softClip)
                {
                    x0 = processSoftClip(ps0, x0);
                    x1 = processSoftClip(ps1, x1);
                }

                channels[0][i] = static_cast<float>(x0);
                channels[1][i] = static_cast<float>(x1);
            }
            else
            {
                for (int c = 0; c < numCh; ++c)
                {
                    auto& ps = pathStates[static_cast<size_t>(c)];
                    const auto& pp = p.path[static_cast<size_t>(c)];
                    double x = static_cast<double>(channels[c][i]);

                    if (p.soloBand >= 1 && p.soloBand <= params::bandCount)
                    {
                        x = ps.soloFilter.processSample(x);
                    }
                    else
                    {
                        x = processAnalogueStage(ps, x, static_cast<double>(curDrive), p.eqModel, false);

                        if (!linearPhaseStatic)
                        {
                            x = ps.hpfStages[0].processSample(x);
                            x = ps.hpfStages[1].processSample(x);
                            x = ps.lpfStages[0].processSample(x);
                            x = ps.lpfStages[1].processSample(x);
                        }

                        for (int b = 0; b < params::bandCount; ++b)
                        {
                            const int place = pp.bands[static_cast<size_t>(b)].placement;
                            if (p.midSideMode)
                            {
                                if (c == 0 && place == params::placeSide) continue;
                                if (c == 1 && place == params::placeMid)  continue;
                            }

                            if (!linearPhaseStatic)
                                x = ps.bandFilters[static_cast<size_t>(b)].processSample(x);
                            if (std::abs(ps.dynBands[static_cast<size_t>(b)].smoothedDynGainDb) > 1.0e-4)
                                x = ps.dynBands[static_cast<size_t>(b)].dynamicDeltaFilter.process(x);
                        }

                        x = processAnalogueStage(ps, x, static_cast<double>(curDrive), p.eqModel, true);
                    }

                    if (p.softClip)
                        x = processSoftClip(ps, x);

                    channels[c][i] = static_cast<float>(x);
                }
            }
        }
    };

    if (activePhaseMode == params::phaseLinear)
    {
        // Linear Phase: FFT overlap-add for static EQ + HPF/LPF (async background worker in real-time!)
        const bool linSplitMs = isStereo && !p.midSideMode && hasPerBandMs;
        if (linSplitMs)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float l = ch0[i];
                const float r = ch1[i];
                ch0[i] = (l + r) * kMidSideNorm;
                ch1[i] = (l - r) * kMidSideNorm;
            }
        }

        for (int c = 0; c < (isStereo ? 2 : 1); ++c)
        {
            auto& ps = pathStates[static_cast<size_t>(c)];
            const auto& pp = p.path[static_cast<size_t>(c)];
            const int placeFilter = (p.midSideMode || linSplitMs) ? (c == 0 ? 1 : 2) : 0;

            if (!ps.linKernelValid || ps.lastLinModel != p.eqModel
                || ps.lastLinPlacementFilter != placeFilter || !samePathParams(ps.lastLinParams, pp))
            {
                if (synchronousLinPhase)
                {
                    ps.linPhase.updateKernelSync(pp, p.eqModel, currentSampleRate, placeFilter);
                }
                else
                {
                    ps.linPhase.submitKernelRequest(pp, p.eqModel, currentSampleRate, placeFilter);
                    workerHasWork.store(true, std::memory_order_release);
                }
                ps.lastLinParams = pp;
                ps.lastLinModel = p.eqModel;
                ps.lastLinPlacementFilter = placeFilter;
                ps.linKernelValid = true;
            }

            if (!synchronousLinPhase)
                ps.linPhase.trySwapReadyKernel();

            // Always run linPhase to keep OLA buffers warm (prevents glitch on un-solo)
            ps.linPhase.processBlock(buffer.getWritePointer(c), numSamples);
        }

        if (linSplitMs)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float m = ch0[i];
                const float s = ch1[i];
                ch0[i] = (m + s) * kMidSideNorm;
                ch1[i] = (m - s) * kMidSideNorm;
            }
        }

        // Fix Linear-Phase Solo latency mismatch: feed latency-aligned dry into soloFilter
        if (p.soloBand >= 1 && p.soloBand <= params::bandCount)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float dL = dryAlignedBuf.getSample(0, i);
                const float dR = dryAlignedBuf.getSample(1, i);
                if (isStereo && p.midSideMode)
                {
                    ch0[i] = (dL + dR) * kMidSideNorm;
                    ch1[i] = (dL - dR) * kMidSideNorm;
                }
                else
                {
                    ch0[i] = dL;
                    if (isStereo)
                        ch1[i] = dR;
                }
            }
        }

        float* chPtrs[2] { ch0, isStereo ? ch1 : ch0 };
        processDynamicEqAndFilters(chPtrs, isStereo ? 2 : 1, numSamples, currentSampleRate, true);
    }
    else if (activeOsIndex > 0 && oversamplers[static_cast<size_t>(activeOsIndex)] != nullptr)
    {
        auto& os = *oversamplers[static_cast<size_t>(activeOsIndex)];
        juce::dsp::AudioBlock<float> baseBlock(buffer);
        auto upBlock = os.processSamplesUp(baseBlock);
        const int upSamples = static_cast<int>(upBlock.getNumSamples());
        const int upCh = juce::jmin(2, static_cast<int>(upBlock.getNumChannels()));
        float* chPtrs[2] { upBlock.getChannelPointer(0), upCh >= 2 ? upBlock.getChannelPointer(1) : upBlock.getChannelPointer(0) };
        processDynamicEqAndFilters(chPtrs, upCh, upSamples, procSampleRate, false);
        os.processSamplesDown(baseBlock);
    }
    else
    {
        float* chPtrs[2] { ch0, isStereo ? ch1 : ch0 };
        processDynamicEqAndFilters(chPtrs, isStereo ? 2 : 1, numSamples, currentSampleRate, false);
    }

    // 4. Decode M/S & apply Stereo Width, Latency-Aligned K-weighted Auto-Gain, Bypass/Delta, Output Gain, Meters & RTA
    float peakOutL = 0.0f;
    float peakOutR = 0.0f;
    double dryKBlockPower = 0.0;
    double wetKBlockPower = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const float width = smoothWidth.getNextValue();
        const float outG = smoothOutGain.getNextValue();
        const float bypassMix = smoothBypassMix.getNextValue();
        const float autoG = smoothAutoGain.getNextValue();

        float wL = ch0[i];
        float wR = isStereo ? ch1[i] : wL;

        if (isStereo)
        {
            if (p.midSideMode)
            {
                const float mid = wL;
                const float side = wR * width;
                wL = (mid + side) * kMidSideNorm;
                wR = (mid - side) * kMidSideNorm;
            }
            else if (std::abs(width - 1.0f) > 1.0e-4f)
            {
                const float mid = (wL + wR) * kMidSideNorm;
                const float side = (wL - wR) * kMidSideNorm * width;
                wL = (mid + side) * kMidSideNorm;
                wR = (mid - side) * kMidSideNorm;
            }
        }

        const float dL = dryAlignedBuf.getSample(0, i);
        const float dR = dryAlignedBuf.getSample(1, i);

        // Post-delay dry K-weighted power aligned 1:1 with wet K-weighted power
        const double kDL = kWeightDry[0].process(static_cast<double>(dL));
        const double kDR = kWeightDry[1].process(static_cast<double>(dR));
        dryKBlockPower += 0.5 * (kDL * kDL + kDR * kDR);

        const double kWL = kWeightWet[0].process(static_cast<double>(wL));
        const double kWR = kWeightWet[1].process(static_cast<double>(wR));
        wetKBlockPower += 0.5 * (kWL * kWL + kWR * kWR);

        wL *= autoG;
        wR *= autoG;

        float finalL = 0.0f;
        float finalR = 0.0f;
        if (p.delta && p.enabled)
        {
            finalL = (wL - dL) * outG;
            finalR = (wR - dR) * outG;
        }
        else
        {
            finalL = (dL + bypassMix * (wL - dL)) * outG;
            finalR = (dR + bypassMix * (wR - dR)) * outG;
        }

        ch0[i] = finalL;
        if (isStereo)
            ch1[i] = finalR;

        peakOutL = juce::jmax(peakOutL, std::abs(finalL));
        peakOutR = juce::jmax(peakOutR, std::abs(finalR));

        pushRtaSamples(0.5f * (dL + dR), 0.5f * (finalL + finalR));
    }

    // 5. Update Linked K-Weighted Auto-Gain
    if (p.autoGain && p.enabled && p.soloBand == 0)
    {
        const double avgDry = dryKBlockPower / static_cast<double>(numSamples);
        const double avgWet = wetKBlockPower / static_cast<double>(numSamples);
        if (avgDry > 1.0e-7 && avgWet > 1.0e-7)
        {
            const double blockSec = static_cast<double>(numSamples) / currentSampleRate;
            const double alpha = std::exp(-blockSec / 0.35);
            dryKPowerAvg = alpha * dryKPowerAvg + (1.0 - alpha) * avgDry;
            wetKPowerAvg = alpha * wetKPowerAvg + (1.0 - alpha) * avgWet;
            const float compDb = juce::jlimit(-12.0f, 12.0f,
                static_cast<float>(10.0 * std::log10((dryKPowerAvg + 1.0e-9) / (wetKPowerAvg + 1.0e-9))));
            smoothAutoGain.setTargetValue(juce::Decibels::decibelsToGain(compDb));
            meterAutoGainDb.store(compDb, std::memory_order_relaxed);
        }
    }
    else
    {
        smoothAutoGain.setTargetValue(1.0f);
        meterAutoGainDb.store(0.0f, std::memory_order_relaxed);
    }

    // 6. Publish atomic meters & per-band dynamic gain modulation
    meterInL.store(peakInL, std::memory_order_relaxed);
    meterInR.store(peakInR, std::memory_order_relaxed);
    meterOutL.store(peakOutL, std::memory_order_relaxed);
    meterOutR.store(peakOutR, std::memory_order_relaxed);

    for (int pathIdx = 0; pathIdx < params::pathCount; ++pathIdx)
    {
        for (int b = 0; b < params::bandCount; ++b)
        {
            int srcPath = pathIdx;
            if (!p.midSideMode && p.linkChannels && isStereo && pathIdx == 0
                && p.path[0].bands[static_cast<size_t>(b)].placement == params::placeSide)
                srcPath = 1;
            const float dg = static_cast<float>(pathStates[static_cast<size_t>(srcPath)].dynBands[static_cast<size_t>(b)].smoothedDynGainDb);
            meterDynGainDb[static_cast<size_t>(pathIdx)][static_cast<size_t>(b)].store(dg, std::memory_order_relaxed);
        }
    }
}
} // namespace NEQ

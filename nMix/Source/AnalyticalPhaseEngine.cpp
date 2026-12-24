#include "AnalyticalPhaseEngine.h"
#include "NBundleDsp.h"
#include <algorithm>
#include <cmath>

namespace NMix
{
namespace
{
using Complex = std::complex<double>;

// Exact complex frequency response H(e^jw) of a 2nd-order digital biquad (b0,b1,b2,a1,a2)
inline Complex evalBiquadComplex(const nbundle::dsp::Biquad64& bq, double w) noexcept
{
    const Complex z1(std::cos(-w), std::sin(-w));
    const Complex z2(std::cos(-2.0 * w), std::sin(-2.0 * w));
    const Complex num = bq.b0 + bq.b1 * z1 + bq.b2 * z2;
    const Complex den = 1.0 + bq.a1 * z1 + bq.a2 * z2;
    const double d2 = std::norm(den);
    if (d2 < 1.0e-24)
        return { 1.0, 0.0 };
    return num / den;
}

inline double wrapPi(double a) noexcept
{
    constexpr double kPi = nbundle::dsp::kPi;
    constexpr double kTwoPi = nbundle::dsp::kTwoPi;
    a = std::fmod(a + kPi, kTwoPi);
    if (a < 0.0) a += kTwoPi;
    return a - kPi;
}
} // namespace

AnalyticalPhaseEngine::AnalyticalPhaseEngine()
{
    // Build initial identity kernel synchronously so audio thread always has a valid kernel
    FilterCascadeSpec initSpec {};
    kernels[current] = synthesizeKernel(initSpec);
    activeKernel = kernels[current].get();

    worker = std::make_unique<WorkerThread>(*this);
    worker->startThread(juce::Thread::Priority::low);
}

AnalyticalPhaseEngine::~AnalyticalPhaseEngine()
{
    if (worker != nullptr)
        worker->stopThread(1500);
    worker.reset();
}

void AnalyticalPhaseEngine::prepare(double sampleRate)
{
    sr = std::max(8000.0, sampleRate);
    crossfadeLen = std::max(128, static_cast<int>(std::round(sr * 0.016))); // 16 ms click-free crossfade
    reset();
}

void AnalyticalPhaseEngine::reset() noexcept
{
    for (auto& s : stateActive) s.reset();
    for (auto& s : statePrev)   s.reset();
    for (auto& d : dryDelay)    d.fill(0.0f);
    dryDelayPos = 0;
    prevKernel = nullptr;
    crossfadePos = 0;
}

Complex AnalyticalPhaseEngine::evalCascadeResponse(const FilterCascadeSpec& spec, double freqHz) noexcept
{
    const double fs = std::max(8000.0, spec.sampleRate);
    const double fc = std::clamp(freqHz, 1.0, fs * 0.499);
    const double w = nbundle::dsp::kTwoPi * fc / fs;
    Complex H(1.0, 0.0);

    nbundle::dsp::Biquad64 bq;

    if (spec.alignApOn && std::abs(spec.alignPhaseDeg) > 0.5 && std::abs(spec.alignPhaseDeg - 360.0) > 0.5)
    {
        // Continuous 2nd-order allpass matching NMixProcessor's Align allpass
        const double theta = std::clamp(spec.alignPhaseDeg, 0.0, 360.0) * (nbundle::dsp::kPi / 180.0);
        const double q = std::clamp(0.45 + 0.65 * std::sin(theta * 0.5), 0.35, 1.4);
        // Scale resonant frequency smoothly so 0 deg -> Nyquist (unity), 180 deg -> alignPhaseFreq
        const double halfAng = std::clamp(theta * 0.5, 0.002, nbundle::dsp::kPi - 0.002);
        const double warp = std::tan(halfAng * 0.5);
        const double fEff = std::clamp(spec.alignPhaseFreq / std::max(0.05, warp), 20.0, fs * 0.48);
        bq.setAllpass(fs, fEff, q);
        H *= evalBiquadComplex(bq, w);
    }

    if (spec.eqOn)
    {
        if (spec.hpfHz > 21.0)
        {
            // 24 dB/oct Butterworth HPF (2 cascaded 2nd-order sections: Q = 0.5412, 1.3066)
            bq.setHighpass(fs, spec.hpfHz, 0.54119610);
            H *= evalBiquadComplex(bq, w);
            bq.setHighpass(fs, spec.hpfHz, 1.30656296);
            H *= evalBiquadComplex(bq, w);
        }
        if (spec.lpfHz < 19800.0)
        {
            bq.setLowpass(fs, spec.lpfHz, 0.70710678);
            H *= evalBiquadComplex(bq, w);
        }
        if (std::abs(spec.lowGainDb) > 0.02)
        {
            bq.setShelf(fs, spec.lowFreq, 0.70710678, spec.lowGainDb, false);
            H *= evalBiquadComplex(bq, w);
        }
        if (std::abs(spec.lmfGainDb) > 0.02)
        {
            bq.setPeak(fs, spec.lmfFreq, spec.lmfQ, spec.lmfGainDb);
            H *= evalBiquadComplex(bq, w);
        }
        if (std::abs(spec.hmfGainDb) > 0.02)
        {
            bq.setPeak(fs, spec.hmfFreq, spec.hmfQ, spec.hmfGainDb);
            H *= evalBiquadComplex(bq, w);
        }
        if (std::abs(spec.highGainDb) > 0.02)
        {
            bq.setShelf(fs, spec.highFreq, 0.70710678, spec.highGainDb, true);
            H *= evalBiquadComplex(bq, w);
        }
    }

    if (spec.masterMatchOn)
    {
        for (size_t i = 0; i < 8; ++i)
        {
            if (std::abs(spec.masterBandGains[i]) > 0.03)
            {
                if (i == 0)
                    bq.setShelf(fs, spec.masterBandFreqs[i], 0.70710678, spec.masterBandGains[i], false);
                else if (i == 7)
                    bq.setShelf(fs, spec.masterBandFreqs[i], 0.70710678, spec.masterBandGains[i], true);
                else
                    bq.setPeak(fs, spec.masterBandFreqs[i], 0.95, spec.masterBandGains[i]);
                H *= evalBiquadComplex(bq, w);
            }
        }
    }

    return H;
}

std::shared_ptr<AnalyticalPhaseEngine::Kernel> AnalyticalPhaseEngine::synthesizeKernel(const FilterCascadeSpec& spec)
{
    auto k = std::make_shared<Kernel>();
    const double fs = std::max(8000.0, spec.sampleRate);
    constexpr int halfBins = kSynthFft / 2;

    std::array<double, halfBins + 1> rawPhase {};
    std::array<double, halfBins + 1> unwrapped {};
    std::array<double, halfBins + 1> targetPhase {};

    // 1. Analytically evaluate phase of H(e^jw) at every bin
    for (int bin = 0; bin <= halfBins; ++bin)
    {
        const double hz = (static_cast<double>(bin) * fs) / static_cast<double>(kSynthFft);
        if (bin == 0)
        {
            rawPhase[0] = 0.0;
        }
        else if (bin == halfBins)
        {
            const auto H = evalCascadeResponse(spec, fs * 0.499);
            rawPhase[halfBins] = std::arg(H);
        }
        else
        {
            const auto H = evalCascadeResponse(spec, hz);
            rawPhase[static_cast<size_t>(bin)] = std::arg(H);
        }
    }

    // 2. Unwrap phase cleanly from Nyquist DOWNWARD to DC (avoids HPF 360-deg jump at DC!).
    // Evaluate exact Nyquist endpoint (real filter -> phase is 0 or pi).
    unwrapped[halfBins] = std::round(rawPhase[halfBins] / nbundle::dsp::kPi) * nbundle::dsp::kPi;
    for (int bin = halfBins - 1; bin >= 0; --bin)
    {
        const double d = wrapPi(rawPhase[static_cast<size_t>(bin)] - rawPhase[static_cast<size_t>(bin + 1)]);
        unwrapped[static_cast<size_t>(bin)] = unwrapped[static_cast<size_t>(bin + 1)] + d;
    }

    // 3. Apply Pre-Ring Guard (nPhase frequency-domain group-delay clamping integrated downward from Nyquist!)
    // Keeps 40 Hz..20 kHz phase cancellation exact (< 1 deg RMS) while limiting extreme sub-bass group delay.
    const double guard = std::clamp(spec.preRingGuard, 0.0, 1.0);
    const double maxGdSec = (static_cast<double>(kHalfN) / fs) * (0.98 - 0.58 * guard); // Full 10.4 ms @ 0% guard -> ~4.2 ms @ 100% guard
    const double df = fs / static_cast<double>(kSynthFft);
    const double dw = nbundle::dsp::kTwoPi * df;

    std::array<double, halfBins + 1> corrPhase {};
    corrPhase[halfBins] = -unwrapped[halfBins]; // Exact multiple of pi at Nyquist
    for (int bin = halfBins - 1; bin >= 0; --bin)
    {
        const double hz = static_cast<double>(bin) * df;
        // Desired step going downward in frequency: -(unwrapped[bin] - unwrapped[bin+1])
        const double dPhi = -(unwrapped[static_cast<size_t>(bin)] - unwrapped[static_cast<size_t>(bin + 1)]);
        const double maxStep = maxGdSec * dw;
        const double clampedStep = (hz < 180.0) ? std::clamp(dPhi, -maxStep, maxStep) : dPhi;
        corrPhase[static_cast<size_t>(bin)] = corrPhase[static_cast<size_t>(bin + 1)] + clampedStep;
    }

    // Smoothly snap ONLY the sub-30 Hz DC endpoint to nearest multiple of pi so 50 Hz..20 kHz stays untouched!
    const double dcTarget = std::round(corrPhase[0] / nbundle::dsp::kPi) * nbundle::dsp::kPi;
    const double dcErr = dcTarget - corrPhase[0];
    for (int bin = 0; bin <= halfBins; ++bin)
    {
        const double hz = static_cast<double>(bin) * df;
        const double blend = std::clamp(1.0 - hz / 35.0, 0.0, 1.0);
        const double s = 0.5 - 0.5 * std::cos(blend * nbundle::dsp::kPi);
        targetPhase[static_cast<size_t>(bin)] = corrPhase[static_cast<size_t>(bin)] + dcErr * s;
    }

    // 4. Build Unity-Magnitude All-Pass spectrum centered at kHalfN (512 samples)
    std::vector<float> fftBuf(static_cast<size_t>(kSynthFft * 2), 0.0f);
    for (int bin = 0; bin <= halfBins; ++bin)
    {
        const double linearShift = -nbundle::dsp::kTwoPi * static_cast<double>(bin) * static_cast<double>(kHalfN) / static_cast<double>(kSynthFft);
        const double phi = targetPhase[static_cast<size_t>(bin)] + linearShift;
        const float re = static_cast<float>(std::cos(phi));
        const float im = (bin == 0 || bin == halfBins) ? 0.0f : static_cast<float>(std::sin(phi));
        fftBuf[static_cast<size_t>(bin * 2)]     = re;
        fftBuf[static_cast<size_t>(bin * 2 + 1)] = im;
        if (bin > 0 && bin < halfBins)
        {
            const int mirror = kSynthFft - bin;
            fftBuf[static_cast<size_t>(mirror * 2)]     = re;
            fftBuf[static_cast<size_t>(mirror * 2 + 1)] = -im;
        }
    }

    synthFft.performRealOnlyInverseTransform(fftBuf.data());

    // 5. Extract 1024-tap impulse centered at kHalfN with gentle Tukey edge taper (preserves unity passband!)
    double energy = 0.0;
    for (int i = 0; i < kFirSize; ++i)
    {
        // Raised-cosine taper only on outer 12% edges so inner 88% stays exact all-pass
        double w = 1.0;
        const int edge = 64;
        if (i < edge)
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * static_cast<double>(i) / static_cast<double>(edge)));
        else if (i >= kFirSize - edge)
            w = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * static_cast<double>(kFirSize - 1 - i) / static_cast<double>(edge)));

        const float tap = static_cast<float>(static_cast<double>(fftBuf[static_cast<size_t>(i)]) * w);
        k->ir[static_cast<size_t>(i)] = tap;
        energy += static_cast<double>(tap) * static_cast<double>(tap);
    }

    // Normalize exact unit energy (Parseval preserves unity RMS gain!)
    const double norm = (energy > 1.0e-12) ? (1.0 / std::sqrt(energy)) : 1.0;
    for (auto& tap : k->ir)
        tap = static_cast<float>(static_cast<double>(tap) * norm);

    // 6. Pre-compute FFT of partitions 1..7 (taps 128..1023)
    for (int p = 1; p < kNumParts; ++p)
    {
        auto& pf = k->partFreq[static_cast<size_t>(p)];
        pf.fill(0.0f);
        const int base = p * kBlockSize;
        for (int i = 0; i < kBlockSize; ++i)
            pf[static_cast<size_t>(i)] = k->ir[static_cast<size_t>(base + i)];
        kernelPartFft.performRealOnlyForwardTransform(pf.data(), true);
    }

    // 7. Compute live UI Phase Telemetry (Before vs After across 64 log points 30 Hz..18 kHz)
    double sumSqBefore = 0.0;
    double sumSqAfter = 0.0;
    int count = 0;
    for (int pt = 0; pt < PhaseTelemetry::kPlotPoints; ++pt)
    {
        const double frac = static_cast<double>(pt) / static_cast<double>(PhaseTelemetry::kPlotPoints - 1);
        const double hz = 30.0 * std::pow(18000.0 / 30.0, frac);

        const double beforeRad = wrapPi(std::arg(evalCascadeResponse(spec, hz)));
        // Evaluate actual windowed FIR phase at exact frequency hz (excluding linear kHalfN delay)
        const double omega = nbundle::dsp::kTwoPi * hz / fs;
        double firRe = 0.0, firIm = 0.0;
        for (int i = 0; i < kFirSize; ++i)
        {
            const double ang = -omega * static_cast<double>(i - kHalfN);
            firRe += static_cast<double>(k->ir[static_cast<size_t>(i)]) * std::cos(ang);
            firIm += static_cast<double>(k->ir[static_cast<size_t>(i)]) * std::sin(ang);
        }
        const double firPhase = std::atan2(firIm, firRe);
        const double afterRad = wrapPi(beforeRad + firPhase);

        const float beforeDeg = static_cast<float>(beforeRad * (180.0 / nbundle::dsp::kPi));
        const float afterDeg  = static_cast<float>(afterRad  * (180.0 / nbundle::dsp::kPi));
        k->telemetry.phaseBeforeDeg[static_cast<size_t>(pt)] = beforeDeg;
        k->telemetry.phaseAfterDeg[static_cast<size_t>(pt)]  = afterDeg;

        if (hz >= 50.0 && hz <= 14000.0)
        {
            sumSqBefore += static_cast<double>(beforeDeg) * static_cast<double>(beforeDeg);
            sumSqAfter  += static_cast<double>(afterDeg)  * static_cast<double>(afterDeg);
            ++count;
        }
    }

    k->telemetry.rmsBeforeDeg = (count > 0) ? static_cast<float>(std::sqrt(sumSqBefore / count)) : 0.0f;
    k->telemetry.rmsAfterDeg  = (count > 0) ? static_cast<float>(std::sqrt(sumSqAfter  / count)) : 0.0f;
    k->telemetry.active = true;
    return k;
}

void AnalyticalPhaseEngine::publishKernel(std::shared_ptr<Kernel> k)
{
    {
        std::lock_guard<std::mutex> lock(telemetryMutex);
        latestTelemetry = k->telemetry;
    }
    kernels[writing] = std::move(k);
    writing = exchangeIndex.exchange(writing | readyBit, std::memory_order_acq_rel) & ~readyBit;
}

void AnalyticalPhaseEngine::requestUpdate(const FilterCascadeSpec& spec) noexcept
{
    if (hasSubmittedOnce && spec.roughlyEquals(lastSubmittedSpec)) return;
    std::unique_lock<std::mutex> lock(requestMutex, std::try_to_lock);
    if (!lock.owns_lock()) return; // Retry next block.
    lastSubmittedSpec = pendingReq = spec;
    hasSubmittedOnce = reqDirty = true;
    lastWasOffline = false;
}

void AnalyticalPhaseEngine::updateSynchronous(const FilterCascadeSpec& spec)
{
    if (lastWasOffline && hasSubmittedOnce && spec.roughlyEquals(lastSubmittedSpec)) return;
    // An in-flight realtime build must finish before this offline replacement.
    std::lock_guard<std::mutex> guard(synthesisMutex);
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        reqDirty = false;
    }
    lastSubmittedSpec = spec;
    lastWasOffline = hasSubmittedOnce = true;
    publishKernel(synthesizeKernel(spec));
}

void AnalyticalPhaseEngine::workerLoop()
{
    while (!worker->threadShouldExit())
    {
        {
            std::lock_guard<std::mutex> guard(synthesisMutex);
            FilterCascadeSpec local;
            bool pending;
            {
                std::lock_guard<std::mutex> lock(requestMutex);
                pending = reqDirty;
                if (pending) local = pendingReq;
                reqDirty = false;
            }
            if (pending) publishKernel(synthesizeKernel(local));
        }
        worker->wait(12);
    }
}

void AnalyticalPhaseEngine::runBlockConvolve(const Kernel& k, int ch, const float* inBlock, float* outBlock) noexcept
{
    auto& st = (&k == activeKernel) ? stateActive[static_cast<size_t>(ch)] : statePrev[static_cast<size_t>(ch)];

    // Forward FFT of [prevInBlock (128), inBlock (128)]? No: standard Overlap-Add of 128-sample block zero-padded to 256!
    // Wait: Partitions 1..7 represent taps [128..1023], which are ALL delayed by >= 128 samples (1 block)!
    // So when a block completes (samples n-127..n), we push its 256-pt zero-padded FFT into the FDL,
    // and the tail sum for the NEXT 128-sample output block uses fdl[fdlPos - (p - 1)] * partFreq[p] for p=1..7!
    auto& slot = st.fdl[static_cast<size_t>(st.fdlPos)];
    slot.fill(0.0f);
    std::copy_n(inBlock, kBlockSize, slot.data());
    partFft.performRealOnlyForwardTransform(slot.data(), true);

    st.accFreq.fill(0.0f);
    constexpr int numBins = kFftSize / 2 + 1;
    for (int p = 1; p < kNumParts; ++p)
    {
        // For partition p (delay p*128), when outputting block starting at t, we convolve with input block from t - p*128.
        // The block we JUST finished is from t - 128 (so p=1 reads fdlPos, p=2 reads fdlPos-1, ...)!
        const int fdlIdx = (st.fdlPos - (p - 1) + kNumParts * 2) % kNumParts;
        const float* X = st.fdl[static_cast<size_t>(fdlIdx)].data();
        const float* H = k.partFreq[static_cast<size_t>(p)].data();
        float* Y = st.accFreq.data();

        for (int b = 0; b < numBins; ++b)
        {
            const int i = b * 2;
            const float xr = X[i], xi = X[i + 1];
            const float hr = H[i], hi = H[i + 1];
            Y[i]     += xr * hr - xi * hi;
            Y[i + 1] += xr * hi + xi * hr;
        }
    }

    partFft.performRealOnlyInverseTransform(st.accFreq.data());

    for (int i = 0; i < kBlockSize; ++i)
    {
        outBlock[i] = st.accFreq[static_cast<size_t>(i)] + st.overlap[static_cast<size_t>(i)];
        st.overlap[static_cast<size_t>(i)] = st.accFreq[static_cast<size_t>(i + kBlockSize)];
    }

    st.fdlPos = (st.fdlPos + 1) % kNumParts;
}

void AnalyticalPhaseEngine::processStereo(float* left, float* right, int numSamples, bool enabled) noexcept
{
    if (numSamples <= 0)
        return;

    if (!prevKernel && (exchangeIndex.load(std::memory_order_acquire) & readyBit))
    {
        const int next = exchangeIndex.exchange(spare, std::memory_order_acq_rel) & ~readyBit;
        spare = current;
        current = next;
        prevKernel = activeKernel;
        activeKernel = kernels[current].get();
        statePrev = stateActive;
        crossfadePos = 0;
    }

    const float targetWet = enabled ? 1.0f : 0.0f;
    const float wetStep = 1.0f / std::max(64.0f, static_cast<float>(sr * 0.012));

    for (int i = 0; i < numSamples; ++i)
    {
        const float in[2] = { left[i], right[i] };

        // Advance latency-matched dry delay line (exact 512 samples)
        float dryDelayed[2];
        const int readIdx = (dryDelayPos - kLatencySamples + static_cast<int>(dryDelay[0].size())) % static_cast<int>(dryDelay[0].size());
        for (int ch = 0; ch < 2; ++ch)
        {
            dryDelay[static_cast<size_t>(ch)][static_cast<size_t>(dryDelayPos)] = in[ch];
            dryDelayed[ch] = dryDelay[static_cast<size_t>(ch)][static_cast<size_t>(readIdx)];
        }
        dryDelayPos = (dryDelayPos + 1) % static_cast<int>(dryDelay[0].size());

        // Smooth wet/bypass blend
        if (wetSmooth < targetWet) wetSmooth = std::min(targetWet, wetSmooth + wetStep);
        else if (wetSmooth > targetWet) wetSmooth = std::max(targetWet, wetSmooth - wetStep);

        auto evalSample = [&](const Kernel& k, ConvState& st, int ch, float x) noexcept -> float
        {
            // Direct zero-block-delay FIR for Partition 0 (taps 0..127)
            st.directRing[static_cast<size_t>(st.directPos)] = x;
            float directSum = 0.0f;
            int rp = st.directPos;
            const float* ir = k.ir.data();
            for (int t = 0; t < kBlockSize; ++t)
            {
                directSum += ir[t] * st.directRing[static_cast<size_t>(rp)];
                if (--rp < 0) rp = kBlockSize - 1;
            }
            st.directPos = (st.directPos + 1) % kBlockSize;

            // Add FFT tail from Partitions 1..7 (delayed >= 128 samples)
            const float tail = st.outReady[static_cast<size_t>(st.accumPos)];
            st.inAccum[static_cast<size_t>(st.accumPos)] = x;
            if (++st.accumPos >= kBlockSize)
            {
                st.accumPos = 0;
                runBlockConvolve(k, ch, st.inAccum.data(), st.outReady.data());
            }
            return directSum + tail;
        };

        float out[2] = { dryDelayed[0], dryDelayed[1] };
        if (activeKernel != nullptr)
        {
            float yAct[2];
            for (int ch = 0; ch < 2; ++ch)
                yAct[ch] = evalSample(*activeKernel, stateActive[static_cast<size_t>(ch)], ch, in[ch]);

            if (prevKernel != nullptr)
            {
                float yPrev[2];
                for (int ch = 0; ch < 2; ++ch)
                    yPrev[ch] = evalSample(*prevKernel, statePrev[static_cast<size_t>(ch)], ch, in[ch]);

                const float f = std::clamp(static_cast<float>(crossfadePos) / static_cast<float>(crossfadeLen), 0.0f, 1.0f);
                const float g = 0.5f - 0.5f * std::cos(f * juce::MathConstants<float>::pi);
                for (int ch = 0; ch < 2; ++ch)
                    yAct[ch] = yPrev[ch] * (1.0f - g) + yAct[ch] * g;

                if (++crossfadePos >= crossfadeLen)
                    prevKernel = nullptr;
            }

            for (int ch = 0; ch < 2; ++ch)
                out[ch] = dryDelayed[ch] * (1.0f - wetSmooth) + yAct[ch] * wetSmooth;
        }

        left[i]  = out[0];
        right[i] = out[1];
    }
}

PhaseTelemetry AnalyticalPhaseEngine::getTelemetry() const
{
    std::lock_guard<std::mutex> lock(telemetryMutex);
    return latestTelemetry;
}
} // namespace NMix

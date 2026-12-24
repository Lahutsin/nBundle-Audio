#include "NCleanProcessor.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace NClean
{
namespace
{
// 64-bit TPT SVF surgical notch (m0 = 1, m1 = -depth * k, m2 = 0 -> exact unity away from f0, deep null at f0)
inline void configureSurgicalNotch(nbundle::dsp::TptSvf64& svf,
                                   double sr,
                                   double freqHz,
                                   double q,
                                   double depth) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double fc = std::clamp(freqHz, 15.0, fs * 0.45);
    const double g  = std::tan(nbundle::dsp::kPi * fc / fs);
    const double k  = 1.0 / std::clamp(q, 1.0, 80.0);
    const double a1 = 1.0 / (1.0 + g * (g + k));
    svf.g  = g;
    svf.k  = k;
    svf.a1 = a1;
    svf.a2 = g * a1;
    svf.a3 = g * svf.a2;
    svf.m0 = 1.0;
    svf.m1 = -std::clamp(depth, 0.0, 1.0) * k;
    svf.m2 = 0.0;
}

// Fast, high-accuracy Exponential Integral E1(v) (Abramowitz & Stegun 5.1.53 & 5.1.56, < 2e-7 error)
inline double expIntegralE1(double v) noexcept
{
    const double x = std::clamp(v, 1.0e-6, 40.0);
    if (x <= 1.0)
    {
        return -std::log(x)
            - 0.57721566
            + x * (0.99999193
            + x * (-0.24991055
            + x * (0.05519968
            + x * (-0.00976004
            + x * 0.00107857))));
    }
    const double num = (((x + 8.5733287401) * x + 18.0590169730) * x + 8.6347608925) * x + 0.2677737343;
    const double den = (((x + 9.5733223454) * x + 25.6329561486) * x + 21.0996530827) * x + 3.9584969228;
    return (std::exp(-x) / x) * (num / den);
}

inline float powerToSpecDb(float power) noexcept
{
    // Normalize 1024-pt Hann FFT power so 0 dBFS full-scale sine reads near 0 dB
    constexpr float kNorm = 4.0f / (static_cast<float>(kFftSize) * static_cast<float>(kFftSize) * 0.25f);
    const float scaled = std::max(1.0e-12f, power * kNorm);
    return std::clamp(10.0f * std::log10(scaled), -96.0f, 6.0f);
}
} // namespace

DspProcessor::DspProcessor()
{
    // Periodic Hann window: sum_{m=0..3} w^2(n + m*N/4) == 1.5 exactly (COLA-exact for 75% overlap)
    constexpr double kInvCola = 1.0 / 1.5;
    for (int i = 0; i < kFftSize; ++i)
    {
        const double w = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kFftSize)));
        analysisWin[static_cast<size_t>(i)]  = static_cast<float>(w);
        synthesisWin[static_cast<size_t>(i)] = static_cast<float>(w * kInvCola);
    }

    dispInDb.fill(-96.0f);
    dispOutDb.fill(-96.0f);
    dispNoiseDb.fill(-96.0f);
    dispRedDb.fill(0.0f);
    telemetry.inSpecDb.fill(-96.0f);
    telemetry.outSpecDb.fill(-96.0f);
    telemetry.noiseFloorDb.fill(-96.0f);
    telemetry.reductionDb.fill(0.0f);
}

void DspProcessor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    using namespace NClean::params;
    pPower.bind(apvts, kPower, 1.0f);
    pListenMode.bind(apvts, kListenMode, 0.0f);
    pMix.bind(apvts, kMix, 100.0f);
    pOutTrimDb.bind(apvts, kOutTrimDb, 0.0f);

    pRumbleHz.bind(apvts, kRumbleHz, 0.0f);
    pDeHumMode.bind(apvts, kDeHumMode, 0.0f);
    pDeHumAmount.bind(apvts, kDeHumAmount, 75.0f);
    pDeHumHarmonics.bind(apvts, kDeHumHarmonics, 5.0f);

    pDeClickAmount.bind(apvts, kDeClickAmount, 0.0f);
    pDeClickSens.bind(apvts, kDeClickSens, 55.0f);

    pDenoiseMode.bind(apvts, kDenoiseMode, 0.0f);
    pLearnNoise.bind(apvts, kLearnNoise, 0.0f);
    pDenoiseReduction.bind(apvts, kDenoiseReduction, 12.0f);
    pDenoiseThresh.bind(apvts, kDenoiseThresh, 0.0f);
    pSmoothness.bind(apvts, kSmoothness, 50.0f);
    pDereverbAmount.bind(apvts, kDereverbAmount, 0.0f);
    pDereverbTailMs.bind(apvts, kDereverbTailMs, 450.0f);
    pDereverbFocus.bind(apvts, kDereverbFocus, 50.0f);
    pVoiceFocus.bind(apvts, kVoiceFocus, 35.0f);
    paramsBound = true;
}

void DspProcessor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    paramCoeff = 1.0 - std::exp(-1.0 / (sr * 0.012)); // 12 ms smooth parameter ramping
    clickEnvAlpha = 1.0 - std::exp(-1.0 / (sr * 0.025)); // 25 ms local innovation baseline
    sigEnvAlpha   = 1.0 - std::exp(-1.0 / (sr * 0.015));
    maxClickRunSamples = std::clamp(static_cast<int>(std::round(sr * 0.0022)), 24, 256);

    // Precompute log-spaced OLED spectrum bin ranges (20 Hz .. 20 kHz)
    constexpr double fMin = 20.0;
    const double fMax = std::min(20000.0, sr * 0.495);
    const double ratio = fMax / fMin;
    const double binHz = sr / static_cast<double>(kFftSize);

    for (int i = 0; i < kSpecPoints; ++i)
    {
        const double t0 = static_cast<double>(i) / static_cast<double>(kSpecPoints);
        const double t1 = static_cast<double>(i + 1) / static_cast<double>(kSpecPoints);
        const double f0 = fMin * std::pow(ratio, t0);
        const double f1 = fMin * std::pow(ratio, t1);
        specBinLow[static_cast<size_t>(i)]  = static_cast<float>(std::clamp(f0 / binHz, 1.0, static_cast<double>(kNumBins - 1)));
        specBinHigh[static_cast<size_t>(i)] = static_cast<float>(std::clamp(f1 / binHz, 1.0, static_cast<double>(kNumBins - 1)));
    }

    reset();
}

void DspProcessor::reset() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        rumbleHpf[static_cast<size_t>(ch)][0].reset();
        rumbleHpf[static_cast<size_t>(ch)][1].reset();
        for (int h = 0; h < kMaxHarmonics; ++h)
            humNotches[static_cast<size_t>(ch)][static_cast<size_t>(h)].reset();
        deClickCh[static_cast<size_t>(ch)].reset();
        inRing[static_cast<size_t>(ch)].fill(0.0f);
        olaRing[static_cast<size_t>(ch)].fill(0.0f);
        dryDelay[static_cast<size_t>(ch)].fill(0.0f);
        stage2Delay[static_cast<size_t>(ch)].fill(0.0f);
        fftWork[static_cast<size_t>(ch)].fill(0.0f);
    }

    lastRumbleHz = -1.0f;
    lastDeHumMode = -1;
    lastDeHumAmt = -1.0f;
    lastDeHumHarmonics = -1;
    rumbleBlend = 0.0;
    humBlend = 0.0;
    humEnergyIn = 0.0;
    humEnergyRemoved = 0.0;

    clickMeterSmooth = 0.0f;
    clickCounterAccum = 0;
    clickCounterDecaySamples = 0;

    inWritePos = 0;
    outReadPos = 0;
    delayWritePos = 0;
    hopCount = 0;

    curPower.fill(0.0f);
    smoothedPower.fill(0.0f);
    prevCleanPsd.fill(0.0f);
    adaptiveNoisePsd.fill(1.0e-12f);
    noiseSmoothed.fill(1.0e-12f);
    gainRaw.fill(1.0f);
    gainSmooth.fill(1.0f);
    gainPrev.fill(1.0f);

    for (auto& sw : minSubWin)
        sw.fill(1.0e12f);
    minSubSlot = 0;
    minSubFrame = 0;
    speechProb.fill(0.0f);
    adaptiveFrameCount = 0;

    for (auto& eh : earlyPowerHist)
        eh.fill(0.0f);
    earlyHistPos = 0;
    lateReverbPsd.fill(0.0f);

    wasLearning = false;
    learnFrameCount = 0;

    powerGain = paramsBound ? (pPower.loadBool() ? 1.0 : 0.0) : 1.0;
    mixSmooth = paramsBound ? static_cast<double>(std::clamp(pMix.load(), 0.0f, 100.0f)) * 0.01 : 1.0;
    outGainSmooth = paramsBound ? nbundle::dsp::dbToLin(static_cast<double>(pOutTrimDb.load())) : 1.0;

    dispInDb.fill(-96.0f);
    dispOutDb.fill(-96.0f);
    dispNoiseDb.fill(-96.0f);
    dispRedDb.fill(0.0f);
    dispAvgRedDb = 0.0f;

    const juce::SpinLock::ScopedLockType sl(telemetryLock);
    telemetry = MeterSnapshot {};
    telemetry.sampleRate = sr;
    telemetry.pdcSamples = kPdcSamples;
    telemetry.hasLearnedProfile = hasLearnedProfile.load(std::memory_order_relaxed);
    telemetry.inSpecDb.fill(-96.0f);
    telemetry.outSpecDb.fill(-96.0f);
    telemetry.noiseFloorDb.fill(-96.0f);
    telemetry.reductionDb.fill(0.0f);
}

void DspProcessor::updateStage1Filters(float rumbleHz, int deHumMode, float deHumAmtPct, int harmonics) noexcept
{
    const float clampedRumble = std::clamp(rumbleHz, 0.0f, 180.0f);
    if (std::abs(clampedRumble - lastRumbleHz) > 0.1f)
    {
        lastRumbleHz = clampedRumble;
        const double fc = std::max(20.0, static_cast<double>(clampedRumble));
        // Exact 4th-order Butterworth (24 dB/oct, maximally flat passband)
        constexpr double kQ1 = 0.541196100146197;
        constexpr double kQ2 = 1.3065629648763766;
        for (int ch = 0; ch < 2; ++ch)
        {
            rumbleHpf[static_cast<size_t>(ch)][0].setHighpass(sr, fc, kQ1);
            rumbleHpf[static_cast<size_t>(ch)][1].setHighpass(sr, fc, kQ2);
        }
    }

    const int clampedHarm = std::clamp(harmonics, 1, kMaxHarmonics);
    if (deHumMode != lastDeHumMode || std::abs(deHumAmtPct - lastDeHumAmt) > 0.05f || clampedHarm != lastDeHumHarmonics)
    {
        lastDeHumMode = deHumMode;
        lastDeHumAmt = deHumAmtPct;
        lastDeHumHarmonics = clampedHarm;

        const double baseHz = (deHumMode == 1) ? 50.0 : 60.0;
        const double amt = std::clamp(static_cast<double>(deHumAmtPct) * 0.01, 0.0, 1.0);
        // Smooth nonlinear depth: 75% -> ~30 dB notch, 100% -> full null (>50 dB), 0% -> 0 dB
        const double depth = (deHumMode == 0 || amt <= 1.0e-4) ? 0.0 : (1.0 - std::pow(1.0 - amt, 2.5));

        for (int h = 0; h < kMaxHarmonics; ++h)
        {
            const double freq = baseHz * static_cast<double>(h + 1);
            const double q = 34.0 + 1.5 * static_cast<double>(h); // Q = 34..44.5 surgical notch comb
            const double hDepth = (h < clampedHarm && freq < sr * 0.44) ? depth : 0.0;
            for (int ch = 0; ch < 2; ++ch)
                configureSurgicalNotch(humNotches[static_cast<size_t>(ch)][static_cast<size_t>(h)], sr, freq, q, hDepth);
        }
    }
}

double DspProcessor::processDeClickSample(int ch, double x, float amount, float sens, bool& clickedOut) noexcept
{
    clickedOut = false;
    auto& st = deClickCh[static_cast<size_t>(ch)];
    auto& h = st.cleanHist;
    auto& r = st.rawHist;

    const double absX = std::abs(x);
    st.sigEnv += sigEnvAlpha * (absX - st.sigEnv);

    // Warm-up guard: seed history on initial samples so signal onset never false-triggers
    if (st.warmSamples < 8)
    {
        const double rawInnov = (st.warmSamples >= 3) ? std::abs(x - (3.0 * r[0] - 3.0 * r[1] + r[2])) : 0.0;
        if (st.warmSamples >= 3)
            st.envSlow = std::max(st.envSlow, rawInnov);
        h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = x;
        r[3] = r[2]; r[2] = r[1]; r[1] = r[0]; r[0] = x;
        ++st.warmSamples;
        return x;
    }

    // 3rd-order backward-difference high-pass innovation against clean history:
    // Suppresses smooth tones (1 kHz) by >50 dB while isolating 1-3 sample & 0.2-2 ms mouth clicks at 0 dB.
    const double quadPred = 3.0 * h[0] - 3.0 * h[1] + h[2];
    const double innov = x - quadPred;
    const double absInnov = std::abs(innov);

    // Sensitivity maps threshold multiplier: 0% -> 14.0x, 50% -> 7.5x, 100% -> 3.5x
    const double sensNorm = std::clamp(static_cast<double>(sens) * 0.01, 0.0, 1.0);
    const double kMult = 14.0 - 10.5 * sensNorm;
    const double minFloor = 0.0030 * (1.25 - 0.85 * sensNorm);
    const double hfGuard = st.sigEnv * 0.040 * (1.2 - 0.75 * sensNorm);
    const double threshold = std::max({ minFloor, st.envSlow * kMult, hfGuard });

    double cleanSample = x;
    bool impulseDetected = false;
    if (st.cooldown > 0)
    {
        --st.cooldown;
    }
    else if (absInnov > threshold)
    {
        if (st.repairRun < maxClickRunSamples)
        {
            impulseDetected = true;
        }
        else
        {
            // Sustained high-frequency transient (not a micro-click): resync cleanly & cool down
            st.repairRun = 0;
            st.cooldown = 16;
            h = r;
        }
    }

    if (impulseDetected)
    {
        clickedOut = true;
        double pred = quadPred;
        if (st.repairRun == 0)
        {
            st.lastSlope = h[0] - h[1];
            pred = quadPred;
        }
        else if (st.repairRun < 4)
        {
            // Exact quadratic continuation across 1..4 sample clicks
            pred = quadPred;
            st.lastSlope = (pred - h[0]) * 0.94;
        }
        else
        {
            // Stable damped continuation for longer 0.5-2 ms mouth pops
            st.lastSlope *= 0.86;
            pred = h[0] * 0.96 + st.lastSlope;
        }

        const double localBound = std::max(0.05, st.sigEnv * 3.5);
        cleanSample = std::clamp(pred, -localBound, localBound);
        ++st.repairRun;
    }
    else
    {
        // Freeze baseline during click; resume adaptive baseline when clean.
        // Because absInnov <= threshold here, x already matches quadPred smoothly — no step perturbation!
        st.envSlow += clickEnvAlpha * (absInnov - st.envSlow);
        st.repairRun = 0;
        cleanSample = x;
    }

    // Shift clean & raw history
    h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = cleanSample;
    r[3] = r[2]; r[2] = r[1]; r[1] = r[0]; r[0] = x;

    const double amt = std::clamp(static_cast<double>(amount) * 0.01, 0.0, 1.0);
    return x + amt * (cleanSample - x);
}

void DspProcessor::processSpectralFrame(int activeChannels,
                                        int denoiseMode,
                                        bool learnNow,
                                        float denoiseRedDb,
                                        float denoiseThreshDb,
                                        float smoothnessPct,
                                        float dereverbAmtPct,
                                        float dereverbTailMs,
                                        float dereverbFocusPct,
                                        float voiceFocusPct) noexcept
{
    // Reload learned profile from state deserialization if pending (non-blocking)
    if (pendingProfileReload.exchange(false, std::memory_order_acq_rel))
    {
        const juce::SpinLock::ScopedTryLockType tl(profileLock);
        if (tl.isLocked())
        {
            if (savedProfileValid)
            {
                learnedNoisePsd = savedLearnedPsd;
                learnedProfileSr = savedProfileSr;
                hasLearnedProfile.store(true, std::memory_order_release);
            }
            else
            {
                learnedNoisePsd.fill(0.0f);
                hasLearnedProfile.store(false, std::memory_order_release);
            }
        }
        else
        {
            pendingProfileReload.store(true, std::memory_order_release);
        }
    }

    // 1. Window & Forward Real FFT per active channel
    for (int ch = 0; ch < activeChannels; ++ch)
    {
        auto& work = fftWork[static_cast<size_t>(ch)];
        const auto& ring = inRing[static_cast<size_t>(ch)];
        for (int i = 0; i < kFftSize; ++i)
        {
            const int idx = (inWritePos + i) & kInMask;
            work[static_cast<size_t>(i)] = ring[static_cast<size_t>(idx)] * analysisWin[static_cast<size_t>(i)];
        }
        std::fill(work.begin() + kFftSize, work.end(), 0.0f);
        fft.performRealOnlyForwardTransform(work.data(), true);
    }

    // 2. Stereo-linked Power Spectrum P[k]
    const float invCh = (activeChannels > 1) ? 0.5f : 1.0f;
    for (int k = 0; k < kNumBins; ++k)
    {
        const size_t kk = static_cast<size_t>(k);
        float p = 0.0f;
        for (int ch = 0; ch < activeChannels; ++ch)
        {
            const float re = fftWork[static_cast<size_t>(ch)][kk * 2];
            const float im = fftWork[static_cast<size_t>(ch)][kk * 2 + 1];
            p += (re * re + im * im);
        }
        curPower[kk] = p * invCh;
    }

    // 3. Learned Noise Profile Capture (if LEARN active)
    if (learnNow)
    {
        if (!wasLearning)
        {
            learnFrameCount = 0;
            learnedNoisePsd.fill(0.0f);
        }
        ++learnFrameCount;
        const float alpha = (learnFrameCount <= 24)
            ? (1.0f / static_cast<float>(learnFrameCount))
            : 0.04f;
        for (int k = 0; k < kNumBins; ++k)
        {
            const size_t kk = static_cast<size_t>(k);
            learnedNoisePsd[kk] += alpha * (curPower[kk] - learnedNoisePsd[kk]);
        }
        learnedProfileSr = sr;
        hasLearnedProfile.store(true, std::memory_order_release);

        // Publish updated profile snapshot for state serialization
        const juce::SpinLock::ScopedTryLockType tl(profileLock);
        if (tl.isLocked())
        {
            savedLearnedPsd = learnedNoisePsd;
            savedProfileSr = sr;
            savedProfileValid = true;
        }
    }
    else if (wasLearning && learnFrameCount > 0)
    {
        // Finalize snapshot on Learn release
        const juce::SpinLock::ScopedLockType sl(profileLock);
        savedLearnedPsd = learnedNoisePsd;
        savedProfileSr = sr;
        savedProfileValid = true;
    }
    wasLearning = learnNow;

    // 4. Adaptive Minimum-Statistics + Spectral-Valley Tonal Guard Noise Tracker
    ++adaptiveFrameCount;
    for (int k = 0; k < kNumBins; ++k)
    {
        const size_t kk = static_cast<size_t>(k);
        const float pk = curPower[kk];
        if (adaptiveFrameCount == 1)
            smoothedPower[kk] = pk;
        else
            smoothedPower[kk] = 0.78f * smoothedPower[kk] + 0.22f * pk;
    }

    for (int k = 0; k < kNumBins; ++k)
    {
        const size_t kk = static_cast<size_t>(k);
        const float sk = smoothedPower[kk];

        // Spectral-valley tonal guard: check neighboring bins +/-4..6 away (~190..280 Hz)
        // Broadband hiss has similar power in neighbors; narrowband vocal/instrument harmonics tower above neighbors!
        const int km6 = std::max(1, k - 6);
        const int km4 = std::max(1, k - 4);
        const int kp4 = std::min(kNumBins - 1, k + 4);
        const int kp6 = std::min(kNumBins - 1, k + 6);
        const float valley = std::min({ smoothedPower[static_cast<size_t>(km6)],
                                        smoothedPower[static_cast<size_t>(km4)],
                                        smoothedPower[static_cast<size_t>(kp4)],
                                        smoothedPower[static_cast<size_t>(kp6)] });
        const float tonalCap = std::max(1.0e-15f, valley * 1.90f);

        if (adaptiveFrameCount == 1)
        {
            const float initEst = std::min(std::max(1.0e-14f, sk), tonalCap);
            adaptiveNoisePsd[kk] = initEst;
            for (int w = 0; w < kMinSubWindows; ++w)
                minSubWin[static_cast<size_t>(w)][kk] = initEst;
            speechProb[kk] = (sk > tonalCap * 2.0f) ? 1.0f : 0.0f;
            continue;
        }

        // Sliding sub-window minimum tracker
        auto& curSub = minSubWin[static_cast<size_t>(minSubSlot)][kk];
        if (sk < curSub)
            curSub = sk;

        float sMin = minSubWin[0][kk];
        for (int w = 1; w < kMinSubWindows; ++w)
            sMin = std::min(sMin, minSubWin[static_cast<size_t>(w)][kk]);

        const float srRatio = sk / std::max(1.0e-18f, std::min(sMin, tonalCap));
        const float instantSpeech = (srRatio > 2.4f) ? 1.0f : ((srRatio < 1.5f) ? 0.0f : (srRatio - 1.5f) / 0.9f);
        speechProb[kk] = 0.75f * speechProb[kk] + 0.25f * instantSpeech;

        // Fast downward track, speech-protected slow upward track
        float nEst = adaptiveNoisePsd[kk];
        if (adaptiveFrameCount <= 12)
        {
            const float target = std::min(sk, tonalCap);
            nEst += (1.0f / static_cast<float>(adaptiveFrameCount)) * (target - nEst);
        }
        else if (sk < nEst)
        {
            nEst = 0.72f * nEst + 0.28f * sk;
        }
        else
        {
            const float alphaD = 0.86f + 0.138f * speechProb[kk]; // 0.86 in noise, 0.998 during sustained voice/notes
            nEst = alphaD * nEst + (1.0f - alphaD) * std::min(sk, tonalCap);
        }

        // Prevent noise floor from latching onto narrowband tones or loud transients
        const float msCeiling = std::max(1.0e-15f, std::min(sMin * 2.2f, tonalCap * 1.25f));
        if (nEst > msCeiling)
            nEst = 0.82f * nEst + 0.18f * std::min(sMin * 1.45f, tonalCap);

        adaptiveNoisePsd[kk] = std::max(1.0e-15f, nEst);
    }

    if (++minSubFrame >= kMinSubWinLen)
    {
        minSubFrame = 0;
        minSubSlot = (minSubSlot + 1) % kMinSubWindows;
        for (int k = 0; k < kNumBins; ++k)
            minSubWin[static_cast<size_t>(minSubSlot)][static_cast<size_t>(k)] = std::max(1.0e-14f, smoothedPower[static_cast<size_t>(k)]);
    }

    // Select active noise floor profile + mild 3-bin spectral smoothing for variance reduction
    const bool useLearned = (denoiseMode == 1) && hasLearnedProfile.load(std::memory_order_acquire);
    const auto& activeNoiseSrc = useLearned ? learnedNoisePsd : adaptiveNoisePsd;
    for (int k = 0; k < kNumBins; ++k)
    {
        const size_t kk = static_cast<size_t>(k);
        const float nC = activeNoiseSrc[kk];
        const float nL = (k > 0) ? activeNoiseSrc[kk - 1] : nC;
        const float nR = (k + 1 < kNumBins) ? activeNoiseSrc[kk + 1] : nC;
        noiseSmoothed[kk] = std::max(1.0e-15f, 0.2f * nL + 0.6f * nC + 0.2f * nR);
    }

    // 5. Check if Spectral Stage is completely neutral (exact COLA unity bypass!)
    const bool denoiseActive  = (denoiseRedDb > 0.05f) && !learnNow;
    const bool dereverbActive = (dereverbAmtPct > 0.1f) && !learnNow;

    if (!denoiseActive && !dereverbActive)
    {
        gainPrev.fill(1.0f);
        prevCleanPsd = curPower;
        // Still feed dereverb history so enabling it is seamless
        earlyPowerHist[static_cast<size_t>(earlyHistPos)] = curPower;
        earlyHistPos = (earlyHistPos + 1) % kEarlyHops;
        lateReverbPsd.fill(0.0f);
    }
    else
    {
        const float gMinDn = static_cast<float>(nbundle::dsp::dbToLin(-static_cast<double>(std::clamp(denoiseRedDb, 0.0f, 36.0f))));
        const float threshPow = static_cast<float>(std::pow(10.0, static_cast<double>(std::clamp(denoiseThreshDb, -18.0f, 18.0f)) * 0.1));
        const float overSub = useLearned ? 1.35f : 1.25f;
        const float smoothNorm = std::clamp(smoothnessPct * 0.01f, 0.0f, 1.0f);
        const float alphaDD = 0.94f + 0.04f * smoothNorm; // 0.94..0.98 Ephraim-Malah Decision-Directed smoothing
        const float voiceNorm = std::clamp(voiceFocusPct * 0.01f, 0.0f, 1.0f);

        const float revAmt = std::clamp(dereverbAmtPct * 0.01f, 0.0f, 1.0f);
        const float revFocus = std::clamp(dereverbFocusPct * 0.01f, 0.0f, 1.0f);
        const float hopMs = static_cast<float>((static_cast<double>(kHopSize) / sr) * 1000.0);
        const float tauPowerMs = std::max(10.0f, std::clamp(dereverbTailMs, 100.0f, 1500.0f) / 13.8155f);
        const float revDecay = std::exp(-hopMs / tauPowerMs);
        const int oldestEarlyPos = earlyHistPos; // circular buffer oldest entry

        const float binHz = static_cast<float>(sr / static_cast<double>(kFftSize));

        for (int k = 0; k < kNumBins; ++k)
        {
            const size_t kk = static_cast<size_t>(k);
            const float freq = static_cast<float>(k) * binHz;
            const float pk = curPower[kk];

            // --- A) Cohen OM-LSA / Ephraim-Malah Decision-Directed MMSE Spectral De-Noise ---
            float gDn = 1.0f;
            if (denoiseActive)
            {
                const float nEff = std::max(1.0e-15f, noiseSmoothed[kk] * threshPow * overSub);
                const float gamma = std::clamp(pk / nEff, 1.0e-4f, 1.0e6f);
                const float xiPrev = prevCleanPsd[kk] / nEff;
                const float xi = std::max(1.0e-4f, alphaDD * xiPrev + (1.0f - alphaDD) * std::max(0.0f, gamma - 1.0f));

                const double xiRatio = static_cast<double>(xi) / (1.0 + static_cast<double>(xi));
                const double v = xiRatio * static_cast<double>(gamma);
                const double gLsa = std::clamp(xiRatio * std::exp(0.5 * expIntegralE1(v)), static_cast<double>(gMinDn), 1.0);

                // Optimally-Modified LSA (OM-LSA) Speech Presence Probability weighting:
                // Preserves tonal/vocal peaks (pSpp -> 1.0) while cleanly reaching full reduction depth in noise pauses (pSpp -> 0.0)
                const double lr = (1.0 + static_cast<double>(xi)) * std::exp(-std::min(25.0, 1.45 * v));
                const double pSpp = 1.0 / (1.0 + 3.2 * lr);
                const double gOmLsa = std::pow(gLsa, pSpp) * std::pow(static_cast<double>(gMinDn), 1.0 - pSpp);
                gDn = static_cast<float>(std::clamp(gOmLsa, static_cast<double>(gMinDn), 1.0));

                // Spectral Tone Preservation / Voice & HF Air Protect (lifts tonal vocal formants 1.5-14 kHz)
                if (voiceNorm > 0.01f && freq >= 1200.0f && freq <= 15000.0f && xi > 1.2f)
                {
                    const float tonalConf = std::clamp((xi - 1.2f) / 4.5f, 0.0f, 1.0f);
                    const float bandShape = (freq < 2200.0f) ? ((freq - 1200.0f) / 1000.0f)
                                          : (freq > 11000.0f ? std::max(0.25f, 1.0f - (freq - 11000.0f) / 5000.0f) : 1.0f);
                    const float lift = voiceNorm * 0.65f * tonalConf * bandShape;
                    gDn += lift * (1.0f - gDn);
                }
            }

            const float pPostDn = pk * gDn * gDn;
            prevCleanPsd[kk] = pPostDn;

            // --- B) Spectral Late-Reverb Tail Estimator & Suppressor ---
            const float pDelayed = earlyPowerHist[static_cast<size_t>(oldestEarlyPos)][kk];
            earlyPowerHist[static_cast<size_t>(earlyHistPos)][kk] = pPostDn;

            float gRev = 1.0f;
            if (dereverbActive)
            {
                // Mid-high diffuse room focus weighting
                float focusW = 1.0f;
                if (revFocus > 0.01f)
                {
                    float shape = 1.15f;
                    if (freq < 220.0f)
                        shape = 0.45f + 0.70f * std::clamp(freq / 220.0f, 0.0f, 1.0f);
                    else if (freq > 8000.0f)
                        shape = std::max(0.60f, 1.15f - 0.55f * ((freq - 8000.0f) / 8000.0f));
                    focusW = 1.0f + revFocus * (shape - 1.0f);
                }

                const float seed = (0.30f + 0.45f * revAmt) * focusW;
                lateReverbPsd[kk] = std::max(lateReverbPsd[kk] * revDecay, pDelayed * seed);

                // Protect rising/sustained direct sound onsets while suppressing decaying diffuse tails
                const float ratioToDel = pPostDn / std::max(1.0e-18f, pDelayed);
                const float decayWeight = (pDelayed > 1.0e-14f)
                    ? std::clamp((0.92f - ratioToDel) / 0.35f, 0.20f, 1.0f)
                    : 1.0f;

                const float revEst = lateReverbPsd[kk] * (0.45f + 1.55f * revAmt) * decayWeight;
                const float directEst = std::max(0.0f, pPostDn - revEst);
                const float gMinRev = static_cast<float>(nbundle::dsp::dbToLin(-22.0 * static_cast<double>(revAmt * focusW)));
                const float gRawRev = std::sqrt(directEst / std::max(1.0e-18f, pPostDn));
                gRev = std::clamp(gRawRev, gMinRev, 1.0f);
            }
            else
            {
                lateReverbPsd[kk] *= revDecay;
            }

            gainRaw[kk] = std::clamp(gDn * gRev, 0.01f, 1.0f);
        }
        earlyHistPos = (earlyHistPos + 1) % kEarlyHops;

        // 6. 3-bin Frequency Smoothing + Asymmetric Temporal Smoothing (zero musical noise)
        const float freqSmooth = 0.08f + 0.24f * smoothNorm; // center weight 0.84..0.52
        const float tempAttack  = 0.55f - 0.20f * smoothNorm; // fast opening on voice/transients
        const float tempRelease = 0.25f - 0.14f * smoothNorm; // smooth closing in noise/reverb

        for (int k = 0; k < kNumBins; ++k)
        {
            const size_t kk = static_cast<size_t>(k);
            const float gC = gainRaw[kk];
            const float gL = (k > 0) ? gainRaw[kk - 1] : gC;
            const float gR = (k + 1 < kNumBins) ? gainRaw[kk + 1] : gC;
            const float gFreq = gC * (1.0f - 2.0f * freqSmooth) + (gL + gR) * freqSmooth;

            const float prev = gainPrev[kk];
            const float c = (gFreq > prev) ? tempAttack : tempRelease;
            const float gFinal = prev + c * (gFreq - prev);
            gainSmooth[kk] = gFinal;
            gainPrev[kk] = gFinal;
        }

        // 7. Apply Spectral Gains to Complex Spectrum + Mirror Conjugate Symmetry
        for (int ch = 0; ch < activeChannels; ++ch)
        {
            auto& work = fftWork[static_cast<size_t>(ch)];
            work[0] *= gainSmooth[0];
            work[1] = 0.0f;
            work[kFftSize] *= gainSmooth[static_cast<size_t>(kFftSize / 2)];
            work[kFftSize + 1] = 0.0f;

            for (int k = 1; k < kFftSize / 2; ++k)
            {
                const float g = gainSmooth[static_cast<size_t>(k)];
                const size_t idx = static_cast<size_t>(k * 2);
                const float re = work[idx] * g;
                const float im = work[idx + 1] * g;
                work[idx] = re;
                work[idx + 1] = im;

                // Mirror conjugate for backend-independent JUCE IFFT
                const size_t mirrorIdx = static_cast<size_t>((kFftSize - k) * 2);
                work[mirrorIdx] = re;
                work[mirrorIdx + 1] = -im;
            }
        }
    }

    // Mirror conjugate symmetry on neutral path too so all JUCE FFT backends reconstruct bit-identically
    if (!denoiseActive && !dereverbActive)
    {
        for (int ch = 0; ch < activeChannels; ++ch)
        {
            auto& work = fftWork[static_cast<size_t>(ch)];
            work[1] = 0.0f;
            work[kFftSize + 1] = 0.0f;
            for (int k = 1; k < kFftSize / 2; ++k)
            {
                const size_t idx = static_cast<size_t>(k * 2);
                const size_t mirrorIdx = static_cast<size_t>((kFftSize - k) * 2);
                work[mirrorIdx] = work[idx];
                work[mirrorIdx + 1] = -work[idx + 1];
            }
        }
    }

    // 8. Inverse FFT & Exact 75% Overlap-Add into olaRing at (outReadPos + 1)
    for (int ch = 0; ch < activeChannels; ++ch)
    {
        auto& work = fftWork[static_cast<size_t>(ch)];
        fft.performRealOnlyInverseTransform(work.data());

        auto& ola = olaRing[static_cast<size_t>(ch)];
        const int writeBase = outReadPos + 1;
        for (int i = 0; i < kFftSize; ++i)
        {
            const int dst = (writeBase + i) & kOlaMask;
            ola[static_cast<size_t>(dst)] += work[static_cast<size_t>(i)] * synthesisWin[static_cast<size_t>(i)];
        }
    }

    // 9. Update Log-Frequency OLED Display Arrays (smooth UI ballistic decay)
    float redSumDb = 0.0f;
    float energyWeightSum = 0.0f;
    for (int i = 0; i < kSpecPoints; ++i)
    {
        const size_t ii = static_cast<size_t>(i);
        const int b0 = std::clamp(static_cast<int>(std::floor(specBinLow[ii])), 1, kNumBins - 1);
        const int b1 = std::clamp(static_cast<int>(std::ceil(specBinHigh[ii])), b0, kNumBins - 1);

        float maxIn = 0.0f;
        float maxOut = 0.0f;
        float maxNoise = 0.0f;
        float minGain = 1.0f;

        for (int b = b0; b <= b1; ++b)
        {
            const size_t bb = static_cast<size_t>(b);
            const float pIn = curPower[bb];
            const float g = (denoiseActive || dereverbActive) ? gainSmooth[bb] : 1.0f;
            const float pOut = pIn * g * g;
            const float nF = noiseSmoothed[bb];
            if (pIn > maxIn) maxIn = pIn;
            if (pOut > maxOut) maxOut = pOut;
            if (nF > maxNoise) maxNoise = nF;
            if (g < minGain) minGain = g;
        }

        const float inDb = powerToSpecDb(maxIn);
        const float outDb = powerToSpecDb(maxOut);
        const float nDb = powerToSpecDb(maxNoise);
        const float rDb = std::clamp(-20.0f * std::log10(std::max(1.0e-4f, minGain)), 0.0f, 36.0f);

        auto smoothCurve = [](float cur, float target, float atk, float rel) noexcept
        {
            const float c = (target > cur) ? atk : rel;
            return cur + c * (target - cur);
        };

        dispInDb[ii]    = smoothCurve(dispInDb[ii], inDb, 0.45f, 0.14f);
        dispOutDb[ii]   = smoothCurve(dispOutDb[ii], outDb, 0.45f, 0.14f);
        dispNoiseDb[ii] = smoothCurve(dispNoiseDb[ii], nDb, 0.25f, 0.12f);
        dispRedDb[ii]   = smoothCurve(dispRedDb[ii], rDb, 0.35f, 0.15f);

        const float w = std::max(0.05f, (inDb + 80.0f) * 0.0125f);
        redSumDb += rDb * w;
        energyWeightSum += w;
    }

    const float instantAvgRed = (energyWeightSum > 0.0f) ? (redSumDb / energyWeightSum) : 0.0f;
    dispAvgRedDb += 0.20f * (instantAvgRed - dispAvgRedDb);
}

void DspProcessor::publishTelemetry(float inL, float inR, float outL, float outR,
                                    float humDb, float clickAct, uint32_t clicks,
                                    bool learnNow) noexcept
{
    const juce::SpinLock::ScopedTryLockType tl(telemetryLock);
    if (!tl.isLocked())
        return;

    telemetry.inPeakDbL = static_cast<float>(nbundle::dsp::linToDb(inL));
    telemetry.inPeakDbR = static_cast<float>(nbundle::dsp::linToDb(inR));
    telemetry.outPeakDbL = static_cast<float>(nbundle::dsp::linToDb(outL));
    telemetry.outPeakDbR = static_cast<float>(nbundle::dsp::linToDb(outR));
    telemetry.avgReductionDb = dispAvgRedDb;
    telemetry.humReductionDb = humDb;
    telemetry.clickActivity = clickAct;
    telemetry.recentClicks = clicks;
    telemetry.isLearning = learnNow;
    telemetry.hasLearnedProfile = hasLearnedProfile.load(std::memory_order_relaxed);
    telemetry.pdcSamples = kPdcSamples;
    telemetry.sampleRate = sr;
    telemetry.inSpecDb = dispInDb;
    telemetry.outSpecDb = dispOutDb;
    telemetry.noiseFloorDb = dispNoiseDb;
    telemetry.reductionDb = dispRedDb;
}

void DspProcessor::process(juce::AudioBuffer<float>& buffer, int numInputChannels) noexcept
{
    const int numOutCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numOutCh <= 0 || numSamples <= 0)
        return;

    // Handle Mono-in -> Stereo-out bus layout cleanly
    const int safeInCh = std::clamp(numInputChannels, 1, numOutCh);
    if (safeInCh == 1 && numOutCh >= 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);

    const int activeCh = std::min(2, numOutCh);

    // Load cached atomic parameters (zero string lookup on audio thread)
    const bool powerOn        = pPower.loadBool();
    const int listenMode      = std::clamp(pListenMode.loadInt(), 0, params::kListenModeCount - 1);
    const float mixTarget     = std::clamp(pMix.load(), 0.0f, 100.0f) * 0.01f;
    const double outGainTgt   = nbundle::dsp::dbToLin(static_cast<double>(std::clamp(pOutTrimDb.load(), -12.0f, 12.0f)));

    const float rumbleHz      = pRumbleHz.load();
    const int deHumMode       = std::clamp(pDeHumMode.loadInt(), 0, params::kDeHumModeCount - 1);
    const float deHumAmtPct   = std::clamp(pDeHumAmount.load(), 0.0f, 100.0f);
    const int deHumHarm       = std::clamp(pDeHumHarmonics.loadInt(), 1, kMaxHarmonics);

    const float deClickAmt    = std::clamp(pDeClickAmount.load(), 0.0f, 100.0f);
    const float deClickSens   = std::clamp(pDeClickSens.load(), 0.0f, 100.0f);

    const int denoiseMode     = std::clamp(pDenoiseMode.loadInt(), 0, params::kDenoiseModeCount - 1);
    const bool learnNow       = pLearnNoise.loadBool();
    const float denoiseRedDb  = std::clamp(pDenoiseReduction.load(), 0.0f, 36.0f);
    const float denoiseThrDb  = std::clamp(pDenoiseThresh.load(), -18.0f, 18.0f);
    const float smoothnessPct = std::clamp(pSmoothness.load(), 0.0f, 100.0f);
    const float dereverbAmt   = std::clamp(pDereverbAmount.load(), 0.0f, 100.0f);
    const float dereverbTail  = std::clamp(pDereverbTailMs.load(), 100.0f, 1500.0f);
    const float dereverbFocus = std::clamp(pDereverbFocus.load(), 0.0f, 100.0f);
    const float voiceFocus    = std::clamp(pVoiceFocus.load(), 0.0f, 100.0f);

    updateStage1Filters(rumbleHz, deHumMode, deHumAmtPct, deHumHarm);

    const double targetRumbleBlend = (rumbleHz >= 20.0f) ? 1.0 : 0.0;
    const double targetHumBlend    = (deHumMode > 0 && deHumAmtPct > 0.05f) ? 1.0 : 0.0;
    const bool deClickOn           = (deClickAmt > 0.05f);
    const double targetPower       = (powerOn && listenMode != 3) ? 1.0 : 0.0;

    float inPeakL = 0.0f, inPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (activeCh > 1) ? buffer.getWritePointer(1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        powerGain     += paramCoeff * (targetPower - powerGain);
        mixSmooth     += paramCoeff * (static_cast<double>(mixTarget) - mixSmooth);
        outGainSmooth += paramCoeff * (outGainTgt - outGainSmooth);
        rumbleBlend   += paramCoeff * (targetRumbleBlend - rumbleBlend);
        humBlend      += paramCoeff * (targetHumBlend - humBlend);

        const float rawL = ch0[i];
        const float rawR = (ch1 != nullptr) ? ch1[i] : rawL;
        inPeakL = std::max(inPeakL, std::abs(rawL));
        inPeakR = std::max(inPeakR, std::abs(rawR));

        // 1) Store raw dry sample in exact 1024-sample PDC alignment ring
        dryDelay[0][static_cast<size_t>(delayWritePos)] = rawL;
        if (activeCh > 1)
            dryDelay[1][static_cast<size_t>(delayWritePos)] = rawR;

        const int delayedIdx = (delayWritePos - kPdcSamples) & kDelayMask;
        const float dryAlignedL = dryDelay[0][static_cast<size_t>(delayedIdx)];
        const float dryAlignedR = (activeCh > 1) ? dryDelay[1][static_cast<size_t>(delayedIdx)] : dryAlignedL;

        // 2) Stage 1: Subsonic Rumble HPF + Surgical De-Hum Comb (zero latency)
        double s1[2] { static_cast<double>(rawL), static_cast<double>(rawR) };
        double preHumSq = 0.0;
        double humDiffSq = 0.0;

        for (int c = 0; c < activeCh; ++c)
        {
            double x = s1[c];
            if (rumbleBlend > 1.0e-5)
            {
                const double hp = rumbleHpf[static_cast<size_t>(c)][1].process(
                    rumbleHpf[static_cast<size_t>(c)][0].process(x));
                x = x + rumbleBlend * (hp - x);
            }

            if (humBlend > 1.0e-5)
            {
                const double beforeHum = x;
                double y = x;
                for (int h = 0; h < deHumHarm; ++h)
                    y = humNotches[static_cast<size_t>(c)][static_cast<size_t>(h)].process(y);
                x = beforeHum + humBlend * (y - beforeHum);
                preHumSq += beforeHum * beforeHum;
                const double diff = beforeHum - x;
                humDiffSq += diff * diff;
            }
            s1[c] = x;
        }
        humEnergyIn      = 0.9992 * humEnergyIn + 0.0008 * preHumSq;
        humEnergyRemoved = 0.9992 * humEnergyRemoved + 0.0008 * humDiffSq;

        // 3) Stage 2: Zero-Latency Transient De-Click
        double s2[2] { s1[0], s1[1] };
        bool clickedAny = false;
        if (deClickOn)
        {
            for (int c = 0; c < activeCh; ++c)
            {
                bool clk = false;
                s2[c] = processDeClickSample(c, s1[c], deClickAmt, deClickSens, clk);
                clickedAny = clickedAny || clk;
            }
        }
        else
        {
            // Keep clean & raw history hot for click-free engagement
            for (int c = 0; c < activeCh; ++c)
            {
                auto& st = deClickCh[static_cast<size_t>(c)];
                auto& h = st.cleanHist;
                auto& r = st.rawHist;
                h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = s1[c];
                r[3] = r[2]; r[2] = r[1]; r[1] = r[0]; r[0] = s1[c];
                st.sigEnv += sigEnvAlpha * (std::abs(s1[c]) - st.sigEnv);
                if (st.warmSamples < 8) ++st.warmSamples;
            }
        }

        if (clickedAny)
        {
            clickMeterSmooth = 1.0f;
            ++clickCounterAccum;
            clickCounterDecaySamples = static_cast<int>(sr * 1.2);
        }
        else
        {
            clickMeterSmooth *= 0.9992f;
            if (clickCounterDecaySamples > 0)
            {
                if (--clickCounterDecaySamples == 0)
                    clickCounterAccum = 0;
            }
        }

        // Store Stage 2 output in 1024-sample alignment ring (for NOISE ONLY spectral residual audition)
        stage2Delay[0][static_cast<size_t>(delayWritePos)] = static_cast<float>(s2[0]);
        if (activeCh > 1)
            stage2Delay[1][static_cast<size_t>(delayWritePos)] = static_cast<float>(s2[1]);
        const float stage2AlignedL = stage2Delay[0][static_cast<size_t>(delayedIdx)];
        const float stage2AlignedR = (activeCh > 1) ? stage2Delay[1][static_cast<size_t>(delayedIdx)] : stage2AlignedL;

        delayWritePos = (delayWritePos + 1) & kDelayMask;

        // 4) Stage 3: STFT 1024-pt Hann 75%-Overlap Spectral Restoration (exact 1024-smp latency)
        inRing[0][static_cast<size_t>(inWritePos)] = static_cast<float>(s2[0]);
        if (activeCh > 1)
            inRing[1][static_cast<size_t>(inWritePos)] = static_cast<float>(s2[1]);
        inWritePos = (inWritePos + 1) & kInMask;

        if (++hopCount >= kHopSize)
        {
            hopCount = 0;
            processSpectralFrame(activeCh, denoiseMode, learnNow,
                                 denoiseRedDb, denoiseThrDb, smoothnessPct,
                                 dereverbAmt, dereverbTail, dereverbFocus, voiceFocus);
        }

        const float cleanL = olaRing[0][static_cast<size_t>(outReadPos)];
        olaRing[0][static_cast<size_t>(outReadPos)] = 0.0f;
        float cleanR = cleanL;
        if (activeCh > 1)
        {
            cleanR = olaRing[1][static_cast<size_t>(outReadPos)];
            olaRing[1][static_cast<size_t>(outReadPos)] = 0.0f;
        }
        outReadPos = (outReadPos + 1) & kOlaMask;

        // 5) Monitoring & Master Mix / Power Crossfade / Output Trim
        float wetL = cleanL;
        float wetR = cleanR;
        if (listenMode == 1) // DIFF (exact delta = dryAligned - clean)
        {
            wetL = dryAlignedL - cleanL;
            wetR = dryAlignedR - cleanR;
        }
        else if (listenMode == 2) // NOISE ONLY (spectral noise & reverb removed by Stage 3)
        {
            wetL = stage2AlignedL - cleanL;
            wetR = stage2AlignedR - cleanR;
        }

        float finalL = 0.0f;
        float finalR = 0.0f;
        if (listenMode == 1 || listenMode == 2)
        {
            // Audition modes output the exact isolated residual with power crossfade & trim
            finalL = static_cast<float>(dryAlignedL + powerGain * (static_cast<double>(wetL) * outGainSmooth - dryAlignedL));
            finalR = static_cast<float>(dryAlignedR + powerGain * (static_cast<double>(wetR) * outGainSmooth - dryAlignedR));
        }
        else
        {
            const double mixedL = static_cast<double>(dryAlignedL) + mixSmooth * (static_cast<double>(wetL) - static_cast<double>(dryAlignedL));
            const double mixedR = static_cast<double>(dryAlignedR) + mixSmooth * (static_cast<double>(wetR) - static_cast<double>(dryAlignedR));
            finalL = static_cast<float>(static_cast<double>(dryAlignedL) + powerGain * (mixedL * outGainSmooth - static_cast<double>(dryAlignedL)));
            finalR = static_cast<float>(static_cast<double>(dryAlignedR) + powerGain * (mixedR * outGainSmooth - static_cast<double>(dryAlignedR)));
        }

        ch0[i] = finalL;
        if (ch1 != nullptr)
            ch1[i] = finalR;

        outPeakL = std::max(outPeakL, std::abs(finalL));
        outPeakR = std::max(outPeakR, std::abs(finalR));
    }

    // Clear any extra channels beyond stereo
    for (int ch = 2; ch < numOutCh; ++ch)
        buffer.clear(ch, 0, numSamples);

    const float humDb = (humEnergyIn > 1.0e-12 && targetHumBlend > 0.5)
        ? static_cast<float>(std::clamp(-10.0 * std::log10(std::max(1.0e-4, 1.0 - std::min(0.9999, humEnergyRemoved / humEnergyIn))), 0.0, 36.0))
        : 0.0f;

    publishTelemetry(inPeakL, inPeakR, outPeakL, outPeakR, humDb, clickMeterSmooth, clickCounterAccum, learnNow);
}

MeterSnapshot DspProcessor::getMeterSnapshot() const noexcept
{
    const juce::SpinLock::ScopedLockType sl(telemetryLock);
    return telemetry;
}

bool DspProcessor::getLearnedNoiseProfile(std::array<float, kNumBins>& outPsd, double& outSampleRate) const noexcept
{
    const juce::SpinLock::ScopedLockType sl(profileLock);
    if (!savedProfileValid)
        return false;
    outPsd = savedLearnedPsd;
    outSampleRate = savedProfileSr;
    return true;
}

void DspProcessor::loadLearnedNoiseProfile(const std::array<float, kNumBins>& psd, double savedSampleRate) noexcept
{
    {
        const juce::SpinLock::ScopedLockType sl(profileLock);
        savedLearnedPsd = psd;
        savedProfileSr = std::max(8000.0, savedSampleRate);
        savedProfileValid = true;
    }
    hasLearnedProfile.store(true, std::memory_order_release);
    pendingProfileReload.store(true, std::memory_order_release);
}

void DspProcessor::clearLearnedNoiseProfile() noexcept
{
    {
        const juce::SpinLock::ScopedLockType sl(profileLock);
        savedLearnedPsd.fill(0.0f);
        savedProfileValid = false;
    }
    hasLearnedProfile.store(false, std::memory_order_release);
    pendingProfileReload.store(true, std::memory_order_release);
}
} // namespace NClean

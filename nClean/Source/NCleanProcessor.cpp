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

    // Symmetric Tukey (flat-top) IR window (513 taps: flat |n|<=192, cosine taper 192..256)
    // Preserves sharp single-bin tonal passbands while eliminating circular convolution wrap-around
    constexpr int kFlatHalf = 192;
    for (int n = 0; n <= kGainIrHalfLen; ++n)
    {
        if (n <= kFlatHalf)
        {
            gainIrWindow[static_cast<size_t>(n)] = 1.0f;
        }
        else
        {
            const double t = static_cast<double>(n - kFlatHalf) / static_cast<double>(kGainIrHalfLen - kFlatHalf);
            gainIrWindow[static_cast<size_t>(n)] = static_cast<float>(0.5 * (1.0 + std::cos(nbundle::dsp::kPi * t)));
        }
    }

    for (auto& a : bandThreshOffsetDb)
        a.store(0.0f, std::memory_order_relaxed);
    bandThreshDbPerBin.fill(0.0f);
    neuralGruH.fill(0.0f);
    neuralBandPrevLog.fill(-12.0f);
    curMag.fill(0.0f);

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
    pDeClipAmount.bind(apvts, kDeClipAmount, 0.0f);
    pDeClipThresh.bind(apvts, kDeClipThresh, -0.3f);
    pDePlosiveAmount.bind(apvts, kDePlosiveAmount, 0.0f);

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
    earlyHops = std::clamp(static_cast<int>(std::round((0.021333 * sr) / static_cast<double>(kHopSize))), 2, kMaxEarlyHops);

    // Stage 2b: De-Plosive detector & dynamic low-shelf filter setup
    plosiveAtkFast   = 1.0 - std::exp(-1.0 / (sr * 0.0025));
    plosiveRelFast   = 1.0 - std::exp(-1.0 / (sr * 0.035));
    plosiveSlowCoeff = 1.0 - std::exp(-1.0 / (sr * 0.250));
    plosiveMidCoeff  = 1.0 - std::exp(-1.0 / (sr * 0.015));
    for (int ch = 0; ch < 2; ++ch)
    {
        plosiveLowLp[static_cast<size_t>(ch)].setLowpass(sr, 160.0, 0.70710678);
        plosiveMidBp[static_cast<size_t>(ch)].setBandpass(sr, 1100.0, 0.75);
        plosiveShelf[static_cast<size_t>(ch)].setShelf(sr, 165.0, 0.70710678, 0.0, false);
    }

    // Precompute 22 ERB-spaced band edges (Glasberg & Moore) for Neural Voice Masker
    {
        auto hzToErb = [](double f) { return 21.4 * std::log10(1.0 + 0.00437 * f); };
        auto erbToHz = [](double e) { return (std::pow(10.0, e / 21.4) - 1.0) / 0.00437; };
        const double erbMin = hzToErb(60.0);
        const double erbMax = hzToErb(std::min(16000.0, sr * 0.48));
        const double binHzLocal = sr / static_cast<double>(kFftSize);
        for (int b = 0; b <= kNeuralBands; ++b)
        {
            const double t = static_cast<double>(b) / static_cast<double>(kNeuralBands);
            const double f = erbToHz(erbMin + t * (erbMax - erbMin));
            int bin = std::clamp(static_cast<int>(std::round(f / binHzLocal)), 1, kNumBins - 1);
            if (b > 0 && bin <= neuralBandEdges[static_cast<size_t>(b - 1)])
                bin = std::min(kNumBins - 1, neuralBandEdges[static_cast<size_t>(b - 1)] + 1);
            neuralBandEdges[static_cast<size_t>(b)] = bin;
        }
        neuralBandEdges[kNeuralBands] = kNumBins - 1;
    }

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
        plosiveLowLp[static_cast<size_t>(ch)].reset();
        plosiveMidBp[static_cast<size_t>(ch)].reset();
        plosiveShelf[static_cast<size_t>(ch)].reset();
        plosiveShelf[static_cast<size_t>(ch)].setShelf(sr, 165.0, 0.70710678, 0.0, false);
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

    plosiveEnvLowFast = 0.0;
    plosiveEnvLowSlow = 1.0e-4;
    plosiveEnvMid = 1.0e-4;
    plosiveGainDbSmooth = 0.0;

    neuralGruH.fill(0.0f);
    neuralBandPrevLog.fill(-12.0f);
    neuralVoiceGruH = 0.0f;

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

    // Symmetric Tukey (flat-top) IR window (513 taps: flat |n|<=192, cosine taper 192..256)
    // Preserves sharp single-bin tonal passbands while eliminating circular convolution wrap-around
    constexpr int kFlatHalf = 192;
    for (int n = 0; n <= kGainIrHalfLen; ++n)
    {
        if (n <= kFlatHalf)
        {
            gainIrWindow[static_cast<size_t>(n)] = 1.0f;
        }
        else
        {
            const double t = static_cast<double>(n - kFlatHalf) / static_cast<double>(kGainIrHalfLen - kFlatHalf);
            gainIrWindow[static_cast<size_t>(n)] = static_cast<float>(0.5 * (1.0 + std::cos(nbundle::dsp::kPi * t)));
        }
    }

    for (auto& a : bandThreshOffsetDb)
        a.store(0.0f, std::memory_order_relaxed);
    bandThreshDbPerBin.fill(0.0f);
    neuralGruH.fill(0.0f);
    neuralBandPrevLog.fill(-12.0f);
    curMag.fill(0.0f);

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

void DspProcessor::windowSpectralGainMask(std::array<float, kNumBins>& gains) noexcept
{
    bool allUnity = true;
    gainMaskWork.fill(0.0f);
    for (int k = 0; k < kNumBins; ++k)
    {
        const float g = gains[static_cast<size_t>(k)];
        if (g < 0.9999f)
            allUnity = false;
        gainMaskWork[static_cast<size_t>(k * 2)] = g;
        gainMaskWork[static_cast<size_t>(k * 2 + 1)] = 0.0f;
    }
    if (allUnity)
        return;

    for (int k = 1; k < kFftSize / 2; ++k)
    {
        const size_t pos = static_cast<size_t>(k * 2);
        const size_t neg = static_cast<size_t>((kFftSize - k) * 2);
        gainMaskWork[neg]     =  gainMaskWork[pos];
        gainMaskWork[neg + 1] = -gainMaskWork[pos + 1];
    }

    fft.performRealOnlyInverseTransform(gainMaskWork.data());

    for (int n = 1; n <= kGainIrHalfLen; ++n)
    {
        const float w = gainIrWindow[static_cast<size_t>(n)];
        gainMaskWork[static_cast<size_t>(n)] *= w;
        gainMaskWork[static_cast<size_t>(kFftSize - n)] *= w;
    }
    for (int n = kGainIrHalfLen + 1; n < kFftSize - kGainIrHalfLen; ++n)
        gainMaskWork[static_cast<size_t>(n)] = 0.0f;
    std::fill(gainMaskWork.begin() + kFftSize, gainMaskWork.end(), 0.0f);

    fft.performRealOnlyForwardTransform(gainMaskWork.data(), false);

    for (int k = 0; k < kNumBins; ++k)
        gains[static_cast<size_t>(k)] = std::clamp(gainMaskWork[static_cast<size_t>(k * 2)], 0.01f, 1.0f);
}

void DspProcessor::processDeClipFrame(float* frame, int len, float amountPct, float threshDb) noexcept
{
    const float amt = std::clamp(amountPct * 0.01f, 0.0f, 1.0f);
    if (amt <= 1.0e-4f || len < 16)
        return;

    const float thr = static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(std::clamp(threshDb, -12.0f, 0.0f)))) * 0.985f;
    const float maxAbs = std::min(3.5f, thr * 3.2f);

    int i = 3;
    while (i < len - 3)
    {
        if (std::abs(frame[i]) < thr)
        {
            ++i;
            continue;
        }

        const float sgn = (frame[i] >= 0.0f) ? 1.0f : -1.0f;
        const int a = i;
        int b = i;
        while (b + 1 < len - 3 && frame[b + 1] * sgn >= thr)
            ++b;

        const int runLen = b - a + 1;
        if (runLen >= 1 && runLen <= 144)
        {
            const int i0 = a - 1;
            const int i1 = b + 1;
            const float y0 = frame[i0];
            const float y1 = frame[i1];

            // 2nd-order backward/forward derivative estimates at clip entry & exit
            float m0 = 1.5f * frame[i0] - 2.0f * frame[i0 - 1] + 0.5f * frame[i0 - 2];
            if (m0 * sgn <= 0.0f)
                m0 = frame[i0] - frame[i0 - 1];
            float m1 = -1.5f * frame[i1] + 2.0f * frame[i1 + 1] - 0.5f * frame[i1 + 2];
            if (m1 * sgn >= 0.0f)
                m1 = frame[i1 + 1] - frame[i1];

            if (m0 * sgn > 1.0e-5f && m1 * sgn < -1.0e-5f)
            {
                const float span = static_cast<float>(i1 - i0);
                const float d0 = m0 * span;
                const float d1 = m1 * span;
                for (int k = a; k <= b; ++k)
                {
                    const float u = static_cast<float>(k - i0) / span;
                    const float u2 = u * u;
                    const float u3 = u2 * u;
                    const float h00 =  2.0f * u3 - 3.0f * u2 + 1.0f;
                    const float h10 =         u3 - 2.0f * u2 + u;
                    const float h01 = -2.0f * u3 + 3.0f * u2;
                    const float h11 =         u3 -        u2;
                    float rec = h00 * y0 + h10 * d0 + h01 * y1 + h11 * d1;
                    // Guarantee reconstructed arch stays outward from clipped ceiling & safely bounded
                    if (rec * sgn < frame[k] * sgn)
                        rec = frame[k];
                    rec = std::clamp(rec, -maxAbs, maxAbs);
                    frame[k] = frame[k] + amt * (rec - frame[k]);
                }
            }
        }
        i = b + 1;
    }
}

void DspProcessor::computeNeuralVoiceMask(float denoiseThreshDb,
                                          float gMinDn,
                                          std::array<float, kNumBins>& outGains) noexcept
{
    auto sigmoidf = [](float x) noexcept -> float
    {
        return 1.0f / (1.0f + std::exp(-std::clamp(x, -16.0f, 16.0f)));
    };

    const float binHz = static_cast<float>(sr / static_cast<double>(kFftSize));
    float totalPower = 1.0e-12f;
    float vocalPower = 0.0f;
    for (int k = 0; k < kNumBins; ++k)
    {
        const size_t kk = static_cast<size_t>(k);
        const float p = curPower[kk];
        curMag[kk] = std::sqrt(std::max(0.0f, p));
        totalPower += p;
        const float f = static_cast<float>(k) * binHz;
        if (f >= 140.0f && f <= 3800.0f)
            vocalPower += p;
    }
    const float formantRatio = std::clamp(vocalPower / totalPower, 0.0f, 1.0f);

    // 1) Harmonic Comb Pitch Strength across vocal F0 range (85..400 Hz)
    float bestComb = 1.0f;
    for (float f0 = 85.0f; f0 <= 400.0f; f0 += 12.5f)
    {
        float harmSum = 0.0f;
        float interSum = 0.0f;
        for (int h = 1; h <= 6; ++h)
        {
            const int bh = static_cast<int>(std::round((static_cast<float>(h) * f0) / binHz));
            if (bh >= 2 && bh < kNumBins - 2)
                harmSum += curPower[static_cast<size_t>(bh)];
            const int bi = static_cast<int>(std::round(((static_cast<float>(h) + 0.5f) * f0) / binHz));
            if (bi >= 2 && bi < kNumBins - 2)
                interSum += 0.5f * (curPower[static_cast<size_t>(bi)] + curPower[static_cast<size_t>(bi + 1)]);
        }
        const float ratio = harmSum / std::max(1.0e-12f, interSum);
        if (ratio > bestComb)
            bestComb = ratio;
    }
    // Broadband white noise gives bestComb ~ 1.4..2.6; harmonic voice gives 15..300+
    const float harmonicity = std::clamp((std::log2(std::max(1.0f, bestComb)) - 1.85f) / 2.3f, 0.0f, 1.0f);

    // 2) Extract 22 ERB-Band Acoustic Features (Tonality, Spectral Crest, Log-Energy Flux)
    std::array<float, kNeuralBands> bandTonality {};
    std::array<float, kNeuralBands> bandCrest {};
    std::array<float, kNeuralBands> bandMask {};
    float midTonalitySum = 0.0f;
    int midBandCount = 0;

    for (int b = 0; b < kNeuralBands; ++b)
    {
        const int b0 = neuralBandEdges[static_cast<size_t>(b)];
        const int b1 = std::max(b0 + 1, neuralBandEdges[static_cast<size_t>(b + 1)]);
        const int cnt = b1 - b0;

        float sumP = 0.0f;
        float maxP = 0.0f;
        float sumLogP = 0.0f;
        for (int k = b0; k < b1; ++k)
        {
            const float p = std::max(1.0e-15f, curPower[static_cast<size_t>(k)]);
            sumP += p;
            if (p > maxP) maxP = p;
            sumLogP += std::log(p);
        }
        const float meanP = sumP / static_cast<float>(cnt);
        const float geoP  = std::exp(sumLogP / static_cast<float>(cnt));
        const float flatness = std::clamp(geoP / std::max(1.0e-15f, meanP), 0.0f, 1.0f);
        const float tonality = 1.0f - flatness;
        const float crest    = std::clamp((maxP / std::max(1.0e-15f, meanP) - 2.6f) / 6.0f, 0.0f, 1.0f);

        bandTonality[static_cast<size_t>(b)] = tonality;
        bandCrest[static_cast<size_t>(b)]    = crest;

        const float logE = std::log10(meanP + 1.0e-12f);
        neuralBandPrevLog[static_cast<size_t>(b)] = logE;

        const float fc = 0.5f * static_cast<float>(b0 + b1) * binHz;
        if (fc >= 150.0f && fc <= 3800.0f)
        {
            midTonalitySum += tonality;
            ++midBandCount;
        }
    }
    const float midTonality = (midBandCount > 0) ? (midTonalitySum / static_cast<float>(midBandCount)) : 0.0f;

    // 3) Global Voice-Activity GRU Cell (tracks speech presence across non-stationary noise bursts)
    const float threshBias = -0.10f * denoiseThreshDb;
    const float gZ = sigmoidf(2.4f * harmonicity + 1.0f * (midTonality - 0.55f) - 0.3f * neuralVoiceGruH + 0.2f);
    const float gR = sigmoidf(1.8f * harmonicity + 0.9f * midTonality + 0.4f * neuralVoiceGruH);
    const float gCand = std::tanh(4.2f * (harmonicity - 0.26f)
                                + 1.6f * (midTonality - 0.60f)
                                + 0.8f * (formantRatio - 0.35f)
                                + threshBias
                                + 0.45f * (gR * neuralVoiceGruH));
    neuralVoiceGruH = (1.0f - gZ) * neuralVoiceGruH + gZ * gCand;
    const float globalVoiceProb = sigmoidf(4.2f * neuralVoiceGruH - 0.35f);

    // 4) Per-Band Recurrent GRU Speech-Presence Mask (22 ERB bands)
    for (int b = 0; b < kNeuralBands; ++b)
    {
        const size_t bb = static_cast<size_t>(b);
        const int b0 = neuralBandEdges[bb];
        const int b1 = std::max(b0 + 1, neuralBandEdges[bb + 1]);
        const int bMid = (b0 + b1) / 2;
        const float fc = static_cast<float>(bMid) * binHz;
        const float bandOffDb = bandThreshDbPerBin[static_cast<size_t>(std::clamp(bMid, 0, kNumBins - 1))];
        const bool inVocalRange = (fc >= 110.0f && fc <= 5200.0f);

        const float ev = 2.0f * (bandTonality[bb] - 0.62f)
                       + 1.3f * bandCrest[bb]
                       + 3.6f * (globalVoiceProb - 0.48f)
                       + (inVocalRange ? 0.20f : -0.65f)
                       - 0.12f * (denoiseThreshDb + bandOffDb);

        float& h = neuralGruH[bb];
        const float zb = sigmoidf(1.8f * std::abs(ev) + 0.40f);
        const float rb = sigmoidf(0.8f * ev + 0.4f * h);
        const float ht = std::tanh(1.65f * ev + 0.45f * (rb * h));
        h = (1.0f - zb) * h + zb * ht;
        bandMask[bb] = sigmoidf(4.0f * h - 0.55f);
    }

    // 5) Map 22 ERB Band Masks -> Per-Bin Gains (with local harmonic bin preservation)
    outGains.fill(gMinDn);
    for (int b = 0; b < kNeuralBands; ++b)
    {
        const int b0 = neuralBandEdges[static_cast<size_t>(b)];
        const int b1 = (b + 1 < kNeuralBands) ? neuralBandEdges[static_cast<size_t>(b + 1)] : kNumBins;
        const float mCur = bandMask[static_cast<size_t>(b)];
        const float mNxt = (b + 1 < kNeuralBands) ? bandMask[static_cast<size_t>(b + 1)] : mCur;
        const float span = static_cast<float>(std::max(1, b1 - b0));
        for (int k = b0; k < b1 && k < kNumBins; ++k)
        {
            const float t = static_cast<float>(k - b0) / span;
            float m = mCur + t * (mNxt - mCur);
            // Preserve sharp harmonic peaks during active speech
            if (globalVoiceProb > 0.50f && k >= 2 && k < kNumBins - 2)
            {
                const float localAvg = 0.25f * (curPower[static_cast<size_t>(k - 2)] + curPower[static_cast<size_t>(k - 1)]
                                              + curPower[static_cast<size_t>(k + 1)] + curPower[static_cast<size_t>(k + 2)]);
                if (curPower[static_cast<size_t>(k)] > localAvg * 2.5f)
                    m = std::max(m, 0.85f * globalVoiceProb + 0.15f);
            }
            outGains[static_cast<size_t>(k)] = std::clamp(gMinDn + (1.0f - gMinDn) * m, gMinDn, 1.0f);
        }
    }
    outGains[0] = outGains[1];
}

void DspProcessor::processSpectralFrame(int activeChannels,
                                        int denoiseMode,
                                        bool learnNow,
                                        float deClipAmtPct,
                                        float deClipThreshDb,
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

    // 1. Copy Frame (+ Optional RX-Style Cubic Hermite De-Clip), Window & Forward Real FFT
    const bool deClipOn = (deClipAmtPct > 0.05f);
    for (int ch = 0; ch < activeChannels; ++ch)
    {
        auto& work = fftWork[static_cast<size_t>(ch)];
        const auto& ring = inRing[static_cast<size_t>(ch)];
        for (int i = 0; i < kFftSize; ++i)
        {
            const int idx = (inWritePos + i) & kInMask;
            work[static_cast<size_t>(i)] = ring[static_cast<size_t>(idx)];
        }
        if (deClipOn)
            processDeClipFrame(work.data(), kFftSize, deClipAmtPct, deClipThreshDb);
        for (int i = 0; i < kFftSize; ++i)
            work[static_cast<size_t>(i)] *= analysisWin[static_cast<size_t>(i)];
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

    // Select active noise floor profile (with Hz-accurate resampling when learnedProfileSr != sr) + 3-bin smoothing
    const bool useLearned = (denoiseMode == 1) && hasLearnedProfile.load(std::memory_order_acquire);
    const bool resampleLearned = useLearned && learnedProfileSr > 7999.0 && std::abs(learnedProfileSr - sr) > 1.0;
    const double srRatio = resampleLearned ? (sr / learnedProfileSr) : 1.0;
    auto sampleLearnedAt = [&](int k) noexcept -> float
    {
        if (!resampleLearned)
            return learnedNoisePsd[static_cast<size_t>(k)];
        const double srcBin = std::clamp(static_cast<double>(k) * srRatio, 0.0, static_cast<double>(kNumBins - 1));
        const int b0 = static_cast<int>(std::floor(srcBin));
        const int b1 = std::min(kNumBins - 1, b0 + 1);
        const float frac = static_cast<float>(srcBin - static_cast<double>(b0));
        return learnedNoisePsd[static_cast<size_t>(b0)] * (1.0f - frac)
             + learnedNoisePsd[static_cast<size_t>(b1)] * frac;
    };
    auto readNoiseBin = [&](int k) noexcept -> float
    {
        return useLearned ? sampleLearnedAt(k) : adaptiveNoisePsd[static_cast<size_t>(k)];
    };
    for (int k = 0; k < kNumBins; ++k)
    {
        const size_t kk = static_cast<size_t>(k);
        const float nC = readNoiseBin(k);
        const float nL = (k > 0) ? readNoiseBin(k - 1) : nC;
        const float nR = (k + 1 < kNumBins) ? readNoiseBin(k + 1) : nC;
        noiseSmoothed[kk] = std::max(1.0e-15f, 0.2f * nL + 0.6f * nC + 0.2f * nR);
    }

    // 5. Compute 5-Node Multi-Band Spectral Threshold Shaping Curve (log-freq interpolation)
    {
        static constexpr std::array<float, kThreshBands> kNodeLogHz {
            4.78749f, // ln(120 Hz)
            6.21461f, // ln(500 Hz)
            7.31322f, // ln(1500 Hz)
            8.29405f, // ln(4000 Hz)
            9.21034f  // ln(10000 Hz)
        };
        std::array<float, kThreshBands> nodeDb {};
        bool anyNonZero = false;
        for (int b = 0; b < kThreshBands; ++b)
        {
            nodeDb[static_cast<size_t>(b)] = bandThreshOffsetDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
            if (std::abs(nodeDb[static_cast<size_t>(b)]) > 0.01f)
                anyNonZero = true;
        }
        if (!anyNonZero)
        {
            bandThreshDbPerBin.fill(0.0f);
        }
        else
        {
            const float binHzLocal = static_cast<float>(sr / static_cast<double>(kFftSize));
            bandThreshDbPerBin[0] = nodeDb[0];
            for (int k = 1; k < kNumBins; ++k)
            {
                const float lf = std::log(std::max(20.0f, static_cast<float>(k) * binHzLocal));
                float db = nodeDb[kThreshBands - 1];
                if (lf <= kNodeLogHz[0])
                {
                    db = nodeDb[0];
                }
                else
                {
                    for (int b = 0; b < kThreshBands - 1; ++b)
                    {
                        if (lf <= kNodeLogHz[static_cast<size_t>(b + 1)])
                        {
                            const float t = (lf - kNodeLogHz[static_cast<size_t>(b)])
                                          / (kNodeLogHz[static_cast<size_t>(b + 1)] - kNodeLogHz[static_cast<size_t>(b)]);
                            db = nodeDb[static_cast<size_t>(b)] + t * (nodeDb[static_cast<size_t>(b + 1)] - nodeDb[static_cast<size_t>(b)]);
                            break;
                        }
                    }
                }
                bandThreshDbPerBin[static_cast<size_t>(k)] = db;
            }
        }
    }

    // 5b. Check if Spectral Stage is completely neutral (exact COLA unity bypass!)
    const bool denoiseActive  = (denoiseRedDb > 0.05f) && !learnNow;
    const bool dereverbActive = (dereverbAmtPct > 0.1f) && !learnNow;
    const bool useNeuralMode  = (denoiseMode == 2) && denoiseActive;

    if (!denoiseActive && !dereverbActive)
    {
        gainPrev.fill(1.0f);
        prevCleanPsd = curPower;
        // Still feed dereverb history so enabling it is seamless
        earlyPowerHist[static_cast<size_t>(earlyHistPos)] = curPower;
        earlyHistPos = (earlyHistPos + 1) % earlyHops;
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

        std::array<float, kNumBins> neuralGains {};
        if (useNeuralMode)
            computeNeuralVoiceMask(denoiseThreshDb, gMinDn, neuralGains);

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

            // --- A) Spectral De-Noise (Neural Recurrent Voice Mask OR Cohen OM-LSA MMSE) ---
            float gDn = 1.0f;
            if (useNeuralMode)
            {
                gDn = neuralGains[kk];
            }
            else if (denoiseActive)
            {
                const float bandMult = (std::abs(bandThreshDbPerBin[kk]) > 0.01f)
                    ? static_cast<float>(std::pow(10.0, static_cast<double>(bandThreshDbPerBin[kk]) * 0.1))
                    : 1.0f;
                const float nEff = std::max(1.0e-15f, noiseSmoothed[kk] * threshPow * bandMult * overSub);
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
        earlyHistPos = (earlyHistPos + 1) % earlyHops;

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

        // 6b. Zero-phase IR windowing of the spectral gain mask prevents circular convolution pre-echo
        windowSpectralGainMask(gainSmooth);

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
    const float deClipAmt     = std::clamp(pDeClipAmount.load(), 0.0f, 100.0f);
    const float deClipThresh  = std::clamp(pDeClipThresh.load(), -12.0f, 0.0f);
    const float dePlosiveAmt  = std::clamp(pDePlosiveAmount.load(), 0.0f, 100.0f);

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
    const bool dePlosiveOn         = (dePlosiveAmt > 0.05f) || (plosiveGainDbSmooth < -0.05);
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

        // 3b) Stage 2b: Zero-Latency Dynamic De-Plosive (20-165 Hz air-blast suppressor)
        if (dePlosiveOn)
        {
            const double monoS2 = (activeCh > 1) ? 0.5 * (s2[0] + s2[1]) : s2[0];
            const double lowSig = plosiveLowLp[0].process(monoS2);
            const double midSig = plosiveMidBp[0].process(monoS2);
            const double absLow = std::abs(lowSig);
            const double absMid = std::abs(midSig);

            plosiveEnvLowFast += ((absLow > plosiveEnvLowFast) ? plosiveAtkFast : plosiveRelFast) * (absLow - plosiveEnvLowFast);
            plosiveEnvLowSlow += plosiveSlowCoeff * (absLow - plosiveEnvLowSlow);
            plosiveEnvMid     += plosiveMidCoeff  * (absMid - plosiveEnvMid);

            const double subToMid   = plosiveEnvLowFast / std::max(0.012, plosiveEnvMid * 0.90);
            const double burstRatio = plosiveEnvLowFast / std::max(0.012, plosiveEnvLowSlow * 1.15);
            const double plosiveScore = std::max(0.0, std::min(subToMid, burstRatio) - 1.20);
            const double targetCutDb = (dePlosiveAmt > 0.05f)
                ? (-std::clamp(plosiveScore * 8.0, 0.0, 22.0) * (static_cast<double>(dePlosiveAmt) * 0.01))
                : 0.0;

            const double gCoeff = (targetCutDb < plosiveGainDbSmooth) ? plosiveAtkFast : plosiveRelFast;
            plosiveGainDbSmooth += gCoeff * (targetCutDb - plosiveGainDbSmooth);

            if ((i & 3) == 0)
            {
                for (int c = 0; c < activeCh; ++c)
                    plosiveShelf[static_cast<size_t>(c)].setShelf(sr, 165.0, 0.70710678, plosiveGainDbSmooth, false);
            }
            for (int c = 0; c < activeCh; ++c)
                s2[c] = plosiveShelf[static_cast<size_t>(c)].process(s2[c]);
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
                                 deClipAmt, deClipThresh,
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

void DspProcessor::setBandThresholdOffsetDb(int bandIndex, float offsetDb) noexcept
{
    if (bandIndex >= 0 && bandIndex < kThreshBands)
        bandThreshOffsetDb[static_cast<size_t>(bandIndex)].store(std::clamp(offsetDb, -18.0f, 18.0f), std::memory_order_relaxed);
}

float DspProcessor::getBandThresholdOffsetDb(int bandIndex) const noexcept
{
    if (bandIndex >= 0 && bandIndex < kThreshBands)
        return bandThreshOffsetDb[static_cast<size_t>(bandIndex)].load(std::memory_order_relaxed);
    return 0.0f;
}

void DspProcessor::resetBandThresholdOffsets() noexcept
{
    for (auto& a : bandThreshOffsetDb)
        a.store(0.0f, std::memory_order_relaxed);
}
} // namespace NClean

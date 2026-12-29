#include "NVerDelProcessor.h"
#include <algorithm>
#include <cmath>

namespace NVerDel
{
namespace
{
constexpr double kInvSqrt8 = 0.3535533905932737622;

inline double sanitize(double x) noexcept
{
    if (!std::isfinite(x))
        return 0.0;
    if (std::abs(x) < 1.0e-24)
        return 0.0;
    return std::clamp(x, -16.0, 16.0);
}

// Fast 8-point orthonormal Walsh-Hadamard transform (energy-preserving)
inline void hadamard8(std::array<double, 8>& v) noexcept
{
    for (int i = 0; i < 8; i += 2)
    {
        const double a = v[static_cast<size_t>(i)];
        const double b = v[static_cast<size_t>(i + 1)];
        v[static_cast<size_t>(i)]     = a + b;
        v[static_cast<size_t>(i + 1)] = a - b;
    }
    for (int i = 0; i < 8; i += 4)
    {
        for (int j = 0; j < 2; ++j)
        {
            const double a = v[static_cast<size_t>(i + j)];
            const double b = v[static_cast<size_t>(i + j + 2)];
            v[static_cast<size_t>(i + j)]     = a + b;
            v[static_cast<size_t>(i + j + 2)] = a - b;
        }
    }
    for (int j = 0; j < 4; ++j)
    {
        const double a = v[static_cast<size_t>(j)];
        const double b = v[static_cast<size_t>(j + 4)];
        v[static_cast<size_t>(j)]     = (a + b) * kInvSqrt8;
        v[static_cast<size_t>(j + 4)] = (a - b) * kInvSqrt8;
    }
}

// 4-point orthonormal Hadamard transform
inline void hadamard4(std::array<double, 4>& v) noexcept
{
    const double a0 = v[0] + v[1];
    const double a1 = v[0] - v[1];
    const double a2 = v[2] + v[3];
    const double a3 = v[2] - v[3];
    v[0] = 0.5 * (a0 + a2);
    v[1] = 0.5 * (a1 + a3);
    v[2] = 0.5 * (a0 - a2);
    v[3] = 0.5 * (a1 - a3);
}

// Prime-ratio base delay lengths in ms for 8-ch FDN
constexpr std::array<double, 8> kFdnBaseMs {
    29.7, 37.1, 41.3, 47.9, 53.7, 61.1, 67.3, 73.9
};

constexpr std::array<double, 4> kApBaseMs {
    4.7, 7.3, 11.1, 16.7
};

constexpr std::array<double, 6> kErTapMsL {
    5.3, 11.7, 19.1, 27.4, 38.2, 51.6
};
constexpr std::array<double, 6> kErTapMsR {
    6.9, 13.4, 21.8, 31.1, 42.9, 56.3
};
} // namespace

void Processor::CachedParams::ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    if (boundApvts == &apvts)
        return;
    boundApvts = &apvts;
    power.bind(apvts, params::kPower, 1.0f);
    routing.bind(apvts, params::kRouting, 0.0f);
    colorMode.bind(apvts, params::kColorMode, 1.0f);
    revMode.bind(apvts, params::kRevMode, 3.0f);
    revDecay.bind(apvts, params::kRevDecay, 2.8f);
    revPreDelay.bind(apvts, params::kRevPreDelay, 18.0f);
    revPreSync.bind(apvts, params::kRevPreSync, 0.0f);
    revPreSyncDiv.bind(apvts, params::kRevPreSyncDiv, 0.0f);
    revSize.bind(apvts, params::kRevSize, 100.0f);
    revDiffusion.bind(apvts, params::kRevDiffusion, 75.0f);
    revModRate.bind(apvts, params::kRevModRate, 0.45f);
    revModDepth.bind(apvts, params::kRevModDepth, 28.0f);
    revHpf.bind(apvts, params::kRevHpf, 80.0f);
    revLpf.bind(apvts, params::kRevLpf, 12000.0f);
    revShimmer.bind(apvts, params::kRevShimmer, 0.0f);
    revShimmerPitch.bind(apvts, params::kRevShimmerPitch, 4.0f);
    revLevel.bind(apvts, params::kRevLevel, 75.0f);
    freeze.bind(apvts, params::kFreeze, 0.0f);
    echoMode.bind(apvts, params::kEchoMode, 0.0f);
    echoDelay.bind(apvts, params::kEchoDelay, 375.0f);
    echoSync.bind(apvts, params::kEchoSync, 0.0f);
    echoSyncDiv.bind(apvts, params::kEchoSyncDiv, 8.0f);
    echoSyncDivR.bind(apvts, params::kEchoSyncDivR, 0.0f);
    echoPingPong.bind(apvts, params::kEchoPingPong, 0.0f);
    echoOffset.bind(apvts, params::kEchoOffset, 0.0f);
    echoFeedback.bind(apvts, params::kEchoFeedback, 38.0f);
    echoSpread.bind(apvts, params::kEchoSpread, 30.0f);
    echoDriveDetune.bind(apvts, params::kEchoDriveDetune, 20.0f);
    echoHpf.bind(apvts, params::kEchoHpf, 20.0f);
    echoLpf.bind(apvts, params::kEchoLpf, 20000.0f);
    echoTimeMode.bind(apvts, params::kEchoTimeMode, 0.0f);
    echoPitch.bind(apvts, params::kEchoPitch, 0.0f);
    echoPattern.bind(apvts, params::kEchoPattern, 0.0f);
    echoLevel.bind(apvts, params::kEchoLevel, 65.0f);
    echoFreeze.bind(apvts, params::kEchoFreeze, 0.0f);
    crossSend.bind(apvts, params::kCrossSend, 100.0f);
    mix.bind(apvts, params::kMix, 42.0f);
    killDry.bind(apvts, params::kKillDry, 0.0f);
    width.bind(apvts, params::kWidth, 100.0f);
    duck.bind(apvts, params::kDuck, 15.0f);
    duckTarget.bind(apvts, params::kDuckTarget, 0.0f);
    duckRelease.bind(apvts, params::kDuckRelease, 140.0f);
    duckHpf.bind(apvts, params::kDuckHpf, 20.0f);
    duckLpf.bind(apvts, params::kDuckLpf, 20000.0f);
    extSc.bind(apvts, params::kExtSc, 0.0f);
    output.bind(apvts, params::kOutput, 0.0f);
}

void Processor::ColorEqModel::configure(double srIn, int colorMode, double hpfHz, double lpfHz) noexcept
{
    sampleRate = std::max(8000.0, srIn);
    hpf.setHighpass(sampleRate, hpfHz, 0.7071);
    lpf.setLowpass(sampleRate, lpfHz, 0.7071);

    switch (colorMode)
    {
        case 0:
            cLow.setShelf(sampleRate, 150.0, 0.7, -1.5, false);
            cHigh.setShelf(sampleRate, 6500.0, 0.7, 2.5, true);
            break;
        case 2:
            cLow.setShelf(sampleRate, 220.0, 0.7, 1.5, false);
            cHigh.setShelf(sampleRate, 3200.0, 0.7, -3.5, true);
            break;
        case 3:
            cLow.setPeak(sampleRate, 280.0, 0.9, -1.8);
            cHigh.setShelf(sampleRate, 8000.0, 0.7, 1.6, true);
            break;
        default:
            cLow.setUnity();
            cHigh.setUnity();
            break;
    }
}

double Processor::ColorEqModel::magnitudeAt(double freqHz) const noexcept
{
    return hpf.magnitudeAt(freqHz, sampleRate)
         * lpf.magnitudeAt(freqHz, sampleRate)
         * cLow.magnitudeAt(freqHz, sampleRate)
         * cHigh.magnitudeAt(freqHz, sampleRate);
}

double Processor::hannWindow(double p) noexcept
{
    const double x = p - std::floor(p);
    return 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * x));
}

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);

    const int preMax = static_cast<int>(sr * 0.35) + 32;
    preDelayL.allocate(preMax);
    preDelayR.allocate(preMax);

    const int erMax = static_cast<int>(sr * 0.16) + 32;
    erLineL.allocate(erMax);
    erLineR.allocate(erMax);

    const int pitchMax = static_cast<int>(sr * 0.25) + 64;
    revPitchBufL.allocate(pitchMax);
    revPitchBufR.allocate(pitchMax);

    const int apMax = static_cast<int>(sr * 0.06) + 32;
    for (int i = 0; i < kAllpassStages; ++i)
    {
        apL[static_cast<size_t>(i)].dl.allocate(apMax);
        apR[static_cast<size_t>(i)].dl.allocate(apMax);
        apL[static_cast<size_t>(i)].length = std::max(8, static_cast<int>(kApBaseMs[static_cast<size_t>(i)] * 0.001 * sr));
        apR[static_cast<size_t>(i)].length = std::max(8, static_cast<int>((kApBaseMs[static_cast<size_t>(i)] + 1.1) * 0.001 * sr));
        apL[static_cast<size_t>(i)].gain = 0.58;
        apR[static_cast<size_t>(i)].gain = 0.58;
    }

    const int fdnMax = static_cast<int>(sr * 0.45) + 64;
    for (int i = 0; i < kFdnChannels; ++i)
        fdnLines[static_cast<size_t>(i)].allocate(fdnMax);

    const int echoMax = static_cast<int>(sr * 2.5) + 128;
    const int echoPitchMax = static_cast<int>(sr * 0.20) + 64;
    for (int i = 0; i < kEchoVoices; ++i)
    {
        echoLines[static_cast<size_t>(i)].allocate(echoMax);
        echoPitchBuf[static_cast<size_t>(i)].allocate(echoPitchMax);
    }

    constexpr std::array<double, 4> kSpreadApMs { 13.7, 19.3, 27.1, 35.9 };
    for (int i = 0; i < 4; ++i)
    {
        echoSpreadAp[static_cast<size_t>(i)].dl.allocate(static_cast<int>(sr * 0.08) + 32);
        echoSpreadAp[static_cast<size_t>(i)].length = std::max(12, static_cast<int>(kSpreadApMs[static_cast<size_t>(i)] * 0.001 * sr));
        echoSpreadAp[static_cast<size_t>(i)].gain = 0.54;
    }

    revDcL.prepare(sr, 5.0);
    revDcR.prepare(sr, 5.0);
    echoDcL.prepare(sr, 5.0);
    echoDcR.prepare(sr, 5.0);

    // Sample-rate-independent smoothing & envelope ballistics (44.1 - 192 kHz)
    delaySmoothCoeff     = 1.0 - std::exp(-1.0 / (sr * 0.0085));
    preDelaySmoothCoeff  = 1.0 - std::exp(-1.0 / (sr * 0.012));
    paramSmoothCoeff     = 1.0 - std::exp(-1.0 / (sr * 0.010));
    freezeSmoothCoeff    = 1.0 - std::exp(-1.0 / (sr * 0.015));
    freezeRmsCoeff       = 1.0 - std::exp(-1.0 / (sr * 0.100));
    nonlinPeakDecayCoeff = std::exp(-1.0 / (sr * 0.026));
    nonlinEnvAtkCoeff    = 1.0 - std::exp(-1.0 / (sr * 0.0014));
    nonlinEnvRelCoeff    = 1.0 - std::exp(-1.0 / (sr * 0.0115));

    lastRevColor = -1;
    lastRevHpf = -1.0;
    lastRevLpf = -1.0;
    lastEchoColor = -1;
    lastToneEchoMode = -1;
    lastToneDriveDetune = -1.0;
    lastEchoHpf = -1.0;
    lastEchoLpf = -1.0;
    lastDuckHpf = -1.0;
    lastDuckLpf = -1.0;

    reset();
}

void Processor::reset() noexcept
{
    preDelayL.clear();
    preDelayR.clear();
    erLineL.clear();
    erLineR.clear();
    revPitchBufL.clear();
    revPitchBufR.clear();
    revPitchL.reset();
    revPitchR.reset();
    for (int i = 0; i < kAllpassStages; ++i)
    {
        apL[static_cast<size_t>(i)].dl.clear();
        apR[static_cast<size_t>(i)].dl.clear();
    }
    for (int i = 0; i < kFdnChannels; ++i)
    {
        fdnLines[static_cast<size_t>(i)].clear();
        fdnLpState[static_cast<size_t>(i)] = 0.0;
        fdnHpState[static_cast<size_t>(i)] = 0.0;
        fdnLfoPhase[static_cast<size_t>(i)] = static_cast<double>(i) / static_cast<double>(kFdnChannels);
    }
    nonlinEnv = 0.0;
    nonlinPeak = 0.0;
    nonlinHold = 0.0;
    revFreezeMix = 0.0;
    revFreezeRmsSq = 0.0;
    revFreezeTargetRms = 0.0;
    revFreezeCaptureTimer = 0.0;
    lastRevFreeze = false;

    revHpfL.reset(); revHpfR.reset();
    revLpfL.reset(); revLpfR.reset();
    revColorLowL.reset(); revColorLowR.reset();
    revColorHighL.reset(); revColorHighR.reset();
    revDcL.reset(); revDcR.reset();

    for (int i = 0; i < kEchoVoices; ++i)
    {
        const auto idx = static_cast<size_t>(i);
        echoLines[idx].clear();
        echoPitchBuf[idx].clear();
        echoPitchHead[idx].reset();
        echoFeedbackState[idx] = 0.0;
        echoLfoPhase[idx] = static_cast<double>(i) * 0.25;
        echoSpreadAp[idx].dl.clear();
        tapeSat[idx].reset();
        echoToneLp[idx].reset();
        echoToneHp[idx].reset();
        echoFbHpf[idx].reset();
        echoFbLpf[idx].reset();
        lofiHold[idx] = 0.0;
    }
    echoColorLow[0].reset(); echoColorLow[1].reset();
    echoColorHigh[0].reset(); echoColorHigh[1].reset();
    echoDcL.reset(); echoDcR.reset();

    pitchL.reset();
    pitchR.reset();
    revHeadPhaseLA = 0.0;
    revHeadPhaseRA = 0.0;
    lofiCounter = 0.0;
    fadeActive = false;
    fadePos = 1.0;
    echoFreezeMix = 0.0;
    echoFreezeRmsSq = 0.0;
    echoFreezeTargetRms = 0.0;
    echoFreezeCaptureTimer = 0.0;
    lastEchoFreeze = false;
    duckEnv = 0.0;
    duckScHpfL.reset(); duckScHpfR.reset();
    duckScLpfL.reset(); duckScLpfR.reset();
    prevRevOutL = prevRevOutR = 0.0;
    bloomEnv = 1.0;
    bloomTrigEnv = 0.0;
    firstBlockAfterReset = true;

    for (auto& v : revHistory)
        v.store(0.0f, std::memory_order_relaxed);
    for (auto& v : echoHistory)
        v.store(0.0f, std::memory_order_relaxed);
    historyWriteIdx.store(0, std::memory_order_relaxed);
}

void Processor::fastClearTails() noexcept
{
    // O(1) audio-thread-safe tail clear: resets validSamples counters without memsetting 16 MB buffers or taking locks
    preDelayL.fastClear();
    preDelayR.fastClear();
    erLineL.fastClear();
    erLineR.fastClear();
    revPitchBufL.fastClear();
    revPitchBufR.fastClear();
    revPitchL.reset();
    revPitchR.reset();
    for (int i = 0; i < kAllpassStages; ++i)
    {
        apL[static_cast<size_t>(i)].dl.fastClear();
        apR[static_cast<size_t>(i)].dl.fastClear();
    }
    for (int i = 0; i < kFdnChannels; ++i)
    {
        fdnLines[static_cast<size_t>(i)].fastClear();
        fdnLpState[static_cast<size_t>(i)] = 0.0;
        fdnHpState[static_cast<size_t>(i)] = 0.0;
    }
    nonlinEnv = 0.0;
    nonlinPeak = 0.0;
    nonlinHold = 0.0;
    revFreezeRmsSq = 0.0;
    revFreezeTargetRms = 0.0;
    revFreezeCaptureTimer = 0.0;

    revHpfL.reset(); revHpfR.reset();
    revLpfL.reset(); revLpfR.reset();
    revColorLowL.reset(); revColorLowR.reset();
    revColorHighL.reset(); revColorHighR.reset();
    revDcL.reset(); revDcR.reset();

    for (int i = 0; i < kEchoVoices; ++i)
    {
        const auto idx = static_cast<size_t>(i);
        echoLines[idx].fastClear();
        echoPitchBuf[idx].fastClear();
        echoPitchHead[idx].reset();
        echoFeedbackState[idx] = 0.0;
        echoSpreadAp[idx].dl.fastClear();
        tapeSat[idx].reset();
        echoToneLp[idx].reset();
        echoToneHp[idx].reset();
        echoFbHpf[idx].reset();
        echoFbLpf[idx].reset();
        lofiHold[idx] = 0.0;
    }
    echoColorLow[0].reset(); echoColorLow[1].reset();
    echoColorHigh[0].reset(); echoColorHigh[1].reset();
    echoDcL.reset(); echoDcR.reset();

    pitchL.reset();
    pitchR.reset();
    revHeadPhaseLA = 0.0;
    revHeadPhaseRA = 0.0;
    lofiCounter = 0.0;
    echoFreezeRmsSq = 0.0;
    echoFreezeTargetRms = 0.0;
    echoFreezeCaptureTimer = 0.0;

    for (auto& v : revHistory)
        v.store(0.0f, std::memory_order_relaxed);
    for (auto& v : echoHistory)
        v.store(0.0f, std::memory_order_relaxed);
}

void Processor::updateReverbFilters(int colorMode, double hpfHz, double lpfHz) noexcept
{
    if (colorMode == lastRevColor && std::abs(hpfHz - lastRevHpf) < 0.5 && std::abs(lpfHz - lastRevLpf) < 1.0)
        return;

    lastRevColor = colorMode;
    lastRevHpf = hpfHz;
    lastRevLpf = lpfHz;

    revHpfL.setHighpass(sr, hpfHz, 0.7071);
    revHpfR.setHighpass(sr, hpfHz, 0.7071);
    revLpfL.setLowpass(sr, lpfHz, 0.7071);
    revLpfR.setLowpass(sr, lpfHz, 0.7071);

    // Color shaping: 0=BRIGHT, 1=NEUTRAL, 2=DARK, 3=STUDIO
    switch (colorMode)
    {
        case 0: // BRIGHT
            revColorLowL.setShelf(sr, 150.0, 0.7, -1.5, false);
            revColorLowR.setShelf(sr, 150.0, 0.7, -1.5, false);
            revColorHighL.setShelf(sr, 6500.0, 0.7, 2.5, true);
            revColorHighR.setShelf(sr, 6500.0, 0.7, 2.5, true);
            break;
        case 2: // DARK
            revColorLowL.setShelf(sr, 220.0, 0.7, 1.5, false);
            revColorLowR.setShelf(sr, 220.0, 0.7, 1.5, false);
            revColorHighL.setShelf(sr, 3200.0, 0.7, -3.5, true);
            revColorHighR.setShelf(sr, 3200.0, 0.7, -3.5, true);
            break;
        case 3: // STUDIO
            revColorLowL.setPeak(sr, 280.0, 0.9, -1.8);
            revColorLowR.setPeak(sr, 280.0, 0.9, -1.8);
            revColorHighL.setShelf(sr, 8000.0, 0.7, 1.6, true);
            revColorHighR.setShelf(sr, 8000.0, 0.7, 1.6, true);
            break;
        case 1: // NEUTRAL
        default:
            revColorLowL.setUnity(); revColorLowR.setUnity();
            revColorHighL.setUnity(); revColorHighR.setUnity();
            break;
    }
}

void Processor::updateEchoFilters(int colorMode) noexcept
{
    if (colorMode == lastEchoColor)
        return;
    lastEchoColor = colorMode;

    switch (colorMode)
    {
        case 0: // BRIGHT
            echoColorLow[0].setShelf(sr, 140.0, 0.7, -1.5, false);
            echoColorLow[1].setShelf(sr, 140.0, 0.7, -1.5, false);
            echoColorHigh[0].setShelf(sr, 6000.0, 0.7, 2.2, true);
            echoColorHigh[1].setShelf(sr, 6000.0, 0.7, 2.2, true);
            break;
        case 2: // DARK
            echoColorLow[0].setShelf(sr, 210.0, 0.7, 1.4, false);
            echoColorLow[1].setShelf(sr, 210.0, 0.7, 1.4, false);
            echoColorHigh[0].setShelf(sr, 3000.0, 0.7, -3.5, true);
            echoColorHigh[1].setShelf(sr, 3000.0, 0.7, -3.5, true);
            break;
        case 3: // STUDIO
            echoColorLow[0].setPeak(sr, 280.0, 0.9, -1.6);
            echoColorLow[1].setPeak(sr, 280.0, 0.9, -1.6);
            echoColorHigh[0].setShelf(sr, 7500.0, 0.7, 1.5, true);
            echoColorHigh[1].setShelf(sr, 7500.0, 0.7, 1.5, true);
            break;
        case 1: // NEUTRAL
        default:
            echoColorLow[0].setUnity(); echoColorLow[1].setUnity();
            echoColorHigh[0].setUnity(); echoColorHigh[1].setUnity();
            break;
    }
}

void Processor::updateEchoToneFilters(int echoMode, double driveDetune01) noexcept
{
    if (echoMode == lastToneEchoMode && std::abs(driveDetune01 - lastToneDriveDetune) < 1.0e-4)
        return;

    const bool modeChanged = (echoMode != lastToneEchoMode);
    lastToneEchoMode = echoMode;
    lastToneDriveDetune = driveDetune01;

    if (modeChanged)
    {
        for (int v = 0; v < kEchoVoices; ++v)
        {
            const auto idx = static_cast<size_t>(v);
            echoToneLp[idx].reset();
            echoToneHp[idx].reset();
            tapeSat[idx].reset();
        }
    }

    const double maxFreq = sr * 0.44;
    if (echoMode == 1) // TAPE
    {
        const double fc = std::clamp(5200.0 - driveDetune01 * 1800.0, 500.0, maxFreq);
        for (int v = 0; v < kEchoVoices; ++v)
            echoToneLp[static_cast<size_t>(v)].setLowpass(sr, fc, 0.707);
    }
    else if (echoMode == 2) // DIGITAL
    {
        const double fc = std::clamp(8200.0, 500.0, maxFreq);
        for (int v = 0; v < kEchoVoices; ++v)
            echoToneLp[static_cast<size_t>(v)].setLowpass(sr, fc, 1.1);
    }
    else if (echoMode == 3) // ANALOG
    {
        const double fc = std::clamp(3100.0 - driveDetune01 * 900.0, 500.0, maxFreq);
        for (int v = 0; v < kEchoVoices; ++v)
            echoToneLp[static_cast<size_t>(v)].setLowpass(sr, fc, 0.75);
    }
    else if (echoMode == 4) // LOFI
    {
        const double hpFc = std::clamp(260.0, 40.0, maxFreq);
        const double lpFc = std::clamp(3400.0, 500.0, maxFreq);
        for (int v = 0; v < kEchoVoices; ++v)
        {
            const auto idx = static_cast<size_t>(v);
            echoToneHp[idx].setHighpass(sr, hpFc, 0.707);
            echoToneLp[idx].setLowpass(sr, lpFc, 0.707);
        }
    }
}

void Processor::updateEchoFeedbackFilters(double hpfHz, double lpfHz) noexcept
{
    if (std::abs(hpfHz - lastEchoHpf) < 0.5 && std::abs(lpfHz - lastEchoLpf) < 1.0)
        return;

    lastEchoHpf = hpfHz;
    lastEchoLpf = lpfHz;
    echoFbHpfActive = (hpfHz > 20.5);
    echoFbLpfActive = (lpfHz < 19950.0);

    const double maxFreq = sr * 0.44;
    const double clampedHpf = std::clamp(hpfHz, 20.0, maxFreq);
    const double clampedLpf = std::clamp(lpfHz, 500.0, maxFreq);

    for (int v = 0; v < kEchoVoices; ++v)
    {
        const auto idx = static_cast<size_t>(v);
        if (echoFbHpfActive)
            echoFbHpf[idx].setHighpass(sr, clampedHpf, 0.7071);
        else
            echoFbHpf[idx].setUnity();

        if (echoFbLpfActive)
            echoFbLpf[idx].setLowpass(sr, clampedLpf, 0.7071);
        else
            echoFbLpf[idx].setUnity();
    }
}

void Processor::updateDuckSidechainFilters(double hpfHz, double lpfHz) noexcept
{
    if (std::abs(hpfHz - lastDuckHpf) < 0.5 && std::abs(lpfHz - lastDuckLpf) < 1.0)
        return;

    const bool prevHpfActive = duckScHpfActive;
    const bool prevLpfActive = duckScLpfActive;
    lastDuckHpf = hpfHz;
    lastDuckLpf = lpfHz;
    duckScHpfActive = (hpfHz > 20.5);
    duckScLpfActive = (lpfHz < 19950.0);

    const double maxFreq = sr * 0.44;
    const double clampedHpf = std::clamp(hpfHz, 20.0, std::min(1000.0, maxFreq));
    const double clampedLpf = std::clamp(lpfHz, 1000.0, maxFreq);

    if (duckScHpfActive)
    {
        duckScHpfL.setHighpass(sr, clampedHpf, 0.7071);
        duckScHpfR.setHighpass(sr, clampedHpf, 0.7071);
        if (!prevHpfActive) { duckScHpfL.reset(); duckScHpfR.reset(); }
    }
    else
    {
        duckScHpfL.setUnity(); duckScHpfR.setUnity();
        duckScHpfL.reset();    duckScHpfR.reset();
    }

    if (duckScLpfActive)
    {
        duckScLpfL.setLowpass(sr, clampedLpf, 0.7071);
        duckScLpfR.setLowpass(sr, clampedLpf, 0.7071);
        if (!prevLpfActive) { duckScLpfL.reset(); duckScLpfR.reset(); }
    }
    else
    {
        duckScLpfL.setUnity(); duckScLpfR.setUnity();
        duckScLpfL.reset();    duckScLpfR.reset();
    }
}

double Processor::getColorEqMagnitude(double freqHz, int colorMode, double hpfHz, double lpfHz) const noexcept
{
    ColorEqModel model;
    model.configure(sr, colorMode, hpfHz, lpfHz);
    return model.magnitudeAt(freqHz);
}

void Processor::processReverbSample(double inL, double inR,
                                    int revMode, int colorMode,
                                    double decaySec, double preDelayMs, double sizePct,
                                    double modRateHz, double modDepthPct,
                                    bool freezeOn, double diffusion01,
                                    double shimmer01, int shimmerPitchIdx,
                                    double& outL, double& outR) noexcept
{
    // Mode scaling: 0=ROOM, 1=CHAMBER, 2=PLATE, 3=HALL, 4=CATHEDRAL, 5=SPACE, 6=FROZEN, 7=NONLIN
    double modeSizeScale = 1.0;
    double modeDiffGain = 0.58;
    double modeDampFreq = 8500.0;
    double modeErMix = 0.25;
    bool isFrozenMode = (revMode == 6) || freezeOn;
    bool isNonlinMode = (revMode == 7);

    switch (revMode)
    {
        case 0: modeSizeScale = 0.52; modeDiffGain = 0.48; modeDampFreq = 7800.0;  modeErMix = 0.45; break; // ROOM
        case 1: modeSizeScale = 0.72; modeDiffGain = 0.55; modeDampFreq = 6800.0;  modeErMix = 0.35; break; // CHAMBER
        case 2: modeSizeScale = 0.85; modeDiffGain = 0.68; modeDampFreq = 11500.0; modeErMix = 0.15; break; // PLATE
        case 3: modeSizeScale = 1.00; modeDiffGain = 0.58; modeDampFreq = 8200.0;  modeErMix = 0.25; break; // HALL
        case 4: modeSizeScale = 1.32; modeDiffGain = 0.62; modeDampFreq = 6200.0;  modeErMix = 0.22; break; // CATHEDRAL
        case 5: modeSizeScale = 1.55; modeDiffGain = 0.66; modeDampFreq = 9500.0;  modeErMix = 0.12; break; // SPACE
        case 6: modeSizeScale = 1.38; modeDiffGain = 0.66; modeDampFreq = 14000.0; modeErMix = 0.10; break; // FROZEN
        case 7: modeSizeScale = 0.82; modeDiffGain = 0.52; modeDampFreq = 9000.0;  modeErMix = 0.55; break; // NONLIN
        default: break;
    }

    if (colorMode == 0) modeDampFreq *= 1.35;      // BRIGHT
    else if (colorMode == 2) modeDampFreq *= 0.55; // DARK
    else if (colorMode == 3) modeDampFreq *= 1.15; // STUDIO
    modeDampFreq = std::clamp(modeDampFreq, 1200.0, sr * 0.44);

    // Pre-delay (smoothed to eliminate automation clicks)
    smoothPreDelayMs += preDelaySmoothCoeff * (preDelayMs - smoothPreDelayMs);
    preDelayL.write(inL);
    preDelayR.write(inR);
    const double preSamples = std::max(1.0, smoothPreDelayMs * 0.001 * sr);
    double pL = preDelayL.readLinear(preSamples);
    double pR = preDelayR.readLinear(preSamples);

    // Smooth freeze crossfade + RMS energy guard
    revFreezeMix += freezeSmoothCoeff * ((freezeOn ? 1.0 : 0.0) - revFreezeMix);
    const double revCurRms = std::sqrt(std::max(0.0, revFreezeRmsSq));
    if (freezeOn && !lastRevFreeze)
    {
        revFreezeCaptureTimer = sr * 0.12;
        revFreezeTargetRms = std::min(revCurRms, 0.70);
    }
    else if (!freezeOn)
    {
        revFreezeCaptureTimer = 0.0;
        revFreezeTargetRms = 0.0;
    }
    lastRevFreeze = freezeOn;

    double revFreezeStabGain = 1.0;
    if (freezeOn)
    {
        if (revFreezeCaptureTimer > 0.0)
        {
            revFreezeCaptureTimer -= 1.0;
            revFreezeTargetRms = std::max(revFreezeTargetRms, std::min(revCurRms, 0.70));
        }
        else if (revCurRms > 1.0e-4 && revFreezeTargetRms > 1.0e-4)
        {
            revFreezeStabGain = std::clamp(std::pow(revFreezeTargetRms / revCurRms, 0.10), 0.985, 1.012);
        }
        if (revCurRms > 0.75)
            revFreezeStabGain = std::min(revFreezeStabGain, 0.985);
    }

    const double normalMix = 1.0 - revFreezeMix;
    pL *= normalMix;
    pR *= normalMix;

    const double sizeScale = std::clamp(sizePct * 0.01, 0.2, 1.5) * modeSizeScale;

    // Early reflections
    erLineL.write(pL);
    erLineR.write(pR);
    double erL = 0.0, erR = 0.0;
    for (int t = 0; t < kErTaps; ++t)
    {
        const double tapGain = isNonlinMode
            ? (0.14 + 0.05 * static_cast<double>(t)) // reverse-like crescendo ERs for NONLIN
            : (0.28 / (1.0 + 0.35 * static_cast<double>(t)));
        const double dL = std::max(2.0, kErTapMsL[static_cast<size_t>(t)] * sizeScale * 0.001 * sr);
        const double dR = std::max(2.0, kErTapMsR[static_cast<size_t>(t)] * sizeScale * 0.001 * sr);
        erL += tapGain * erLineL.readLinear(dL);
        erR += tapGain * erLineR.readLinear(dR);
    }

    // 4-stage stereo allpass input diffusers
    const double diffGain = std::clamp(modeDiffGain * (diffusion01 / 0.75), 0.0, 0.72);
    double diffL = pL;
    double diffR = pR;
    for (int s = 0; s < kAllpassStages; ++s)
    {
        apL[static_cast<size_t>(s)].gain = diffGain;
        apR[static_cast<size_t>(s)].gain = diffGain;
        diffL = apL[static_cast<size_t>(s)].process(diffL);
        diffR = apR[static_cast<size_t>(s)].process(diffR);
    }

    // 8-channel Hadamard FDN
    std::array<double, kFdnChannels> fdnOut {};
    const double lfoInc = modRateHz / sr;
    const double modSamplesMax = (modDepthPct * 0.01) * 0.0028 * sr; // up to ~2.8 ms peak-to-peak
    const double lpCoeff = std::exp(-nbundle::dsp::kTwoPi * modeDampFreq / sr);
    const double hpCoeff = std::exp(-nbundle::dsp::kTwoPi * 35.0 / sr);
    const double effectiveDecay = isNonlinMode ? std::min(decaySec, 1.4) : decaySec;

    for (int ch = 0; ch < kFdnChannels; ++ch)
    {
        fdnLfoPhase[static_cast<size_t>(ch)] += lfoInc;
        if (fdnLfoPhase[static_cast<size_t>(ch)] >= 1.0)
            fdnLfoPhase[static_cast<size_t>(ch)] -= 1.0;

        const double lfo = std::sin(nbundle::dsp::kTwoPi * fdnLfoPhase[static_cast<size_t>(ch)]);
        const double baseDelaySamples = kFdnBaseMs[static_cast<size_t>(ch)] * sizeScale * 0.001 * sr;
        const double delaySamples = std::max(8.0, baseDelaySamples + lfo * modSamplesMax);

        double tap = fdnLines[static_cast<size_t>(ch)].readCubic(delaySamples);

        double normalTap = tap;
        if (revFreezeMix < 0.9995)
        {
            // RT60 gain per channel
            const double loopSec = delaySamples / sr;
            double g = (revMode == 6) ? 0.9994 : std::pow(10.0, -3.0 * loopSec / std::max(0.08, effectiveDecay));
            g = std::clamp(g, 0.0, 0.9996);

            // 1-pole HF damping + gentle DC/sub control
            fdnLpState[static_cast<size_t>(ch)] = (1.0 - lpCoeff) * tap + lpCoeff * fdnLpState[static_cast<size_t>(ch)];
            const double damped = (revMode == 6) ? tap : fdnLpState[static_cast<size_t>(ch)];
            fdnHpState[static_cast<size_t>(ch)] = (1.0 - hpCoeff) * damped + hpCoeff * fdnHpState[static_cast<size_t>(ch)];
            normalTap = (damped - fdnHpState[static_cast<size_t>(ch)]) * g;
        }

        const double frozenTap = tap * revFreezeStabGain;
        tap = normalTap * normalMix + frozenTap * revFreezeMix;

        fdnOut[static_cast<size_t>(ch)] = sanitize(tap);
    }

    double fdnInstEnergy = 0.0;
    for (int ch = 0; ch < kFdnChannels; ++ch)
        fdnInstEnergy += fdnOut[static_cast<size_t>(ch)] * fdnOut[static_cast<size_t>(ch)];
    fdnInstEnergy *= (1.0 / static_cast<double>(kFdnChannels));
    revFreezeRmsSq += freezeRmsCoeff * (fdnInstEnergy - revFreezeRmsSq);

    auto mixed = fdnOut;
    hadamard8(mixed);

    // Granular pitch-shifter inside the FDN feedback loop (Shimmer)
    double shimmerL = 0.0;
    double shimmerR = 0.0;
    const double fdnLoopL = 0.25 * (fdnOut[0] + fdnOut[2] + fdnOut[4] + fdnOut[6]);
    const double fdnLoopR = 0.25 * (fdnOut[1] + fdnOut[3] + fdnOut[5] + fdnOut[7]);
    revPitchBufL.write(sanitize(fdnLoopL));
    revPitchBufR.write(sanitize(fdnLoopR));

    if (shimmer01 > 0.001 && normalMix > 0.001)
    {
        constexpr std::array<double, 5> kPitchRatios {
            0.5, 0.667419927, 1.334839854, 1.498307077, 2.0
        };
        const double ratio = kPitchRatios[static_cast<size_t>(std::clamp(shimmerPitchIdx, 0, 4))];
        const double grainLen = std::clamp(0.065 * sr, 256.0, sr * 0.12);
        const double phaseSlope = (1.0 - ratio) / grainLen;

        auto stepPitch = [&](PitchGrainHead& head, const DelayLine& buf) noexcept -> double
        {
            head.phaseA += phaseSlope;
            head.phaseB += phaseSlope;
            head.phaseA -= std::floor(head.phaseA);
            head.phaseB -= std::floor(head.phaseB);
            const double dA = 8.0 + head.phaseA * grainLen;
            const double dB = 8.0 + head.phaseB * grainLen;
            return hannWindow(head.phaseA) * buf.readCubic(dA)
                 + hannWindow(head.phaseB) * buf.readCubic(dB);
        };

        shimmerL = stepPitch(revPitchL, revPitchBufL) * shimmer01 * 0.55 * normalMix;
        shimmerR = stepPitch(revPitchR, revPitchBufR) * shimmer01 * 0.55 * normalMix;
    }

    // Inject stereo diffused input + shimmer feedback into FDN channels
    const double inGain = 0.35 * normalMix;
    for (int ch = 0; ch < kFdnChannels; ++ch)
    {
        const double inject = (ch & 1) == 0 ? diffL : diffR;
        const double shim = (ch & 1) == 0 ? shimmerL : shimmerR;
        fdnLines[static_cast<size_t>(ch)].write(sanitize(mixed[static_cast<size_t>(ch)] + inject * inGain + shim));
    }

    // Sum stereo output from alternating FDN channels + ERs
    double wetL = 0.25 * (fdnOut[0] + fdnOut[2] + fdnOut[4] + fdnOut[6]);
    double wetR = 0.25 * (fdnOut[1] + fdnOut[3] + fdnOut[5] + fdnOut[7]);

    wetL = wetL * (1.0 - modeErMix * 0.45) + erL * modeErMix;
    wetR = wetR * (1.0 - modeErMix * 0.45) + erR * modeErMix;

    // NONLIN gated envelope shaping
    if (isNonlinMode && !isFrozenMode)
    {
        const double inEnergy = std::max(std::abs(pL), std::abs(pR));
        if (inEnergy > nonlinPeak)
        {
            nonlinPeak = inEnergy;
            nonlinHold = sr * std::clamp(decaySec * 0.14, 0.05, 0.45);
        }
        else
        {
            nonlinPeak *= nonlinPeakDecayCoeff;
        }

        double targetGate = 0.0;
        if (nonlinHold > 0.0)
        {
            nonlinHold -= 1.0;
            targetGate = 1.0;
        }
        const double envCoeff = targetGate > nonlinEnv ? nonlinEnvAtkCoeff : nonlinEnvRelCoeff;
        nonlinEnv += envCoeff * (targetGate - nonlinEnv);
        const double gateGain = std::clamp(0.12 + 1.15 * nonlinEnv, 0.0, 1.25);
        wetL *= gateGain;
        wetR *= gateGain;
    }

    // Tail EQ + Color EQ + DC block
    wetL = revLpfL.process(revHpfL.process(wetL));
    wetR = revLpfR.process(revHpfR.process(wetR));
    wetL = revColorHighL.process(revColorLowL.process(wetL));
    wetR = revColorHighR.process(revColorLowR.process(wetR));

    outL = sanitize(revDcL.process(wetL));
    outR = sanitize(revDcR.process(wetR));
}

void Processor::processEchoSample(double inL, double inR,
                                  int echoMode, int /*colorMode*/, int echoTimeMode,
                                  int echoPitch, int echoPattern,
                                  double delayMs, double delayMsR, double feedback01,
                                  double spread01, double driveDetune01,
                                  double /*echoHpfHz*/, double /*echoLpfHz*/,
                                  bool pingPong, bool echoFreeze,
                                  double& outL, double& outR) noexcept
{
    constexpr std::array<std::array<double, 4>, params::kEchoPatternCount> kPatternScales {{
        { 1.0,  1.0,         0.75,        0.5         }, // 0: STRAIGHT (exact legacy)
        { 1.0,  0.618033989, 0.381966011, 0.236067977 }, // 1: GOLDEN (phi cascade)
        { 1.0,  0.666666667, 0.333333333, 0.833333333 }, // 2: TRIPLET (triplet shuffle)
        { 0.25, 0.50,        0.75,        1.0         }  // 3: CASCADE (ascending staircase)
    }};
    const int patIdx = std::clamp(echoPattern, 0, params::kEchoPatternCount - 1);
    const auto& patScales = kPatternScales[static_cast<size_t>(patIdx)];
    // Smooth echo freeze crossfade + gentle RMS stabilization
    echoFreezeMix += freezeSmoothCoeff * ((echoFreeze ? 1.0 : 0.0) - echoFreezeMix);
    const double echoCurRms = std::sqrt(std::max(0.0, echoFreezeRmsSq));
    if (echoFreeze && !lastEchoFreeze)
    {
        echoFreezeCaptureTimer = std::max(0.06, delayMs * 0.001) * sr;
        echoFreezeTargetRms = std::min(echoCurRms, 0.75);
    }
    else if (!echoFreeze)
    {
        echoFreezeCaptureTimer = 0.0;
        echoFreezeTargetRms = 0.0;
    }
    lastEchoFreeze = echoFreeze;

    double echoFreezeStabGain = 1.0;
    if (echoFreeze)
    {
        if (echoFreezeCaptureTimer > 0.0)
        {
            echoFreezeCaptureTimer -= 1.0;
            echoFreezeTargetRms = std::max(echoFreezeTargetRms, std::min(echoCurRms, 0.75));
        }
        else if (echoCurRms > 1.0e-4 && echoFreezeTargetRms > 1.0e-4)
        {
            echoFreezeStabGain = std::clamp(std::pow(echoFreezeTargetRms / echoCurRms, 0.12), 0.985, 1.015);
        }
        if (echoCurRms > 0.85)
            echoFreezeStabGain = std::min(echoFreezeStabGain, 0.98);
    }

    const double normalEchoMix = 1.0 - echoFreezeMix;
    const double normalFb = std::clamp(feedback01, 0.0, 0.96);
    const double fb = normalFb * normalEchoMix + echoFreezeStabGain * echoFreezeMix;

    const double effInL = normalEchoMix * (pingPong ? 0.5 * (inL + inR) : inL);
    const double effInR = normalEchoMix * (pingPong ? 0.0 : inR);

    // Write stereo input + feedback into voices 0..3
    // Voices 0,2 = Left-leaning; Voices 1,3 = Right-leaning
    std::array<double, kEchoVoices> voiceIn {
        effInL + (pingPong ? echoFeedbackState[1] : echoFeedbackState[0]) * fb,
        effInR + (pingPong ? echoFeedbackState[0] : echoFeedbackState[1]) * fb,
        effInL + (pingPong ? echoFeedbackState[3] : echoFeedbackState[2]) * fb,
        effInR + (pingPong ? echoFeedbackState[2] : echoFeedbackState[3]) * fb
    };

    for (int v = 0; v < kEchoVoices; ++v)
        echoLines[static_cast<size_t>(v)].write(sanitize(voiceIn[static_cast<size_t>(v)]));

    // Helper to read all 4 voice taps at a given (delaySamplesL, delaySamplesR)
    auto readTapsAt = [&](double dSampL, double dSampR, std::array<double, kEchoVoices>& outTap, bool advanceMod) noexcept
    {
        const double rOffsetScale = dSampR / std::max(1.0, dSampL);

        if (echoMode >= 6 && echoMode <= 9)
        {
            // Windowed Reverse modes: 6=REVERSE, 7=REV OCT UP, 8=REV OCT DN, 9=REV UP/DN
            // Lock Hann crossfade window strictly to grain wrap boundaries (zero mid-grain wrap clicks!)
            const double winLen  = std::max(64.0, dSampL);
            const double winLenR = std::max(64.0, dSampR);

            double ratioL = 2.0; // dd/dn = 1 + S (S=1 reverse -> 2.0, S=2 +12st -> 3.0, S=0.5 -12st -> 1.5)
            double ratioR = 2.0;
            if (echoMode == 7) { ratioL = 3.0; ratioR = 3.0; }
            else if (echoMode == 8) { ratioL = 1.5; ratioR = 1.5; }
            else if (echoMode == 9) { ratioL = 3.0; ratioR = 1.5; }

            if (advanceMod)
            {
                revHeadPhaseLA += ratioL / winLen;
                revHeadPhaseLA -= std::floor(revHeadPhaseLA);
                revHeadPhaseRA += ratioR / winLenR;
                revHeadPhaseRA -= std::floor(revHeadPhaseRA);
            }

            const double pLA = revHeadPhaseLA;
            const double pLB = pLA + 0.5 - std::floor(pLA + 0.5);
            const double pRA = revHeadPhaseRA;
            const double pRB = pRA + 0.5 - std::floor(pRA + 0.5);

            const double wLA = hannWindow(pLA);
            const double wLB = hannWindow(pLB);
            const double wRA = hannWindow(pRA);
            const double wRB = hannWindow(pRB);

            const double dLA = 4.0 + pLA * winLen;
            const double dLB = 4.0 + pLB * winLen;
            const double dRA = 4.0 + pRA * winLenR;
            const double dRB = 4.0 + pRB * winLenR;

            const double s2 = (patIdx == 0) ? 1.015 : patScales[2];
            const double s3 = (patIdx == 0) ? 0.985 : patScales[3];
            outTap[0] = wLA * echoLines[0].readCubic(std::max(4.0, dLA * patScales[0]))
                      + wLB * echoLines[0].readCubic(std::max(4.0, dLB * patScales[0]));
            outTap[1] = wRA * echoLines[1].readCubic(std::max(4.0, dRA * patScales[1]))
                      + wRB * echoLines[1].readCubic(std::max(4.0, dRB * patScales[1]));
            outTap[2] = wLA * echoLines[2].readCubic(std::max(4.0, dLA * s2))
                      + wLB * echoLines[2].readCubic(std::max(4.0, dLB * s2));
            outTap[3] = wRA * echoLines[3].readCubic(std::max(4.0, dRA * s3))
                      + wRB * echoLines[3].readCubic(std::max(4.0, dRB * s3));
        }
        else if (echoMode == 10)
        {
            // SPARKLE: +12 st shimmer pitch-shifted echoes using dual Hann-windowed grains
            // Stereo delay offset (dSampL vs dSampR) & pattern scales are strictly decoupled from pitch read-rate!
            const double minDelay = std::min(dSampL, dSampR);
            const double grainLen = std::clamp(0.065 * sr, 256.0, std::max(256.0, minDelay * 0.85));
            const double detuneOffset = driveDetune01 * 0.008;
            if (advanceMod)
            {
                const double speedL = 1.0 / grainLen;
                const double speedR = (1.0 + detuneOffset) / grainLen;
                pitchL.phaseA += speedL; pitchL.phaseB += speedL;
                pitchL.phaseA -= std::floor(pitchL.phaseA);
                pitchL.phaseB -= std::floor(pitchL.phaseB);
                pitchR.phaseA += speedR; pitchR.phaseB += speedR;
                pitchR.phaseA -= std::floor(pitchR.phaseA);
                pitchR.phaseB -= std::floor(pitchR.phaseB);
            }

            const double baseL = std::max(grainLen + 6.0, dSampL * patScales[0]);
            const double baseR = std::max(grainLen + 6.0, dSampR * patScales[1]);

            const double dLA = std::max(4.0, baseL - pitchL.phaseA * grainLen);
            const double dLB = std::max(4.0, baseL - pitchL.phaseB * grainLen);
            const double dRA = std::max(4.0, baseR - pitchR.phaseA * grainLen);
            const double dRB = std::max(4.0, baseR - pitchR.phaseB * grainLen);

            const double wLA = hannWindow(pitchL.phaseA);
            const double wLB = hannWindow(pitchL.phaseB);
            const double wRA = hannWindow(pitchR.phaseA);
            const double wRB = hannWindow(pitchR.phaseB);

            const double sp2 = (patIdx == 0) ? 0.997 : patScales[2];
            const double sp3 = (patIdx == 0) ? 1.003 : patScales[3];
            outTap[0] = wLA * echoLines[0].readCubic(dLA) + wLB * echoLines[0].readCubic(dLB);
            outTap[1] = wRA * echoLines[1].readCubic(dRA) + wRB * echoLines[1].readCubic(dRB);
            outTap[2] = echoLines[2].readCubic(std::max(4.0, dSampL * sp2));
            outTap[3] = echoLines[3].readCubic(std::max(4.0, dSampR * sp3));
            outTap[0] = 0.72 * outTap[0] + 0.28 * outTap[2];
            outTap[1] = 0.72 * outTap[1] + 0.28 * outTap[3];
        }
        else if (echoMode == 11)
        {
            // SWARM: dense multi-tap swarming delay network
            constexpr std::array<double, 4> kSwarmRatios { 0.37, 0.61, 0.83, 1.0 };
            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                if (advanceMod)
                {
                    echoLfoPhase[idx] += (0.35 + 0.17 * v) / sr;
                    if (echoLfoPhase[idx] >= 1.0) echoLfoPhase[idx] -= 1.0;
                }
                const double mod = std::sin(nbundle::dsp::kTwoPi * echoLfoPhase[idx]) * (0.0025 * sr);
                const double vBase = ((v & 1) != 0) ? dSampR : dSampL;
                const double swarmRatio = (patIdx == 0) ? kSwarmRatios[idx] : (0.5 * kSwarmRatios[idx] + 0.5 * patScales[idx]);
                const double d = std::max(8.0, vBase * swarmRatio + mod);
                outTap[idx] = echoLines[idx].readCubic(d);
            }
        }
        else
        {
            // MODERN (0), TAPE (1), DIGITAL (2), ANALOG (3), LOFI (4), DETUNE (5)
            double modRate = 0.45;
            double modDepthSamples = 0.0008 * sr;
            if (echoMode == 1) // TAPE wow & flutter
            {
                modRate = 0.42 + driveDetune01 * 0.6;
                modDepthSamples = (0.0005 + driveDetune01 * 0.0025) * sr;
            }
            else if (echoMode == 5) // DETUNE
            {
                modRate = 0.85 + driveDetune01 * 1.4;
                modDepthSamples = (0.001 + driveDetune01 * 0.0045) * sr;
            }

            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                if (advanceMod)
                {
                    echoLfoPhase[idx] += modRate / sr;
                    if (echoLfoPhase[idx] >= 1.0) echoLfoPhase[idx] -= 1.0;
                }
                double mod = std::sin(nbundle::dsp::kTwoPi * echoLfoPhase[idx]) * modDepthSamples;
                if (echoMode == 1) // add tape flutter
                    mod += std::sin(nbundle::dsp::kTwoPi * 5.8 * echoLfoPhase[idx]) * (0.0003 * sr * driveDetune01);

                const double vBase = ((v & 1) != 0) ? dSampR : dSampL;
                const double d = std::max(6.0, vBase * patScales[idx] + mod);
                outTap[idx] = echoLines[idx].readCubic(d);
            }
        }
    };

    std::array<double, kEchoVoices> tap {};

    if (echoTimeMode == 1) // FADE: dual-tap crossfade without pitch warble
    {
        if (!fadeActive)
        {
            if (std::abs(delayMs - fadeCurMs) > 0.25 || std::abs(delayMsR - fadeCurMsR) > 0.25)
            {
                fadeNextMs = delayMs;
                fadeNextMsR = delayMsR;
                fadePos = 0.0;
                fadeActive = true;
            }
        }

        if (fadeActive)
        {
            const double dCurL  = std::clamp(fadeCurMs  * 0.001 * sr, 8.0, sr * 2.2);
            const double dCurR  = std::clamp(fadeCurMsR * 0.001 * sr, 8.0, sr * 2.2);
            const double dNextL = std::clamp(fadeNextMs  * 0.001 * sr, 8.0, sr * 2.2);
            const double dNextR = std::clamp(fadeNextMsR * 0.001 * sr, 8.0, sr * 2.2);

            std::array<double, kEchoVoices> tapA {};
            std::array<double, kEchoVoices> tapB {};
            readTapsAt(dCurL, dCurR, tapA, true);
            readTapsAt(dNextL, dNextR, tapB, false);

            const double wB = 0.5 * (1.0 - std::cos(nbundle::dsp::kPi * std::clamp(fadePos, 0.0, 1.0)));
            const double wA = 1.0 - wB;
            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                tap[idx] = wA * tapA[idx] + wB * tapB[idx];
            }

            fadePos += 1.0 / (sr * 0.035);
            if (fadePos >= 1.0)
            {
                fadeCurMs = fadeNextMs;
                fadeCurMsR = fadeNextMsR;
                fadePos = 1.0;
                fadeActive = false;
            }
        }
        else
        {
            const double dCurL = std::clamp(fadeCurMs  * 0.001 * sr, 8.0, sr * 2.2);
            const double dCurR = std::clamp(fadeCurMsR * 0.001 * sr, 8.0, sr * 2.2);
            readTapsAt(dCurL, dCurR, tap, true);
        }

        smoothDelayMs = fadeCurMs;
        smoothDelayMsR = fadeCurMsR;
    }
    else // GLIDE: sample-rate-independent smooth delay time gliding
    {
        smoothDelayMs  += delaySmoothCoeff * (delayMs  - smoothDelayMs);
        smoothDelayMsR += delaySmoothCoeff * (delayMsR - smoothDelayMsR);
        fadeCurMs = smoothDelayMs;
        fadeCurMsR = smoothDelayMsR;
        fadeActive = false;
        fadePos = 1.0;

        const double baseDelaySamples  = std::clamp(smoothDelayMs  * 0.001 * sr, 8.0, sr * 2.2);
        const double baseDelaySamplesR = std::clamp(smoothDelayMsR * 0.001 * sr, 8.0, sr * 2.2);
        readTapsAt(baseDelaySamples, baseDelaySamplesR, tap, true);
    }

    // Preserve clean taps for echoFreeze crossfade
    const auto rawTap = tap;

    // Mode-specific character processing on all 4 voices (bypassed smoothly when echoFreeze is active)
    if (echoFreezeMix < 0.9995)
    {
        if (echoMode == 1) // TAPE: per-voice ADAA1 saturation + cached NAB HF rolloff
        {
            const double drive = 1.0 + driveDetune01 * 3.2;
            const double invSqrtDrive = 1.0 / std::sqrt(drive);
            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                tap[idx] = tapeSat[idx].process(tap[idx] * drive) * invSqrtDrive;
                tap[idx] = echoToneLp[idx].process(tap[idx]);
            }
        }
        else if (echoMode == 2) // DIGITAL: 12-bit/7-bit companded crunch + cached steep LPF
        {
            const double bits = 12.0 - driveDetune01 * 5.0;
            const double levels = std::pow(2.0, bits);
            const double invLevels = 1.0 / levels;
            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                tap[idx] = std::round(tap[idx] * levels) * invLevels;
                tap[idx] = echoToneLp[idx].process(tap[idx]);
            }
        }
        else if (echoMode == 3) // ANALOG: warm BBD dark repeats with anti-aliased ADAA1 tanh saturation
        {
            const double drive = 1.0 + driveDetune01 * 1.8;
            const double invDrive = 1.0 / drive;
            const double bbdBias = 0.06 * driveDetune01;
            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                tap[idx] = tapeSat[idx].process(tap[idx] * drive, bbdBias) * invDrive;
                tap[idx] = echoToneLp[idx].process(tap[idx]);
            }
        }
        else if (echoMode == 4) // LOFI: SR-scaled sample-rate decimation + bit reduction + cached mid focus
        {
            const double holdInterval = std::max(1.0, (1.0 + driveDetune01 * 10.0) * (sr / 48000.0));
            lofiCounter += 1.0;
            if (lofiCounter >= holdInterval)
            {
                lofiCounter -= holdInterval;
                const double levels = std::pow(2.0, 10.0 - driveDetune01 * 4.5);
                const double invLevels = 1.0 / levels;
                for (int v = 0; v < kEchoVoices; ++v)
                {
                    const auto idx = static_cast<size_t>(v);
                    lofiHold[idx] = std::round(tap[idx] * levels) * invLevels;
                }
            }
            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                tap[idx] = echoToneLp[idx].process(echoToneHp[idx].process(lofiHold[idx]));
            }
        }

        // Dual-Hann granular pitch-shifter inside Echo feedback loop (bypassed at OFF and during echoFreeze)
        for (int v = 0; v < kEchoVoices; ++v)
            echoPitchBuf[static_cast<size_t>(v)].write(sanitize(tap[static_cast<size_t>(v)]));

        if (echoPitch > 0 && echoPitch < params::kEchoPitchCount)
        {
            constexpr std::array<double, params::kEchoPitchCount> kEchoPitchRatios {
                1.0, 2.0, 0.5, 1.498307077, 0.667419927
            };
            const double ratio = kEchoPitchRatios[static_cast<size_t>(echoPitch)];
            const double grainLen = std::clamp(0.055 * sr, 256.0, sr * 0.10);
            const double phaseSlope = (1.0 - ratio) / grainLen;

            for (int v = 0; v < kEchoVoices; ++v)
            {
                const auto idx = static_cast<size_t>(v);
                auto& head = echoPitchHead[idx];
                head.phaseA += phaseSlope;
                head.phaseB += phaseSlope;
                head.phaseA -= std::floor(head.phaseA);
                head.phaseB -= std::floor(head.phaseB);
                const double dA = 8.0 + head.phaseA * grainLen;
                const double dB = 8.0 + head.phaseB * grainLen;
                tap[idx] = hannWindow(head.phaseA) * echoPitchBuf[idx].readCubic(dA)
                         + hannWindow(head.phaseB) * echoPitchBuf[idx].readCubic(dB);
            }
        }

        // User Echo Feedback HPF / LPF (all 4 voices, bypassed when at 20 Hz / 20 kHz)
        if (echoFbHpfActive)
        {
            for (int v = 0; v < kEchoVoices; ++v)
                tap[static_cast<size_t>(v)] = echoFbHpf[static_cast<size_t>(v)].process(tap[static_cast<size_t>(v)]);
        }
        if (echoFbLpfActive)
        {
            for (int v = 0; v < kEchoVoices; ++v)
                tap[static_cast<size_t>(v)] = echoFbLpf[static_cast<size_t>(v)].process(tap[static_cast<size_t>(v)]);
        }
    }

    // Crossfade processed taps with clean raw taps during echoFreeze
    if (echoFreezeMix > 0.0005)
    {
        for (int v = 0; v < kEchoVoices; ++v)
        {
            const auto idx = static_cast<size_t>(v);
            tap[idx] = tap[idx] * normalEchoMix + rawTap[idx] * echoFreezeMix;
        }
    }

    // SPREAD (0..100%): morphs stereo delay into 4-voice Hadamard + allpass diffused feedback network
    auto diffused = tap;
    if (spread01 > 0.001)
    {
        for (int v = 0; v < kEchoVoices; ++v)
            diffused[static_cast<size_t>(v)] = echoSpreadAp[static_cast<size_t>(v)].process(tap[static_cast<size_t>(v)]);
        hadamard4(diffused);
    }

    double echoInstEnergy = 0.0;
    for (int v = 0; v < kEchoVoices; ++v)
    {
        const auto idx = static_cast<size_t>(v);
        const double blended = tap[idx] * (1.0 - spread01) + diffused[idx] * spread01;
        echoFeedbackState[idx] = sanitize(blended);
        echoInstEnergy += echoFeedbackState[idx] * echoFeedbackState[idx];
    }
    echoInstEnergy *= 0.25;
    echoFreezeRmsSq += freezeRmsCoeff * (echoInstEnergy - echoFreezeRmsSq);

    const double auxTapMix = (patIdx == 0) ? (0.35 * spread01) : std::max(0.45, 0.35 * spread01);
    double eL = echoFeedbackState[0] * (1.0 - auxTapMix) + echoFeedbackState[2] * auxTapMix;
    double eR = echoFeedbackState[1] * (1.0 - auxTapMix) + echoFeedbackState[3] * auxTapMix;

    // Color EQ + DC block
    eL = echoColorHigh[0].process(echoColorLow[0].process(eL));
    eR = echoColorHigh[1].process(echoColorLow[1].process(eR));

    outL = sanitize(echoDcL.process(eL));
    outR = sanitize(echoDcR.process(eR));
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm,
                        const juce::AudioBuffer<float>* sidechainBuffer) noexcept
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    if (clearRequested.exchange(false, std::memory_order_acq_rel))
        fastClearTails();

    cachedParams.ensureBound(apvts);

    const bool powerOn = cachedParams.power.loadBool();
    const int routing = cachedParams.routing.loadInt();
    const int colorMode = cachedParams.colorMode.loadInt();

    // Reverb params
    const int revMode = cachedParams.revMode.loadInt();
    const double revDecay = cachedParams.revDecay.load();
    const bool revPreSync = cachedParams.revPreSync.loadBool();
    const int revPreSyncDiv = cachedParams.revPreSyncDiv.loadInt();
    const double rawRevPreDelay = cachedParams.revPreDelay.load();
    const double revPreDelay = revPreSync
        ? std::clamp(nbundle::dsp::syncDivisionToMs(revPreSyncDiv, hostBpm), 0.0, 250.0)
        : rawRevPreDelay;
    const double revSizeTarget = cachedParams.revSize.load();
    const double revModRate = cachedParams.revModRate.load();
    const double revModDepth = cachedParams.revModDepth.load();
    const double revDiffusion = cachedParams.revDiffusion.load() * 0.01;
    const double revHpf = cachedParams.revHpf.load();
    const double revLpf = cachedParams.revLpf.load();
    const double revShimmer = cachedParams.revShimmer.load() * 0.01;
    const int revShimmerPitch = cachedParams.revShimmerPitch.loadInt();
    const double revLevelTarget = cachedParams.revLevel.load() * 0.01;
    const bool freezeOn = cachedParams.freeze.loadBool();

    // Echo params
    const int echoMode = cachedParams.echoMode.loadInt();
    const bool echoSync = cachedParams.echoSync.loadBool();
    const int echoSyncDiv = cachedParams.echoSyncDiv.loadInt();
    const int echoSyncDivR = cachedParams.echoSyncDivR.loadInt();
    const double rawDelayMs = cachedParams.echoDelay.load();
    const double delayMs = echoSync
        ? std::clamp(nbundle::dsp::syncDivisionToMs(echoSyncDiv, hostBpm), 1.0, 2000.0)
        : rawDelayMs;
    const double echoFeedback = cachedParams.echoFeedback.load() * 0.01;
    const double echoSpread = cachedParams.echoSpread.load() * 0.01;
    const double echoDriveDetune = cachedParams.echoDriveDetune.load() * 0.01;
    const double echoHpf = cachedParams.echoHpf.load();
    const double echoLpf = cachedParams.echoLpf.load();
    const int echoTimeMode = cachedParams.echoTimeMode.loadInt();
    const int echoPitch = cachedParams.echoPitch.loadInt();
    const int echoPattern = cachedParams.echoPattern.loadInt();
    const double echoOffset = cachedParams.echoOffset.load();
    const double baseDelayMsR = (echoSync && echoSyncDivR > 0)
        ? std::clamp(nbundle::dsp::syncDivisionToMs(echoSyncDivR - 1, hostBpm), 1.0, 2000.0)
        : delayMs;
    const double delayMsR = std::clamp(baseDelayMsR * (1.0 + echoOffset * 0.01), 1.0, 2000.0);
    const bool echoPingPong = cachedParams.echoPingPong.loadBool();
    const bool echoFreeze = cachedParams.echoFreeze.loadBool();
    const double echoLevelTarget = cachedParams.echoLevel.load() * 0.01;

    // Master params
    const double crossSendTarget = cachedParams.crossSend.load() * 0.01;
    const double mixTarget = cachedParams.mix.load() * 0.01;
    const double widthTarget = cachedParams.width.load() * 0.01;
    const double duckAmount = cachedParams.duck.load() * 0.01;
    const int duckTarget = cachedParams.duckTarget.loadInt();
    const double duckReleaseMs = std::clamp(static_cast<double>(cachedParams.duckRelease.load()), 20.0, 500.0);
    const double duckHpf = cachedParams.duckHpf.load();
    const double duckLpf = cachedParams.duckLpf.load();
    const double outGainTarget = nbundle::dsp::dbToLin(cachedParams.output.load());
    const double killDryTarget = cachedParams.killDry.loadBool() ? 1.0 : 0.0;
    const double powerTarget = powerOn ? 1.0 : 0.0;
    const bool extSc = cachedParams.extSc.loadBool();

    if (firstBlockAfterReset)
    {
        firstBlockAfterReset = false;
        smoothMix = mixTarget;
        smoothWidth = widthTarget;
        smoothOutGain = outGainTarget;
        smoothRevLvl = revLevelTarget;
        smoothEchoLvl = echoLevelTarget;
        smoothCrossSend = crossSendTarget;
        smoothRevSize = revSizeTarget;
        smoothPower = powerTarget;
        smoothKillDry = killDryTarget;
        smoothPreDelayMs = revPreDelay;
        smoothDelayMs = delayMs;
        smoothDelayMsR = delayMsR;
        fadeCurMs = delayMs;
        fadeCurMsR = delayMsR;
    }
    const bool hasSc = extSc && sidechainBuffer != nullptr && sidechainBuffer->getNumChannels() > 0 && sidechainBuffer->getNumSamples() >= numSamples;
    const float* scL = hasSc ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* scR = (hasSc && sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : scL;

    updateReverbFilters(colorMode, revHpf, revLpf);
    updateEchoFilters(colorMode);
    updateEchoToneFilters(echoMode, echoDriveDetune);
    updateEchoFeedbackFilters(echoHpf, echoLpf);
    updateDuckSidechainFilters(duckHpf, duckLpf);

    const double duckAtkCoeff = 1.0 - std::exp(-1.0 / (sr * 0.004));
    const double duckRelCoeff = 1.0 - std::exp(-1.0 / (sr * (duckReleaseMs * 0.001)));

    float peakInL = 0.0f, peakInR = 0.0f;
    float peakOutL = 0.0f, peakOutR = 0.0f;
    float maxDuckGrDb = 0.0f;
    float blockRevEnv = 0.0f;
    float blockEchoEnv = 0.0f;

    auto* chL = buffer.getWritePointer(0);
    auto* chR = (numCh > 1) ? buffer.getWritePointer(1) : chL;

    for (int i = 0; i < numSamples; ++i)
    {
        const double dryL = static_cast<double>(chL[i]);
        const double dryR = (numCh > 1) ? static_cast<double>(chR[i]) : dryL;

        peakInL = std::max(peakInL, static_cast<float>(std::abs(dryL)));
        peakInR = std::max(peakInR, static_cast<float>(std::abs(dryR)));

        smoothPower     += paramSmoothCoeff * (powerTarget - smoothPower);
        if (!powerOn && smoothPower < 1.0e-5)
        {
            smoothPower = 0.0;
            peakOutL = std::max(peakOutL, static_cast<float>(std::abs(dryL)));
            peakOutR = std::max(peakOutR, static_cast<float>(std::abs(dryR)));
            continue;
        }

        smoothMix       += paramSmoothCoeff * (mixTarget - smoothMix);
        smoothWidth     += paramSmoothCoeff * (widthTarget - smoothWidth);
        smoothOutGain   += paramSmoothCoeff * (outGainTarget - smoothOutGain);
        smoothRevLvl    += paramSmoothCoeff * (revLevelTarget - smoothRevLvl);
        smoothEchoLvl   += paramSmoothCoeff * (echoLevelTarget - smoothEchoLvl);
        smoothCrossSend += paramSmoothCoeff * (crossSendTarget - smoothCrossSend);
        smoothRevSize   += delaySmoothCoeff * (revSizeTarget - smoothRevSize);
        smoothKillDry   += paramSmoothCoeff * (killDryTarget - smoothKillDry);

        double echoOutL = 0.0, echoOutR = 0.0;
        double revOutL = 0.0, revOutR = 0.0;
        const double revBack = static_cast<double>(revToEchoSend.load(std::memory_order_relaxed));

        if (routing == 0)
        {
            // ECHO > REV (with optional soft-limited Reverb->Echo bidirectional matrix feedback)
            const double fbInL = dryL + std::tanh(prevRevOutL * revBack);
            const double fbInR = dryR + std::tanh(prevRevOutR * revBack);
            processEchoSample(fbInL, fbInR, echoMode, colorMode, echoTimeMode, echoPitch, echoPattern,
                              delayMs, delayMsR, echoFeedback, echoSpread, echoDriveDetune,
                              echoHpf, echoLpf, echoPingPong, echoFreeze,
                              echoOutL, echoOutR);
            const double revInL = dryL + echoOutL * smoothEchoLvl * smoothCrossSend;
            const double revInR = dryR + echoOutR * smoothEchoLvl * smoothCrossSend;
            processReverbSample(revInL, revInR, revMode, colorMode,
                                revDecay, revPreDelay, smoothRevSize, revModRate, revModDepth,
                                freezeOn, revDiffusion, revShimmer, revShimmerPitch, revOutL, revOutR);
        }
        else if (routing == 1)
        {
            // REV > ECHO
            processReverbSample(dryL, dryR, revMode, colorMode,
                                revDecay, revPreDelay, smoothRevSize, revModRate, revModDepth,
                                freezeOn, revDiffusion, revShimmer, revShimmerPitch, revOutL, revOutR);
            const double echoInL = dryL + revOutL * smoothRevLvl * smoothCrossSend;
            const double echoInR = dryR + revOutR * smoothRevLvl * smoothCrossSend;
            processEchoSample(echoInL, echoInR, echoMode, colorMode, echoTimeMode, echoPitch, echoPattern,
                              delayMs, delayMsR, echoFeedback, echoSpread, echoDriveDetune,
                              echoHpf, echoLpf, echoPingPong, echoFreeze,
                              echoOutL, echoOutR);
        }
        else
        {
            // PARALLEL (with optional bidirectional cross-send from Reverb -> Echo)
            const double fbInL = dryL + std::tanh(prevRevOutL * revBack);
            const double fbInR = dryR + std::tanh(prevRevOutR * revBack);
            processEchoSample(fbInL, fbInR, echoMode, colorMode, echoTimeMode, echoPitch, echoPattern,
                              delayMs, delayMsR, echoFeedback, echoSpread, echoDriveDetune,
                              echoHpf, echoLpf, echoPingPong, echoFreeze,
                              echoOutL, echoOutR);
            processReverbSample(dryL, dryR, revMode, colorMode,
                                revDecay, revPreDelay, smoothRevSize, revModRate, revModDepth,
                                freezeOn, revDiffusion, revShimmer, revShimmerPitch, revOutL, revOutR);
        }
        prevRevOutL = revOutL;
        prevRevOutR = revOutR;

        // Optional Swell / Bloom envelope on wet Reverb tail
        const double bMs = static_cast<double>(bloomMs.load(std::memory_order_relaxed));
        if (bMs > 1.0 && !freezeOn)
        {
            const double dPk = std::max(std::abs(dryL), std::abs(dryR));
            if (dPk > bloomTrigEnv * 2.5 + 0.02)
                bloomEnv = std::min(bloomEnv, 0.08);
            bloomTrigEnv = std::max(dPk, bloomTrigEnv * 0.9992);
            const double bAlpha = 1.0 - std::exp(-1.0 / (bMs * 0.001 * sr));
            bloomEnv += bAlpha * (1.0 - bloomEnv);
            revOutL *= bloomEnv;
            revOutR *= bloomEnv;
        }
        else
        {
            bloomEnv = 1.0;
        }

        blockRevEnv = std::max(blockRevEnv, static_cast<float>(std::max(std::abs(revOutL), std::abs(revOutR))));
        blockEchoEnv = std::max(blockEchoEnv, static_cast<float>(std::max(std::abs(echoOutL), std::abs(echoOutR))));

        // Self-Ducking (or External Sidechain) with 2-pole Butterworth sidechain bandpass & Target (0=BOTH, 1=REV, 2=ECHO)
        double detL = hasSc ? static_cast<double>(scL[i]) : dryL;
        double detR = hasSc ? static_cast<double>(scR[i]) : dryR;
        if (duckScHpfActive)
        {
            detL = duckScHpfL.process(detL);
            detR = duckScHpfR.process(detR);
        }
        if (duckScLpfActive)
        {
            detL = duckScLpfL.process(detL);
            detR = duckScLpfR.process(detR);
        }
        const double det = std::max(std::abs(detL), std::abs(detR));
        const double coeff = (det > duckEnv) ? duckAtkCoeff : duckRelCoeff;
        duckEnv += coeff * (det - duckEnv);
        const double duckDb = std::clamp(duckEnv * 4.5 * duckAmount * 18.0, 0.0, 24.0);
        const double duckGain = nbundle::dsp::dbToLin(-duckDb);
        maxDuckGrDb = std::max(maxDuckGrDb, static_cast<float>(duckDb));

        const double revDuckGain  = (duckTarget == 2) ? 1.0 : duckGain;
        const double echoDuckGain = (duckTarget == 1) ? 1.0 : duckGain;

        double wetL = echoOutL * smoothEchoLvl * echoDuckGain + revOutL * smoothRevLvl * revDuckGain;
        double wetR = echoOutR * smoothEchoLvl * echoDuckGain + revOutR * smoothRevLvl * revDuckGain;

        // Stereo Width (-100%..+200%)
        const double mid = 0.5 * (wetL + wetR);
        const double side = 0.5 * (wetL - wetR) * smoothWidth;
        wetL = mid + side;
        wetR = mid - side;

        const double dryMix = (1.0 - smoothKillDry) * (1.0 - smoothMix);
        const double wetMix = smoothKillDry + (1.0 - smoothKillDry) * smoothMix;
        const double procL = (dryL * dryMix + wetL * wetMix) * smoothOutGain;
        const double procR = (dryR * dryMix + wetR * wetMix) * smoothOutGain;
        const double outL = dryL + smoothPower * (procL - dryL);
        const double outR = dryR + smoothPower * (procR - dryR);

        chL[i] = static_cast<float>(outL);
        if (numCh > 1)
            chR[i] = static_cast<float>(outR);

        peakOutL = std::max(peakOutL, static_cast<float>(std::abs(outL)));
        peakOutR = std::max(peakOutR, static_cast<float>(std::abs(outR)));
    }

    meterInL.store(static_cast<float>(nbundle::dsp::linToDb(peakInL)), std::memory_order_relaxed);
    meterInR.store(static_cast<float>(nbundle::dsp::linToDb(peakInR)), std::memory_order_relaxed);
    meterOutL.store(static_cast<float>(nbundle::dsp::linToDb(peakOutL)), std::memory_order_relaxed);
    meterOutR.store(static_cast<float>(nbundle::dsp::linToDb(peakOutR)), std::memory_order_relaxed);
    meterDuckGr.store(maxDuckGrDb, std::memory_order_relaxed);
    meterRevEnv.store(blockRevEnv, std::memory_order_relaxed);
    meterEchoEnv.store(blockEchoEnv, std::memory_order_relaxed);
    meterActiveDelayMs.store(static_cast<float>(delayMs), std::memory_order_relaxed);
    meterFrozen.store(freezeOn || (revMode == 6), std::memory_order_relaxed);

    // Lock-free SPSC history ring write (zero SpinLocks on audio thread)
    {
        const int wIdx = historyWriteIdx.load(std::memory_order_relaxed);
        revHistory[static_cast<size_t>(wIdx)].store(blockRevEnv, std::memory_order_relaxed);
        echoHistory[static_cast<size_t>(wIdx)].store(blockEchoEnv, std::memory_order_relaxed);
        historyWriteIdx.store((wIdx + 1) % kHistorySize, std::memory_order_release);
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inLDb = meterInL.load(std::memory_order_relaxed);
    s.inRDb = meterInR.load(std::memory_order_relaxed);
    s.outLDb = meterOutL.load(std::memory_order_relaxed);
    s.outRDb = meterOutR.load(std::memory_order_relaxed);
    s.duckGrDb = meterDuckGr.load(std::memory_order_relaxed);
    s.revTailEnv = meterRevEnv.load(std::memory_order_relaxed);
    s.echoEnv = meterEchoEnv.load(std::memory_order_relaxed);
    s.activeDelayMs = meterActiveDelayMs.load(std::memory_order_relaxed);
    s.frozen = meterFrozen.load(std::memory_order_relaxed);
    return s;
}

std::array<float, Processor::kHistorySize> Processor::getRevHistory() const noexcept
{
    std::array<float, kHistorySize> out {};
    const int w = historyWriteIdx.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
        out[static_cast<size_t>(i)] = revHistory[static_cast<size_t>((w + i) % kHistorySize)].load(std::memory_order_relaxed);
    return out;
}

std::array<float, Processor::kHistorySize> Processor::getEchoHistory() const noexcept
{
    std::array<float, kHistorySize> out {};
    const int w = historyWriteIdx.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
        out[static_cast<size_t>(i)] = echoHistory[static_cast<size_t>((w + i) % kHistorySize)].load(std::memory_order_relaxed);
    return out;
}
} // namespace NVerDel

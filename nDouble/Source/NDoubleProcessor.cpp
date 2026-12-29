#include "NDoubleProcessor.h"
#include <algorithm>
#include <cmath>

namespace NDouble
{
namespace
{
constexpr std::array<double, Processor::kNumVoices> kBaseLfoRates { 0.23, 0.31, 0.41, 0.53 };
constexpr std::array<double, Processor::kNumVoices> kBaseLfoPhases { 0.0, 0.27, 0.54, 0.81 };
constexpr std::array<double, Processor::kNumVoices> kShifterInitPhases { 0.0, 0.33, 0.67, 0.17 };

// Voice configuration: L1, R1, L2, R2
constexpr std::array<double, Processor::kNumVoices> kVoiceDetuneMult { 1.0, -1.0, -0.58, 0.58 };
constexpr std::array<double, Processor::kNumVoices> kVoiceDelayMult2V { 0.30, 0.82, 0.30, 0.82 };
constexpr std::array<double, Processor::kNumVoices> kVoiceDelayMult4V { 0.20, 0.46, 0.74, 1.00 };
constexpr std::array<double, Processor::kNumVoices> kVoiceFormantSign { 1.0, -1.0, 0.65, -0.65 };

// Prime-ish allpass lengths at 48 kHz for phase decorrelation without metallic ringing
constexpr std::array<std::array<int, Processor::kAllpassStages>, Processor::kNumVoices> kAllpassBaseLens48k {{
    { 79, 149, 241 },
    { 97, 173, 269 },
    { 113, 193, 293 },
    { 131, 211, 317 }
}};
} // namespace

void Processor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    cachedParams.power.bind(apvts, params::kPower, 1.0f);
    cachedParams.voices.bind(apvts, params::kVoices, 1.0f);
    cachedParams.harmonyMode.bind(apvts, params::kHarmonyMode, 0.0f);
    cachedParams.harmKey.bind(apvts, params::kHarmKey, 0.0f);
    cachedParams.harmScale.bind(apvts, params::kHarmScale, 0.0f);
    cachedParams.detune.bind(apvts, params::kDetune, 14.0f);
    cachedParams.delaySpread.bind(apvts, params::kDelaySpread, 16.0f);
    cachedParams.preDelay.bind(apvts, params::kPreDelay, 0.0f);
    cachedParams.preSync.bind(apvts, params::kPreSync, 0.0f);
    cachedParams.preSyncDiv.bind(apvts, params::kPreSyncDiv, 2.0f);
    cachedParams.modulation.bind(apvts, params::kModulation, 28.0f);
    cachedParams.formantSpread.bind(apvts, params::kFormantSpread, 25.0f);
    cachedParams.formantLock.bind(apvts, params::kFormantLock, 0.0f);
    cachedParams.width.bind(apvts, params::kWidth, 120.0f);
    cachedParams.lowMonoFreq.bind(apvts, params::kLowMonoFreq, 20.0f);
    cachedParams.hpf.bind(apvts, params::kHpf, 120.0f);
    cachedParams.lpf.bind(apvts, params::kLpf, 14000.0f);
    cachedParams.duck.bind(apvts, params::kDuck, 0.0f);
    cachedParams.sibGuard.bind(apvts, params::kSibGuard, 0.0f);
    cachedParams.mix.bind(apvts, params::kMix, 42.0f);
    cachedParams.killDry.bind(apvts, params::kKillDry, 0.0f);
    cachedParams.output.bind(apvts, params::kOutput, 0.0f);
    for (int v = 0; v < kNumVoices; ++v)
    {
        cachedParams.voicePan[static_cast<size_t>(v)].bind(apvts, params::kVoicePan[static_cast<size_t>(v)], 0.0f);
        cachedParams.voiceTrim[static_cast<size_t>(v)].bind(apvts, params::kVoiceTrim[static_cast<size_t>(v)], 0.0f);
    }
    paramsBound = true;
}

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    const double srScale = sr / 48000.0;
    const int maxDelaySamples = static_cast<int>(std::ceil(0.065 * sr)) + 32;
    const int maxPreDelaySamples = static_cast<int>(std::ceil(1.2 * sr)) + 32;

    preDelayLineL.allocate(maxPreDelaySamples);
    preDelayLineR.allocate(maxPreDelaySamples);

    for (int v = 0; v < kNumVoices; ++v)
    {
        auto& ve = voices[static_cast<size_t>(v)];
        ve.microDelay.allocate(maxDelaySamples);
        ve.shifter.prepare(sr, kShifterInitPhases[static_cast<size_t>(v)]);
        ve.psola.prepare(sr);
        ve.lfoRateHz = kBaseLfoRates[static_cast<size_t>(v)];
        ve.lfoPhase = kBaseLfoPhases[static_cast<size_t>(v)];

        for (int s = 0; s < kAllpassStages; ++s)
        {
            const int len = std::max(16, static_cast<int>(std::round(kAllpassBaseLens48k[static_cast<size_t>(v)][static_cast<size_t>(s)] * srScale)));
            ve.allpass[static_cast<size_t>(s)].length = len;
            ve.allpass[static_cast<size_t>(s)].gain = 0.42;
            ve.allpass[static_cast<size_t>(s)].dl.allocate(len + 16);
        }

        ve.formantLow.setUnity();
        ve.formantHigh.setUnity();
        ve.smoothedDelaySamples = 8.0 * 0.001 * sr;
        ve.smoothedCents = 0.0;
        ve.smoothedPan = kVoicePanBase[static_cast<size_t>(v)];
        ve.smoothedTrimLin = 1.0;
        ve.smoothedFormantSt = 0.0;
        ve.cachedRatio = 1.0;
        ve.cachedFormantRatio = 1.0;
        const double initPanAngle = (std::clamp(ve.smoothedPan, -1.0, 1.0) * 0.5 + 0.5) * (nbundle::dsp::kPi * 0.5);
        ve.cachedPanCos = std::cos(initPanAngle) * 1.41421356;
        ve.cachedPanSin = std::sin(initPanAngle) * 1.41421356;
        ve.cachedLfo = 0.0;
        ve.psolaBlend = 0.0;
        ve.env = 0.0;
    }

    // Exact PDC latency & WSOLA/PSOLA alignment (eliminates 23 ms flam/comb mismatch on VOCAL LOCK crossfade)
    const int psolaLat = voices[0].psola.getLatencySamples();
    const int granularLat = voices[0].shifter.getLatencySamples();
    totalLatencySamples = std::max(psolaLat, granularLat);
    granularAlignSamples = std::max(0, totalLatencySamples - granularLat);
    for (int v = 0; v < kNumVoices; ++v)
        voices[static_cast<size_t>(v)].granularAlignDelay.allocate(granularAlignSamples + 32);
    dryAlignL.allocate(totalLatencySamples + 32);
    dryAlignR.allocate(totalLatencySamples + 32);

    // Prepare 2x-decimated YIN pitch tracker with 70 Hz HPF + anti-aliasing LPF
    yinSr = sr * 0.5;
    yinMinTau = std::max(2, static_cast<int>(std::floor(yinSr / 1000.0)));
    yinMaxTau = std::min(kYinRingSize / 2 - 16, std::max(yinMinTau + 8, static_cast<int>(std::ceil(yinSr / 65.0))));
    yinWindowSize = std::clamp(static_cast<int>(std::round(yinSr * 0.016)), 128, 768);
    yinHopSize = std::clamp(static_cast<int>(std::round(yinSr * 0.008)), 64, 384);
    yinInputBuf.assign(kYinRingSize, 0.0f);
    yinWorkBuf.assign(static_cast<size_t>(yinWindowSize + yinMaxTau + 4), 0.0f);
    yinDiffBuf.assign(static_cast<size_t>(yinMaxTau + 2), 0.0f);
    yinCmndfBuf.assign(static_cast<size_t>(yinMaxTau + 2), 1.0f);
    yinPreHpf.setHighpass(sr, 70.0, 0.70710678);
    yinPreLpf.setLowpass(sr, std::min(2200.0, sr * 0.18), 0.70710678);

    // Prepare Sibilance Guard bandpass (5-10 kHz center ~7.2 kHz)
    sibBandpass.setBandpass(sr, 7200.0, 1.1);

    // Initialize LR4 Low Mono crossover to safe default
    lowMonoLp1L.setLowpass(sr, 80.0, 0.70710678);
    lowMonoLp2L.setLowpass(sr, 80.0, 0.70710678);
    lowMonoHp1L.setHighpass(sr, 80.0, 0.70710678);
    lowMonoHp2L.setHighpass(sr, 80.0, 0.70710678);
    lowMonoLp1R.setLowpass(sr, 80.0, 0.70710678);
    lowMonoLp2R.setLowpass(sr, 80.0, 0.70710678);
    lowMonoHp1R.setHighpass(sr, 80.0, 0.70710678);
    lowMonoHp2R.setHighpass(sr, 80.0, 0.70710678);

    cachedHpf = -1.0;
    cachedLpf = -1.0;
    cachedLowMonoFreq = -1.0;
    cachedFormant = -999.0;
    reset();
}

void Processor::reset() noexcept
{
    for (int v = 0; v < kNumVoices; ++v)
    {
        auto& ve = voices[static_cast<size_t>(v)];
        ve.microDelay.clear();
        ve.shifter.reset(kShifterInitPhases[static_cast<size_t>(v)]);
        ve.granularAlignDelay.clear();
        ve.psola.reset();
        for (auto& ap : ve.allpass)
            ap.dl.clear();
        ve.formantLow.reset();
        ve.formantHigh.reset();
        ve.smoothedPan = kVoicePanBase[static_cast<size_t>(v)];
        ve.smoothedTrimLin = 1.0;
        ve.smoothedFormantSt = 0.0;
        ve.cachedRatio = 1.0;
        ve.cachedFormantRatio = 1.0;
        const double initPanAngle = (std::clamp(ve.smoothedPan, -1.0, 1.0) * 0.5 + 0.5) * (nbundle::dsp::kPi * 0.5);
        ve.cachedPanCos = std::cos(initPanAngle) * 1.41421356;
        ve.cachedPanSin = std::sin(initPanAngle) * 1.41421356;
        ve.cachedLfo = 0.0;
        ve.psolaBlend = 0.0;
        ve.env = 0.0;
    }

    std::fill(yinInputBuf.begin(), yinInputBuf.end(), 0.0f);
    std::fill(yinWorkBuf.begin(), yinWorkBuf.end(), 0.0f);
    std::fill(yinDiffBuf.begin(), yinDiffBuf.end(), 0.0f);
    std::fill(yinCmndfBuf.begin(), yinCmndfBuf.end(), 1.0f);
    yinPreHpf.reset();
    yinPreLpf.reset();
    yinWritePos = 0;
    yinHopCounter = 0;
    yinDecimPhase = 0;
    detectedHz = 180.0;
    isVoiced = false;
    lastDiatonicCentsL = 400.0;
    lastDiatonicCentsR = 400.0;
    lastDiatonicMidi = -1;
    lastHarmonyMode = 0;
    lastHarmKey = 0;
    lastHarmScale = 0;
    controlCounter = 0;

    sibBandpass.reset();
    sibFullEnv = 0.0;
    sibHfEnv = 0.0;
    sibZcrEnv = 0.0;
    sibPrevMono = 0.0;
    sibDuckState = 0.0;
    smoothedSibGuardNorm = 0.0;

    preDelayLineL.clear();
    preDelayLineR.clear();
    dryAlignL.clear();
    dryAlignR.clear();
    smoothedPreDelaySamples = 0.0;
    duckEnv = 0.0;
    smoothedDuckNorm = 0.0;

    wetHpfL.reset();
    wetHpfR.reset();
    wetLpfL.reset();
    wetLpfR.reset();
    lowMonoLp1L.reset();
    lowMonoLp2L.reset();
    lowMonoHp1L.reset();
    lowMonoHp2L.reset();
    lowMonoLp1R.reset();
    lowMonoLp2R.reset();
    lowMonoHp1R.reset();
    lowMonoHp2R.reset();
    smoothedLowMonoBlend = 0.0;

    mDuckGrDb.store(0.0f, std::memory_order_relaxed);
    mSibGrDb.store(0.0f, std::memory_order_relaxed);
    mPreDelayMs.store(0.0f, std::memory_order_relaxed);
    mVocalLockActive.store(false, std::memory_order_relaxed);

    corrNum = 0.0;
    corrDenL = 1.0e-6;
    corrDenR = 1.0e-6;
    scopeDecimCounter = 0;
    for (int i = 0; i < kScopePoints; ++i)
    {
        scopeL[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        scopeR[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
    }
}

void Processor::runYinDetection() noexcept
{
    const int totalNeed = yinWindowSize + yinMaxTau;
    if (static_cast<int>(yinWorkBuf.size()) < totalNeed || yinInputBuf.empty())
        return;

    const int startIdx = (yinWritePos - totalNeed) & kYinRingMask;
    float energy = 0.0f;
    for (int j = 0; j < totalNeed; ++j)
    {
        const float s = yinInputBuf[static_cast<size_t>((startIdx + j) & kYinRingMask)];
        yinWorkBuf[static_cast<size_t>(j)] = s;
        if (j < yinWindowSize)
            energy += s * s;
    }

    const float rms = std::sqrt(energy / static_cast<float>(std::max(1, yinWindowSize)));
    if (rms < 0.0018f)
    {
        isVoiced = false;
        return;
    }

    const float* x = yinWorkBuf.data();
    yinDiffBuf[0] = 0.0f;
    yinCmndfBuf[0] = 1.0f;
    double runningSum = 0.0;

    for (int tau = 1; tau <= yinMaxTau; ++tau)
    {
        float sum = 0.0f;
        const float* xShifted = x + tau;
        for (int j = 0; j < yinWindowSize; ++j)
        {
            const float d = x[j] - xShifted[j];
            sum += d * d;
        }
        yinDiffBuf[static_cast<size_t>(tau)] = sum;
        runningSum += static_cast<double>(sum);
        yinCmndfBuf[static_cast<size_t>(tau)] = (runningSum > 1.0e-12)
            ? static_cast<float>(static_cast<double>(sum) * static_cast<double>(tau) / runningSum)
            : 1.0f;
    }

    int bestTau = -1;
    for (int tau = yinMinTau; tau <= yinMaxTau; ++tau)
    {
        if (yinCmndfBuf[static_cast<size_t>(tau)] < 0.16f)
        {
            while (tau + 1 <= yinMaxTau &&
                   yinCmndfBuf[static_cast<size_t>(tau + 1)] < yinCmndfBuf[static_cast<size_t>(tau)])
            {
                ++tau;
            }
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        float minVal = 10.0f;
        int minIdx = -1;
        for (int tau = yinMinTau; tau <= yinMaxTau; ++tau)
        {
            const float v = yinCmndfBuf[static_cast<size_t>(tau)];
            if (v < minVal)
            {
                minVal = v;
                minIdx = tau;
            }
        }
        if (minIdx >= yinMinTau && minVal < 0.35f)
            bestTau = minIdx;
    }

    if (bestTau < yinMinTau || bestTau > yinMaxTau)
    {
        isVoiced = false;
        return;
    }

    double betterTau = static_cast<double>(bestTau);
    if (bestTau > 1 && bestTau < yinMaxTau)
    {
        const double s0 = yinCmndfBuf[static_cast<size_t>(bestTau - 1)];
        const double s1 = yinCmndfBuf[static_cast<size_t>(bestTau)];
        const double s2 = yinCmndfBuf[static_cast<size_t>(bestTau + 1)];
        const double denom = 2.0 * (2.0 * s1 - s2 - s0);
        if (std::abs(denom) > 1.0e-12)
            betterTau += std::clamp((s2 - s0) / denom, -0.5, 0.5);
    }

    const double freq = yinSr / std::max(1.0, betterTau);
    if (freq < 60.0 || freq > 1050.0)
    {
        isVoiced = false;
        return;
    }

    detectedHz = freq;
    isVoiced = true;
}

void Processor::computeDiatonicCents(int harmonyMode, int harmKey, int harmScale,
                                     double freqHz, int& lastMidiRef, double& outL, double& outR) noexcept
{
    static constexpr std::array<int, 7> kScaleMajor      { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr std::array<int, 7> kScaleMinor      { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr std::array<int, 7> kScaleDorian     { 0, 2, 3, 5, 7, 9, 10 };
    static constexpr std::array<int, 7> kScaleMixolydian { 0, 2, 4, 5, 7, 9, 10 };
    static constexpr std::array<int, 5> kScalePentatonic { 0, 2, 4, 7, 9 };

    const int* scalePtr = kScaleMajor.data();
    int scaleLen = 7;
    switch (std::clamp(harmScale, 0, params::kHarmScaleCount - 1))
    {
        case 0: scalePtr = kScaleMajor.data();      scaleLen = 7; break;
        case 1: scalePtr = kScaleMinor.data();      scaleLen = 7; break;
        case 2: scalePtr = kScaleDorian.data();     scaleLen = 7; break;
        case 3: scalePtr = kScaleMixolydian.data(); scaleLen = 7; break;
        case 4: scalePtr = kScalePentatonic.data(); scaleLen = 5; break;
        default: break;
    }

    const double safeHz = std::clamp(freqHz, 40.0, 2000.0);
    const double midiFloat = 69.0 + 12.0 * std::log2(safeHz / 440.0);

    // +/-35 cent hysteresis past the semitone midpoint (+/-0.85 st from locked MIDI note)
    // prevents vocal vibrato near a scale boundary from jittering harmonies.
    int nearestMidi = static_cast<int>(std::lround(midiFloat));
    if (lastMidiRef >= 0 && std::abs(midiFloat - static_cast<double>(lastMidiRef)) < 0.85)
        nearestMidi = lastMidiRef;
    else
        lastMidiRef = nearestMidi;

    const int keyPc = std::clamp(harmKey, 0, 11);
    const int relPc = ((nearestMidi - keyPc) % 12 + 12) % 12;

    int bestDeg = 0;
    int bestDist = 99;
    for (int i = 0; i < scaleLen; ++i)
    {
        const int rawDist = std::abs(relPc - scalePtr[i]);
        const int circDist = std::min(rawDist, 12 - rawDist);
        if (circDist < bestDist)
        {
            bestDist = circDist;
            bestDeg = i;
        }
    }

    auto scaleSemitone = [&](int idx) noexcept -> int
    {
        int oct = 0;
        int d = idx;
        while (d < 0)
        {
            d += scaleLen;
            --oct;
        }
        while (d >= scaleLen)
        {
            d -= scaleLen;
            ++oct;
        }
        return oct * 12 + scalePtr[d];
    };

    const int baseSt = scaleSemitone(bestDeg);
    auto intervalCents = [&](int step) noexcept -> double
    {
        return static_cast<double>(scaleSemitone(bestDeg + step) - baseSt) * 100.0;
    };

    const int step3 = 2;
    const int step5 = (scaleLen == 5) ? 3 : 4;
    const int step6 = (scaleLen == 5) ? 4 : 5;

    switch (harmonyMode)
    {
        case 5: // 3RD UP
            outL = intervalCents(step3);
            outR = outL;
            break;
        case 6: // 3RD DN
            outL = intervalCents(-step3);
            outR = outL;
            break;
        case 7: // 3RD +/-
            outL = intervalCents(step3);
            outR = intervalCents(-step3);
            break;
        case 8: // 6TH UP
            outL = intervalCents(step6);
            outR = outL;
            break;
        case 9: // 5TH/3RD
            outL = intervalCents(step5);
            outR = intervalCents(step3);
            break;
        default:
            outL = 0.0;
            outR = 0.0;
            break;
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm,
                        const juce::AudioBuffer<float>* sidechain) noexcept
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    if (!paramsBound)
        bindParameters(apvts);

    const bool powerOn = cachedParams.power.loadBool();
    const int voiceMode = std::clamp(cachedParams.voices.loadInt(), 0, 1);
    const bool fourVoices = (voiceMode == 1);
    const int harmonyMode = std::clamp(cachedParams.harmonyMode.loadInt(), 0, params::kHarmonyModeCount - 1);
    const int harmKey = std::clamp(cachedParams.harmKey.loadInt(), 0, params::kHarmKeyCount - 1);
    const int harmScale = std::clamp(cachedParams.harmScale.loadInt(), 0, params::kHarmScaleCount - 1);
    const double detuneCents = std::clamp(static_cast<double>(cachedParams.detune.load()), 0.0, 50.0);
    const double delaySpreadMs = std::clamp(static_cast<double>(cachedParams.delaySpread.load()), 0.0, 40.0);
    const double preDelayManualMs = std::clamp(static_cast<double>(cachedParams.preDelay.load()), 0.0, 80.0);
    const bool preSync = cachedParams.preSync.loadBool();
    const int preSyncDiv = std::clamp(cachedParams.preSyncDiv.loadInt(), 0, params::kPreSyncDivCount - 1);
    const double modNorm = std::clamp(static_cast<double>(cachedParams.modulation.load()) * 0.01, 0.0, 1.0);
    const double formantNorm = std::clamp(static_cast<double>(cachedParams.formantSpread.load()) * 0.01, -1.0, 1.0);
    const bool formantLock = cachedParams.formantLock.loadBool();
    const double widthNorm = std::clamp(static_cast<double>(cachedParams.width.load()) * 0.01, 0.0, 2.0);
    const double lowMonoFreq = std::clamp(static_cast<double>(cachedParams.lowMonoFreq.load()), 20.0, 250.0);
    const double hpfHz = std::clamp(static_cast<double>(cachedParams.hpf.load()), 20.0, 600.0);
    const double lpfHz = std::clamp(static_cast<double>(cachedParams.lpf.load()), 2000.0, 20000.0);
    const double duckNorm = std::clamp(static_cast<double>(cachedParams.duck.load()) * 0.01, 0.0, 1.0);
    const double sibGuardNorm = std::clamp(static_cast<double>(cachedParams.sibGuard.load()) * 0.01, 0.0, 1.0);
    const double mixNorm = std::clamp(static_cast<double>(cachedParams.mix.load()) * 0.01, 0.0, 1.0);
    const bool killDry = cachedParams.killDry.loadBool();
    const double outGainTarget = nbundle::dsp::dbToLin(std::clamp(static_cast<double>(cachedParams.output.load()), -12.0, 12.0));

    std::array<double, kNumVoices> voicePanTarget {};
    std::array<double, kNumVoices> voiceTrimDb {};
    std::array<double, kNumVoices> voiceTrimLinTarget {};
    for (int v = 0; v < kNumVoices; ++v)
    {
        const double panOff = std::clamp(static_cast<double>(cachedParams.voicePan[static_cast<size_t>(v)].load()), -1.0, 1.0);
        const double trimDb = std::clamp(static_cast<double>(cachedParams.voiceTrim[static_cast<size_t>(v)].load()), -12.0, 6.0);
        voicePanTarget[static_cast<size_t>(v)] = std::clamp(kVoicePanBase[static_cast<size_t>(v)] + panOff, -1.0, 1.0);
        voiceTrimDb[static_cast<size_t>(v)] = trimDb;
        voiceTrimLinTarget[static_cast<size_t>(v)] = nbundle::dsp::dbToLin(trimDb);
    }

    const bool isDiatonicMode = (harmonyMode >= 5);
    const bool vocalLockNeeded = formantLock && (harmonyMode != 0 || std::abs(formantNorm) > 0.01);
    const bool yinNeeded = isDiatonicMode || vocalLockNeeded;
    const bool lowMonoActive = (lowMonoFreq > 25.0);

    if (harmonyMode != lastHarmonyMode || harmKey != lastHarmKey || harmScale != lastHarmScale)
    {
        lastDiatonicMidi = -1;
        if (isDiatonicMode)
        {
            const double tonicHz = 261.625565 * std::pow(2.0, static_cast<double>(harmKey) / 12.0);
            int initMidi = -1;
            computeDiatonicCents(harmonyMode, harmKey, harmScale, tonicHz, initMidi, lastDiatonicCentsL, lastDiatonicCentsR);
        }
    }
    lastHarmonyMode = harmonyMode;
    lastHarmKey = harmKey;
    lastHarmScale = harmScale;

    double targetPreDelayMs = preDelayManualMs;
    if (preSync)
    {
        const double safeBpm = std::clamp(hostBpm, 20.0, 300.0);
        targetPreDelayMs = (60000.0 / safeBpm) * params::syncDivBeats(preSyncDiv);
    }
    targetPreDelayMs = std::clamp(targetPreDelayMs, 0.0, 1000.0);
    const double targetPreDelaySamples = targetPreDelayMs * 0.001 * sr;

    // Fixed harmony semitone offsets for modes 0..4 (L2, R2 in 4V; L1, R1 in 2V)
    static constexpr std::array<std::array<double, 2>, 5> kFixedHarmonyCents {{
        {    0.0,     0.0 }, // UNISON
        { 1200.0,  1200.0 }, // +12 ST
        {-1200.0, -1200.0 }, // -12 ST
        { 1200.0, -1200.0 }, // OCT +/-
        {  700.0,   700.0 }  // +7 ST
    }};

    if (std::abs(hpfHz - cachedHpf) > 0.25)
    {
        cachedHpf = hpfHz;
        wetHpfL.setHighpass(sr, hpfHz, 0.70710678);
        wetHpfR.setHighpass(sr, hpfHz, 0.70710678);
    }

    if (std::abs(lpfHz - cachedLpf) > 1.0)
    {
        cachedLpf = lpfHz;
        wetLpfL.setLowpass(sr, lpfHz, 0.70710678);
        wetLpfR.setLowpass(sr, lpfHz, 0.70710678);
    }

    const double effLowMonoFreq = std::max(25.0, lowMonoFreq);
    if (std::abs(effLowMonoFreq - cachedLowMonoFreq) > 0.25)
    {
        cachedLowMonoFreq = effLowMonoFreq;
        lowMonoLp1L.setLowpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoLp2L.setLowpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoHp1L.setHighpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoHp2L.setHighpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoLp1R.setLowpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoLp2R.setLowpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoHp1R.setHighpass(sr, effLowMonoFreq, 0.70710678);
        lowMonoHp2R.setHighpass(sr, effLowMonoFreq, 0.70710678);
    }

    if (std::abs(formantNorm - cachedFormant) > 0.002)
    {
        cachedFormant = formantNorm;
        for (int v = 0; v < kNumVoices; ++v)
        {
            const double tilt = formantNorm * kVoiceFormantSign[static_cast<size_t>(v)];
            auto& ve = voices[static_cast<size_t>(v)];
            if (std::abs(tilt) < 0.005)
            {
                ve.formantLow.setUnity();
                ve.formantHigh.setUnity();
            }
            else
            {
                ve.formantLow.setPeak(sr, 580.0, 0.85, -3.5 * tilt);
                ve.formantHigh.setPeak(sr, 2600.0, 0.85, 4.2 * tilt);
            }
        }
    }

    const double smoothFast = 1.0 - std::exp(-1.0 / (sr * 0.012));
    const double smoothSlow = 1.0 - std::exp(-1.0 / (sr * 0.025));
    const double envAttack  = 1.0 - std::exp(-1.0 / (sr * 0.010));
    const double envRelease = 1.0 - std::exp(-1.0 / (sr * 0.120));
    const double duckAttack  = 1.0 - std::exp(-1.0 / (sr * 0.005));
    const double duckRelease = 1.0 - std::exp(-1.0 / (sr * 0.150));
    const double sibFullAtk  = 1.0 - std::exp(-1.0 / (sr * 0.002));
    const double sibFullRel  = 1.0 - std::exp(-1.0 / (sr * 0.045));
    const double sibHfAtk    = 1.0 - std::exp(-1.0 / (sr * 0.0015));
    const double sibHfRel    = 1.0 - std::exp(-1.0 / (sr * 0.035));
    const double sibZcrAlpha = 1.0 - std::exp(-1.0 / (sr * 0.005));
    const double sibDuckAtk  = 1.0 - std::exp(-1.0 / (sr * 0.002));
    const double sibDuckRel  = 1.0 - std::exp(-1.0 / (sr * 0.045));
    const double corrAlpha   = 1.0 - std::exp(-1.0 / (sr * 0.080));

    const double targetBypass = powerOn ? 1.0 : 0.0;
    const double targetFourBlend = fourVoices ? 1.0 : 0.0;
    const double targetLowMonoBlend = lowMonoActive ? 1.0 : 0.0;

    float inPeakL = 0.0f, inPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;
    float maxDuckGrDb = 0.0f;
    float maxSibGrDb = 0.0f;

    std::array<double, kNumVoices> lastCents {};
    std::array<double, kNumVoices> lastDelayMs {};
    constexpr int kControlStep = 16;
    const double lfoControlScale = static_cast<double>(kControlStep) / sr;
    controlCounter = 0;

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const bool controlTick = (controlCounter == 0);
        if (++controlCounter >= kControlStep)
            controlCounter = 0;

        const double dryRawL = static_cast<double>(ch0[i]);
        const double dryRawR = (ch1 != nullptr) ? static_cast<double>(ch1[i]) : dryRawL;

        // PDC-aligned dry signal (matches WSOLA + PSOLA wet latency exactly)
        dryAlignL.write(dryRawL);
        dryAlignR.write(dryRawR);
        const double dryL = dryAlignL.readNearest(totalLatencySamples);
        const double dryR = dryAlignR.readNearest(totalLatencySamples);

        inPeakL = std::max(inPeakL, static_cast<float>(std::abs(dryRawL)));
        inPeakR = std::max(inPeakR, static_cast<float>(std::abs(dryRawR)));

        bypassMix += smoothFast * (targetBypass - bypassMix);
        smoothedFourVoiceBlend += smoothSlow * (targetFourBlend - smoothedFourVoiceBlend);
        smoothedWidth += smoothFast * (widthNorm - smoothedWidth);
        smoothedMix += smoothFast * (mixNorm - smoothedMix);
        smoothedOutGain += smoothFast * (outGainTarget - smoothedOutGain);
        smoothedPreDelaySamples += smoothFast * (targetPreDelaySamples - smoothedPreDelaySamples);
        smoothedDuckNorm += smoothFast * (duckNorm - smoothedDuckNorm);
        smoothedSibGuardNorm += smoothFast * (sibGuardNorm - smoothedSibGuardNorm);

        const double inLeftFeed  = (numCh > 1) ? (0.78 * dryRawL + 0.22 * dryRawR) : dryRawL;
        const double inRightFeed = (numCh > 1) ? (0.78 * dryRawR + 0.22 * dryRawL) : dryRawL;

        // Shared stereo pre-delay before the 4-voice doubler engine
        preDelayLineL.write(inLeftFeed);
        preDelayLineR.write(inRightFeed);
        double delayedL = inLeftFeed;
        double delayedR = inRightFeed;
        if (smoothedPreDelaySamples >= 2.0)
        {
            delayedL = preDelayLineL.readCubic(smoothedPreDelaySamples);
            delayedR = preDelayLineR.readCubic(smoothedPreDelaySamples);
        }
        else if (smoothedPreDelaySamples > 1.0e-4)
        {
            const double frac = smoothedPreDelaySamples * 0.5;
            delayedL = inLeftFeed + frac * (preDelayLineL.readCubic(2.0) - inLeftFeed);
            delayedR = inRightFeed + frac * (preDelayLineR.readCubic(2.0) - inRightFeed);
        }

        // Feed shared 2x-decimated YIN pitch tracker with 70 Hz HPF + anti-aliasing LPF
        if (yinNeeded)
        {
            const double monoFeed = 0.5 * (delayedL + delayedR);
            const float yinFiltered = static_cast<float>(yinPreLpf.process(yinPreHpf.process(monoFeed)));
            if (yinDecimPhase == 0)
            {
                yinDecimPhase = 1;
            }
            else
            {
                yinInputBuf[static_cast<size_t>(yinWritePos)] = yinFiltered;
                yinWritePos = (yinWritePos + 1) & kYinRingMask;
                yinDecimPhase = 0;
                if (++yinHopCounter >= yinHopSize)
                {
                    yinHopCounter = 0;
                    runYinDetection();
                    if (isDiatonicMode && isVoiced)
                        computeDiatonicCents(harmonyMode, harmKey, harmScale, detectedHz, lastDiatonicMidi, lastDiatonicCentsL, lastDiatonicCentsR);
                }
            }
        }

        double harmPairL = 0.0;
        double harmPairR = 0.0;
        if (isDiatonicMode)
        {
            harmPairL = lastDiatonicCentsL;
            harmPairR = lastDiatonicCentsR;
        }
        else
        {
            harmPairL = kFixedHarmonyCents[static_cast<size_t>(harmonyMode)][0];
            harmPairR = kFixedHarmonyCents[static_cast<size_t>(harmonyMode)][1];
        }

        double wetL = 0.0;
        double wetR = 0.0;
        const bool skipExtraVoices = (!fourVoices && smoothedFourVoiceBlend < 1.0e-4);

        for (int v = 0; v < kNumVoices; ++v)
        {
            auto& ve = voices[static_cast<size_t>(v)];
            if (v >= 2 && skipExtraVoices)
            {
                ve.env *= 0.98;
                if (i == numSamples - 1)
                {
                    lastCents[static_cast<size_t>(v)] = ve.smoothedCents;
                    lastDelayMs[static_cast<size_t>(v)] = ve.smoothedDelaySamples * 1000.0 / sr;
                }
                continue;
            }

            const bool isLeftVoice = (v == 0 || v == 2);
            const double voiceIn = isLeftVoice ? delayedL : delayedR;

            const double delayMult = fourVoices
                ? kVoiceDelayMult4V[static_cast<size_t>(v)]
                : kVoiceDelayMult2V[static_cast<size_t>(v)];

            // Control-rate LFO + organic random-walk Humanize Drift (every 16 samples -> 3 kHz at 48 kHz)
            if (controlTick)
            {
                ve.lfoPhase += ve.lfoRateHz * lfoControlScale;
                if (ve.lfoPhase >= 1.0)
                    ve.lfoPhase -= 1.0;
                ve.cachedLfo = 0.72 * std::sin(nbundle::dsp::kTwoPi * ve.lfoPhase)
                             + 0.28 * std::sin(nbundle::dsp::kTwoPi * (2.0 * ve.lfoPhase + 0.19));

                const double hDrift = static_cast<double>(humanizeDriftAmt.load(std::memory_order_relaxed));
                if (hDrift > 1.0e-4)
                {
                    auto nextRand = [](uint32_t& st) noexcept -> double
                    {
                        st ^= st << 13; st ^= st >> 17; st ^= st << 5;
                        return (static_cast<double>(st & 0xFFFFu) / 32767.5) - 1.0;
                    };
                    const auto vs = static_cast<size_t>(v);
                    const double rPitch = nextRand(driftRng[vs]);
                    const double rDelay = nextRand(driftRng[vs]);
                    driftPitchState[vs] = 0.992 * driftPitchState[vs] + 0.008 * rPitch;
                    driftDelayState[vs] = 0.994 * driftDelayState[vs] + 0.006 * rDelay;
                }
            }
            const double lfo = ve.cachedLfo;
            const double hDrift = static_cast<double>(humanizeDriftAmt.load(std::memory_order_relaxed));

            const double modDriftMs = modNorm * 0.55 * lfo + hDrift * 1.8 * driftDelayState[static_cast<size_t>(v)];
            const double targetDelayMs = std::max(0.1, delaySpreadMs * delayMult + modDriftMs);
            const double targetDelaySamples = std::max(2.0, targetDelayMs * 0.001 * sr);
            ve.smoothedDelaySamples += smoothSlow * (targetDelaySamples - ve.smoothedDelaySamples);

            const double modCents = modNorm * 10.5 * lfo + hDrift * 12.0 * driftPitchState[static_cast<size_t>(v)];
            // In 4 VOICES: voices 2 & 3 (L2, R2) carry harmony while L1/R1 stay unison.
            // In 2 VOICES: active voices 0 & 1 (L1, R1) carry harmony cleanly.
            double harmonyCents = 0.0;
            if (fourVoices)
                harmonyCents = (v == 2) ? harmPairL : ((v == 3) ? harmPairR : 0.0);
            else
                harmonyCents = (v == 0) ? harmPairL : ((v == 1) ? harmPairR : 0.0);

            const double targetCents = detuneCents * kVoiceDetuneMult[static_cast<size_t>(v)] + modCents + harmonyCents;
            ve.smoothedCents += smoothSlow * (targetCents - ve.smoothedCents);

            // True PSOLA formant shift target (+/-4 semitones max spread across L/R voices)
            const double targetFormantSt = formantLock
                ? std::clamp(formantNorm * kVoiceFormantSign[static_cast<size_t>(v)] * 4.0, -4.0, 4.0)
                : 0.0;
            ve.smoothedFormantSt += smoothSlow * (targetFormantSt - ve.smoothedFormantSt);

            // Per-voice stage pan & level trim smoothing
            ve.smoothedPan += smoothFast * (voicePanTarget[static_cast<size_t>(v)] - ve.smoothedPan);
            ve.smoothedTrimLin += smoothFast * (voiceTrimLinTarget[static_cast<size_t>(v)] - ve.smoothedTrimLin);

            // Control-rate pow(2, cents/1200), formant ratio, and equal-power pan sin/cos
            if (controlTick)
            {
                ve.cachedRatio = std::pow(2.0, std::clamp(ve.smoothedCents, -1400.0, 1400.0) / 1200.0);
                ve.cachedFormantRatio = std::pow(2.0, std::clamp(ve.smoothedFormantSt, -6.0, 6.0) / 12.0);
                const double pan = std::clamp(ve.smoothedPan, -1.0, 1.0);
                const double panAngle = (pan * 0.5 + 0.5) * (nbundle::dsp::kPi * 0.5);
                ve.cachedPanCos = std::cos(panAngle) * 1.41421356;
                ve.cachedPanSin = std::sin(panAngle) * 1.41421356;
            }

            // 1. Micro-delay
            ve.microDelay.write(voiceIn);
            double sig = ve.microDelay.readCubic(ve.smoothedDelaySamples);

            // 2. Latency-aligned WSOLA Granular + True PSOLA VOCAL LOCK (zero 23 ms flam on crossfade!)
            const bool voiceNeedsPsola = formantLock && (std::abs(harmonyCents) > 50.0 || std::abs(targetFormantSt) > 0.05);
            const double targetPsolaBlend = voiceNeedsPsola ? 1.0 : 0.0;
            ve.psolaBlend += smoothSlow * (targetPsolaBlend - ve.psolaBlend);

            const double granularRaw = ve.shifter.process(sig, ve.cachedRatio);
            double granularSig = granularRaw;
            if (granularAlignSamples > 0)
            {
                ve.granularAlignDelay.write(granularRaw);
                granularSig = ve.granularAlignDelay.readNearest(granularAlignSamples);
            }

            if (ve.psolaBlend > 1.0e-4)
            {
                const double psolaSig = ve.psola.process(sig, ve.cachedRatio, ve.cachedFormantRatio, detectedHz, isVoiced, sr);
                sig = granularSig + ve.psolaBlend * (psolaSig - granularSig);
            }
            else
            {
                ve.psola.writePassive(sig);
                sig = granularSig;
            }

            // 3. Formant/timbre EQ tilt (used when VOCAL LOCK PSOLA is off; smoothly bypassed when PSOLA handles formants)
            const double eqSig = ve.formantHigh.process(ve.formantLow.process(sig));
            sig = eqSig + ve.psolaBlend * (sig - eqSig);

            // 4. All-pass decorrelation for clean mono sum (integer-delay readNearest)
            for (int s = 0; s < kAllpassStages; ++s)
                sig = ve.allpass[static_cast<size_t>(s)].process(sig);

            // Voice weight (fade voices 2 & 3 smoothly when switching 2 <-> 4 voices)
            const double baseVoiceGain = (v < 2)
                ? (0.70710678 - 0.20710678 * smoothedFourVoiceBlend)
                : (0.50 * smoothedFourVoiceBlend);
            const double voiceGain = baseVoiceGain * ve.smoothedTrimLin;

            const double absSig = std::abs(sig * voiceGain);
            const double envCoeff = (absSig > ve.env) ? envAttack : envRelease;
            ve.env += envCoeff * (absSig - ve.env);

            wetL += sig * (ve.cachedPanCos * voiceGain);
            wetR += sig * (ve.cachedPanSin * voiceGain);

            if (i == numSamples - 1)
            {
                lastCents[static_cast<size_t>(v)] = ve.smoothedCents;
                lastDelayMs[static_cast<size_t>(v)] = ve.smoothedDelaySamples * 1000.0 / sr;
            }
        }

        // Wet HPF / LPF
        wetL = wetLpfL.process(wetHpfL.process(wetL));
        wetR = wetLpfR.process(wetHpfR.process(wetR));

        // Wet M/S Stereo Width (0..200%)
        const double mid  = 0.5 * (wetL + wetR);
        const double side = 0.5 * (wetL - wetR) * smoothedWidth;
        wetL = mid + side;
        wetR = mid - side;

        // LR4 Phase-Coherent Low Mono Crossover on wet output (always warm; phase-matched allpass crossfade!)
        smoothedLowMonoBlend += smoothFast * (targetLowMonoBlend - smoothedLowMonoBlend);
        {
            const double lowL  = lowMonoLp2L.process(lowMonoLp1L.process(wetL));
            const double highL = lowMonoHp2L.process(lowMonoHp1L.process(wetL));
            const double lowR  = lowMonoLp2R.process(lowMonoLp1R.process(wetR));
            const double highR = lowMonoHp2R.process(lowMonoHp1R.process(wetR));
            if (smoothedLowMonoBlend > 1.0e-5)
            {
                const double lowMono = 0.5 * (lowL + lowR);
                const double apL = lowL + highL;
                const double apR = lowR + highR;
                const double monoedL = lowMono + highL;
                const double monoedR = lowMono + highR;
                wetL = apL + smoothedLowMonoBlend * (monoedL - apL);
                wetR = apR + smoothedLowMonoBlend * (monoedR - apR);
            }
        }

        // Time-aligned dry-triggered (or external sidechain) wet ducking (up to 12 dB GR)
        double duckDetAbs = std::max(std::abs(dryL), std::abs(dryR));
        if (sidechain != nullptr && sidechain->getNumChannels() > 0 && sidechain->getNumSamples() > i)
        {
            const double scL = std::abs(static_cast<double>(sidechain->getSample(0, i)));
            const double scR = (sidechain->getNumChannels() > 1) ? std::abs(static_cast<double>(sidechain->getSample(1, i))) : scL;
            duckDetAbs = std::max(scL, scR);
        }
        const double dCoeff = (duckDetAbs > duckEnv) ? duckAttack : duckRelease;
        duckEnv += dCoeff * (duckDetAbs - duckEnv);
        if (smoothedDuckNorm > 1.0e-4)
        {
            const double dryEnvDb = nbundle::dsp::linToDb(duckEnv);
            const double overDb = std::max(0.0, dryEnvDb + 36.0);
            const double grDb = std::min(12.0 * smoothedDuckNorm, overDb * 0.5 * smoothedDuckNorm);
            const double duckGain = nbundle::dsp::dbToLin(-grDb);
            wetL *= duckGain;
            wetR *= duckGain;
            if (powerOn)
                maxDuckGrDb = std::max(maxDuckGrDb, static_cast<float>(grDb));
        }

        // Wet Sibilance Guard (5-10 kHz HF + ZCR consonant duck, up to 12 dB on wet voices only)
        const double dryMono = 0.5 * (dryL + dryR);
        const double absMono = std::abs(dryMono);
        const double sibHf = std::abs(sibBandpass.process(dryMono));
        sibFullEnv += ((absMono > sibFullEnv) ? sibFullAtk : sibFullRel) * (absMono - sibFullEnv);
        sibHfEnv   += ((sibHf > sibHfEnv) ? sibHfAtk : sibHfRel) * (sibHf - sibHfEnv);
        const double zc = ((dryMono >= 0.0) != (sibPrevMono >= 0.0)) ? 1.0 : 0.0;
        sibPrevMono = dryMono;
        sibZcrEnv += sibZcrAlpha * (zc - sibZcrEnv);

        double sibGrDb = 0.0;
        if (smoothedSibGuardNorm > 1.0e-4)
        {
            const double hfRatio = sibHfEnv / (sibFullEnv + 1.0e-5);
            const double normZcr = sibZcrEnv * (sr / 48000.0);
            const double hfDrive = std::clamp((hfRatio - 0.18) / 0.45, 0.0, 1.0);
            const double zcrDrive = std::clamp((normZcr - 0.12) / 0.20, 0.0, 1.0);
            const double levelGate = std::clamp((sibHfEnv - 0.0015) / 0.008, 0.0, 1.0);
            const double rawSib = levelGate * std::clamp(0.65 * hfDrive + 0.55 * zcrDrive, 0.0, 1.0);
            const double sCoeff = (rawSib > sibDuckState) ? sibDuckAtk : sibDuckRel;
            sibDuckState += sCoeff * (rawSib - sibDuckState);

            sibGrDb = 12.0 * smoothedSibGuardNorm * sibDuckState;
            const double sibGain = nbundle::dsp::dbToLin(-sibGrDb);
            wetL *= sibGain;
            wetR *= sibGain;
        }
        else
        {
            sibDuckState += sibDuckRel * (0.0 - sibDuckState);
        }
        if (powerOn)
            maxSibGrDb = std::max(maxSibGrDb, static_cast<float>(sibGrDb));

        const double dryWeight = killDry ? 0.0 : (1.0 - smoothedMix * 0.65);
        const double wetWeight = killDry ? 1.0 : smoothedMix;

        const double procL = (dryL * dryWeight + wetL * wetWeight) * smoothedOutGain;
        const double procR = (dryR * dryWeight + wetR * wetWeight) * smoothedOutGain;

        const double outL = dryL + bypassMix * (procL - dryL);
        const double outR = dryR + bypassMix * (procR - dryR);

        outPeakL = std::max(outPeakL, static_cast<float>(std::abs(outL)));
        outPeakR = std::max(outPeakR, static_cast<float>(std::abs(outR)));

        corrNum  += corrAlpha * (outL * outR - corrNum);
        corrDenL += corrAlpha * (outL * outL - corrDenL);
        corrDenR += corrAlpha * (outR * outR - corrDenR);

        if (++scopeDecimCounter >= 8)
        {
            scopeDecimCounter = 0;
            const int idx = (scopeWriteIdx.load(std::memory_order_relaxed) + 1) % kScopePoints;
            scopeL[static_cast<size_t>(idx)].store(static_cast<float>(std::clamp(outL, -1.5, 1.5)), std::memory_order_relaxed);
            scopeR[static_cast<size_t>(idx)].store(static_cast<float>(std::clamp(outR, -1.5, 1.5)), std::memory_order_relaxed);
            scopeWriteIdx.store(idx, std::memory_order_release);
        }

        ch0[i] = static_cast<float>(outL);
        if (ch1 != nullptr)
            ch1[i] = static_cast<float>(outR);
    }

    mInLDb.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
    mInRDb.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
    mOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(outPeakL)), std::memory_order_relaxed);
    mOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(outPeakR)), std::memory_order_relaxed);

    const double denom = std::sqrt(std::max(1.0e-12, corrDenL * corrDenR));
    mCorrelation.store(static_cast<float>(std::clamp(corrNum / denom, -1.0, 1.0)), std::memory_order_relaxed);
    mDuckGrDb.store(maxDuckGrDb, std::memory_order_relaxed);
    mSibGrDb.store(maxSibGrDb, std::memory_order_relaxed);
    mPreDelayMs.store(static_cast<float>(targetPreDelayMs), std::memory_order_relaxed);
    mActiveVoices.store(fourVoices ? 4 : 2, std::memory_order_relaxed);
    mVocalLockActive.store(vocalLockNeeded, std::memory_order_relaxed);

    for (int v = 0; v < kNumVoices; ++v)
    {
        auto& av = mVoices[static_cast<size_t>(v)];
        av.pan.store(static_cast<float>(voices[static_cast<size_t>(v)].smoothedPan), std::memory_order_relaxed);
        av.cents.store(static_cast<float>(lastCents[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.delayMs.store(static_cast<float>(lastDelayMs[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.formant.store(static_cast<float>(formantNorm * kVoiceFormantSign[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.level.store(static_cast<float>(std::clamp(voices[static_cast<size_t>(v)].env * 3.0, 0.0, 1.0)), std::memory_order_relaxed);
        av.trimDb.store(static_cast<float>(voiceTrimDb[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.active.store(fourVoices || v < 2, std::memory_order_relaxed);
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot snap;
    snap.inLDb = mInLDb.load(std::memory_order_relaxed);
    snap.inRDb = mInRDb.load(std::memory_order_relaxed);
    snap.outLDb = mOutLDb.load(std::memory_order_relaxed);
    snap.outRDb = mOutRDb.load(std::memory_order_relaxed);
    snap.correlation = mCorrelation.load(std::memory_order_relaxed);
    snap.duckGrDb = mDuckGrDb.load(std::memory_order_relaxed);
    snap.sibGrDb = mSibGrDb.load(std::memory_order_relaxed);
    snap.preDelayMs = mPreDelayMs.load(std::memory_order_relaxed);
    snap.activeVoices = mActiveVoices.load(std::memory_order_relaxed);
    snap.vocalLockActive = mVocalLockActive.load(std::memory_order_relaxed);

    for (int v = 0; v < kNumVoices; ++v)
    {
        const auto& av = mVoices[static_cast<size_t>(v)];
        auto& dst = snap.voices[static_cast<size_t>(v)];
        dst.pan = av.pan.load(std::memory_order_relaxed);
        dst.cents = av.cents.load(std::memory_order_relaxed);
        dst.delayMs = av.delayMs.load(std::memory_order_relaxed);
        dst.formant = av.formant.load(std::memory_order_relaxed);
        dst.level = av.level.load(std::memory_order_relaxed);
        dst.trimDb = av.trimDb.load(std::memory_order_relaxed);
        dst.active = av.active.load(std::memory_order_relaxed);
    }
    return snap;
}

std::array<std::pair<float, float>, Processor::kScopePoints> Processor::getScopeHistory() const noexcept
{
    std::array<std::pair<float, float>, kScopePoints> out {};
    const int head = scopeWriteIdx.load(std::memory_order_acquire);
    for (int i = 0; i < kScopePoints; ++i)
    {
        const int idx = (head + 1 + i) % kScopePoints;
        out[static_cast<size_t>(i)] = {
            scopeL[static_cast<size_t>(idx)].load(std::memory_order_relaxed),
            scopeR[static_cast<size_t>(idx)].load(std::memory_order_relaxed)
        };
    }
    return out;
}
} // namespace NDouble

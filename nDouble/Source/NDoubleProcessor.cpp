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
constexpr std::array<double, Processor::kNumVoices> kVoicePanBase { -0.86, 0.86, -0.52, 0.52 };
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
        ve.env = 0.0;
    }

    cachedHpf = -1.0;
    cachedLpf = -1.0;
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
        for (auto& ap : ve.allpass)
            ap.dl.clear();
        ve.formantLow.reset();
        ve.formantHigh.reset();
        ve.env = 0.0;
    }

    preDelayLineL.clear();
    preDelayLineR.clear();
    smoothedPreDelaySamples = 0.0;
    duckEnv = 0.0;
    smoothedDuckNorm = 0.0;

    wetHpfL.reset();
    wetHpfR.reset();
    wetLpfL.reset();
    wetLpfR.reset();

    mDuckGrDb.store(0.0f, std::memory_order_relaxed);
    mPreDelayMs.store(0.0f, std::memory_order_relaxed);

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

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm) noexcept
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool powerOn = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const int voiceMode = std::clamp(nbundle::dsp::loadInt(apvts, params::kVoices, 1), 0, 1);
    const bool fourVoices = (voiceMode == 1);
    const int harmonyMode = std::clamp(nbundle::dsp::loadInt(apvts, params::kHarmonyMode, 0), 0, params::kHarmonyModeCount - 1);
    const double detuneCents = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDetune, 14.0f)), 0.0, 50.0);
    const double delaySpreadMs = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDelaySpread, 16.0f)), 0.0, 40.0);
    const double preDelayManualMs = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kPreDelay, 0.0f)), 0.0, 80.0);
    const bool preSync = nbundle::dsp::loadBool(apvts, params::kPreSync, false);
    const int preSyncDiv = std::clamp(nbundle::dsp::loadInt(apvts, params::kPreSyncDiv, 2), 0, params::kPreSyncDivCount - 1);
    const double modNorm = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kModulation, 28.0f)) * 0.01, 0.0, 1.0);
    const double formantNorm = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kFormantSpread, 25.0f)) * 0.01, -1.0, 1.0);
    const double widthNorm = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kWidth, 120.0f)) * 0.01, 0.0, 2.0);
    const double hpfHz = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kHpf, 120.0f)), 20.0, 600.0);
    const double lpfHz = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLpf, 14000.0f)), 2000.0, 20000.0);
    const double duckNorm = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDuck, 0.0f)) * 0.01, 0.0, 1.0);
    const double mixNorm = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kMix, 42.0f)) * 0.01, 0.0, 1.0);
    const bool killDry = nbundle::dsp::loadBool(apvts, params::kKillDry, false);
    const double outGainTarget = nbundle::dsp::dbToLin(std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kOutput, 0.0f)), -12.0, 12.0));

    double targetPreDelayMs = preDelayManualMs;
    if (preSync)
    {
        const double safeBpm = std::clamp(hostBpm, 20.0, 300.0);
        targetPreDelayMs = (60000.0 / safeBpm) * params::syncDivBeats(preSyncDiv);
    }
    targetPreDelayMs = std::clamp(targetPreDelayMs, 0.0, 1000.0);
    const double targetPreDelaySamples = targetPreDelayMs * 0.001 * sr;

    // Harmony semitone offsets for voices 3 & 4 (L2, R2)
    static constexpr std::array<std::array<double, 2>, params::kHarmonyModeCount> kHarmonyCents {{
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
    const double corrAlpha  = 1.0 - std::exp(-1.0 / (sr * 0.080));

    const double targetBypass = powerOn ? 1.0 : 0.0;
    const double targetFourBlend = fourVoices ? 1.0 : 0.0;

    float inPeakL = 0.0f, inPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;
    float maxDuckGrDb = 0.0f;

    std::array<double, kNumVoices> lastCents {};
    std::array<double, kNumVoices> lastDelayMs {};

    for (int i = 0; i < numSamples; ++i)
    {
        const double dryL = static_cast<double>(buffer.getSample(0, i));
        const double dryR = (numCh > 1) ? static_cast<double>(buffer.getSample(1, i)) : dryL;

        inPeakL = std::max(inPeakL, static_cast<float>(std::abs(dryL)));
        inPeakR = std::max(inPeakR, static_cast<float>(std::abs(dryR)));

        bypassMix += smoothFast * (targetBypass - bypassMix);
        smoothedFourVoiceBlend += smoothSlow * (targetFourBlend - smoothedFourVoiceBlend);
        smoothedWidth += smoothFast * (widthNorm - smoothedWidth);
        smoothedMix += smoothFast * (mixNorm - smoothedMix);
        smoothedOutGain += smoothFast * (outGainTarget - smoothedOutGain);
        smoothedPreDelaySamples += smoothFast * (targetPreDelaySamples - smoothedPreDelaySamples);
        smoothedDuckNorm += smoothFast * (duckNorm - smoothedDuckNorm);

        const double inLeftFeed  = (numCh > 1) ? (0.78 * dryL + 0.22 * dryR) : dryL;
        const double inRightFeed = (numCh > 1) ? (0.78 * dryR + 0.22 * dryL) : dryL;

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

        double wetL = 0.0;
        double wetR = 0.0;

        for (int v = 0; v < kNumVoices; ++v)
        {
            auto& ve = voices[static_cast<size_t>(v)];
            const bool isLeftVoice = (v == 0 || v == 2);
            const double voiceIn = isLeftVoice ? delayedL : delayedR;

            // Organic dual-harmonic LFO per voice
            ve.lfoPhase += ve.lfoRateHz / sr;
            if (ve.lfoPhase >= 1.0)
                ve.lfoPhase -= 1.0;
            const double lfo = 0.72 * std::sin(nbundle::dsp::kTwoPi * ve.lfoPhase)
                             + 0.28 * std::sin(nbundle::dsp::kTwoPi * (2.0 * ve.lfoPhase + 0.19));

            const double delayMult = fourVoices
                ? kVoiceDelayMult4V[static_cast<size_t>(v)]
                : kVoiceDelayMult2V[static_cast<size_t>(v)];

            const double modDriftMs = modNorm * 0.55 * lfo;
            const double targetDelayMs = std::max(0.1, delaySpreadMs * delayMult + modDriftMs);
            const double targetDelaySamples = std::max(2.0, targetDelayMs * 0.001 * sr);
            ve.smoothedDelaySamples += smoothSlow * (targetDelaySamples - ve.smoothedDelaySamples);

            const double modCents = modNorm * 10.5 * lfo;
            const double harmonyCents = (v >= 2) ? kHarmonyCents[static_cast<size_t>(harmonyMode)][static_cast<size_t>(v - 2)] : 0.0;
            const double targetCents = detuneCents * kVoiceDetuneMult[static_cast<size_t>(v)] + modCents + harmonyCents;
            ve.smoothedCents += smoothSlow * (targetCents - ve.smoothedCents);

            // 1. Micro-delay
            ve.microDelay.write(voiceIn);
            double sig = ve.microDelay.readCubic(ve.smoothedDelaySamples);

            // 2. Granular dual-Hann micro-pitch shifter
            sig = ve.shifter.process(sig, ve.smoothedCents);

            // 3. Formant/timbre tilt
            sig = ve.formantHigh.process(ve.formantLow.process(sig));

            // 4. All-pass decorrelation for clean mono sum
            for (int s = 0; s < kAllpassStages; ++s)
                sig = ve.allpass[static_cast<size_t>(s)].process(sig);

            // Voice weight (fade voices 2 & 3 smoothly when switching 2 <-> 4 voices)
            const double voiceGain = (v < 2)
                ? (0.70710678 - 0.20710678 * smoothedFourVoiceBlend)
                : (0.50 * smoothedFourVoiceBlend);

            const double absSig = std::abs(sig * voiceGain);
            const double envCoeff = (absSig > ve.env) ? envAttack : envRelease;
            ve.env += envCoeff * (absSig - ve.env);

            // Equal-power-ish stereo pan
            const double pan = kVoicePanBase[static_cast<size_t>(v)];
            const double panAngle = (pan * 0.5 + 0.5) * (nbundle::dsp::kPi * 0.5);
            const double gL = std::cos(panAngle) * 1.41421356 * voiceGain;
            const double gR = std::sin(panAngle) * 1.41421356 * voiceGain;

            wetL += sig * gL;
            wetR += sig * gR;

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

        // Dry-triggered wet ducking (up to 12 dB GR)
        const double dryAbs = std::max(std::abs(dryL), std::abs(dryR));
        const double dCoeff = (dryAbs > duckEnv) ? duckAttack : duckRelease;
        duckEnv += dCoeff * (dryAbs - duckEnv);
        const double dryEnvDb = nbundle::dsp::linToDb(duckEnv);
        const double overDb = std::max(0.0, dryEnvDb + 36.0);
        const double grDb = std::min(12.0 * smoothedDuckNorm, overDb * 0.5 * smoothedDuckNorm);
        const double duckGain = nbundle::dsp::dbToLin(-grDb);
        wetL *= duckGain;
        wetR *= duckGain;
        if (powerOn)
            maxDuckGrDb = std::max(maxDuckGrDb, static_cast<float>(grDb));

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

        buffer.setSample(0, i, static_cast<float>(outL));
        if (numCh > 1)
            buffer.setSample(1, i, static_cast<float>(outR));
    }

    mInLDb.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
    mInRDb.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
    mOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(outPeakL)), std::memory_order_relaxed);
    mOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(outPeakR)), std::memory_order_relaxed);

    const double denom = std::sqrt(std::max(1.0e-12, corrDenL * corrDenR));
    mCorrelation.store(static_cast<float>(std::clamp(corrNum / denom, -1.0, 1.0)), std::memory_order_relaxed);
    mDuckGrDb.store(maxDuckGrDb, std::memory_order_relaxed);
    mPreDelayMs.store(static_cast<float>(targetPreDelayMs), std::memory_order_relaxed);
    mActiveVoices.store(fourVoices ? 4 : 2, std::memory_order_relaxed);

    for (int v = 0; v < kNumVoices; ++v)
    {
        auto& av = mVoices[static_cast<size_t>(v)];
        av.pan.store(static_cast<float>(kVoicePanBase[static_cast<size_t>(v)] * std::clamp(widthNorm, 0.2, 1.4)), std::memory_order_relaxed);
        av.cents.store(static_cast<float>(lastCents[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.delayMs.store(static_cast<float>(lastDelayMs[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.formant.store(static_cast<float>(formantNorm * kVoiceFormantSign[static_cast<size_t>(v)]), std::memory_order_relaxed);
        av.level.store(static_cast<float>(std::clamp(voices[static_cast<size_t>(v)].env * 3.0, 0.0, 1.0)), std::memory_order_relaxed);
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
    snap.preDelayMs = mPreDelayMs.load(std::memory_order_relaxed);
    snap.activeVoices = mActiveVoices.load(std::memory_order_relaxed);

    for (int v = 0; v < kNumVoices; ++v)
    {
        const auto& av = mVoices[static_cast<size_t>(v)];
        auto& dst = snap.voices[static_cast<size_t>(v)];
        dst.pan = av.pan.load(std::memory_order_relaxed);
        dst.cents = av.cents.load(std::memory_order_relaxed);
        dst.delayMs = av.delayMs.load(std::memory_order_relaxed);
        dst.formant = av.formant.load(std::memory_order_relaxed);
        dst.level = av.level.load(std::memory_order_relaxed);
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

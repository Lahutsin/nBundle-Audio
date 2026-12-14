#include "NVerbProcessor.h"
#include <algorithm>
#include <cmath>

namespace NVerb
{
namespace
{
constexpr float kTwoPi    = juce::MathConstants<float>::twoPi;
constexpr float kPi       = juce::MathConstants<float>::pi;
constexpr float kInvSqrt8 = 0.35355339059327376f;

// Mutually prime FDN base delay times (ms) tuned per reverb topology
constexpr std::array<std::array<float, Processor::kNumLines>, params::kModeCount> kModeBaseDelaysMs {{
    // PLATE: dense, fast onset, metallic silk
    { 19.3f, 23.7f, 29.1f, 34.9f, 41.3f, 47.9f, 53.1f, 61.7f },
    // HALL: lush, spacious concert geometry
    { 29.7f, 37.1f, 43.9f, 53.3f, 61.9f, 71.3f, 83.1f, 97.7f },
    // ROOM: tight, intimate studio reflections
    { 11.3f, 14.9f, 19.1f, 23.3f, 28.7f, 34.1f, 40.9f, 47.3f },
    // CHAMBER: warm, mid-sized resonant stone/wood
    { 17.9f, 22.7f, 28.3f, 35.9f, 43.1f, 52.3f, 61.1f, 73.3f },
    // SHIMMER: expansive ambient cavern for octave-up bloom
    { 31.3f, 41.9f, 53.7f, 67.1f, 79.3f, 94.7f, 109.1f, 127.7f },
    // NONLIN: classic 80s gated/non-linear dense drum room
    { 8.3f, 11.9f, 15.7f, 21.1f, 26.3f, 33.7f, 41.9f, 51.1f },
    // SPRING: dispersive helical spring tank geometry
    { 24.1f, 27.3f, 31.7f, 35.9f, 39.1f, 43.3f, 47.9f, 52.3f },
    // BLACKHOLE: cavernous deep modulated pitch-drift ambient space
    { 38.7f, 51.3f, 67.9f, 83.1f, 101.3f, 119.7f, 137.9f, 157.3f }
}};

// Early reflections stereo tap times (ms) & gains for spatial depth and acoustic realism
constexpr std::array<float, Processor::kNumErTaps> kErTapMsL { 5.3f, 11.7f, 17.9f, 24.1f, 31.7f, 41.3f };
constexpr std::array<float, Processor::kNumErTaps> kErTapMsR { 6.1f, 12.9f, 19.3f, 26.3f, 34.9f, 44.7f };
constexpr std::array<float, Processor::kNumErTaps> kErTapGain { 0.30f, -0.25f, 0.21f, -0.17f, 0.14f, -0.11f };

// Input diffuser base times (ms) for L/R
constexpr std::array<float, Processor::kNumDiff> kDiffBaseMsL { 3.7f, 6.1f, 9.7f, 14.3f };
constexpr std::array<float, Processor::kNumDiff> kDiffBaseMsR { 4.1f, 6.7f, 10.3f, 15.1f };

// Subtle per-line LFO rate multipliers so lines never phase-lock
constexpr std::array<float, Processor::kNumLines> kLfoRateRatio {
    0.83f, 0.91f, 0.97f, 1.03f, 1.09f, 1.13f, 1.21f, 1.29f
};

inline float toDb(float lin) noexcept
{
    return 20.0f * std::log10(std::max(1.0e-4f, lin));
}
} // namespace

// ============================================================================
// DelayLine
// ============================================================================
void Processor::DelayLine::allocate(int minSamples)
{
    int sz = 64;
    while (sz < minSamples + 8)
        sz <<= 1;
    buf.assign(static_cast<size_t>(sz), 0.0f);
    mask = sz - 1;
    writePos = 0;
}

void Processor::DelayLine::clear()
{
    std::fill(buf.begin(), buf.end(), 0.0f);
    writePos = 0;
}

float Processor::DelayLine::readLinear(float delaySamples) const noexcept
{
    const float maxD = static_cast<float>(mask - 2);
    const float d = juce::jlimit(1.0f, maxD, delaySamples);
    const int dInt = static_cast<int>(d);
    const float frac = d - static_cast<float>(dInt);
    const int idx0 = (writePos - dInt) & mask;
    const int idx1 = (idx0 - 1) & mask;
    return buf[static_cast<size_t>(idx0)] + frac * (buf[static_cast<size_t>(idx1)] - buf[static_cast<size_t>(idx0)]);
}

float Processor::DelayLine::readCubic(float delaySamples) const noexcept
{
    const float maxD = static_cast<float>(mask - 4);
    const float d = juce::jlimit(2.0f, maxD, delaySamples);
    const int dInt = static_cast<int>(d);
    const float t = d - static_cast<float>(dInt);

    const int i0 = (writePos - dInt + 1) & mask;
    const int i1 = (writePos - dInt) & mask;
    const int i2 = (writePos - dInt - 1) & mask;
    const int i3 = (writePos - dInt - 2) & mask;

    const float y0 = buf[static_cast<size_t>(i0)];
    const float y1 = buf[static_cast<size_t>(i1)];
    const float y2 = buf[static_cast<size_t>(i2)];
    const float y3 = buf[static_cast<size_t>(i3)];

    // Catmull-Rom cubic Hermite interpolation
    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

// ============================================================================
// AllpassStage
// ============================================================================
float Processor::AllpassStage::process(float x, float g, float delaySamp) noexcept
{
    const float delayed = delay.readCubic(delaySamp);
    const float v = x - g * delayed;
    delay.write(v);
    return delayed + g * v;
}

// ============================================================================
// ShimmerShifter (+12 semitones dual-head Hann granular pitch shifter)
// ============================================================================
void Processor::ShimmerShifter::prepare(double sr, float startPhase)
{
    grainSamples = std::max(512, static_cast<int>(sr * 0.050)); // 50 ms grain
    int sz = 1024;
    while (sz < grainSamples * 4)
        sz <<= 1;
    buf.assign(static_cast<size_t>(sz), 0.0f);
    mask = sz - 1;
    writePos = 0;
    initialPhase = startPhase;
    phase = initialPhase;
    lpState = 0.0f;
}

void Processor::ShimmerShifter::clear()
{
    std::fill(buf.begin(), buf.end(), 0.0f);
    writePos = 0;
    phase = initialPhase;
    lpState = 0.0f;
}

float Processor::ShimmerShifter::processSample(float x, float lpAlpha, float pitchRatio) noexcept
{
    buf[static_cast<size_t>(writePos)] = x;
    writePos = (writePos + 1) & mask;

    // For pitchRatio > 1 (e.g. 2.0 = +1 octave), delay decreases by (pitchRatio - 1) samples per output sample
    // For pitchRatio < 1 (e.g. 0.99 = -17 cents), delay increases by (1 - pitchRatio) samples per output sample
    const float inc = (pitchRatio - 1.0f) / static_cast<float>(grainSamples);
    phase += inc;
    if (phase >= 1.0f)
        phase -= 1.0f;
    else if (phase < 0.0f)
        phase += 1.0f;

    const float p1 = phase;
    const float p2 = (phase + 0.5f >= 1.0f) ? (phase - 0.5f) : (phase + 0.5f);

    const float d1 = (1.0f - p1) * static_cast<float>(grainSamples) + 2.0f;
    const float d2 = (1.0f - p2) * static_cast<float>(grainSamples) + 2.0f;

    auto readTapCubic = [this](float d) noexcept -> float {
        const int di = static_cast<int>(d);
        const float t = d - static_cast<float>(di);
        const int i0 = (writePos - di + 1) & mask;
        const int i1 = (writePos - di) & mask;
        const int i2 = (writePos - di - 1) & mask;
        const int i3 = (writePos - di - 2) & mask;

        const float y0 = buf[static_cast<size_t>(i0)];
        const float y1 = buf[static_cast<size_t>(i1)];
        const float y2 = buf[static_cast<size_t>(i2)];
        const float y3 = buf[static_cast<size_t>(i3)];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    };

    const float w1 = 0.5f * (1.0f - std::cos(kTwoPi * p1));
    const float w2 = 0.5f * (1.0f - std::cos(kTwoPi * p2));
    const float raw = readTapCubic(d1) * w1 + readTapCubic(d2) * w2;

    lpState += lpAlpha * (raw - lpState);
    return lpState;
}

// ============================================================================
// 8x8 Orthonormal Fast Walsh-Hadamard Transform
// ============================================================================
void Processor::hadamard8(std::array<float, kNumLines>& v) noexcept
{
    // Stage 1 (stride 1)
    for (int i = 0; i < 8; i += 2)
    {
        const float a = v[static_cast<size_t>(i)];
        const float b = v[static_cast<size_t>(i + 1)];
        v[static_cast<size_t>(i)]     = a + b;
        v[static_cast<size_t>(i + 1)] = a - b;
    }
    // Stage 2 (stride 2)
    for (int i = 0; i < 8; i += 4)
    {
        for (int j = 0; j < 2; ++j)
        {
            const float a = v[static_cast<size_t>(i + j)];
            const float b = v[static_cast<size_t>(i + j + 2)];
            v[static_cast<size_t>(i + j)]     = a + b;
            v[static_cast<size_t>(i + j + 2)] = a - b;
        }
    }
    // Stage 3 (stride 4) + orthonormal 1/sqrt(8) scaling
    for (int j = 0; j < 4; ++j)
    {
        const float a = v[static_cast<size_t>(j)];
        const float b = v[static_cast<size_t>(j + 4)];
        v[static_cast<size_t>(j)]     = (a + b) * kInvSqrt8;
        v[static_cast<size_t>(j + 4)] = (a - b) * kInvSqrt8;
    }
}

// ============================================================================
// Processor Lifecycle
// ============================================================================
Processor::Processor()
{
    for (auto& h : tailHistory)
        h.store(-72.0f, std::memory_order_relaxed);
    for (auto& d : duckHistory)
        d.store(0.0f, std::memory_order_relaxed);
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);

    // Pre-delay up to 300 ms
    const int maxPreDelaySamp = static_cast<int>(std::ceil(sampleRate * 0.30));
    for (auto& pd : preDelayLines)
        pd.allocate(maxPreDelaySamp);

    // Early reflections lines up to 100 ms
    const int maxErSamp = static_cast<int>(std::ceil(sampleRate * 0.10));
    for (auto& er : erLines)
        er.allocate(maxErSamp);

    // Input diffusers up to 35 ms
    const int maxDiffSamp = static_cast<int>(std::ceil(sampleRate * 0.035));
    for (auto& ch : diffusers)
        for (auto& stage : ch)
            stage.allocate(maxDiffSamp);

    // FDN lines up to 300 ms (covers 157.3 ms * 1.5 size + deep Blackhole modulation headroom)
    const int maxFdnSamp = static_cast<int>(std::ceil(sampleRate * 0.30));
    for (int i = 0; i < kNumLines; ++i)
    {
        fdnLines[static_cast<size_t>(i)].allocate(maxFdnSamp);
        lfoPhase[static_cast<size_t>(i)] = static_cast<float>(i) * (kTwoPi / static_cast<float>(kNumLines));
        currentDelaySamples[static_cast<size_t>(i)] =
            kModeBaseDelaysMs[params::kHall][static_cast<size_t>(i)] * 0.001f * static_cast<float>(sampleRate);
    }

    shimmerL.prepare(sampleRate, 0.0f);
    shimmerR.prepare(sampleRate, 0.25f);

    // Resonant spring tank coil shimmer peaks (slightly offset L/R for organic stereo spring spread)
    springTankEq[0].setPeak(sampleRate, 2150.0, 2.2, 4.0);
    springTankEq[1].setPeak(sampleRate, 2320.0, 2.2, 4.0);

    historyStepSamples = std::max(128, static_cast<int>(sampleRate * 0.018)); // ~18 ms per OLED point (~2.3s window)
    lastHpfHz = -1.0f;
    lastLpfHz = -1.0f;
    lastLowShelfDb = -999.0f;
    lastHighShelfDb = -999.0f;
    reset();
}

void Processor::reset()
{
    for (auto& pd : preDelayLines)
        pd.clear();
    for (auto& er : erLines)
        er.clear();
    for (auto& ch : diffusers)
        for (auto& stage : ch)
            stage.clear();
    for (auto& line : fdnLines)
        line.clear();

    dampLpState.fill(0.0f);
    dampHpState.fill(0.0f);
    bassLpState.fill(0.0f);
    highLpState.fill(0.0f);
    shimmerL.clear();
    shimmerR.clear();
    for (auto& ch : springDisp)
        for (auto& ap : ch)
            ap.clear();
    for (int c = 0; c < 2; ++c)
    {
        springTankEq[static_cast<size_t>(c)].reset();
        tailHpf[static_cast<size_t>(c)].reset();
        tailLpf[static_cast<size_t>(c)].reset();
        tailLowShelf[static_cast<size_t>(c)].reset();
        tailHighShelf[static_cast<size_t>(c)].reset();
    }

    nonlinHoldCounter = 0;
    nonlinGateGain = 1.0f;

    duckEnv = 0.0f;
    duckGainSmooth = 1.0f;
    freezeEnergyEst = 0.0f;
    historySampleCounter = 0;
    historyTailSqAccum = 0.0f;
    historyDuckMax = 0.0f;

    meterInL.store(-72.0f, std::memory_order_relaxed);
    meterInR.store(-72.0f, std::memory_order_relaxed);
    meterOutL.store(-72.0f, std::memory_order_relaxed);
    meterOutR.store(-72.0f, std::memory_order_relaxed);
    meterDuckGr.store(0.0f, std::memory_order_relaxed);
    meterTailDb.store(-72.0f, std::memory_order_relaxed);

    for (auto& h : tailHistory)
        h.store(-72.0f, std::memory_order_relaxed);
    for (auto& d : duckHistory)
        d.store(0.0f, std::memory_order_relaxed);
    historyWriteIdx.store(0, std::memory_order_relaxed);
}

// ============================================================================
// Main Audio Processing
// ============================================================================
void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm,
                        const juce::AudioBuffer<float>* sidechain)
{
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float sr = static_cast<float>(sampleRate);
    const bool isMono = (numCh == 1);

    // Read parameters using shared nbundle::dsp helpers
    const float pPower       = nbundle::dsp::loadBool(apvts, params::power, true) ? 1.0f : 0.0f;
    const int   pMode        = juce::jlimit(0, params::kModeCount - 1,
                                            nbundle::dsp::loadInt(apvts, params::mode, params::kHall));
    const float pDecaySec    = juce::jlimit(0.2f, 20.0f, nbundle::dsp::loadFloat(apvts, params::decay, 2.4f));
    const float pPreDelayRaw = nbundle::dsp::loadFloat(apvts, params::preDelay, 22.0f);
    const bool  pPreSync     = nbundle::dsp::loadBool(apvts, params::preDelaySync, false);
    const float pSize        = juce::jlimit(0.20f, 1.50f, nbundle::dsp::loadFloat(apvts, params::size, 100.0f) * 0.01f);
    const float pDiff        = juce::jlimit(0.0f, 1.0f, nbundle::dsp::loadFloat(apvts, params::diffusion, 78.0f) * 0.01f);
    const float pDampHz      = juce::jlimit(1000.0f, 20000.0f, nbundle::dsp::loadFloat(apvts, params::dampFreq, 6800.0f));
    const float pModRateHz   = juce::jlimit(0.1f, 5.0f, nbundle::dsp::loadFloat(apvts, params::modRate, 0.75f));
    const float pModDepth    = juce::jlimit(0.0f, 1.0f, nbundle::dsp::loadFloat(apvts, params::modDepth, 32.0f) * 0.01f);
    const float pHpfHz       = juce::jlimit(20.0f, 800.0f, nbundle::dsp::loadFloat(apvts, params::hpfFreq, 85.0f));
    const float pLpfHz       = juce::jlimit(1000.0f, 20000.0f, nbundle::dsp::loadFloat(apvts, params::lpfFreq, 12500.0f));
    const float pLowShelfDb  = juce::jlimit(-12.0f, 12.0f, nbundle::dsp::loadFloat(apvts, params::lowShelfDb, 0.0f));
    const float pHighShelfDb = juce::jlimit(-12.0f, 12.0f, nbundle::dsp::loadFloat(apvts, params::highShelfDb, 0.0f));
    const float pDuckAmt     = juce::jlimit(0.0f, 1.0f, nbundle::dsp::loadFloat(apvts, params::duckAmount, 0.0f) * 0.01f);
    const float pDuckRelMs   = juce::jlimit(20.0f, 500.0f, nbundle::dsp::loadFloat(apvts, params::duckRelease, 180.0f));
    const float pWidth       = juce::jlimit(0.0f, 2.0f, nbundle::dsp::loadFloat(apvts, params::width, 100.0f) * 0.01f);
    const float pMix         = juce::jlimit(0.0f, 1.0f, nbundle::dsp::loadFloat(apvts, params::mix, 32.0f) * 0.01f);
    const float pFreeze      = nbundle::dsp::loadBool(apvts, params::freeze, false) ? 1.0f : 0.0f;
    const float pKillDry     = nbundle::dsp::loadBool(apvts, params::killDry, false) ? 1.0f : 0.0f;
    const bool  pExtSc       = nbundle::dsp::loadBool(apvts, params::extSc, false);
    const float pOutputDb    = juce::jlimit(-12.0f, 12.0f, nbundle::dsp::loadFloat(apvts, params::outputGain, 0.0f));
    const float pOutputGain  = std::pow(10.0f, pOutputDb * 0.05f);
    const float pErLevel     = juce::jlimit(0.0f, 1.0f, nbundle::dsp::loadFloat(apvts, params::erLevel, 50.0f) * 0.01f);
    const float pBassMult    = juce::jlimit(0.5f, 2.0f, nbundle::dsp::loadFloat(apvts, params::bassMult, 1.0f));
    const float pHighMult    = juce::jlimit(0.25f, 1.5f, nbundle::dsp::loadFloat(apvts, params::highMult, 1.0f));

    const bool useExtSc = pExtSc && (sidechain != nullptr)
                       && (sidechain->getNumChannels() > 0)
                       && (sidechain->getNumSamples() >= numSamples);
    const float* scL = useExtSc ? sidechain->getReadPointer(0) : nullptr;
    const float* scR = (useExtSc && sidechain->getNumChannels() > 1) ? sidechain->getReadPointer(1) : scL;

    // Update 64-bit Tail EQ biquads when parameters change
    if (std::abs(pHpfHz - lastHpfHz) > 0.25f)
    {
        for (auto& f : tailHpf)
            f.setHighpass(sampleRate, static_cast<double>(pHpfHz), 0.70710678);
        lastHpfHz = pHpfHz;
    }
    if (std::abs(pLpfHz - lastLpfHz) > 0.5f)
    {
        for (auto& f : tailLpf)
            f.setLowpass(sampleRate, static_cast<double>(pLpfHz), 0.70710678);
        lastLpfHz = pLpfHz;
    }
    if (std::abs(pLowShelfDb - lastLowShelfDb) > 0.02f)
    {
        for (auto& f : tailLowShelf)
            f.setShelf(sampleRate, kLowShelfHz, 0.70710678, static_cast<double>(pLowShelfDb), false);
        lastLowShelfDb = pLowShelfDb;
    }
    if (std::abs(pHighShelfDb - lastHighShelfDb) > 0.02f)
    {
        for (auto& f : tailHighShelf)
            f.setShelf(sampleRate, kHighShelfHz, 0.70710678, static_cast<double>(pHighShelfDb), true);
        lastHighShelfDb = pHighShelfDb;
    }

    const float targetPreDelayMs   = params::resolvePreDelayMs(pPreDelayRaw, pPreSync, hostBpm);
    const float targetPreDelaySamp = targetPreDelayMs * 0.001f * sr;

    // Smoothing coefficients (sample-rate independent)
    const float ctrlAlpha   = 1.0f - std::exp(-1.0f / (0.015f * sr));
    const float delayAlpha  = 1.0f - std::exp(-1.0f / (0.040f * sr));

    // Mode-dependent character tweaks
    float modeDiffBoost = 1.0f;
    float modeModScale  = 1.0f;
    float modeLfDampHz  = 55.0f;
    float modeErMix     = 0.22f;
    float modeErScale   = 1.0f;
    float shimmerMix    = 0.0f;
    float blackholeMix  = 0.0f;
    const bool isNonlin    = (pMode == params::kNonlin);
    const bool isSpring    = (pMode == params::kSpring);
    const bool isBlackhole = (pMode == params::kBlackhole);

    switch (pMode)
    {
        case params::kPlate:     modeDiffBoost = 1.12f; modeModScale = 0.85f; modeLfDampHz = 85.0f;  modeErMix = 0.14f; modeErScale = 0.75f; break;
        case params::kHall:      modeDiffBoost = 1.00f; modeModScale = 1.05f; modeLfDampHz = 55.0f;  modeErMix = 0.26f; modeErScale = 1.10f; break;
        case params::kRoom:      modeDiffBoost = 0.88f; modeModScale = 0.65f; modeLfDampHz = 70.0f;  modeErMix = 0.36f; modeErScale = 0.62f; break;
        case params::kChamber:   modeDiffBoost = 1.05f; modeModScale = 0.80f; modeLfDampHz = 65.0f;  modeErMix = 0.30f; modeErScale = 0.88f; break;
        case params::kShimmer:   modeDiffBoost = 1.08f; modeModScale = 1.25f; modeLfDampHz = 60.0f;  modeErMix = 0.16f; modeErScale = 1.15f; shimmerMix = 0.26f; break;
        case params::kNonlin:    modeDiffBoost = 1.15f; modeModScale = 0.45f; modeLfDampHz = 95.0f;  modeErMix = 0.42f; modeErScale = 0.72f; break;
        case params::kSpring:    modeDiffBoost = 0.55f; modeModScale = 0.50f; modeLfDampHz = 140.0f; modeErMix = 0.12f; modeErScale = 0.55f; break;
        case params::kBlackhole: modeDiffBoost = 1.25f; modeModScale = 2.60f; modeLfDampHz = 42.0f;  modeErMix = 0.10f; modeErScale = 1.30f; blackholeMix = 0.24f; break;
        default: break;
    }

    // Damping filter coefficients + 3-band decay EQ crossovers (Low < 280 Hz, Mid, High > 3000 Hz)
    const float hfAlphaBase      = 1.0f - std::exp(-kTwoPi * pDampHz / sr);
    const float lfAlphaBase      = 1.0f - std::exp(-kTwoPi * modeLfDampHz / sr);
    const float bassShelfAlpha   = 1.0f - std::exp(-kTwoPi * 280.0f / sr);
    const float highShelfAlpha   = 1.0f - std::exp(-kTwoPi * 3000.0f / sr);
    const float shimmerLpAlpha   = 1.0f - std::exp(-kTwoPi * 6800.0f / sr);
    const float blackholeLpAlpha = 1.0f - std::exp(-kTwoPi * 5200.0f / sr);
    const bool  hasBassMult      = std::abs(pBassMult - 1.0f) > 1.0e-4f;
    const bool  hasHighMult      = std::abs(pHighMult - 1.0f) > 1.0e-4f;

    // Nonlin / Gated hold duration & gate ballistics (scaled by Decay knob)
    const float nonlinHoldSec     = juce::jlimit(0.08f, 1.80f, 0.12f + 0.18f * std::sqrt(pDecaySec));
    const int   nonlinHoldSamples = std::max(1, static_cast<int>(nonlinHoldSec * sr));
    const float nonlinAtkCoeff    = 1.0f - std::exp(-1.0f / (0.002f * sr));
    const float nonlinRelCoeff    = 1.0f - std::exp(-1.0f / (0.025f * sr));

    // Ducking envelope coefficients
    const float duckAtkCoeff    = 1.0f - std::exp(-1.0f / (0.0025f * sr));
    const float duckRelCoeff    = 1.0f - std::exp(-1.0f / (pDuckRelMs * 0.001f * sr));
    const float duckSmoothCoeff = 1.0f - std::exp(-1.0f / (0.004f * sr));

    // Modulation excursion (max ~1.6 ms peak, chorus-free lush movement)
    const float modExcursionSamp = pModDepth * modeModScale * 0.0016f * sr;
    const float lfoIncBase = kTwoPi * pModRateHz / sr;

    // Target FDN delay lengths in samples
    std::array<float, kNumLines> targetLineSamp {};
    const auto& baseMs = kModeBaseDelaysMs[static_cast<size_t>(pMode)];
    for (int i = 0; i < kNumLines; ++i)
        targetLineSamp[static_cast<size_t>(i)] = baseMs[static_cast<size_t>(i)] * 0.001f * sr;

    float* chL = buffer.getWritePointer(0);
    float* chR = isMono ? nullptr : buffer.getWritePointer(1);

    float blockInPeakL  = 0.0f;
    float blockInPeakR  = 0.0f;
    float blockOutPeakL = 0.0f;
    float blockOutPeakR = 0.0f;
    float blockDuckGrMax = 0.0f;
    float blockTailSqSum = 0.0f;

    std::array<float, kNumLines> fdnRead {};

    for (int n = 0; n < numSamples; ++n)
    {
        const float dryL = chL[n];
        const float dryR = isMono ? dryL : chR[n];

        blockInPeakL = std::max(blockInPeakL, std::abs(dryL));
        blockInPeakR = std::max(blockInPeakR, std::abs(dryR));

        // Smooth scalar controls
        smoothPreDelaySamp += delayAlpha * (targetPreDelaySamp - smoothPreDelaySamp);
        smoothSize         += delayAlpha * (pSize - smoothSize);
        smoothDiff         += ctrlAlpha  * (pDiff - smoothDiff);
        smoothErLevel      += ctrlAlpha  * (pErLevel - smoothErLevel);
        smoothMix          += ctrlAlpha  * (pMix - smoothMix);
        smoothOutputGain   += ctrlAlpha  * (pOutputGain - smoothOutputGain);
        smoothWidth        += ctrlAlpha  * (pWidth - smoothWidth);
        smoothPower        += ctrlAlpha  * (pPower - smoothPower);
        smoothFreeze       += ctrlAlpha  * (pFreeze - smoothFreeze);
        smoothKillDry      += ctrlAlpha  * (pKillDry - smoothKillDry);

        // 1. Self-Ducking / External Sidechain Detector
        const float detIn = useExtSc
            ? std::max(std::abs(scL[n]), std::abs(scR[n]))
            : std::max(std::abs(dryL), std::abs(dryR));
        const float envCoeff = (detIn > duckEnv) ? duckAtkCoeff : duckRelCoeff;
        duckEnv += envCoeff * (detIn - duckEnv);

        float duckGrDb = 0.0f;
        if (pDuckAmt > 0.001f)
        {
            const float envDb = toDb(duckEnv);
            // Smooth knee above -36 dBFS, reaching full duck depth around -6 dBFS
            const float over = juce::jlimit(0.0f, 36.0f, envDb + 36.0f);
            const float normOver = over / 30.0f;
            const float shaped = std::min(1.0f, normOver);
            duckGrDb = shaped * pDuckAmt * 20.0f; // up to 20 dB ducking
        }
        const float targetDuckGain = std::pow(10.0f, -duckGrDb / 20.0f);
        duckGainSmooth += duckSmoothCoeff * (targetDuckGain - duckGainSmooth);
        blockDuckGrMax = std::max(blockDuckGrMax, duckGrDb);

        // 2. Stereo Pre-Delay
        preDelayLines[0].write(dryL);
        preDelayLines[1].write(dryR);
        float pdL = (smoothPreDelaySamp > 1.5f) ? preDelayLines[0].readLinear(smoothPreDelaySamp) : dryL;
        float pdR = (smoothPreDelaySamp > 1.5f) ? preDelayLines[1].readLinear(smoothPreDelaySamp) : dryR;

        // 2b. Stereo Early Reflections Tap Network (muted cleanly in Freeze)
        const float erInGain = 1.0f - smoothFreeze;
        erLines[0].write(pdL * erInGain);
        erLines[1].write(pdR * erInGain);
        float erL = 0.0f;
        float erR = 0.0f;
        const float erScale = modeErScale * (0.55f + 0.45f * smoothSize) * 0.001f * sr;
        for (int t = 0; t < kNumErTaps; ++t)
        {
            const size_t ti = static_cast<size_t>(t);
            const float tapL = erLines[0].readLinear(kErTapMsL[ti] * erScale);
            const float tapR = erLines[1].readLinear(kErTapMsR[ti] * erScale);
            const float g = kErTapGain[ti];
            // Alternating cross-reflection stereo imaging
            if ((t & 1) == 0)
            {
                erL += tapL * g;
                erR += tapR * g;
            }
            else
            {
                erL += tapR * (g * 0.85f);
                erR += tapL * (g * 0.85f);
            }
        }
        const float erBalanceGain = modeErMix * (smoothErLevel * 2.0f) * erInGain;
        erL *= erBalanceGain;
        erR *= erBalanceGain;

        // 3. Input Allpass Diffusers (4 cascaded stages per channel)
        const float maxDiffG = isBlackhole ? 0.74f : 0.68f;
        const float diffG = juce::jlimit(0.0f, maxDiffG, smoothDiff * 0.64f * modeDiffBoost);
        const float diffSizeScale = 0.65f + 0.35f * smoothSize;
        for (int s = 0; s < kNumDiff; ++s)
        {
            const float dL = kDiffBaseMsL[static_cast<size_t>(s)] * diffSizeScale * 0.001f * sr;
            const float dR = kDiffBaseMsR[static_cast<size_t>(s)] * diffSizeScale * 0.001f * sr;
            pdL = diffusers[0][static_cast<size_t>(s)].process(pdL, diffG, dL);
            pdR = diffusers[1][static_cast<size_t>(s)].process(pdR, diffG, dR);
        }

        // 3b. Spring Tank Dispersive Allpass Chain (12 cascaded 1st-order allpasses for classic spring chirp/boing)
        if (isSpring)
        {
            constexpr float springDispA = 0.76f;
            for (int s = 0; s < kSpringDispStages; ++s)
            {
                pdL = springDisp[0][static_cast<size_t>(s)].process(pdL, springDispA);
                pdR = springDisp[1][static_cast<size_t>(s)].process(pdR, springDispA);
            }
        }

        // 3c. Non-Linear / Gated Reverb Trigger & Envelope
        float effNonlinGate = 1.0f;
        float effMidDecaySec = pDecaySec;
        if (isNonlin)
        {
            const float dryPeak = std::max(std::abs(dryL), std::abs(dryR));
            if (dryPeak > 0.004f)
                nonlinHoldCounter = nonlinHoldSamples;

            if (nonlinHoldCounter > 0)
            {
                --nonlinHoldCounter;
                nonlinGateGain += nonlinAtkCoeff * (1.0f - nonlinGateGain);
                // Flat, dense burst envelope during the gate hold window
                effMidDecaySec = std::max(pDecaySec * 2.5f, 4.5f);
            }
            else
            {
                nonlinGateGain += nonlinRelCoeff * (0.0f - nonlinGateGain);
                // Steeply damp the FDN once the gate closes so tails cut off cleanly
                effMidDecaySec = std::min(pDecaySec * 0.22f, 0.18f);
            }
            effNonlinGate = nonlinGateGain + smoothFreeze * (1.0f - nonlinGateGain);
        }
        const float effBassDecaySec = effMidDecaySec * pBassMult;
        const float effHighDecaySec = effMidDecaySec * pHighMult;

        // Mute new input into the FDN when FREEZE is engaged
        const float inputInject = (1.0f - smoothFreeze) * 0.35f;
        const float inL = pdL * inputInject;
        const float inR = pdR * inputInject;

        // 4. Read 8 modulated FDN delay lines + compute exact 3-band RT60 feedback gain
        const float hfAlpha = hfAlphaBase + smoothFreeze * (1.0f - hfAlphaBase); // bypass HF damping when frozen
        const float lfMix   = 1.0f - smoothFreeze;                                // bypass LF damping when frozen

        float lineEnergySq = 0.0f;
        for (int i = 0; i < kNumLines; ++i)
        {
            const size_t idx = static_cast<size_t>(i);
            const float desiredDelay = targetLineSamp[idx] * smoothSize;
            currentDelaySamples[idx] += delayAlpha * (desiredDelay - currentDelaySamples[idx]);

            lfoPhase[idx] += lfoIncBase * kLfoRateRatio[idx];
            if (lfoPhase[idx] >= kTwoPi)
                lfoPhase[idx] -= kTwoPi;

            const float modOffset = std::sin(lfoPhase[idx]) * modExcursionSamp;
            const float readDelay = std::max(4.0f, currentDelaySamples[idx] + modOffset);
            float y = fdnLines[idx].readCubic(readDelay);

            // Per-line HF low-pass damping
            dampLpState[idx] += hfAlpha * (y - dampLpState[idx]);
            y = dampLpState[idx];

            // Per-line gentle LF high-pass damping (prevents low-end boom, bypassed in Freeze)
            dampHpState[idx] += lfAlphaBase * (y - dampHpState[idx]);
            y = y - lfMix * 0.32f * dampHpState[idx];

            // Exact 3-Band RT60 decay gain: Low (<280 Hz via bassMult), Mid (pDecaySec), High (>3000 Hz via highMult)
            // Blended cleanly to 1.0 in FREEZE; when bassMult == 1.0 and highMult == 1.0, exact legacy Mid gain!
            const float delaySec = currentDelaySamples[idx] / sr;
            const float decayGainMid = std::pow(10.0f, -3.0f * delaySec / effMidDecaySec);
            const float gMid = decayGainMid + smoothFreeze * (1.0f - decayGainMid);

            bassLpState[idx] += bassShelfAlpha * (y - bassLpState[idx]);
            highLpState[idx] += highShelfAlpha * (y - highLpState[idx]);

            float lineOut = y * gMid;
            if (hasBassMult)
            {
                const float decayGainLow = std::pow(10.0f, -3.0f * delaySec / effBassDecaySec);
                const float gLow = decayGainLow + smoothFreeze * (1.0f - decayGainLow);
                lineOut += bassLpState[idx] * (gLow - gMid);
            }
            if (hasHighMult)
            {
                const float decayGainHigh = std::pow(10.0f, -3.0f * delaySec / effHighDecaySec);
                const float gHigh = decayGainHigh + smoothFreeze * (1.0f - decayGainHigh);
                lineOut += (y - highLpState[idx]) * (gHigh - gMid);
            }
            fdnRead[idx] = lineOut;
            lineEnergySq += fdnRead[idx] * fdnRead[idx];
        }

        // Gentle energy stabilizer when FREEZE is active so frozen pads neither drift nor clip
        if (smoothFreeze > 0.01f)
        {
            const float instRms = std::sqrt(lineEnergySq * 0.125f);
            if (freezeEnergyEst < 1.0e-5f)
                freezeEnergyEst = instRms;
            if (instRms > 0.45f)
            {
                const float trim = 1.0f - 0.002f * smoothFreeze * (instRms - 0.45f);
                for (auto& x : fdnRead)
                    x *= trim;
            }
        }
        else
        {
            freezeEnergyEst = 0.0f;
        }

        // Extract stereo wet tap before matrix mixing (alternating polarity for wide decorrelated stereo)
        float wetL = 0.25f * (fdnRead[0] + fdnRead[2] - fdnRead[4] - fdnRead[6]);
        float wetR = 0.25f * (fdnRead[1] - fdnRead[3] + fdnRead[5] - fdnRead[7]);

        // 5. Shimmer Octave-Up (+12 st) / Blackhole Detuned Pitch-Drift Feedback Path
        float shimL = 0.0f;
        float shimR = 0.0f;
        if (shimmerMix > 0.001f)
        {
            const float shimInL = wetL * (1.0f - 0.85f * smoothFreeze);
            const float shimInR = wetR * (1.0f - 0.85f * smoothFreeze);
            shimL = shimmerL.processSample(shimInL, shimmerLpAlpha, 2.0f) * shimmerMix * (1.0f - smoothFreeze);
            shimR = shimmerR.processSample(shimInR, shimmerLpAlpha, 2.0f) * shimmerMix * (1.0f - smoothFreeze);
        }
        else if (blackholeMix > 0.001f)
        {
            // Lush stereo detuned pitch-drift (-17 cents L / +17 cents R) for expansive Blackhole cloud bloom
            const float bhInL = wetL * (1.0f - 0.85f * smoothFreeze);
            const float bhInR = wetR * (1.0f - 0.85f * smoothFreeze);
            shimL = shimmerL.processSample(bhInL, blackholeLpAlpha, 0.990f) * blackholeMix * (1.0f - smoothFreeze);
            shimR = shimmerR.processSample(bhInR, blackholeLpAlpha, 1.010f) * blackholeMix * (1.0f - smoothFreeze);
        }

        // 6. Orthonormal 8x8 Hadamard Feedback Matrix + Input/Shimmer Injection
        hadamard8(fdnRead);

        for (int i = 0; i < kNumLines; ++i)
        {
            const size_t idx = static_cast<size_t>(i);
            const float sign = (i & 2) ? -1.0f : 1.0f;
            const float inj = ((i & 1) == 0) ? (inL + shimL) : (inR + shimR);
            float fb = fdnRead[idx] + sign * inj;
            if (fb > 4.0f)       fb = 4.0f;
            else if (fb < -4.0f) fb = -4.0f;
            fdnLines[idx].write(fb);
        }

        // Blend Early Reflections into the wet reverb bus before Tail EQ
        wetL += erL;
        wetR += erR;

        // Mode-specific wet bus shaping (NONLIN gate & SPRING resonant tank shimmer)
        if (isNonlin)
        {
            wetL *= effNonlinGate;
            wetR *= effNonlinGate;
        }
        else if (isSpring)
        {
            wetL = static_cast<float>(springTankEq[0].process(static_cast<double>(wetL)));
            wetR = static_cast<float>(springTankEq[1].process(static_cast<double>(wetR)));
        }

        // 7. 64-bit Tail EQ (HPF + LPF + Low Shelf + High Shelf)
        double eqL = static_cast<double>(wetL);
        double eqR = static_cast<double>(wetR);
        eqL = tailHighShelf[0].process(tailLowShelf[0].process(tailLpf[0].process(tailHpf[0].process(eqL))));
        eqR = tailHighShelf[1].process(tailLowShelf[1].process(tailLpf[1].process(tailHpf[1].process(eqR))));
        wetL = static_cast<float>(eqL);
        wetR = static_cast<float>(eqR);

        // 8. Stereo Width (Mid/Side 0..200%)
        const float mid  = 0.5f * (wetL + wetR);
        const float side = 0.5f * (wetL - wetR) * smoothWidth;
        wetL = mid + side;
        wetR = mid - side;

        // 9. Apply Self-Ducking to Wet Tail
        wetL *= duckGainSmooth;
        wetR *= duckGainSmooth;

        const float wetEnergy = 0.5f * (wetL * wetL + wetR * wetR);
        blockTailSqSum += wetEnergy;

        // Accumulate OLED history (~18 ms bins)
        historyTailSqAccum += wetEnergy;
        historyDuckMax = std::max(historyDuckMax, duckGrDb);
        if (++historySampleCounter >= historyStepSamples)
        {
            const float rms = std::sqrt(historyTailSqAccum / static_cast<float>(historySampleCounter));
            const float db = juce::jlimit(-72.0f, 0.0f, toDb(rms));
            const int wIdx = historyWriteIdx.load(std::memory_order_relaxed);
            tailHistory[static_cast<size_t>(wIdx)].store(db, std::memory_order_relaxed);
            duckHistory[static_cast<size_t>(wIdx)].store(historyDuckMax, std::memory_order_relaxed);
            historyWriteIdx.store((wIdx + 1) % kHistorySize, std::memory_order_release);

            historySampleCounter = 0;
            historyTailSqAccum = 0.0f;
            historyDuckMax = 0.0f;
        }

        // 10. Wet/Dry Mix, Kill Dry, Output Gain, and Power Bypass
        const float dryGain = (1.0f - smoothKillDry) * std::cos(smoothMix * (0.5f * kPi));
        const float wetGain = smoothKillDry + (1.0f - smoothKillDry) * std::sin(smoothMix * (0.5f * kPi));

        const float procL = (dryL * dryGain + wetL * wetGain) * smoothOutputGain;
        const float procR = (dryR * dryGain + wetR * wetGain) * smoothOutputGain;

        const float outL = dryL + smoothPower * (procL - dryL);
        const float outR = dryR + smoothPower * (procR - dryR);

        chL[n] = outL;
        if (!isMono)
            chR[n] = outR;

        blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));
    }

    // Update atomic meters with smooth ballistics
    auto updatePeak = [](std::atomic<float>& atom, float blockPeak) {
        const float cur = atom.load(std::memory_order_relaxed);
        const float db = juce::jlimit(-72.0f, 6.0f, toDb(blockPeak));
        const float next = (db > cur) ? db : (cur * 0.86f + db * 0.14f);
        atom.store(next, std::memory_order_relaxed);
    };

    updatePeak(meterInL, blockInPeakL);
    updatePeak(meterInR, blockInPeakR);
    updatePeak(meterOutL, blockOutPeakL);
    updatePeak(meterOutR, blockOutPeakR);

    const float curGr = meterDuckGr.load(std::memory_order_relaxed);
    meterDuckGr.store(blockDuckGrMax > curGr ? blockDuckGrMax : (curGr * 0.85f + blockDuckGrMax * 0.15f),
                      std::memory_order_relaxed);

    const float tailRms = std::sqrt(blockTailSqSum / static_cast<float>(numSamples));
    const float tailDb = juce::jlimit(-72.0f, 0.0f, toDb(tailRms));
    const float curTail = meterTailDb.load(std::memory_order_relaxed);
    meterTailDb.store(tailDb > curTail ? tailDb : (curTail * 0.85f + tailDb * 0.15f),
                      std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inPeakL      = meterInL.load(std::memory_order_relaxed);
    m.inPeakR      = meterInR.load(std::memory_order_relaxed);
    m.outPeakL     = meterOutL.load(std::memory_order_relaxed);
    m.outPeakR     = meterOutR.load(std::memory_order_relaxed);
    m.duckGrDb     = meterDuckGr.load(std::memory_order_relaxed);
    m.tailEnergyDb = meterTailDb.load(std::memory_order_relaxed);
    return m;
}

void Processor::copyHistory(std::array<float, kHistorySize>& tailDbOut,
                            std::array<float, kHistorySize>& duckDbOut) const noexcept
{
    const int w = historyWriteIdx.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
    {
        const int idx = (w + i) % kHistorySize;
        tailDbOut[static_cast<size_t>(i)] = tailHistory[static_cast<size_t>(idx)].load(std::memory_order_relaxed);
        duckDbOut[static_cast<size_t>(i)] = duckHistory[static_cast<size_t>(idx)].load(std::memory_order_relaxed);
    }
}

float Processor::computeTailResponseDb(float freqHz,
                                       float hpfHz,
                                       float lpfHz,
                                       float lowShelfDb,
                                       float highShelfDb,
                                       float dampHz,
                                       float sr) noexcept
{
    const double safeSr = std::max(8000.0, static_cast<double>(sr));
    const double f = static_cast<double>(freqHz);

    nbundle::dsp::Biquad64 hp, lp, ls, hs;
    hp.setHighpass(safeSr, static_cast<double>(hpfHz), 0.70710678);
    lp.setLowpass(safeSr, static_cast<double>(lpfHz), 0.70710678);
    ls.setShelf(safeSr, kLowShelfHz, 0.70710678, static_cast<double>(lowShelfDb), false);
    hs.setShelf(safeSr, kHighShelfHz, 0.70710678, static_cast<double>(highShelfDb), true);

    double mag = hp.magnitudeAt(f, safeSr)
               * lp.magnitudeAt(f, safeSr)
               * ls.magnitudeAt(f, safeSr)
               * hs.magnitudeAt(f, safeSr);

    // Effective late-tail damping contour (gentle 1st-order tilt above dampHz)
    const double rDamp = f / std::max(500.0, static_cast<double>(dampHz));
    const double magDamp = 1.0 / std::sqrt(1.0 + 0.55 * rDamp * rDamp);
    mag *= magDamp;

    return juce::jlimit(-36.0f, 14.0f, static_cast<float>(20.0 * std::log10(std::max(1.0e-8, mag))));
}
} // namespace NVerb

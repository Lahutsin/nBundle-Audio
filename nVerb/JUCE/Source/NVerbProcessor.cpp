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

// Mutually prime / coprime FDN base delay times (ms) tuned per reverb topology for metallic-free Valhalla-grade density
constexpr std::array<std::array<float, Processor::kNumLines>, params::kModeCount> kModeBaseDelaysMs {{
    // PLATE: dense, fast onset, silky shimmer
    { 19.31f, 23.77f, 29.09f, 35.17f, 41.53f, 48.13f, 54.41f, 62.29f },
    // HALL: lush, spacious concert geometry
    { 29.71f, 37.19f, 44.23f, 53.47f, 62.17f, 71.87f, 83.53f, 97.91f },
    // ROOM: tight, intimate studio reflections
    { 11.29f, 14.87f, 19.07f, 23.41f, 28.79f, 34.33f, 40.99f, 47.59f },
    // CHAMBER: warm, mid-sized resonant stone/wood
    { 17.89f, 22.73f, 28.43f, 35.93f, 43.27f, 52.37f, 61.31f, 73.51f },
    // SHIMMER: expansive ambient cavern for octave-up bloom
    { 31.37f, 41.77f, 53.81f, 67.19f, 79.49f, 94.79f, 109.37f, 127.81f },
    // NONLIN: classic 80s gated/non-linear dense drum room
    { 8.29f, 11.87f, 15.71f, 21.13f, 26.47f, 33.73f, 41.89f, 51.19f },
    // SPRING: dispersive helical spring tank geometry
    { 24.11f, 27.41f, 31.69f, 35.83f, 39.29f, 43.49f, 47.99f, 52.61f },
    // BLACKHOLE: cavernous deep modulated pitch-drift ambient space
    { 38.77f, 51.47f, 67.93f, 83.29f, 101.41f, 119.71f, 138.07f, 157.49f }
}};

// In-loop allpass diffuser base times (ms) - mutually prime across all 8 FDN lines
constexpr std::array<float, Processor::kNumLines> kInLoopDiffMs {
    3.13f, 3.89f, 4.49f, 5.23f, 5.99f, 6.61f, 7.33f, 7.97f
};

// Early reflections stereo tap times (ms) & gains for spatial depth and acoustic realism
constexpr std::array<float, Processor::kNumErTaps> kErTapMsL { 5.3f, 11.7f, 17.9f, 24.1f, 31.7f, 41.3f };
constexpr std::array<float, Processor::kNumErTaps> kErTapMsR { 6.1f, 12.9f, 19.3f, 26.3f, 34.9f, 44.7f };
constexpr std::array<float, Processor::kNumErTaps> kErTapGain { 0.30f, -0.25f, 0.21f, -0.17f, 0.14f, -0.11f };

// Input diffuser base times (ms) for L/R
constexpr std::array<float, Processor::kNumDiff> kDiffBaseMsL { 3.7f, 6.1f, 9.7f, 14.3f };
constexpr std::array<float, Processor::kNumDiff> kDiffBaseMsR { 4.1f, 6.7f, 10.3f, 15.1f };

// Dual non-periodic LFO rate multipliers (incommensurate ratios prevent cyclic chorus periodicity)
constexpr std::array<float, Processor::kNumLines> kLfoRateRatio {
    0.83f, 0.91f, 0.97f, 1.03f, 1.09f, 1.13f, 1.21f, 1.29f
};
constexpr std::array<float, Processor::kNumLines> kLfoRateRatio2 {
    0.531f, 0.618f, 0.707f, 0.785f, 0.866f, 0.941f, 1.057f, 1.173f
};

constexpr float kLn1000 = 6.907755278982137f; // -ln(10^-3) for exact RT60 exponential decay

inline float softLimitFeedback(float x) noexcept
{
    constexpr float kThresh   = 1.6f;
    constexpr float kHeadroom = 2.4f; // asymptotic ceiling at 4.0
    const float ax = std::abs(x);
    if (ax <= kThresh)
        return x;
    const float sign = (x >= 0.0f) ? 1.0f : -1.0f;
    return sign * (kThresh + kHeadroom * std::tanh((ax - kThresh) / kHeadroom));
}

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

void Processor::CachedParams::ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    if (boundApvts == &apvts)
        return;
    boundApvts = &apvts;
    power.bind(apvts, params::power, 1.0f);
    mode.bind(apvts, params::mode, static_cast<float>(params::kHall));
    decay.bind(apvts, params::decay, 2.4f);
    preDelay.bind(apvts, params::preDelay, 22.0f);
    preDelaySync.bind(apvts, params::preDelaySync, 0.0f);
    size.bind(apvts, params::size, 100.0f);
    diffusion.bind(apvts, params::diffusion, 78.0f);
    dampFreq.bind(apvts, params::dampFreq, 6800.0f);
    modRate.bind(apvts, params::modRate, 0.75f);
    modDepth.bind(apvts, params::modDepth, 32.0f);
    hpfFreq.bind(apvts, params::hpfFreq, 85.0f);
    lpfFreq.bind(apvts, params::lpfFreq, 12500.0f);
    lowShelfDb.bind(apvts, params::lowShelfDb, 0.0f);
    highShelfDb.bind(apvts, params::highShelfDb, 0.0f);
    duckAmount.bind(apvts, params::duckAmount, 0.0f);
    duckRelease.bind(apvts, params::duckRelease, 180.0f);
    width.bind(apvts, params::width, 100.0f);
    mix.bind(apvts, params::mix, 32.0f);
    freeze.bind(apvts, params::freeze, 0.0f);
    killDry.bind(apvts, params::killDry, 0.0f);
    extSc.bind(apvts, params::extSc, 0.0f);
    outputGain.bind(apvts, params::outputGain, 0.0f);
    erLevel.bind(apvts, params::erLevel, 50.0f);
    bassMult.bind(apvts, params::bassMult, 1.0f);
    highMult.bind(apvts, params::highMult, 1.0f);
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

    // In-loop FDN modulated allpass diffusers up to 18 ms
    const int maxInLoopDiffSamp = static_cast<int>(std::ceil(sampleRate * 0.018));
    for (auto& stage : fdnInLoopDiff)
        stage.allocate(maxInLoopDiffSamp);

    // FDN lines up to 300 ms (covers 157.49 ms * 1.5 size + deep Blackhole modulation headroom)
    const int maxFdnSamp = static_cast<int>(std::ceil(sampleRate * 0.30));
    for (int i = 0; i < kNumLines; ++i)
    {
        fdnLines[static_cast<size_t>(i)].allocate(maxFdnSamp);
        lfoPhase[static_cast<size_t>(i)]  = static_cast<float>(i) * (kTwoPi / static_cast<float>(kNumLines));
        lfoPhase2[static_cast<size_t>(i)] = static_cast<float>(i) * (kTwoPi * 0.6180339f);
        currentDelaySamples[static_cast<size_t>(i)] =
            kModeBaseDelaysMs[params::kHall][static_cast<size_t>(i)] * 0.001f * static_cast<float>(sampleRate);
    }

    shimmerL.prepare(sampleRate, 0.0f);
    shimmerR.prepare(sampleRate, 0.25f);
    shimmerSubL.prepare(sampleRate, 0.125f);
    shimmerSubR.prepare(sampleRate, 0.375f);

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
    for (auto& stage : fdnInLoopDiff)
        stage.clear();
    for (auto& line : fdnLines)
        line.clear();

    dampLpState.fill(0.0f);
    dampHpState.fill(0.0f);
    bassLpState.fill(0.0f);
    highLpState.fill(0.0f);
    cachedDecayMid.fill(0.8f);
    cachedDecayLow.fill(0.8f);
    cachedDecayHigh.fill(0.8f);
    shimmerL.clear();
    shimmerR.clear();
    shimmerSubL.clear();
    shimmerSubR.clear();
    bloomEnv = 1.0f;
    bloomTriggerEnv = 0.0f;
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

    activeMode = -1;
    pendingMode = -1;
    modeFadeGain = 1.0f;
    modeFadingOut = false;

    nonlinHoldCounter = 0;
    nonlinGateGain = 1.0f;
    nonlinAdaptivePeak = 0.0f;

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

    // Read parameters via cached lock-free atomic pointers (zero string lookups on RT thread)
    cachedParams.ensureBound(apvts);
    const float pPower       = cachedParams.power.loadBool() ? 1.0f : 0.0f;
    const int   requestedMode = juce::jlimit(0, params::kModeCount - 1, cachedParams.mode.loadInt());
    const float pDecaySec    = juce::jlimit(0.2f, 20.0f, cachedParams.decay.load());
    const float pPreDelayRaw = cachedParams.preDelay.load();
    const bool  pPreSync     = cachedParams.preDelaySync.loadBool();
    const float pSize        = juce::jlimit(0.20f, 1.50f, cachedParams.size.load() * 0.01f);
    const float pDiff        = juce::jlimit(0.0f, 1.0f, cachedParams.diffusion.load() * 0.01f);
    const float pDampHz      = juce::jlimit(1000.0f, 20000.0f, cachedParams.dampFreq.load());
    const float pModRateHz   = juce::jlimit(0.1f, 5.0f, cachedParams.modRate.load());
    const float pModDepth    = juce::jlimit(0.0f, 1.0f, cachedParams.modDepth.load() * 0.01f);
    const float pHpfHz       = juce::jlimit(20.0f, 800.0f, cachedParams.hpfFreq.load());
    const float pLpfHz       = juce::jlimit(1000.0f, 20000.0f, cachedParams.lpfFreq.load());
    const float pLowShelfDb  = juce::jlimit(-12.0f, 12.0f, cachedParams.lowShelfDb.load());
    const float pHighShelfDb = juce::jlimit(-12.0f, 12.0f, cachedParams.highShelfDb.load());
    const float pDuckAmt     = juce::jlimit(0.0f, 1.0f, cachedParams.duckAmount.load() * 0.01f);
    const float pDuckRelMs   = juce::jlimit(20.0f, 500.0f, cachedParams.duckRelease.load());
    const float pWidth       = juce::jlimit(0.0f, 2.0f, cachedParams.width.load() * 0.01f);
    const float pMix         = juce::jlimit(0.0f, 1.0f, cachedParams.mix.load() * 0.01f);
    const float pFreeze      = cachedParams.freeze.loadBool() ? 1.0f : 0.0f;
    const float pKillDry     = cachedParams.killDry.loadBool() ? 1.0f : 0.0f;
    const bool  pExtSc       = cachedParams.extSc.loadBool();
    const float pOutputDb    = juce::jlimit(-12.0f, 12.0f, cachedParams.outputGain.load());
    const float pOutputGain  = std::pow(10.0f, pOutputDb * 0.05f);
    const float pErLevel     = juce::jlimit(0.0f, 1.0f, cachedParams.erLevel.load() * 0.01f);
    const float pBassMult    = juce::jlimit(0.5f, 2.0f, cachedParams.bassMult.load());
    const float pHighMult    = juce::jlimit(0.25f, 1.5f, cachedParams.highMult.load());

    // Snap initial mode cleanly after prepare/reset; otherwise initiate smooth ~12 ms fade-out/swap/fade-in
    if (activeMode < 0)
    {
        activeMode = requestedMode;
        pendingMode = requestedMode;
        modeFadeGain = 1.0f;
        modeFadingOut = false;
        const auto& initMs = kModeBaseDelaysMs[static_cast<size_t>(activeMode)];
        for (int i = 0; i < kNumLines; ++i)
            currentDelaySamples[static_cast<size_t>(i)] = initMs[static_cast<size_t>(i)] * 0.001f * sr * pSize;
    }
    else if (requestedMode != activeMode)
    {
        pendingMode = requestedMode;
        modeFadingOut = true;
    }

    const int pMode = activeMode;
    const float modeFadeStep = 1.0f / std::max(1.0f, 0.012f * sr); // 12 ms click-free mode transition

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
    const float nonlinPeakDecay   = std::exp(-1.0f / (0.85f * sr));

    // Ducking envelope coefficients
    const float duckAtkCoeff    = 1.0f - std::exp(-1.0f / (0.0025f * sr));
    const float duckRelCoeff    = 1.0f - std::exp(-1.0f / (pDuckRelMs * 0.001f * sr));
    const float duckSmoothCoeff = 1.0f - std::exp(-1.0f / (0.004f * sr));

    // Modulation excursion (max ~1.6 ms peak, chorus-free lush movement)
    const float modExcursionSamp = pModDepth * modeModScale * 0.0016f * sr;
    const float lfoIncBase = kTwoPi * pModRateHz / sr;
    const float invSr = 1.0f / sr;

    // Target FDN delay lengths in samples
    std::array<float, kNumLines> targetLineSamp {};
    auto loadModeTargets = [&](int modeIdx) {
        const auto& baseMs = kModeBaseDelaysMs[static_cast<size_t>(modeIdx)];
        for (int i = 0; i < kNumLines; ++i)
            targetLineSamp[static_cast<size_t>(i)] = baseMs[static_cast<size_t>(i)] * 0.001f * sr;
    };
    loadModeTargets(pMode);

    float* chL = buffer.getWritePointer(0);
    float* chR = isMono ? nullptr : buffer.getWritePointer(1);

    float blockInPeakL  = 0.0f;
    float blockInPeakR  = 0.0f;
    float blockOutPeakL = 0.0f;
    float blockOutPeakR = 0.0f;
    float blockDuckGrMax = 0.0f;
    float blockTailSqSum = 0.0f;

    std::array<float, kNumLines> fdnRead {};
    int controlCountdown = 0;
    float lastEffMidDecaySec = -1.0f;

    for (int n = 0; n < numSamples; ++n)
    {
        const float dryL = chL[n];
        const float dryR = isMono ? dryL : chR[n];

        blockInPeakL = std::max(blockInPeakL, std::abs(dryL));
        blockInPeakR = std::max(blockInPeakR, std::abs(dryR));

        // Smooth click-free mode transition fade (~12 ms down -> swap -> ~12 ms up)
        if (modeFadingOut)
        {
            modeFadeGain -= modeFadeStep;
            if (modeFadeGain <= 0.0f)
            {
                modeFadeGain = 0.0f;
                modeFadingOut = false;
                activeMode = pendingMode;
                loadModeTargets(activeMode);
                for (int i = 0; i < kNumLines; ++i)
                {
                    const size_t idx = static_cast<size_t>(i);
                    currentDelaySamples[idx] = targetLineSamp[idx] * smoothSize;
                    fdnInLoopDiff[idx].clear();
                }
                for (auto& ch : springDisp)
                    for (auto& ap : ch)
                        ap.clear();
                nonlinHoldCounter = 0;
                nonlinAdaptivePeak = 0.0f;
                controlCountdown = 0;
            }
        }
        else if (modeFadeGain < 1.0f)
        {
            modeFadeGain = std::min(1.0f, modeFadeGain + modeFadeStep);
        }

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
        const float targetDuckGain = (duckGrDb > 1.0e-4f) ? std::exp(-0.11512925465f * duckGrDb) : 1.0f;
        duckGainSmooth += duckSmoothCoeff * (targetDuckGain - duckGainSmooth);
        blockDuckGrMax = std::max(blockDuckGrMax, duckGrDb);

        // 2. Stereo Pre-Delay (Hermite/cubic interpolation; smooth crossfade below 2 samples)
        preDelayLines[0].write(dryL);
        preDelayLines[1].write(dryR);
        float pdL = dryL;
        float pdR = dryR;
        if (smoothPreDelaySamp >= 2.0f)
        {
            pdL = preDelayLines[0].readCubic(smoothPreDelaySamp);
            pdR = preDelayLines[1].readCubic(smoothPreDelaySamp);
        }
        else if (smoothPreDelaySamp > 0.05f)
        {
            const float blend = smoothPreDelaySamp * 0.5f;
            pdL = dryL + blend * (preDelayLines[0].readCubic(2.0f) - dryL);
            pdR = dryR + blend * (preDelayLines[1].readCubic(2.0f) - dryR);
        }

        // 2b. Stereo Early Reflections Tap Network (Hermite/cubic taps, muted cleanly in Freeze)
        const float erInGain = 1.0f - smoothFreeze;
        erLines[0].write(pdL * erInGain);
        erLines[1].write(pdR * erInGain);
        float erL = 0.0f;
        float erR = 0.0f;
        const float erScale = modeErScale * (0.55f + 0.45f * smoothSize) * 0.001f * sr;
        for (int t = 0; t < kNumErTaps; ++t)
        {
            const size_t ti = static_cast<size_t>(t);
            const float tapL = erLines[0].readCubic(kErTapMsL[ti] * erScale);
            const float tapR = erLines[1].readCubic(kErTapMsR[ti] * erScale);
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

        // 3c. Non-Linear / Gated Reverb Adaptive Trigger & Envelope
        float effNonlinGate = 1.0f;
        float effMidDecaySec = pDecaySec;
        if (isNonlin)
        {
            const float dryPeak = std::max(std::abs(dryL), std::abs(dryR));
            nonlinAdaptivePeak = std::max(dryPeak, nonlinAdaptivePeak * nonlinPeakDecay);
            // Adaptive threshold: tracks quiet material down to -60 dBFS (0.001) while rejecting bleed on loud hits
            const float adaptiveThresh = juce::jlimit(0.001f, 0.025f, nonlinAdaptivePeak * 0.12f);
            if (dryPeak > adaptiveThresh)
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

        // Control-rate (32-sample) update of 3-band RT60 feedback gains (eliminates 24x std::pow() per sample)
        if (controlCountdown <= 0 || std::abs(effMidDecaySec - lastEffMidDecaySec) > 0.01f)
        {
            controlCountdown = 32;
            lastEffMidDecaySec = effMidDecaySec;
            const float invMid  = -kLn1000 / std::max(0.05f, effMidDecaySec);
            const float invLow  = -kLn1000 / std::max(0.05f, effBassDecaySec);
            const float invHigh = -kLn1000 / std::max(0.05f, effHighDecaySec);
            for (int i = 0; i < kNumLines; ++i)
            {
                const size_t idx = static_cast<size_t>(i);
                const float delaySec = currentDelaySamples[idx] * invSr;
                cachedDecayMid[idx] = std::exp(invMid * delaySec);
                if (hasBassMult)
                    cachedDecayLow[idx] = std::exp(invLow * delaySec);
                if (hasHighMult)
                    cachedDecayHigh[idx] = std::exp(invHigh * delaySec);
            }
        }
        --controlCountdown;

        // Mute new input into the FDN when FREEZE is engaged
        const float inputInject = (1.0f - smoothFreeze) * 0.35f;
        const float inL = pdL * inputInject;
        const float inR = pdR * inputInject;

        // 4. Read 8 dual-LFO modulated FDN delay lines + subtle unitary in-loop diffusion + exact 3-band RT60 gain
        const float hfAlpha = hfAlphaBase + smoothFreeze * (1.0f - hfAlphaBase); // bypass HF damping when frozen
        const float lfMix   = 1.0f - smoothFreeze;                                // bypass LF damping when frozen
        const float inLoopDiffG = juce::jlimit(0.0f, 0.36f, smoothDiff * 0.32f * (isSpring ? 0.35f : 1.0f));
        const float inLoopModAmp = modExcursionSamp * 0.18f;

        float lineEnergySq = 0.0f;
        for (int i = 0; i < kNumLines; ++i)
        {
            const size_t idx = static_cast<size_t>(i);
            const float desiredDelay = targetLineSamp[idx] * smoothSize;
            currentDelaySamples[idx] += delayAlpha * (desiredDelay - currentDelaySamples[idx]);

            // Dual non-periodic incommensurate LFOs for lush, chorus-free tail modulation
            lfoPhase[idx] += lfoIncBase * kLfoRateRatio[idx];
            if (lfoPhase[idx] >= kTwoPi)
                lfoPhase[idx] -= kTwoPi;

            lfoPhase2[idx] += lfoIncBase * kLfoRateRatio2[idx];
            if (lfoPhase2[idx] >= kTwoPi)
                lfoPhase2[idx] -= kTwoPi;

            const float s1 = std::sin(lfoPhase[idx]);
            const float s2 = std::sin(lfoPhase2[idx]);
            const float modOffset = (0.68f * s1 + 0.32f * s2) * modExcursionSamp;
            const float readDelay = std::max(4.0f, currentDelaySamples[idx] + modOffset);
            float y = fdnLines[idx].readCubic(readDelay);

            // Subtle unitary in-loop modulated allpass diffusion (smooths modal ringing without altering RT60)
            if (inLoopDiffG > 0.005f)
            {
                const float apDelay = std::max(4.0f, kInLoopDiffMs[idx] * 0.001f * sr * diffSizeScale + s2 * inLoopModAmp);
                y = fdnInLoopDiff[idx].process(y, inLoopDiffG, apDelay);
            }

            // Per-line HF low-pass damping
            dampLpState[idx] += hfAlpha * (y - dampLpState[idx]);
            y = dampLpState[idx];

            // Per-line gentle LF high-pass damping (prevents low-end boom, bypassed in Freeze)
            dampHpState[idx] += lfAlphaBase * (y - dampHpState[idx]);
            y = y - lfMix * 0.32f * dampHpState[idx];

            // Exact 3-Band RT60 decay gain using control-rate cached gains
            const float gMid = cachedDecayMid[idx] + smoothFreeze * (1.0f - cachedDecayMid[idx]);

            bassLpState[idx] += bassShelfAlpha * (y - bassLpState[idx]);
            highLpState[idx] += highShelfAlpha * (y - highLpState[idx]);

            float lineOut = y * gMid;
            if (hasBassMult)
            {
                const float gLow = cachedDecayLow[idx] + smoothFreeze * (1.0f - cachedDecayLow[idx]);
                lineOut += bassLpState[idx] * (gLow - gMid);
            }
            if (hasHighMult)
            {
                const float gHigh = cachedDecayHigh[idx] + smoothFreeze * (1.0f - cachedDecayHigh[idx]);
                lineOut += (y - highLpState[idx]) * (gHigh - gMid);
            }
            fdnRead[idx] = lineOut;
            lineEnergySq += fdnRead[idx] * fdnRead[idx];
        }

        // Clamped energy stabilizer when FREEZE is active so frozen pads neither drift nor clip
        if (smoothFreeze > 0.01f)
        {
            const float instRms = std::sqrt(lineEnergySq * 0.125f);
            if (freezeEnergyEst < 1.0e-5f)
                freezeEnergyEst = std::min(instRms, 0.45f);
            if (instRms > 0.45f)
            {
                const float trim = juce::jlimit(0.96f, 1.0f, 1.0f - 0.002f * smoothFreeze * (instRms - 0.45f));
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

        // 5. Shimmer (selectable -12..+12 st or Dual-Octave) / Blackhole Detuned Pitch-Drift Feedback Path
        float shimL = 0.0f;
        float shimR = 0.0f;
        if (shimmerMix > 0.001f)
        {
            const float shimSt = shimmerPitchSemis.load(std::memory_order_relaxed);
            const float shimRatio = std::pow(2.0f, shimSt / 12.0f);
            const bool dualOct = dualOctaveShimmer.load(std::memory_order_relaxed);
            const float shimInL = wetL * (1.0f - 0.85f * smoothFreeze);
            const float shimInR = wetR * (1.0f - 0.85f * smoothFreeze);
            shimL = shimmerL.processSample(shimInL, shimmerLpAlpha, shimRatio) * shimmerMix * (1.0f - smoothFreeze);
            shimR = shimmerR.processSample(shimInR, shimmerLpAlpha, shimRatio) * shimmerMix * (1.0f - smoothFreeze);
            if (dualOct)
            {
                const float subL = shimmerSubL.processSample(shimInL, shimmerLpAlpha, 0.5f) * (shimmerMix * 0.55f) * (1.0f - smoothFreeze);
                const float subR = shimmerSubR.processSample(shimInR, shimmerLpAlpha, 0.5f) * (shimmerMix * 0.55f) * (1.0f - smoothFreeze);
                shimL = 0.72f * shimL + subL;
                shimR = 0.72f * shimR + subR;
            }
        }
        else if (blackholeMix > 0.001f)
        {
            // Lush stereo detuned pitch-drift (-17 cents L / +17 cents R) for expansive Blackhole cloud bloom
            const float bhInL = wetL * (1.0f - 0.85f * smoothFreeze);
            const float bhInR = wetR * (1.0f - 0.85f * smoothFreeze);
            shimL = shimmerL.processSample(bhInL, blackholeLpAlpha, 0.990f) * blackholeMix * (1.0f - smoothFreeze);
            shimR = shimmerR.processSample(bhInR, blackholeLpAlpha, 1.010f) * blackholeMix * (1.0f - smoothFreeze);
        }

        // 6. Orthonormal 8x8 Hadamard Feedback Matrix + Input/Shimmer Injection + Smooth Soft-Limiting
        hadamard8(fdnRead);

        for (int i = 0; i < kNumLines; ++i)
        {
            const size_t idx = static_cast<size_t>(i);
            const float sign = (i & 2) ? -1.0f : 1.0f;
            const float inj = ((i & 1) == 0) ? (inL + shimL) : (inR + shimR);
            const float fb = softLimitFeedback(fdnRead[idx] + sign * inj);
            fdnLines[idx].write(fb);
        }

        // Blend Early Reflections into the wet reverb bus before Tail EQ
        wetL += erL;
        wetR += erR;

        // Optional Swell / Bloom envelope (smooth transient-triggered wet attack swell)
        const float activeBloomMs = bloomMs.load(std::memory_order_relaxed);
        if (activeBloomMs > 1.0f && smoothFreeze < 0.5f)
        {
            const float dryPk = std::max(std::abs(dryL), std::abs(dryR));
            if (dryPk > bloomTriggerEnv * 2.5f + 0.02f)
                bloomEnv = std::min(bloomEnv, 0.08f);
            bloomTriggerEnv = std::max(dryPk, bloomTriggerEnv * 0.9992f);
            const float bloomStep = 1.0f - std::exp(-1.0f / (activeBloomMs * 0.001f * sr));
            bloomEnv += bloomStep * (1.0f - bloomEnv);
            wetL *= bloomEnv;
            wetR *= bloomEnv;
        }
        else
        {
            bloomEnv = 1.0f;
        }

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

        // Apply click-free mode transition fade to wet bus
        wetL *= modeFadeGain;
        wetR *= modeFadeGain;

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

void Processor::TailResponseModel::configure(float hpfHz,
                                             float lpfHz,
                                             float lowShelfDb,
                                             float highShelfDb,
                                             float dampFreqHz,
                                             float sampleRateIn) noexcept
{
    sr = std::max(8000.0, static_cast<double>(sampleRateIn));
    dampHz = dampFreqHz;
    hp.setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
    lp.setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);
    ls.setShelf(sr, kLowShelfHz, 0.70710678, static_cast<double>(lowShelfDb), false);
    hs.setShelf(sr, kHighShelfHz, 0.70710678, static_cast<double>(highShelfDb), true);
}

float Processor::TailResponseModel::evaluateDb(float freqHz) const noexcept
{
    const double f = static_cast<double>(freqHz);
    double mag = hp.magnitudeAt(f, sr)
               * lp.magnitudeAt(f, sr)
               * ls.magnitudeAt(f, sr)
               * hs.magnitudeAt(f, sr);

    const double rDamp = f / std::max(500.0, static_cast<double>(dampHz));
    const double magDamp = 1.0 / std::sqrt(1.0 + 0.55 * rDamp * rDamp);
    mag *= magDamp;

    return juce::jlimit(-36.0f, 14.0f, static_cast<float>(20.0 * std::log10(std::max(1.0e-8, mag))));
}

float Processor::computeTailResponseDb(float freqHz,
                                       float hpfHz,
                                       float lpfHz,
                                       float lowShelfDb,
                                       float highShelfDb,
                                       float dampHz,
                                       float sr) noexcept
{
    TailResponseModel model;
    model.configure(hpfHz, lpfHz, lowShelfDb, highShelfDb, dampHz, sr);
    return model.evaluateDb(freqHz);
}
} // namespace NVerb

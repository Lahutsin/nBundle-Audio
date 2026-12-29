#include "NCompProcessor.h"

#include <algorithm>
#include <cmath>

namespace NComp
{
namespace
{
constexpr double kMidSideMatrixScale = 0.7071067811865475244;
constexpr double kLn2 = 0.693147180559945309417;

double lerp(double start, double end, double amount) noexcept
{
    return start + (end - start) * amount;
}

double encodeMid(double left, double right) noexcept
{
    return (left + right) * kMidSideMatrixScale;
}

double encodeSide(double left, double right) noexcept
{
    return (left - right) * kMidSideMatrixScale;
}

double decodeLeft(double mid, double side) noexcept
{
    return (mid + side) * kMidSideMatrixScale;
}

double decodeRight(double mid, double side) noexcept
{
    return (mid - side) * kMidSideMatrixScale;
}

double characterAttackMultiplier(int modeIndex) noexcept
{
    switch (juce::jlimit(0, 6, modeIndex))
    {
        case 1: return 0.78;  // VCA: crisp bus punch
        case 2: return 0.25;  // FET: ultra-fast sub-ms (down to ~0.0125 ms)
        case 3: return 1.45;  // OPTO: gentle T4B cell onset
        case 4: return 1.15;  // MU: smooth vari-mu onset
        case 5: return 0.90;  // TUBE: warm triode response
        case 6: return 1.0;   // TRN: Dual-stage handles slow leveler + fast peak catcher internally
        default: return 1.0;  // STD: exact calibrated timing
    }
}

double characterReleaseMultiplier(int modeIndex) noexcept
{
    switch (juce::jlimit(0, 6, modeIndex))
    {
        case 1: return 0.80;  // VCA
        case 2: return 0.48;  // FET
        case 3: return 1.35;  // OPTO
        case 4: return 1.65;  // MU
        case 5: return 1.20;  // TUBE
        case 6: return 1.0;   // TRN: Dual-stage adaptive release
        default: return 1.0;  // STD
    }
}

double characterDetectorHpfOffset(int modeIndex) noexcept
{
    switch (juce::jlimit(0, 6, modeIndex))
    {
        case 1: return 8.0;
        case 2: return 14.0;
        case 3: return -12.0;
        case 4: return -8.0;
        case 5: return -4.0;
        case 6: return 12.0;  // TRN: sub-bass protection against pumping
        default: return 0.0;
    }
}

double characterDetectorTiltOffset(int modeIndex) noexcept
{
    switch (juce::jlimit(0, 6, modeIndex))
    {
        case 1: return 0.35;
        case 2: return 1.45;
        case 3: return -0.60;
        case 4: return -0.90;
        case 5: return -0.25;
        case 6: return 0.0;   // TRN: K-weighting handles perceptual balance
        default: return 0.0;
    }
}

double computeDriveAmount(double reductionDb, double userDriveNorm, int modeIndex) noexcept
{
    // Point 5: Transparent 20dB mode enforces 0% harmonic coloration for invisible mastering
    if (modeIndex == 6 || userDriveNorm <= 0.0001)
        return 0.0;

    static constexpr double fullDriveReductionDb = 12.0;
    const double grNorm = juce::jlimit(0.0, 1.0, reductionDb / fullDriveReductionDb);

    double modeScale = 0.35;
    double staticFloor = 0.12;

    switch (juce::jlimit(0, 6, modeIndex))
    {
        case 0: // STD: ultra-clean mastering
            modeScale = 0.25;
            staticFloor = 0.05;
            break;
        case 1: // VCA: subtle iron glue
            modeScale = 0.55;
            staticFloor = 0.14;
            break;
        case 2: // FET: aggressive JFET + transformer bite
            modeScale = 1.15;
            staticFloor = 0.28;
            break;
        case 3: // OPTO: smooth tube makeup
            modeScale = 0.50;
            staticFloor = 0.18;
            break;
        case 4: // MU: rich dual-triode + transformer
            modeScale = 0.90;
            staticFloor = 0.24;
            break;
        case 5: // TUBE: hot triode/pentode warmth
            modeScale = 1.10;
            staticFloor = 0.32;
            break;
        default:
            break;
    }

    const double dynamicMod = staticFloor + (1.0 - staticFloor) * std::pow(grNorm, 0.72);
    return juce::jlimit(0.0, 1.0, userDriveNorm * modeScale * dynamicMod);
}

inline double lnCoshStable(double x) noexcept
{
    const double ax = std::fabs(x);
    return ax + std::log1p(std::exp(-2.0 * ax)) - kLn2;
}
} // namespace

double NCompProcessor::evaluateStaticReductionDb(double inputDb,
                                                 double threshDb,
                                                 double ratio,
                                                 double kneeDb,
                                                 double rangeDb,
                                                 int characterMode,
                                                 bool tubeMu,
                                                 double tubeTran) noexcept
{
    const double safeRatio = std::max(ratio, 1.0);
    if (safeRatio <= 1.0001)
        return 0.0;

    // Character-specific effective knee shaping
    double effectiveKnee = kneeDb;
    if (characterMode == 3) // OPTO
        effectiveKnee = juce::jmax(kneeDb, kneeDb * 1.25 + 2.0);
    else if (characterMode == 4) // MU
        effectiveKnee = juce::jmax(kneeDb, kneeDb * 1.35 + 3.0);
    else if (characterMode == 2) // FET
        effectiveKnee = kneeDb * 0.65;
    else if (characterMode == 6) // TRN: ultra-wide transparent soft knee (Point 5)
        effectiveKnee = juce::jmax(kneeDb, 18.0);

    effectiveKnee = juce::jlimit(0.0, 24.0, effectiveKnee);
    const double halfKnee = effectiveKnee * 0.5;
    const double overDb = inputDb - threshDb;

    if (overDb <= -halfKnee)
        return 0.0;

    double targetReductionDb = 0.0;

    if (characterMode == 4 && tubeMu)
    {
        targetReductionDb = nbundle::tube::muReduction(overDb, effectiveKnee, safeRatio, tubeTran);
    }
    else if (characterMode == 4)
    {
        // Progressive Vari-Mu transfer curve: ratio ramps smoothly with overshoot
        const double shiftedOver = std::max(0.0, overDb + halfKnee);
        const double maxSlope = 1.0 - (1.0 / safeRatio);
        // Smooth progressive ramp: gentle near threshold, tightening deeper into GR
        const double progress = shiftedOver / (shiftedOver + std::max(effectiveKnee, 6.0));
        const double effectiveSlope = maxSlope * (0.28 + 0.72 * progress);
        if (overDb < halfKnee && effectiveKnee > 0.01)
        {
            const double x = overDb + halfKnee;
            targetReductionDb = effectiveSlope * (x * x) / (2.0 * effectiveKnee);
        }
        else
        {
            targetReductionDb = effectiveSlope * std::max(0.0, overDb);
        }
    }
    else
    {
        double slope = 1.0 - (1.0 / safeRatio);

        // FET "All-Buttons" high-ratio inflection when Ratio >= 12:1
        if (characterMode == 2 && safeRatio >= 12.0)
            slope = std::min(0.985, slope * 1.04);

        if (effectiveKnee <= 0.01 || overDb >= halfKnee)
        {
            targetReductionDb = slope * std::max(0.0, overDb);
        }
        else
        {
            const double x = overDb + halfKnee;
            targetReductionDb = slope * (x * x) / (2.0 * effectiveKnee);
        }
    }

    // Smooth Range (Max GR) ceiling when Range < 35.9 dB
    if (rangeDb < 35.9)
    {
        const double safeRange = std::max(0.0, rangeDb);
        if (safeRange <= 0.001)
            return 0.0;
        // Soft hyperbolic ceiling so hitting Range never creates a hard kink
        const double ratioToRange = targetReductionDb / safeRange;
        targetReductionDb = safeRange * std::tanh(ratioToRange);
    }

    return std::max(0.0, targetReductionDb);
}

void NCompProcessor::copyHistory(std::array<float, kHistorySize>& grOut,
                                 std::array<float, kHistorySize>& inOut,
                                 int& writePosOut) const noexcept
{
    writePosOut = historyWriteIndex.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
    {
        grOut[static_cast<size_t>(i)] = historyGrDb[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        inOut[static_cast<size_t>(i)] = historyInDb[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    }
}

void NCompProcessor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    paramsCache.link.bind(state, params::link, 0.0f);
    paramsCache.input1.bind(state, params::input1, 0.0f);
    paramsCache.input2.bind(state, params::input2, 0.0f);
    paramsCache.output1.bind(state, params::output1, 0.0f);
    paramsCache.output2.bind(state, params::output2, 0.0f);
    paramsCache.threshold1.bind(state, params::threshold1, 0.0f);
    paramsCache.threshold2.bind(state, params::threshold2, 0.0f);
    paramsCache.ratio1.bind(state, params::ratio1, 2.0f);
    paramsCache.ratio2.bind(state, params::ratio2, 2.0f);
    paramsCache.attack1.bind(state, params::attack1, 30.0f);
    paramsCache.attack2.bind(state, params::attack2, 30.0f);
    paramsCache.release1.bind(state, params::release1, 200.0f);
    paramsCache.release2.bind(state, params::release2, 200.0f);
    paramsCache.mix.bind(state, params::mix, 100.0f);
    paramsCache.character.bind(state, params::character, 0.0f);
    paramsCache.linkAmount.bind(state, params::linkAmount, 100.0f);
    paramsCache.sidechainHpf.bind(state, params::sidechainHpf, 80.0f);
    paramsCache.sidechainLpf.bind(state, params::sidechainLpf, 20000.0f);
    paramsCache.sidechainTilt.bind(state, params::sidechainTilt, 0.0f);
    paramsCache.sidechainFocus.bind(state, params::sidechainFocus, 0.0f);
    paramsCache.sidechainFocusFreq.bind(state, params::sidechainFocusFreq, 2500.0f);
    paramsCache.knee.bind(state, params::knee, 6.0f);
    paramsCache.range.bind(state, params::range, 36.0f);
    tubeParams.bind(state, params::kTube);
    paramsCache.drive.bind(state, params::drive, 20.0f);
    paramsCache.lookahead.bind(state, params::lookahead, 0.3f);
    paramsCache.oversampling.bind(state, params::oversampling, 1.0f);
    paramsCache.mslr.bind(state, params::mslr, 0.0f);
    paramsCache.sidechain.bind(state, params::sidechain, 0.0f);
    paramsCache.sidechainListen.bind(state, params::sidechainListen, 0.0f);
    paramsCache.power.bind(state, params::power, 0.0f);
    paramsCache.autoGain.bind(state, params::autoGain, 0.0f);
    paramsCache.autoRelease.bind(state, params::autoRelease, 1.0f);
    paramsCache.delta.bind(state, params::delta, 0.0f);
    paramsCache.softClip.bind(state, params::softClip, 0.0f);
    paramsCache.meterMode.bind(state, params::meterMode, 0.0f);
    boundState = &state;
}

void NCompProcessor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(spec.sampleRate, 1.0);
    preparedMaxBlockSize = juce::jmax(1, static_cast<int>(spec.maximumBlockSize));

    overSampler.prepare(preparedMaxBlockSize);
    prepareParallelDelay(overSampler.getMaxLatencySamples());
    setActiveParallelDelaySamples(overSampler.getLatencySamples(activeOsMode));
    prepareLookahead(sampleRate);
    ensureScratchCapacity(preparedMaxBlockSize);

    comp1.initRuntime();
    comp2.initRuntime();
    comp1.setSampleRate(sampleRate);
    comp2.setSampleRate(sampleRate);
    comp1.setDetectorHighPass(80.0);
    comp2.setDetectorHighPass(80.0);
    comp1.setDetectorLowPass(20000.0);
    comp2.setDetectorLowPass(20000.0);
    comp1.setDetectorTilt(0.0);
    comp2.setDetectorTilt(0.0);
    comp1.setDetectorFocus(0.0);
    comp2.setDetectorFocus(0.0);
    comp1.setDetectorFocusFreq(2500.0);
    comp2.setDetectorFocusFreq(2500.0);
    comp1.setAutoRelease(true);
    comp2.setAutoRelease(true);

    detectorMonitorL.setSampleRate(sampleRate);
    detectorMonitorR.setSampleRate(sampleRate);
    detectorMonitorL.setHighPass(80.0);
    detectorMonitorR.setHighPass(80.0);
    detectorMonitorL.setLowPass(20000.0);
    detectorMonitorR.setLowPass(20000.0);
    detectorMonitorL.setTilt(0.0);
    detectorMonitorR.setTilt(0.0);
    detectorMonitorL.setFocus(0.0);
    detectorMonitorR.setFocus(0.0);
    detectorMonitorL.setFocusFreq(2500.0);
    detectorMonitorR.setFocusFreq(2500.0);
    detectorMonitorL.reset();
    detectorMonitorR.reset();

    kWeightRefL.setSampleRate(sampleRate);
    kWeightRefR.setSampleRate(sampleRate);
    kWeightProcL.setSampleRate(sampleRate);
    kWeightProcR.setSampleRate(sampleRate);
    kWeightRefL.reset();
    kWeightRefR.reset();
    kWeightProcL.reset();
    kWeightProcR.reset();

    prepareSidechainListenMonitor(sampleRate);
    prepareAutoGainTracking(sampleRate);

    tubeStage.prepare(sampleRate * overSampler.getOversamplingFactor(activeOsMode));
    analogStage.setSampleRate(sampleRate * static_cast<double>(overSampler.getOversamplingFactor(activeOsMode)));
    analogStage.reset();
    softClipper.reset();
    overSampler.reset();
    resetParameterSmoothers();

    msCrossfadeTotalSamples = std::max(1, static_cast<int>(std::lround(sampleRate * modeCrossfadeSeconds)));
    msCrossfadeSamplesRemaining = 0;

    vuAttackCoef = std::exp(-1000.0 / (12.0 * sampleRate));
    vuReleaseCoef = std::exp(-1000.0 / (220.0 * sampleRate));
    vuGrStateL = vuGrStateR = 0.0;
    vuInStateL = vuInStateR = 0.0;
    vuOutStateL = vuOutStateR = 0.0;

    historySamplesPerPoint = std::max(1, static_cast<int>(std::lround(sampleRate / 60.0)));
    historySampleCounter = 0;
    historyAccumGrDb = 0.0;
    historyAccumInLin = 0.0;
    historyWriteIndex.store(0, std::memory_order_relaxed);
    for (int i = 0; i < kHistorySize; ++i)
    {
        historyGrDb[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        historyInDb[static_cast<size_t>(i)].store(-60.0f, std::memory_order_relaxed);
    }

    modeStateInitialised = false;
    wasMsMode = false;
    wasSidechainListening = false;
    wasSoftClipActive = false;
}

void NCompProcessor::reset() noexcept
{
    resetLookahead();
    resetParallelDelay();
    comp1.initRuntime();
    comp2.initRuntime();
    tubeStage.reset();
    parameterSmoothersReady = false;
    analogStage.reset();
    softClipper.reset();
    overSampler.reset();
    detectorMonitorL.reset();
    detectorMonitorR.reset();
    kWeightRefL.reset();
    kWeightRefR.reset();
    kWeightProcL.reset();
    kWeightProcR.reset();
    resetSidechainListenMonitor();
    resetAutoGainTracking();
    modeStateInitialised = false;
    wasMsMode = false;
    wasSidechainListening = false;
    wasSoftClipActive = false;
    msCrossfadeSamplesRemaining = 0;
    vuGrStateL = vuGrStateR = 0.0;
    vuInStateL = vuInStateR = 0.0;
    vuOutStateL = vuOutStateR = 0.0;
}

double NCompProcessor::dbToLin(double db) noexcept
{
    static constexpr double dbToLog = 0.11512925464970228420089957273422;
    return std::exp(db * dbToLog);
}

double NCompProcessor::linToDb(double lin) noexcept
{
    static constexpr double logToDb = 8.6858896380650365530225783783321;
    return std::log(lin) * logToDb;
}

double NCompProcessor::getParamValue(juce::AudioProcessorValueTreeState& state, const char* id, double fallback) noexcept
{
    if (auto* ptr = state.getRawParameterValue(id))
        return static_cast<double>(ptr->load());
    return fallback;
}

void NCompProcessor::prepareLookahead(double sr)
{
    const double safeSr = std::max(sr, 1.0);
    maxLookaheadSamples = std::max(1, static_cast<int>(std::ceil(safeSr * maxLookaheadMs * 0.001)));
    currentLookaheadSamples = std::max(0, static_cast<int>(std::lround(safeSr * 0.3 * 0.001)));
    prevLookaheadSamples = currentLookaheadSamples;
    lookaheadCrossfadeTotal = std::max(1, static_cast<int>(std::lround(safeSr * 0.010))); // ~10 ms crossfade
    lookaheadCrossfadeRemaining = 0;

    const int size = maxLookaheadSamples + 2;
    lookaheadL.assign(static_cast<size_t>(size), 0.0);
    lookaheadR.assign(static_cast<size_t>(size), 0.0);
    lookaheadWritePos = 0;

    laGainHistL.assign(static_cast<size_t>(size), 0.0);
    laGainHistR.assign(static_cast<size_t>(size), 0.0);
    laWindow.assign(static_cast<size_t>(size), 0.0);
    laGainWritePos = 0;
    rebuildLookaheadWindow(currentLookaheadSamples);
}

void NCompProcessor::rebuildLookaheadWindow(int windowLen) noexcept
{
    const int cap = static_cast<int>(laWindow.size());
    const int len = juce::jlimit(1, juce::jmax(1, cap - 1), windowLen);
    laWindowLen = len;
    if (len <= 1)
    {
        if (!laWindow.empty())
            laWindow[0] = 1.0;
        return;
    }

    // Raised-cosine (Hann) FIR kernel normalized to unity DC gain
    double sum = 0.0;
    for (int k = 0; k < len; ++k)
    {
        const double phase = static_cast<double>(k + 1) / static_cast<double>(len + 1);
        const double w = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * phase);
        laWindow[static_cast<size_t>(k)] = w;
        sum += w;
    }
    const double invSum = (sum > 1.0e-12) ? (1.0 / sum) : (1.0 / static_cast<double>(len));
    for (int k = 0; k < len; ++k)
        laWindow[static_cast<size_t>(k)] *= invSum;
}

void NCompProcessor::processLookaheadGainWindow(double inDbL, double inDbR, double& outDbL, double& outDbR) noexcept
{
    const int bufSize = static_cast<int>(laGainHistL.size());
    if (laWindowLen <= 1 || bufSize <= 1)
    {
        outDbL = inDbL;
        outDbR = inDbR;
        return;
    }

    laGainHistL[static_cast<size_t>(laGainWritePos)] = inDbL;
    laGainHistR[static_cast<size_t>(laGainWritePos)] = inDbR;

    double accL = 0.0;
    double accR = 0.0;
    int idx = laGainWritePos;
    for (int k = 0; k < laWindowLen; ++k)
    {
        const double w = laWindow[static_cast<size_t>(k)];
        accL += w * laGainHistL[static_cast<size_t>(idx)];
        accR += w * laGainHistR[static_cast<size_t>(idx)];
        if (--idx < 0)
            idx = bufSize - 1;
    }

    if (++laGainWritePos >= bufSize)
        laGainWritePos = 0;

    outDbL = accL;
    outDbR = accR;
}

void NCompProcessor::setActiveLookaheadSamples(int samples) noexcept
{
    const int clamped = juce::jlimit(0, maxLookaheadSamples, samples);
    if (clamped != currentLookaheadSamples)
    {
        prevLookaheadSamples = currentLookaheadSamples;
        currentLookaheadSamples = clamped;
        lookaheadCrossfadeRemaining = lookaheadCrossfadeTotal;
        rebuildLookaheadWindow(currentLookaheadSamples);
    }
}

void NCompProcessor::resetLookahead() noexcept
{
    std::fill(lookaheadL.begin(), lookaheadL.end(), 0.0);
    std::fill(lookaheadR.begin(), lookaheadR.end(), 0.0);
    std::fill(laGainHistL.begin(), laGainHistL.end(), 0.0);
    std::fill(laGainHistR.begin(), laGainHistR.end(), 0.0);
    lookaheadWritePos = 0;
    laGainWritePos = 0;
    prevLookaheadSamples = currentLookaheadSamples;
    lookaheadCrossfadeRemaining = 0;
}

void NCompProcessor::prepareParallelDelay(int maxLatencySamples)
{
    maxParallelDelaySamples = juce::jmax(0, maxLatencySamples);
    currentOversamplerLatencySamples = juce::jlimit(0, maxParallelDelaySamples, currentOversamplerLatencySamples);

    const int size = maxParallelDelaySamples + 2;
    parallelDelayL.assign(static_cast<size_t>(size), 0.0);
    parallelDelayR.assign(static_cast<size_t>(size), 0.0);
    rawBypassDelayL.assign(static_cast<size_t>(size), 0.0);
    rawBypassDelayR.assign(static_cast<size_t>(size), 0.0);
    parallelDelayWritePos = 0;
    rawBypassDelayWritePos = 0;
}

void NCompProcessor::setActiveParallelDelaySamples(int latencySamples) noexcept
{
    currentOversamplerLatencySamples = juce::jlimit(0, maxParallelDelaySamples, latencySamples);
}

void NCompProcessor::resetParallelDelay() noexcept
{
    std::fill(parallelDelayL.begin(), parallelDelayL.end(), 0.0);
    std::fill(parallelDelayR.begin(), parallelDelayR.end(), 0.0);
    std::fill(rawBypassDelayL.begin(), rawBypassDelayL.end(), 0.0);
    std::fill(rawBypassDelayR.begin(), rawBypassDelayR.end(), 0.0);
    parallelDelayWritePos = 0;
    rawBypassDelayWritePos = 0;
}

void NCompProcessor::processParallelDelaySample(double inL, double inR, double& outL, double& outR) noexcept
{
    const int size = static_cast<int>(parallelDelayL.size());
    if (size <= 1 || currentOversamplerLatencySamples <= 0)
    {
        outL = inL;
        outR = inR;
        return;
    }

    parallelDelayL[static_cast<size_t>(parallelDelayWritePos)] = inL;
    parallelDelayR[static_cast<size_t>(parallelDelayWritePos)] = inR;

    int readPos = parallelDelayWritePos - currentOversamplerLatencySamples;
    if (readPos < 0)
        readPos += size;

    outL = parallelDelayL[static_cast<size_t>(readPos)];
    outR = parallelDelayR[static_cast<size_t>(readPos)];

    ++parallelDelayWritePos;
    if (parallelDelayWritePos >= size)
        parallelDelayWritePos = 0;
}

void NCompProcessor::processRawBypassDelaySample(double inL, double inR, double& outL, double& outR) noexcept
{
    const int size = static_cast<int>(rawBypassDelayL.size());
    if (size <= 1 || currentOversamplerLatencySamples <= 0)
    {
        outL = inL;
        outR = inR;
        return;
    }

    rawBypassDelayL[static_cast<size_t>(rawBypassDelayWritePos)] = inL;
    rawBypassDelayR[static_cast<size_t>(rawBypassDelayWritePos)] = inR;

    int readPos = rawBypassDelayWritePos - currentOversamplerLatencySamples;
    if (readPos < 0)
        readPos += size;

    outL = rawBypassDelayL[static_cast<size_t>(readPos)];
    outR = rawBypassDelayR[static_cast<size_t>(readPos)];

    ++rawBypassDelayWritePos;
    if (rawBypassDelayWritePos >= size)
        rawBypassDelayWritePos = 0;
}

void NCompProcessor::ensureScratchCapacity(int numSamples)
{
    const auto required = static_cast<size_t>(juce::jmax(0, numSamples));
    auto ensure = [required](std::vector<double>& vec)
    {
        if (vec.size() < required)
            vec.resize(required);
    };

    ensure(delayedBlockL);
    ensure(delayedBlockR);
    ensure(dryBlendBlockL);
    ensure(dryBlendBlockR);
    ensure(alignedDryBlockL);
    ensure(alignedDryBlockR);
    ensure(alignedRawBypassBlockL);
    ensure(alignedRawBypassBlockR);
    ensure(wetInputBlockL);
    ensure(wetInputBlockR);
    ensure(saturatedBlockL);
    ensure(saturatedBlockR);
    ensure(driveAmountBlock);
    ensure(mixBlock);
    ensure(outputGainBlockL);
    ensure(outputGainBlockR);
    ensure(postGainBlockL);
    ensure(postGainBlockR);
    ensure(autoGainBlendBlock);
    ensure(compGainBlockL);
    ensure(compGainBlockR);
}

void NCompProcessor::resetParameterSmoothers() noexcept
{
    auto resetSmoother = [this](SmoothedValue& smoother)
    {
        smoother.reset(sampleRate, automationSmoothingSeconds);
    };

    resetSmoother(inputDbSmoothedL);
    resetSmoother(inputDbSmoothedR);
    resetSmoother(outputDbSmoothedL);
    resetSmoother(outputDbSmoothedR);
    resetSmoother(thresholdDbSmoothedL);
    resetSmoother(thresholdDbSmoothedR);
    resetSmoother(mixSmoothed);
    resetSmoother(autoGainBlendSmoothed);
    resetSmoother(linkAmountSmoothed);
    resetSmoother(bypassBlendSmoothed);
    resetSmoother(deltaBlendSmoothed);
    resetSmoother(driveSmoothed);
    resetSmoother(dynamicsMix);
    parameterSmoothersReady = false;
}

void NCompProcessor::prepareSidechainListenMonitor(double sr) noexcept
{
    const double safeSr = std::max(sr, 1.0);
    sidechainListenTrimLin = dbToLin(sidechainListenOutputTrimDb);
    sidechainListenAttackCoef = std::exp(-1000.0 / (sidechainListenAttackMs * safeSr));
    sidechainListenReleaseCoef = std::exp(-1000.0 / (sidechainListenReleaseMs * safeSr));
    resetSidechainListenMonitor();
}

void NCompProcessor::resetSidechainListenMonitor() noexcept
{
    sidechainListenGainLin = 1.0;
}

double NCompProcessor::applySidechainListenSafetyGain(double left, double right) noexcept
{
    const double trimmedPeak = std::max(std::fabs(left), std::fabs(right)) * sidechainListenTrimLin;
    double targetGain = 1.0;

    if (trimmedPeak > sidechainListenHeadroomLin)
        targetGain = sidechainListenHeadroomLin / trimmedPeak;

    const double followCoef = targetGain < sidechainListenGainLin ? sidechainListenAttackCoef
                                                                  : sidechainListenReleaseCoef;
    sidechainListenGainLin = targetGain + followCoef * (sidechainListenGainLin - targetGain);
    return sidechainListenTrimLin * sidechainListenGainLin;
}

void NCompProcessor::prepareAutoGainTracking(double sr) noexcept
{
    const double safeSr = std::max(sr, 1.0);
    autoGainReferenceAverage.setSampleRate(safeSr);
    autoGainProcessedAverage.setSampleRate(safeSr);
    autoGainMinCompensationLin = dbToLin(autoGainMinCompensationDb);
    autoGainMaxCompensationLin = dbToLin(autoGainMaxCompensationDb);
    autoGainMinResidualCompensationLin = dbToLin(autoGainMinResidualCompensationDb);
    autoGainMaxResidualCompensationLin = dbToLin(autoGainMaxResidualCompensationDb);
    updateAutoGainTiming(autoGainNeutralAttackMs,
                         autoGainNeutralAttackMs,
                         autoGainNeutralReleaseMs,
                         autoGainNeutralReleaseMs,
                         1.0,
                         false);
    resetAutoGainTracking();
}

void NCompProcessor::updateAutoGainTiming(double attackL, double attackR, double releaseL, double releaseR, double mix, bool transparentMode) noexcept
{
    const double dynamicsWeight = juce::jlimit(0.35, 1.0, 0.35 + 0.65 * mix);
    const double fastestAttackMs = std::max(0.1, juce::jmin(attackL, attackR));
    const double slowestReleaseMs = std::max(1.0, juce::jmax(releaseL, releaseR));
    const double effectiveAttackMs = lerp(autoGainNeutralAttackMs, fastestAttackMs, dynamicsWeight);
    const double effectiveReleaseMs = lerp(autoGainNeutralReleaseMs, slowestReleaseMs, dynamicsWeight);
    const double trackerAttackMs = juce::jlimit(autoGainMinTrackerAttackMs,
                                                autoGainMaxTrackerAttackMs,
                                                transparentMode ? std::max(45.0, effectiveAttackMs * 0.8) : effectiveAttackMs * 0.4);
    const double trackerReleaseMs = juce::jlimit(autoGainMinTrackerReleaseMs,
                                                 autoGainMaxTrackerReleaseMs,
                                                 transparentMode ? std::max(600.0, effectiveReleaseMs * 0.8) : (effectiveReleaseMs * 0.32 + effectiveAttackMs * 0.18));
    const double followAttackMs = juce::jlimit(autoGainMinFollowAttackMs,
                                               autoGainMaxFollowAttackMs,
                                               transparentMode ? std::max(80.0, effectiveAttackMs * 1.4) : effectiveAttackMs * 0.9);
    const double followReleaseMs = juce::jlimit(autoGainMinFollowReleaseMs,
                                                autoGainMaxFollowReleaseMs,
                                                transparentMode ? std::max(700.0, effectiveReleaseMs * 0.9) : (effectiveReleaseMs * 0.48 + effectiveAttackMs * 0.28));
    const double safeSr = std::max(sampleRate, 1.0);

    autoGainReferenceAverage.setAttack(trackerAttackMs);
    autoGainReferenceAverage.setRelease(trackerReleaseMs);
    autoGainProcessedAverage.setAttack(trackerAttackMs);
    autoGainProcessedAverage.setRelease(trackerReleaseMs);
    autoGainAttackCoef = std::exp(-1000.0 / (followAttackMs * safeSr));
    autoGainReleaseCoef = std::exp(-1000.0 / (followReleaseMs * safeSr));
}

void NCompProcessor::resetAutoGainTracking() noexcept
{
    autoGainReferencePowerState = 0.0;
    autoGainProcessedPowerState = 0.0;
    autoGainCompensationLin = 1.0;
    autoGainResidualCompensationLin = 1.0;
}

double NCompProcessor::updateAutoGainCompensation(double referenceL,
                                                  double referenceR,
                                                  double processedL,
                                                  double processedR,
                                                  double guideCompensationLin) noexcept
{
    const double wRefL = kWeightRefL.processSample(referenceL);
    const double wRefR = kWeightRefR.processSample(referenceR);
    const double wProcL = kWeightProcL.processSample(processedL);
    const double wProcR = kWeightProcR.processSample(processedR);

    const double referencePower = 0.5 * (wRefL * wRefL + wRefR * wRefR);
    const double processedPower = 0.5 * (wProcL * wProcL + wProcR * wProcR);
    const double guidedProcessedPower = processedPower * guideCompensationLin * guideCompensationLin;

    autoGainReferenceAverage.run(referencePower, autoGainReferencePowerState);
    autoGainProcessedAverage.run(guidedProcessedPower, autoGainProcessedPowerState);

    double residualTargetLin = 1.0;
    if (autoGainReferencePowerState > autoGainSilencePower || autoGainProcessedPowerState > autoGainSilencePower)
    {
        residualTargetLin = std::sqrt((autoGainReferencePowerState + autoGainFloorPower)
                                    / std::max(autoGainProcessedPowerState, autoGainFloorPower));
    }

    residualTargetLin = juce::jlimit(autoGainMinResidualCompensationLin,
                                     autoGainMaxResidualCompensationLin,
                                     residualTargetLin);

    const double followCoef = residualTargetLin > autoGainResidualCompensationLin ? autoGainAttackCoef
                                                                                   : autoGainReleaseCoef;
    autoGainResidualCompensationLin = residualTargetLin
                                    + followCoef * (autoGainResidualCompensationLin - residualTargetLin);
    autoGainCompensationLin = juce::jlimit(autoGainMinCompensationLin,
                                           autoGainMaxCompensationLin,
                                           guideCompensationLin * autoGainResidualCompensationLin);
    return autoGainCompensationLin;
}

//==============================================================================
// KWeightFilter (ITU-R BS.1770-4 perceptual loudness weighting)
//==============================================================================
void NCompProcessor::KWeightFilter::setSampleRate(double sr) noexcept
{
    sampleRate = std::max(sr, 1000.0);

    // Stage 1: +4 dB High-Shelf at 1681.97 Hz, Q = 0.7071
    {
        const double fc = std::min(1681.974450955533, sampleRate * 0.45);
        const double A = std::pow(10.0, 4.0 / 40.0);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sampleRate;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        const double alpha = sinW0 / (2.0 * 0.7071067811865476);
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

        const double a0 = (A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha;
        b0s = (A * ((A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha)) / a0;
        b1s = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0)) / a0;
        b2s = (A * ((A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha)) / a0;
        a1s = (2.0 * ((A - 1.0) - (A + 1.0) * cosW0)) / a0;
        a2s = ((A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha) / a0;
    }

    // Stage 2: 2nd-order High-Pass at 38.135 Hz, Q = 0.5003
    {
        const double fc = std::min(38.13547087602444, sampleRate * 0.45);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sampleRate;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        const double alpha = sinW0 / (2.0 * 0.5003270373238773);

        const double a0 = 1.0 + alpha;
        b0h = ((1.0 + cosW0) * 0.5) / a0;
        b1h = (-(1.0 + cosW0)) / a0;
        b2h = ((1.0 + cosW0) * 0.5) / a0;
        a1h = (-2.0 * cosW0) / a0;
        a2h = (1.0 - alpha) / a0;
    }
}

void NCompProcessor::KWeightFilter::reset() noexcept
{
    s1z1 = s1z2 = 0.0;
    s2z1 = s2z2 = 0.0;
}

double NCompProcessor::KWeightFilter::processSample(double in) noexcept
{
    const double y1 = b0s * in + s1z1;
    s1z1 = b1s * in - a1s * y1 + s1z2;
    s1z2 = b2s * in - a2s * y1;

    const double y2 = b0h * y1 + s2z1;
    s2z1 = b1h * y1 - a1h * y2 + s2z2;
    s2z2 = b2h * y1 - a2h * y2;

    return y2;
}

//==============================================================================
// EnvelopeDetector
//==============================================================================
NCompProcessor::EnvelopeDetector::EnvelopeDetector(double msIn, double sr)
    : sampleRate(sr), ms(msIn)
{
    updateCoef();
}

void NCompProcessor::EnvelopeDetector::setTc(double msIn)
{
    const double clamped = std::max(msIn, 0.0001);
    if (std::abs(clamped - ms) < 1.0e-12)
        return;

    ms = clamped;
    updateCoef();
}

void NCompProcessor::EnvelopeDetector::setSampleRate(double sr)
{
    const double clamped = std::max(sr, 1.0);
    if (std::abs(clamped - sampleRate) < 1.0e-12)
        return;

    sampleRate = clamped;
    updateCoef();
}

void NCompProcessor::EnvelopeDetector::run(double in, double& state) const noexcept
{
    state = in + coef * (state - in);
}

void NCompProcessor::EnvelopeDetector::updateCoef() noexcept
{
    coef = std::exp(-1000.0 / (ms * sampleRate));
}

//==============================================================================
// DetectorEq (2nd-order 12 dB/oct SVF HPF + Tilt + 2.5 kHz Focus Bell)
//==============================================================================
void NCompProcessor::DetectorEq::setSampleRate(double sr) noexcept
{
    const double clamped = std::max(sr, 1.0);
    if (std::abs(clamped - sampleRate) < 1.0e-12)
        return;

    sampleRate = clamped;
    updateCoefficients();
}

void NCompProcessor::DetectorEq::setHighPass(double hz) noexcept
{
    const double clamped = juce::jlimit(20.0, 350.0, hz);
    if (std::abs(clamped - highPassHz) < 1.0e-12)
        return;

    highPassHz = clamped;
    updateCoefficients();
}

void NCompProcessor::DetectorEq::setLowPass(double hz) noexcept
{
    const double clamped = juce::jlimit(1000.0, 20000.0, hz);
    if (std::abs(clamped - lowPassHz) < 1.0e-12)
        return;

    lowPassHz = clamped;
    updateCoefficients();
}

void NCompProcessor::DetectorEq::setTilt(double db) noexcept
{
    const double clamped = juce::jlimit(-6.0, 6.0, db);
    if (std::abs(clamped - tiltDb) < 1.0e-12)
        return;

    tiltDb = clamped;
    updateCoefficients();
}

void NCompProcessor::DetectorEq::setFocus(double db) noexcept
{
    const double clamped = juce::jlimit(-6.0, 6.0, db);
    if (std::abs(clamped - focusDb) < 1.0e-12)
        return;

    focusDb = clamped;
    updateCoefficients();
}

void NCompProcessor::DetectorEq::setFocusFreq(double hz) noexcept
{
    const double clamped = juce::jlimit(200.0, 10000.0, hz);
    if (std::abs(clamped - focusCenterHz) < 1.0e-12)
        return;

    focusCenterHz = clamped;
    updateCoefficients();
}

void NCompProcessor::DetectorEq::reset() noexcept
{
    hpfIc1 = hpfIc2 = 0.0;
    lpfIc1 = lpfIc2 = 0.0;
    tiltState = 0.0;
    fZ1 = fZ2 = 0.0;
    updateCoefficients();
}

double NCompProcessor::DetectorEq::processSample(double in) noexcept
{
    double sig = in;

    // 12 dB/oct TPT SVF High-Pass Filter
    if (!hpfBypassed)
    {
        const double v3 = sig - hpfIc2;
        const double v1 = hpfA1 * hpfIc1 + hpfA2 * v3;
        const double v2 = hpfIc2 + hpfA2 * hpfIc1 + hpfA3 * v3;
        hpfIc1 = 2.0 * v1 - hpfIc1;
        hpfIc2 = 2.0 * v2 - hpfIc2;
        sig = sig - hpfK * v1 - v2;
    }

    // 12 dB/oct TPT SVF Low-Pass Filter
    if (!lpfBypassed)
    {
        const double v3 = sig - lpfIc2;
        const double v1 = lpfA1 * lpfIc1 + lpfA2 * v3;
        const double v2 = lpfIc2 + lpfA2 * lpfIc1 + lpfA3 * v3;
        lpfIc1 = 2.0 * v1 - lpfIc1;
        lpfIc2 = 2.0 * v2 - lpfIc2;
        sig = v2;
    }

    // Tilt EQ around 1.2 kHz
    if (std::fabs(tiltDb) > 0.005)
    {
        tiltState += tiltCoef * (sig - tiltState);
        const double lowBand = tiltState;
        const double highBand = sig - lowBand;
        sig = lowBand * lowBandGain + highBand * highBandGain;
    }

    // Sweepable Mid/Presence Focus Bell (200 Hz - 10 kHz)
    if (!focusBypassed)
    {
        const double y = fB0 * sig + fZ1;
        fZ1 = fB1 * sig - fA1 * y + fZ2;
        fZ2 = fB2 * sig - fA2 * y;
        sig = y;
    }

    return sig;
}

void NCompProcessor::DetectorEq::updateCoefficients() noexcept
{
    const double safeSr = std::max(sampleRate, 1000.0);
    hpfBypassed = (highPassHz <= 20.5);

    if (!hpfBypassed)
    {
        const double fc = juce::jlimit(20.0, safeSr * 0.42, highPassHz);
        hpfG = std::tan(juce::MathConstants<double>::pi * fc / safeSr);
        hpfK = 1.4142135623730951; // Butterworth Q = 0.7071
        hpfA1 = 1.0 / (1.0 + hpfG * (hpfG + hpfK));
        hpfA2 = hpfG * hpfA1;
        hpfA3 = hpfG * hpfA2;
    }

    lpfBypassed = (lowPassHz >= 19950.0);
    if (!lpfBypassed)
    {
        const double fc = juce::jlimit(1000.0, safeSr * 0.45, lowPassHz);
        lpfG = std::tan(juce::MathConstants<double>::pi * fc / safeSr);
        lpfK = 1.4142135623730951; // Butterworth Q = 0.7071
        lpfA1 = 1.0 / (1.0 + lpfG * (lpfG + lpfK));
        lpfA2 = lpfG * lpfA1;
        lpfA3 = lpfG * lpfA2;
    }

    const double tiltPivot = juce::jlimit(200.0, safeSr * 0.42, tiltPivotHz);
    tiltCoef = 1.0 - std::exp((-2.0 * juce::MathConstants<double>::pi * tiltPivot) / safeSr);
    const double halfTiltDb = tiltDb * 0.5;
    lowBandGain = NCompProcessor::dbToLin(-halfTiltDb);
    highBandGain = NCompProcessor::dbToLin(halfTiltDb);

    focusBypassed = (std::fabs(focusDb) <= 0.01);
    if (!focusBypassed)
    {
        const double fc = juce::jlimit(200.0, safeSr * 0.42, focusCenterHz);
        const double A = std::pow(10.0, focusDb / 40.0);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / safeSr;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        const double alpha = sinW0 / (2.0 * 0.85);
        const double a0 = 1.0 + alpha / A;
        fB0 = (1.0 + alpha * A) / a0;
        fB1 = (-2.0 * cosW0) / a0;
        fB2 = (1.0 - alpha * A) / a0;
        fA1 = (-2.0 * cosW0) / a0;
        fA2 = (1.0 - alpha / A) / a0;
    }
}

//==============================================================================
// AttRelEnvelope
//==============================================================================
NCompProcessor::AttRelEnvelope::AttRelEnvelope(double attackMs, double releaseMs, double sr)
    : attack(attackMs, sr), release(releaseMs, sr)
{
}

void NCompProcessor::AttRelEnvelope::setAttack(double ms)
{
    attack.setTc(ms);
}

void NCompProcessor::AttRelEnvelope::setRelease(double ms)
{
    release.setTc(ms);
}

void NCompProcessor::AttRelEnvelope::setSampleRate(double sr)
{
    attack.setSampleRate(sr);
    release.setSampleRate(sr);
}

void NCompProcessor::AttRelEnvelope::run(double in, double& state) const noexcept
{
    if (in > state)
        attack.run(in, state);
    else
        release.run(in, state);
}

//==============================================================================
// SimpleComp (6 Genuine Circuit Topologies: FF / FB / Vari-Mu / T4B Opto / FET / Tube)
//==============================================================================
NCompProcessor::SimpleComp::SimpleComp()
{
    setSampleRate(44100.0);
    setCharacterMode(0);
    setAttack(30.0);
    setRelease(200.0);
    setThresh(0.0);
    setRatio(2.0);
    setKnee(6.0);
    setRange(36.0);
}

void NCompProcessor::SimpleComp::setCharacterMode(int modeIndex)
{
    const int clamped = juce::jlimit(0, 6, modeIndex);
    characterMode = clamped;
    usePerceptualKWeight = false;
    dualStageLeveler = false;
    sCurveMs = 0.0;

    switch (characterMode)
    {
        case 1: // VCA Glue: tight FF + 15% FB glue
            detectorPeakWeight = 0.38;
            feedbackBlend = 0.15;
            holdScale = 0.014;
            releaseFastScale = 0.24;
            releaseSlowScale = 1.05;
            fastRecoveryPortionBase = 0.72;
            optoMemoryWeight = 0.0;
            break;

        case 2: // FET Punch: 85% Feed-Back 1176 topology, peak-focused
            detectorPeakWeight = 0.84;
            feedbackBlend = 0.85;
            holdScale = 0.008;
            releaseFastScale = 0.16;
            releaseSlowScale = 0.72;
            fastRecoveryPortionBase = 0.82;
            optoMemoryWeight = 0.0;
            break;

        case 3: // OPTO Smooth: 90% Feed-Back + T4B photo-cell memory
            detectorPeakWeight = 0.10;
            feedbackBlend = 0.90;
            holdScale = 0.025;
            releaseFastScale = 0.22;
            releaseSlowScale = 1.55;
            fastRecoveryPortionBase = 0.56;
            optoMemoryWeight = 1.0;
            sCurveMs = 1.2;
            break;

        case 4: // Vari-Mu: 80% Feed-Back + progressive ratio curve
            detectorPeakWeight = 0.20;
            feedbackBlend = 0.80;
            holdScale = 0.032;
            releaseFastScale = 0.30;
            releaseSlowScale = 1.70;
            fastRecoveryPortionBase = 0.58;
            optoMemoryWeight = 0.25;
            sCurveMs = 1.5;
            break;

        case 5: // Tube: 55% Feed-Back warm hybrid
            detectorPeakWeight = 0.26;
            feedbackBlend = 0.55;
            holdScale = 0.024;
            releaseFastScale = 0.26;
            releaseSlowScale = 1.38;
            fastRecoveryPortionBase = 0.64;
            optoMemoryWeight = 0.15;
            sCurveMs = 0.8;
            break;

        case 6: // TRN: 6-Point Transparent 20dB Dual-Stage Leveler
            detectorPeakWeight = 0.08;
            feedbackBlend = 0.65;
            holdScale = 0.05;
            releaseFastScale = 0.25;
            releaseSlowScale = 2.20;
            fastRecoveryPortionBase = 0.45;
            optoMemoryWeight = 0.35;
            usePerceptualKWeight = true;
            dualStageLeveler = true;
            sCurveMs = 6.5; // 2nd-order critically damped S-curve envelope
            break;

        default: // STD: pure Feed-Forward mastering precision
            detectorPeakWeight = 0.24;
            feedbackBlend = 0.0;
            holdScale = 0.018;
            releaseFastScale = 0.28;
            releaseSlowScale = 1.32;
            fastRecoveryPortionBase = 0.68;
            optoMemoryWeight = 0.0;
            sCurveMs = 0.5;
            break;
    }

    detectorRmsWeight = 1.0 - detectorPeakWeight;
    updateTimingCoefficients();
}

void NCompProcessor::SimpleComp::setSampleRate(double sr)
{
    sampleRateHz = std::max(sr, 1.0);
    rmsAverage.setSampleRate(sampleRateHz);
    longRmsAverage.setSampleRate(sampleRateHz);
    detectorEq.setSampleRate(sampleRateHz);
    detectorKWeight.setSampleRate(sampleRateHz);
    recovery.prepare(sampleRateHz);
    optoMemoryAttackCoef = coefFromMs(120.0);
    optoMemoryReleaseCoef = coefFromMs(1850.0);
    antiZipperCoef = coefFromMs(0.06);
    lfLpfCoef = 1.0 - std::exp((-2.0 * juce::MathConstants<double>::pi * 160.0) / sampleRateHz);
    lfEnergySmoothCoef = coefFromMs(24.0);
    dynamicHoldMaxSamples = std::max(1, static_cast<int>(std::lround(sampleRateHz * 0.022))); // up to 22 ms dynamic LF hold
    updateTimingCoefficients();
}

void NCompProcessor::SimpleComp::setAttack(double ms)
{
    const double clamped = std::max(ms, 0.015);
    if (std::abs(clamped - attackMs) < 1.0e-12)
        return;

    attackMs = clamped;
    updateTimingCoefficients();
}

void NCompProcessor::SimpleComp::setRelease(double ms)
{
    const double clamped = std::max(ms, 2.0);
    if (std::abs(clamped - releaseMs) < 1.0e-12)
        return;

    releaseMs = clamped;
    updateTimingCoefficients();
}

void NCompProcessor::SimpleComp::setThresh(double db)
{
    threshDb = db;
}

void NCompProcessor::SimpleComp::setRatio(double ratioIn)
{
    ratio = std::max(ratioIn, 1.0);
}

void NCompProcessor::SimpleComp::setKnee(double kneeDbIn)
{
    kneeWidthDb = juce::jlimit(0.0, 24.0, kneeDbIn);
}

void NCompProcessor::SimpleComp::setRange(double rangeDbIn)
{
    rangeDb = juce::jlimit(0.0, 36.0, rangeDbIn);
}

void NCompProcessor::SimpleComp::setDetectorHighPass(double hz)
{
    detectorEq.setHighPass(hz);
}

void NCompProcessor::SimpleComp::setDetectorLowPass(double hz)
{
    detectorEq.setLowPass(hz);
}

void NCompProcessor::SimpleComp::setDetectorTilt(double db)
{
    detectorEq.setTilt(db);
}

void NCompProcessor::SimpleComp::setDetectorFocus(double db)
{
    detectorEq.setFocus(db);
}

void NCompProcessor::SimpleComp::setDetectorFocusFreq(double hz)
{
    detectorEq.setFocusFreq(hz);
}

void NCompProcessor::SimpleComp::setAutoRelease(bool enabled) noexcept
{
    autoReleaseEnabled = enabled;
}

void NCompProcessor::SimpleComp::updateTimingCoefficients() noexcept
{
    attackCoef = coefFromMs(attackMs);
    releaseManualCoef = coefFromMs(releaseMs);
    releaseFastMs = std::max(releaseMs * releaseFastScale, 2.5);
    releaseSlowMs = std::max(releaseMs * releaseSlowScale, 8.0);
    const double holdMs = dualStageLeveler
        ? juce::jlimit(10.0, 22.0, 12.0 + releaseMs * 0.01)
        : juce::jlimit(releaseHoldMinMs, releaseHoldMaxMs, releaseMs * holdScale);
    releaseHoldSamples = std::max(0, static_cast<int>(std::lround(sampleRateHz * holdMs * 0.001)));
    sCurveCoef = sCurveMs > 0.01 ? coefFromMs(sCurveMs) : 0.0;
}

void NCompProcessor::SimpleComp::initRuntime() noexcept
{
    envDb = 0.0;
    levelerEnvDb = 0.0;
    peakEnvDb = 0.0;
    sCurveStage1Db = 0.0;
    sCurveStage2Db = 0.0;
    rmsState = dcOffset;
    longRmsState = dcOffset;
    peakCatcherKeyLin = dcOffset;
    previousKeyLin = dcOffset;
    lfLpfState = 0.0;
    lfEnergyState = dcOffset;
    bbEnergyState = dcOffset;
    releaseProgramState = 0.5;
    recovery.charge = 0;
    optoMemoryState = 0.0;
    gainLin = 1.0;
    releaseHoldCounter = 0;
    releasePhasePending = false;
    releaseBoundaryDb = 0.0;
    detectorEq.reset();
    detectorKWeight.reset();
}

double NCompProcessor::SimpleComp::detectKeyLevel(double sideIn, bool allowFeedback) noexcept
{
    // True Feed-Back topology: detector listens to output-weighted signal when internal sidechain
    double keyInput = sideIn;
    if (allowFeedback && feedbackBlend > 0.001)
    {
        const double fbGain = lerp(1.0, std::sqrt(std::max(gainLin, 0.01)), feedbackBlend);
        keyInput *= fbGain;
    }

    double filtered = detectorEq.processSample(keyInput);
    // Point 3: Perceptual K-weighting in detector for Transparent mode
    if (usePerceptualKWeight)
        filtered = detectorKWeight.processSample(filtered);

    const double rect = std::fabs(filtered) + dcOffset;
    const double sq = rect * rect + dcOffset;
    rmsAverage.run(sq, rmsState);
    const double rms = std::sqrt(rmsState);

    // Track LF-to-broadband energy ratio for adaptive LF hold stability (reduces 50-120 Hz bass-ripple IMD)
    lfLpfState += lfLpfCoef * (filtered - lfLpfState);
    const double lfSq = lfLpfState * lfLpfState + dcOffset;
    lfEnergyState = lfSq + lfEnergySmoothCoef * (lfEnergyState - lfSq);
    bbEnergyState = sq + lfEnergySmoothCoef * (bbEnergyState - sq);

    if (dualStageLeveler)
    {
        longRmsAverage.run(sq, longRmsState);
        peakCatcherKeyLin = 0.65 * rect + 0.35 * rms;
    }

    double effPeakWeight = detectorPeakWeight;
    if (tubeMu && std::abs(tubeTran) > 0.01)
    {
        const double t = std::clamp(tubeTran * 0.01, -1.0, 1.0);
        effPeakWeight = t >= 0.0 ? detectorPeakWeight * (1.0 - 0.90 * t)
                                 : detectorPeakWeight + (-t) * (0.75 - detectorPeakWeight);
    }

    const double keyLin = dualStageLeveler
        ? std::sqrt(longRmsState)
        : (effPeakWeight * rect + (1.0 - effPeakWeight) * rms);

    // Program-dependent release intelligence (crest + sustain + transient rise)
    const double sustainRatio = juce::jlimit(0.0, 1.0, rms / std::max(rect, dcOffset));
    const double crestDb = NCompProcessor::linToDb(std::max(rect, dcOffset))
                         - NCompProcessor::linToDb(std::max(rms, dcOffset));
    const double crestNorm = juce::jlimit(0.0, 1.0, crestDb / 18.0);
    const double riseRatio = juce::jmax(0.0, (keyLin - previousKeyLin) / std::max(previousKeyLin, 1.0e-4));
    const double riseNorm = juce::jlimit(0.0, 1.0, riseRatio * 0.7);

    const double releaseTarget = juce::jlimit(0.0, 1.0,
                                              0.55 * sustainRatio
                                            + 0.25 * (1.0 - crestNorm)
                                            + 0.20 * (1.0 - riseNorm));
    releaseProgramState += 0.065 * (releaseTarget - releaseProgramState);
    previousKeyLin = keyLin;

    return keyLin;
}

double NCompProcessor::SimpleComp::applyGainFromKeyLevel(double& in, double keyLin) noexcept
{
    keyLin = std::max(keyLin, dcOffset);
    const double keyDb = NCompProcessor::linToDb(keyLin);

    if (dualStageLeveler)
    {
        //======================================================================
        // Point 1, 2, 4, 5: Dual-Stage Invisible 20dB Leveler + Peak Catcher
        //======================================================================
        // Stage 1: Slow Perceptual RMS Leveler (rides 75-85% of deep GR smoothly)
        const double targetLevelerDb = NCompProcessor::evaluateStaticReductionDb(
            keyDb, threshDb, ratio, std::max(kneeWidthDb, 18.0), rangeDb, characterMode);

        const double lvlAttackCoef = coefFromMs(std::max(attackMs, 42.0));
        // Crest-aware adaptive release when AUTO REL is ON; exact manual release when OFF
        const double lvlReleaseCoef = autoReleaseEnabled
            ? coefFromMs(juce::jlimit(350.0, 2400.0,
                                      std::max(releaseMs * 1.8, 550.0) * lerp(0.75, 1.75, releaseProgramState)))
            : releaseManualCoef;

        if (targetLevelerDb > levelerEnvDb + 1.0e-9)
        {
            levelerEnvDb = targetLevelerDb + lvlAttackCoef * (levelerEnvDb - targetLevelerDb);
            // Dynamic LF Hold (12-22 ms) prevents bass-wave modulation at 20 dB GR
            releaseHoldCounter = autoReleaseEnabled ? std::min(dynamicHoldMaxSamples, releaseHoldSamples) : 0;
        }
        else if (targetLevelerDb < levelerEnvDb - 1.0e-9)
        {
            if (releaseHoldCounter > 0)
                --releaseHoldCounter;
            else
                levelerEnvDb = targetLevelerDb + lvlReleaseCoef * (levelerEnvDb - targetLevelerDb);
        }

        // Stage 2: Fast Lookahead Peak Catcher (tames residual transient spikes cleanly, max 6 dB)
        const double residualPeakDb = NCompProcessor::linToDb(std::max(peakCatcherKeyLin, dcOffset)) - levelerEnvDb;
        const double targetPeakDb = NCompProcessor::evaluateStaticReductionDb(
            residualPeakDb, threshDb + 3.0, std::max(ratio, 4.0), 6.0, 6.0, 0);

        const double pkAttackCoef = coefFromMs(std::min(attackMs, 2.2));
        const double pkReleaseCoef = coefFromMs(juce::jlimit(35.0, 95.0, releaseMs * 0.25));
        if (targetPeakDb > peakEnvDb)
            peakEnvDb = targetPeakDb + pkAttackCoef * (peakEnvDb - targetPeakDb);
        else
            peakEnvDb = targetPeakDb + pkReleaseCoef * (peakEnvDb - targetPeakDb);

        double combinedDb = levelerEnvDb + peakEnvDb;
        if (rangeDb < 35.9 && rangeDb > 0.001)
            combinedDb = rangeDb * std::tanh(combinedDb / rangeDb);

        // Point 2: 2nd-order critically damped S-curve envelope filter (eliminates Attack->Release kink IMD)
        sCurveStage1Db = combinedDb + sCurveCoef * (sCurveStage1Db - combinedDb);
        sCurveStage2Db = sCurveStage1Db + sCurveCoef * (sCurveStage2Db - sCurveStage1Db);
        envDb = std::max(0.0, sCurveStage2Db);
    }
    else
    {
        double targetReductionDb = NCompProcessor::evaluateStaticReductionDb(
            keyDb, threshDb, ratio, kneeWidthDb, rangeDb, characterMode, tubeMu, tubeTran);
        if (tubeMu)
            targetReductionDb = std::min(rangeDb < 35.9 ? rangeDb : 120.0,
                                         recovery.process(targetReductionDb, autoReleaseEnabled));

        // Update T4B optical photo-cell illumination memory (OPTO / MU / TUBE)
        if (optoMemoryWeight > 0.001)
        {
            const double illumTarget = juce::jlimit(0.0, 1.0, envDb / 12.0);
            const double memCoef = (illumTarget > optoMemoryState) ? optoMemoryAttackCoef : optoMemoryReleaseCoef;
            optoMemoryState = illumTarget + memCoef * (optoMemoryState - illumTarget);
        }

        // Single-stage calibrated log-domain ballistics
        if (targetReductionDb > envDb + 1.0e-9)
        {
            envDb = targetReductionDb + attackCoef * (envDb - targetReductionDb);
            if (autoReleaseEnabled)
            {
                // Adaptive LF hold stability: extend hold up to ~12 ms when sustained LF energy dominates
                const double lfRatio = juce::jlimit(0.0, 1.0, std::sqrt(lfEnergyState / std::max(bbEnergyState, dcOffset)));
                const int lfExtraSamples = static_cast<int>(std::lround(sampleRateHz * 0.010 * lfRatio * lfRatio));
                releaseHoldCounter = std::min(dynamicHoldMaxSamples, releaseHoldSamples + lfExtraSamples);
            }
            else
            {
                releaseHoldCounter = 0;
            }
            releasePhasePending = autoReleaseEnabled;
        }
        else if (targetReductionDb < envDb - 1.0e-9)
        {
            if (!autoReleaseEnabled)
            {
                // Exact manual single-stage release
                envDb = targetReductionDb + releaseManualCoef * (envDb - targetReductionDb);
                releaseHoldCounter = 0;
                releasePhasePending = false;
            }
            else if (releaseHoldCounter > 0)
            {
                --releaseHoldCounter;
            }
            else
            {
                if (releasePhasePending)
                {
                    const double spanDb = std::max(0.0, envDb - targetReductionDb);
                    if (spanDb > 0.5)
                    {
                        const double fastPortion = juce::jlimit(0.35, 0.85,
                                                                fastRecoveryPortionBase - 0.18 * releaseProgramState);
                        releaseBoundaryDb = targetReductionDb + spanDb * (1.0 - fastPortion);
                    }
                    else
                    {
                        releaseBoundaryDb = targetReductionDb;
                    }
                    releasePhasePending = false;
                }

                const double progFast = releaseFastMs * lerp(0.65, 1.05, releaseProgramState);
                const double optoTailStretch = 1.0 + optoMemoryWeight * 2.4 * optoMemoryState;
                const double progSlow = releaseSlowMs * lerp(0.78, 1.45, releaseProgramState) * optoTailStretch;

                const double relCoef = (envDb > releaseBoundaryDb) ? coefFromMs(progFast) : coefFromMs(progSlow);
                envDb = targetReductionDb + relCoef * (envDb - targetReductionDb);
            }
        }
        else if (envDb < 1.0e-6)
        {
            envDb = 0.0;
            releaseHoldCounter = 0;
            releasePhasePending = false;
            releaseBoundaryDb = 0.0;
        }

        // Subtle 2nd-order S-curve polish for STD/OPTO/MU/TUBE
        if (sCurveCoef > 0.0)
        {
            sCurveStage1Db = envDb + sCurveCoef * (sCurveStage1Db - envDb);
            sCurveStage2Db = sCurveStage1Db + sCurveCoef * (sCurveStage2Db - sCurveStage1Db);
        }
        else
        {
            sCurveStage2Db = envDb;
        }
    }

    const double appliedDb = dualStageLeveler ? envDb : sCurveStage2Db;
    const double targetGainLin = NCompProcessor::dbToLin(-appliedDb);
    gainLin = targetGainLin + antiZipperCoef * (gainLin - targetGainLin);

    in *= gainLin;
    return -appliedDb;
}

double NCompProcessor::SimpleComp::sidechain(double& in, double sideIn, bool allowFeedback)
{
    return applyGainFromKeyLevel(in, detectKeyLevel(sideIn, allowFeedback));
}

double NCompProcessor::SimpleComp::coefFromMs(double ms) const noexcept
{
    const double safeMs = std::max(ms, 0.005);
    return std::exp(-1000.0 / (safeMs * sampleRateHz));
}

//==============================================================================
// AnalogStage (Sample-rate independent DC blocker & filters + 1st-order ADAA tanh)
//==============================================================================
void NCompProcessor::AnalogStage::setSampleRate(double sr) noexcept
{
    oversampledSampleRate = std::max(sr, 1000.0);

    auto onePole = [this](double hz) noexcept -> double
    {
        const double clamped = juce::jlimit(1.0, oversampledSampleRate * 0.45, hz);
        return 1.0 - std::exp((-2.0 * juce::MathConstants<double>::pi * clamped) / oversampledSampleRate);
    };

    splitCoef = onePole(210.0);
    dcCoef = onePole(5.0); // True 5 Hz subsonic DC blocker at ANY sample rate & oversampling!

    // Sample-rate-invariant per-topology tone & slew cutoffs (Hz)
    static constexpr double kToneLowHz[6]  = { 14000.0, 12500.0, 16500.0, 10500.0,  9800.0,  9200.0 };
    static constexpr double kToneHighHz[6] = { 19000.0, 17500.0, 21000.0, 14500.0, 15500.0, 13800.0 };
    static constexpr double kSlewLowHz[6]  = { 24000.0, 22000.0, 26000.0, 18000.0, 16000.0, 15000.0 };
    static constexpr double kSlewHighHz[6] = { 26000.0, 24000.0, 28000.0, 19500.0, 19000.0, 17500.0 };

    for (int m = 0; m < 6; ++m)
    {
        toneCoefLow[m]  = onePole(kToneLowHz[m]);
        toneCoefHigh[m] = onePole(kToneHighHz[m]);
        slewCoefLow[m]  = onePole(kSlewLowHz[m]);
        slewCoefHigh[m] = onePole(kSlewHighHz[m]);
    }
}

void NCompProcessor::AnalogStage::reset() noexcept
{
    std::fill(std::begin(splitState), std::end(splitState), 0.0);
    std::fill(&slewState[0][0], &slewState[0][0] + 4, 0.0);
    std::fill(&toneState[0][0], &toneState[0][0] + 4, 0.0);
    std::fill(&dcState[0][0], &dcState[0][0] + 4, 0.0);
    std::fill(&adaaPrevX[0][0][0], &adaaPrevX[0][0][0] + 8, 0.0);
    std::fill(&adaaPrevF1[0][0][0], &adaaPrevF1[0][0][0] + 8, 0.0);
}

double NCompProcessor::AnalogStage::adaaTanh(double x, double& prevX, double& prevF1) noexcept
{
    const double f1 = lnCoshStable(x);
    const double dx = x - prevX;
    double y = 0.0;

    if (std::fabs(dx) < 1.0e-5)
        y = std::tanh(0.5 * (x + prevX));
    else
        y = (f1 - prevF1) / dx;

    prevX = x;
    prevF1 = f1;
    return y;
}

double NCompProcessor::AnalogStage::processBand(double in, int band, int channel, double amount, int modeIndex) noexcept
{
    const double amountClamped = juce::jlimit(0.0, 1.0, amount);
    if (amountClamped <= 1.0e-6)
        return in;

    const bool lowBand = (band == 0);
    const int m = juce::jlimit(0, 5, modeIndex);

    double bandDriveScale = lowBand ? 0.95 : 0.72;
    double bandBiasScale = lowBand ? 0.85 : 0.50;
    double symmetricBlend = lowBand ? 0.85 : 0.92;
    double toneBlend = lowBand ? 0.10 : 0.08;

    switch (m)
    {
        case 0: // STD: ultra-clean
            bandDriveScale = lowBand ? 0.45 : 0.35;
            bandBiasScale = 0.15;
            symmetricBlend = 0.96;
            toneBlend = 0.04;
            break;

        case 1: // VCA: tight symmetric odd-harmonic glue
            bandDriveScale = lowBand ? 0.85 : 0.72;
            bandBiasScale = 0.40;
            symmetricBlend = 0.92;
            toneBlend = lowBand ? 0.08 : 0.06;
            break;

        case 2: // FET: bright asymmetric JFET crunch
            bandDriveScale = lowBand ? 1.15 : 1.38;
            bandBiasScale = lowBand ? 1.25 : 1.50;
            symmetricBlend = lowBand ? 0.62 : 0.68;
            toneBlend = lowBand ? 0.12 : 0.10;
            break;

        case 3: // OPTO: warm even-harmonic tube makeup
            bandDriveScale = lowBand ? 0.78 : 0.65;
            bandBiasScale = 0.85;
            symmetricBlend = 0.72;
            toneBlend = lowBand ? 0.12 : 0.14;
            break;

        case 4: // MU: lush transformer low-end + dual triode
            bandDriveScale = lowBand ? 1.25 : 0.80;
            bandBiasScale = lowBand ? 1.25 : 0.75;
            symmetricBlend = lowBand ? 0.68 : 0.86;
            toneBlend = lowBand ? 0.18 : 0.10;
            break;

        case 5: // TUBE: hot triode/pentode saturation
            bandDriveScale = lowBand ? 1.38 : 1.05;
            bandBiasScale = lowBand ? 1.50 : 1.05;
            symmetricBlend = lowBand ? 0.60 : 0.76;
            toneBlend = lowBand ? 0.22 : 0.14;
            break;

        default:
            break;
    }

    // Sample-rate invariant gentle slew-limiting
    const double sCoef = lowBand ? slewCoefLow[m] : slewCoefHigh[m];
    slewState[band][channel] += sCoef * (in - slewState[band][channel]);
    const double softened = lerp(in, slewState[band][channel], 0.22 * amountClamped);

    const double drive = 1.0 + (1.35 * amountClamped * bandDriveScale);
    const double bias = 0.032 * amountClamped * bandBiasScale;

    const double drivenSym = softened * drive;
    const double drivenAsym = drivenSym + bias;

    const double symmetric = adaaTanh(drivenSym, adaaPrevX[band][channel][0], adaaPrevF1[band][channel][0]) / drive;
    const double asymmetric = (adaaTanh(drivenAsym, adaaPrevX[band][channel][1], adaaPrevF1[band][channel][1]) - std::tanh(bias)) / drive;

    double shaped = symmetricBlend * symmetric + (1.0 - symmetricBlend) * asymmetric;

    // Sample-rate invariant warmth/tone filter
    const double tCoef = lowBand ? toneCoefLow[m] : toneCoefHigh[m];
    toneState[band][channel] += tCoef * (shaped - toneState[band][channel]);
    shaped = lerp(shaped, toneState[band][channel], toneBlend);

    // True 5 Hz DC blocker (preserves all bass & sub-bass!)
    dcState[band][channel] += dcCoef * (shaped - dcState[band][channel]);
    shaped -= dcState[band][channel];

    return in + amountClamped * (shaped - in);
}

double NCompProcessor::AnalogStage::processSample(double in, int channel, double amount, int modeIndex) noexcept
{
    const double amountClamped = juce::jlimit(0.0, 1.0, amount);
    if (amountClamped <= 1.0e-6)
        return in;

    double highBandMultiplier = 1.15;
    switch (juce::jlimit(0, 5, modeIndex))
    {
        case 0: highBandMultiplier = 0.90; break;
        case 1: highBandMultiplier = 1.05; break;
        case 2: highBandMultiplier = 1.45; break;
        case 3: highBandMultiplier = 0.92; break;
        case 4: highBandMultiplier = 0.95; break;
        case 5: highBandMultiplier = 1.02; break;
        default: break;
    }

    splitState[channel] += splitCoef * (in - splitState[channel]);
    const double lowBand = splitState[channel];
    const double highBand = in - lowBand;

    const double lowProcessed = processBand(lowBand, 0, channel, amountClamped, modeIndex);
    const double highProcessed = processBand(highBand, 1, channel, amountClamped * highBandMultiplier, modeIndex);

    return lowProcessed + highProcessed;
}

//==============================================================================
// SoftClipper (Transparent Mastering Ceiling @ -0.3 dBFS with ADAA)
//==============================================================================
void NCompProcessor::SoftClipper::reset() noexcept
{
    prevX[0] = prevX[1] = 0.0;
    prevF1[0] = prevF1[1] = 0.0;
}

double NCompProcessor::SoftClipper::processSample(double in, int channel) noexcept
{
    const double x = in / ceilingLin;
    const double f1 = lnCoshStable(x);
    const double dx = x - prevX[channel];
    double y = 0.0;

    if (std::fabs(dx) < 1.0e-5)
        y = std::tanh(0.5 * (x + prevX[channel]));
    else
        y = (f1 - prevF1[channel]) / dx;

    prevX[channel] = x;
    prevF1[channel] = f1;
    return y * ceilingLin;
}

//==============================================================================
// MultiRateOversampler (1x / 2x / 4x / 8x wrapping BOTH Gain Stage & AnalogStage)
//==============================================================================
NCompProcessor::MultiRateOversampler::MultiRateOversampler()
{
    reset();
}

void NCompProcessor::MultiRateOversampler::prepare(int newMaxBlockSize)
{
    maxBlockSize = juce::jmax(1, newMaxBlockSize);
    os2x.initProcessing(static_cast<size_t>(maxBlockSize));
    os4x.initProcessing(static_cast<size_t>(maxBlockSize));
    os8x.initProcessing(static_cast<size_t>(maxBlockSize));
}

void NCompProcessor::MultiRateOversampler::reset()
{
    os2x.reset();
    os4x.reset();
    os8x.reset();
}

int NCompProcessor::MultiRateOversampler::getLatencySamples(int modeIndex) const noexcept
{
    switch (juce::jlimit(0, 3, modeIndex))
    {
        case 1: return static_cast<int>(std::lround(os2x.getLatencyInSamples()));
        case 2: return static_cast<int>(std::lround(os4x.getLatencyInSamples()));
        case 3: return static_cast<int>(std::lround(os8x.getLatencyInSamples()));
        default: return 0;
    }
}

int NCompProcessor::MultiRateOversampler::getMaxLatencySamples() const noexcept
{
    return std::max({ getLatencySamples(1), getLatencySamples(2), getLatencySamples(3) });
}

int NCompProcessor::MultiRateOversampler::getOversamplingFactor(int modeIndex) const noexcept
{
    switch (juce::jlimit(0, 3, modeIndex))
    {
        case 1: return 2;
        case 2: return 4;
        case 3: return 8;
        default: return 1;
    }
}

void NCompProcessor::MultiRateOversampler::processBlock(double* outputL,
                                                        double* outputR,
                                                        const double* inputL,
                                                        const double* inputR,
                                                        const double* compGainL,
                                                        const double* compGainR,
                                                        const double* driveEnvelope,
                                                        const double* mixEnvelope,
                                                        const double* postGainL,
                                                        const double* postGainR,
                                                        int numSamples,
                                                        bool isMono,
                                                        bool msMode,
                                                        bool softClipActive,
                                                        AnalogStage& saturator,
                                                        nbundle::tube::Stage& tube,
                                                        SoftClipper& clipper,
                                                        int characterMode,
                                                        int osModeIndex)
{
    if (numSamples <= 0)
        return;

    auto processPair = [&](double& s0, double& s1,
                           double g0, double g1,
                           double drv, double mixNow,
                           double pg0, double pg1) noexcept
    {
        const double dry0 = s0;
        const double dry1 = s1;
        const double valveMix = tube.advance();
        auto wet = [&](double dry, double gain, int ch)
        {
            if (valveMix >= 1.0)
                return tube.process(dry, gain, ch);
            const double original = saturator.processSample(dry * gain, ch, drv, characterMode);
            if (valveMix <= 0.0)
                return original;
            return lerp(original, tube.process(dry, gain, ch), valveMix);
        };
        const double wet0 = wet(dry0, g0, 0);
        const double wet1 = isMono ? wet0 : wet(dry1, g1, 1);

        // Phase-coherent dry/wet mix inside the oversampler eliminates IIR parallel comb-filtering
        const double mixed0 = dry0 + mixNow * (wet0 - dry0);
        const double mixed1 = isMono ? mixed0 : (dry1 + mixNow * (wet1 - dry1));

        if (!softClipActive)
        {
            s0 = mixed0;
            s1 = mixed1;
            return;
        }

        const double trimmed0 = mixed0 * pg0;
        const double trimmed1 = isMono ? trimmed0 : (mixed1 * pg1);

        if (msMode && !isMono)
        {
            const double left = decodeLeft(trimmed0, trimmed1);
            const double right = decodeRight(trimmed0, trimmed1);
            s0 = clipper.processSample(left, 0);
            s1 = clipper.processSample(right, 1);
        }
        else
        {
            s0 = clipper.processSample(trimmed0, 0);
            s1 = isMono ? s0 : clipper.processSample(trimmed1, 1);
        }
    };

    const int mode = juce::jlimit(0, 3, osModeIndex);
    if (mode == 0)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            double s0 = inputL[i];
            double s1 = isMono ? s0 : inputR[i];
            processPair(s0, s1,
                        compGainL[i], compGainR[i],
                        driveEnvelope[i], mixEnvelope[i],
                        postGainL[i], postGainR[i]);
            outputL[i] = s0;
            if (!isMono)
                outputR[i] = s1;
        }
        return;
    }

    // Outer process() guarantees numSamples <= maxBlockSize; never reallocate on audio thread
    const int safeNumSamples = juce::jmin(numSamples, maxBlockSize);
    if (safeNumSamples <= 0)
        return;

    auto& activeOs = (mode == 1) ? os2x : (mode == 2 ? os4x : os8x);

    const double* inputChannels[2] { inputL, isMono ? inputL : inputR };
    double* outputChannels[2] { outputL, outputR };
    juce::dsp::AudioBlock<const double> inputBlock(inputChannels, 2u, static_cast<size_t>(safeNumSamples));
    juce::dsp::AudioBlock<double> outputBlock(outputChannels, 2u, static_cast<size_t>(safeNumSamples));

    auto oversampledBlock = activeOs.processSamplesUp(inputBlock);
    auto* osData0 = oversampledBlock.getChannelPointer(0);
    auto* osData1 = oversampledBlock.getChannelPointer(1);
    const int oversampledCount = static_cast<int>(oversampledBlock.getNumSamples());
    const double factor = static_cast<double>(activeOs.getOversamplingFactor());

    for (int i = 0; i < oversampledCount; ++i)
    {
        const double srcPos = static_cast<double>(i) / factor;
        const int idx0 = juce::jlimit(0, safeNumSamples - 1, static_cast<int>(srcPos));
        const int idx1 = juce::jmin(safeNumSamples - 1, idx0 + 1);
        const double frac = juce::jlimit(0.0, 1.0, srcPos - static_cast<double>(idx0));

        const double g0 = lerp(compGainL[idx0], compGainL[idx1], frac);
        const double g1 = lerp(compGainR[idx0], compGainR[idx1], frac);
        const double drv = lerp(driveEnvelope[idx0], driveEnvelope[idx1], frac);
        const double mixNow = lerp(mixEnvelope[idx0], mixEnvelope[idx1], frac);
        const double pg0 = lerp(postGainL[idx0], postGainL[idx1], frac);
        const double pg1 = lerp(postGainR[idx0], postGainR[idx1], frac);

        double s0 = osData0[i];
        double s1 = isMono ? s0 : osData1[i];
        processPair(s0, s1, g0, g1, drv, mixNow, pg0, pg1);
        osData0[i] = s0;
        osData1[i] = s1;
    }

    activeOs.processSamplesDown(outputBlock);
}

//==============================================================================
// Main Process Loop
//==============================================================================
void NCompProcessor::process(juce::AudioBuffer<float>& mainBuffer,
                             const juce::AudioBuffer<float>* sideChainBuffer,
                             juce::AudioProcessorValueTreeState& state,
                             std::atomic<float>& meterL,
                             std::atomic<float>& meterR,
                             std::atomic<float>& transferInputDb,
                             std::atomic<float>& transferOutputDb,
                             std::atomic<float>& transferReductionDb)
{
    const int totalSamples = mainBuffer.getNumSamples();
    if (totalSamples <= 0 || mainBuffer.getNumChannels() <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    const bool isMono = (mainBuffer.getNumChannels() == 1);
    auto* baseOutL = mainBuffer.getWritePointer(0);
    auto* baseOutR = !isMono ? mainBuffer.getWritePointer(1) : nullptr;
    const auto* baseInL = mainBuffer.getReadPointer(0);
    const auto* baseInR = !isMono ? mainBuffer.getReadPointer(1) : baseInL;
    const auto* baseScL = (sideChainBuffer != nullptr && sideChainBuffer->getNumChannels() > 0) ? sideChainBuffer->getReadPointer(0) : nullptr;
    const auto* baseScR = (sideChainBuffer != nullptr && sideChainBuffer->getNumChannels() > 1) ? sideChainBuffer->getReadPointer(1) : baseScL;

    const int maxChunk = juce::jmax(1, preparedMaxBlockSize);
    for (int offset = 0; offset < totalSamples; offset += maxChunk)
    {
        const int chunk = juce::jmin(maxChunk, totalSamples - offset);
        processChunk(baseOutL + offset,
                     baseOutR != nullptr ? (baseOutR + offset) : nullptr,
                     baseInL + offset,
                     baseInR + offset,
                     baseScL != nullptr ? (baseScL + offset) : nullptr,
                     baseScR != nullptr ? (baseScR + offset) : nullptr,
                     chunk,
                     isMono,
                     meterL,
                     meterR,
                     transferInputDb,
                     transferOutputDb,
                     transferReductionDb);
    }
}

void NCompProcessor::processChunk(float* outL,
                                  float* outR,
                                  const float* inLRead,
                                  const float* inRRead,
                                  const float* scL,
                                  const float* scR,
                                  int numSamples,
                                  bool isMono,
                                  std::atomic<float>& meterL,
                                  std::atomic<float>& meterR,
                                  std::atomic<float>& transferInputDb,
                                  std::atomic<float>& transferOutputDb,
                                  std::atomic<float>& transferReductionDb)
{
    const bool linkOn = paramsCache.link.loadInt() == 0;

    const double inputDbL = static_cast<double>(paramsCache.input1.load());
    const double inputDbR = linkOn ? inputDbL : static_cast<double>(paramsCache.input2.load());
    const double outputDbL = static_cast<double>(paramsCache.output1.load());
    const double outputDbR = linkOn ? outputDbL : static_cast<double>(paramsCache.output2.load());

    const double threshL = static_cast<double>(paramsCache.threshold1.load());
    const double threshR = linkOn ? threshL : static_cast<double>(paramsCache.threshold2.load());
    const double ratioL = static_cast<double>(paramsCache.ratio1.load());
    const double ratioR = linkOn ? ratioL : static_cast<double>(paramsCache.ratio2.load());
    const double attackL = static_cast<double>(paramsCache.attack1.load());
    const double attackR = linkOn ? attackL : static_cast<double>(paramsCache.attack2.load());
    const double releaseL = static_cast<double>(paramsCache.release1.load());
    const double releaseR = linkOn ? releaseL : static_cast<double>(paramsCache.release2.load());

    const double mix = juce::jlimit(0.0, 1.0, static_cast<double>(paramsCache.mix.load()) / 100.0);
    const int characterMode = juce::jlimit(0, 6, juce::roundToInt(paramsCache.character.load()));
    const double linkAmount = juce::jlimit(0.0, 1.0, static_cast<double>(paramsCache.linkAmount.load()) / 100.0);
    const double detectorHpf = static_cast<double>(paramsCache.sidechainHpf.load()) + characterDetectorHpfOffset(characterMode);
    const double detectorLpf = static_cast<double>(paramsCache.sidechainLpf.load());
    const double detectorTilt = static_cast<double>(paramsCache.sidechainTilt.load()) + characterDetectorTiltOffset(characterMode);
    const double detectorFocus = static_cast<double>(paramsCache.sidechainFocus.load());
    const double detectorFocusFreq = static_cast<double>(paramsCache.sidechainFocusFreq.load());
    const double kneeDb = static_cast<double>(paramsCache.knee.load());
    const double rangeDb = static_cast<double>(paramsCache.range.load());
    const double userDriveNorm = juce::jlimit(0.0, 1.0, static_cast<double>(paramsCache.drive.load()) / 100.0);
    const double lookaheadMsVal = juce::jlimit(0.0, maxLookaheadMs, static_cast<double>(paramsCache.lookahead.load()));
    const int requestedOsMode = juce::jlimit(0, 3, paramsCache.oversampling.loadInt());

    const bool msMode = paramsCache.mslr.loadInt() == 1;
    const bool sideChainOn = paramsCache.sidechain.loadInt() == 1;
    const bool sidechainListen = paramsCache.sidechainListen.loadInt() == 1;
    const bool powerOn = paramsCache.power.loadInt() == 0;
    const bool autoGainOn = paramsCache.autoGain.loadInt() == 1;
    const bool autoReleaseOn = paramsCache.autoRelease.loadInt() == 1;
    const bool deltaOn = paramsCache.delta.loadInt() == 1;
    const bool softClipOn = paramsCache.softClip.loadInt() == 1;
    const bool softClipActive = softClipOn && !deltaOn;
    const int meterModeIdx = juce::jlimit(0, 2, paramsCache.meterMode.loadInt());

    // Update lookahead & oversampling dynamically (zero allocation on audio thread)
    const int targetLookaheadSamples = static_cast<int>(std::lround(sampleRate * lookaheadMsVal * 0.001));
    setActiveLookaheadSamples(targetLookaheadSamples);

    if (requestedOsMode != activeOsMode)
    {
        activeOsMode = requestedOsMode;
        overSampler.reset();
        setActiveParallelDelaySamples(overSampler.getLatencySamples(activeOsMode));
        tubeStage.prepare(sampleRate * overSampler.getOversamplingFactor(activeOsMode));
        analogStage.setSampleRate(sampleRate * static_cast<double>(overSampler.getOversamplingFactor(activeOsMode)));
        analogStage.reset();
        softClipper.reset();
    }

    const auto tube = tubeParams.load();
    const bool tubeMu = tube.mode == nbundle::tube::colour && characterMode == 4;
    const double dynamics = tube.mode == nbundle::tube::line ? 0.0 : 1.0;
    if (modeStateInitialised && wasMsMode != msMode)
        tubeStage.reset();
    tubeStage.set(tube);

    if (softClipActive != wasSoftClipActive)
    {
        softClipper.reset();
        wasSoftClipActive = softClipActive;
    }

    if (!modeStateInitialised)
    {
        wasMsMode = msMode;
        modeStateInitialised = true;
    }
    else if (wasMsMode != msMode)
    {
        // Click-free crossfade on L/R <-> M/S transition
        comp1.initRuntime();
        comp2.initRuntime();
        msCrossfadeSamplesRemaining = msCrossfadeTotalSamples;
        wasMsMode = msMode;
    }

    if (!parameterSmoothersReady)
    {
        inputDbSmoothedL.setCurrentAndTargetValue(inputDbL);
        inputDbSmoothedR.setCurrentAndTargetValue(inputDbR);
        outputDbSmoothedL.setCurrentAndTargetValue(outputDbL);
        outputDbSmoothedR.setCurrentAndTargetValue(outputDbR);
        thresholdDbSmoothedL.setCurrentAndTargetValue(threshL);
        thresholdDbSmoothedR.setCurrentAndTargetValue(threshR);
        mixSmoothed.setCurrentAndTargetValue(mix);
        autoGainBlendSmoothed.setCurrentAndTargetValue(autoGainOn ? 1.0 : 0.0);
        linkAmountSmoothed.setCurrentAndTargetValue(linkAmount);
        bypassBlendSmoothed.setCurrentAndTargetValue(powerOn ? 1.0 : 0.0);
        deltaBlendSmoothed.setCurrentAndTargetValue(deltaOn ? 1.0 : 0.0);
        driveSmoothed.setCurrentAndTargetValue(userDriveNorm);
        dynamicsMix.setCurrentAndTargetValue(dynamics);
        parameterSmoothersReady = true;
    }

    inputDbSmoothedL.setTargetValue(inputDbL);
    inputDbSmoothedR.setTargetValue(inputDbR);
    outputDbSmoothedL.setTargetValue(outputDbL);
    outputDbSmoothedR.setTargetValue(outputDbR);
    thresholdDbSmoothedL.setTargetValue(threshL);
    thresholdDbSmoothedR.setTargetValue(threshR);
    mixSmoothed.setTargetValue(mix);
    autoGainBlendSmoothed.setTargetValue(autoGainOn ? 1.0 : 0.0);
    linkAmountSmoothed.setTargetValue(linkAmount);
    bypassBlendSmoothed.setTargetValue(powerOn ? 1.0 : 0.0);
    deltaBlendSmoothed.setTargetValue(deltaOn ? 1.0 : 0.0);
    driveSmoothed.setTargetValue(userDriveNorm);
    dynamicsMix.setTargetValue(dynamics);

    const double tranAtkScale = tubeMu ? nbundle::tube::tranAttackScale(tube.tran) : 1.0;
    const double effectiveAttackL = attackL * characterAttackMultiplier(characterMode) * tranAtkScale;
    const double effectiveAttackR = attackR * characterAttackMultiplier(characterMode) * tranAtkScale;
    const double effectiveReleaseL = releaseL * characterReleaseMultiplier(characterMode);
    const double effectiveReleaseR = releaseR * characterReleaseMultiplier(characterMode);

    comp1.setTubeMu(tubeMu, tube.tran);
    comp2.setTubeMu(tubeMu, tube.tran);
    comp1.setCharacterMode(characterMode);
    comp2.setCharacterMode(characterMode);
    comp1.setAttack(effectiveAttackL);
    comp1.setRelease(effectiveReleaseL);
    comp1.setRatio(ratioL);
    comp1.setKnee(kneeDb);
    comp1.setRange(rangeDb);
    comp1.setDetectorHighPass(detectorHpf);
    comp1.setDetectorLowPass(detectorLpf);
    comp1.setDetectorTilt(detectorTilt);
    comp1.setDetectorFocus(detectorFocus);
    comp1.setDetectorFocusFreq(detectorFocusFreq);
    comp1.setAutoRelease(autoReleaseOn);

    comp2.setAttack(effectiveAttackR);
    comp2.setRelease(effectiveReleaseR);
    comp2.setRatio(ratioR);
    comp2.setKnee(kneeDb);
    comp2.setRange(rangeDb);
    comp2.setDetectorHighPass(detectorHpf);
    comp2.setDetectorLowPass(detectorLpf);
    comp2.setDetectorTilt(detectorTilt);
    comp2.setDetectorFocus(detectorFocus);
    comp2.setDetectorFocusFreq(detectorFocusFreq);
    comp2.setAutoRelease(autoReleaseOn);

    updateAutoGainTiming(effectiveAttackL, effectiveAttackR, effectiveReleaseL, effectiveReleaseR, mix, characterMode == 6);
    detectorMonitorL.setHighPass(detectorHpf);
    detectorMonitorR.setHighPass(detectorHpf);
    detectorMonitorL.setLowPass(detectorLpf);
    detectorMonitorR.setLowPass(detectorLpf);
    detectorMonitorL.setTilt(detectorTilt);
    detectorMonitorR.setTilt(detectorTilt);
    detectorMonitorL.setFocus(detectorFocus);
    detectorMonitorR.setFocus(detectorFocus);
    detectorMonitorL.setFocusFreq(detectorFocusFreq);
    detectorMonitorR.setFocusFreq(detectorFocusFreq);

    const bool compActiveL = ratioL > 1.0001;
    const bool compActiveR = ratioR > 1.0001;

    // 1. Run Lookahead ring buffer (always writes & crossfades smoothly over ~10 ms on delay changes)
    const int laBufSize = static_cast<int>(lookaheadL.size());
    for (int i = 0; i < numSamples; ++i)
    {
        const double curInL = static_cast<double>(inLRead[i]);
        const double curInR = static_cast<double>(inRRead[i]);

        if (laBufSize > 1)
        {
            lookaheadL[static_cast<size_t>(lookaheadWritePos)] = curInL;
            lookaheadR[static_cast<size_t>(lookaheadWritePos)] = curInR;

            auto readDelay = [&](const std::vector<double>& buf, int delaySamples) noexcept -> double
            {
                int readPos = lookaheadWritePos - delaySamples;
                if (readPos < 0)
                    readPos += laBufSize;
                return buf[static_cast<size_t>(readPos)];
            };

            if (lookaheadCrossfadeRemaining > 0)
            {
                const double alpha = 1.0 - (static_cast<double>(lookaheadCrossfadeRemaining) / static_cast<double>(lookaheadCrossfadeTotal));
                const double fade = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::pi * alpha);
                delayedBlockL[static_cast<size_t>(i)] = lerp(readDelay(lookaheadL, prevLookaheadSamples),
                                                             readDelay(lookaheadL, currentLookaheadSamples),
                                                             fade);
                delayedBlockR[static_cast<size_t>(i)] = lerp(readDelay(lookaheadR, prevLookaheadSamples),
                                                             readDelay(lookaheadR, currentLookaheadSamples),
                                                             fade);
                --lookaheadCrossfadeRemaining;
            }
            else
            {
                delayedBlockL[static_cast<size_t>(i)] = readDelay(lookaheadL, currentLookaheadSamples);
                delayedBlockR[static_cast<size_t>(i)] = readDelay(lookaheadR, currentLookaheadSamples);
            }

            ++lookaheadWritePos;
            if (lookaheadWritePos >= laBufSize)
                lookaheadWritePos = 0;
        }
        else
        {
            delayedBlockL[static_cast<size_t>(i)] = curInL;
            delayedBlockR[static_cast<size_t>(i)] = curInR;
        }
    }

    // 2. Sidechain Listen mode (latency-aligned with main processing path!)
    if (sidechainListen && powerOn)
    {
        if (!wasSidechainListening)
        {
            detectorMonitorL.reset();
            detectorMonitorR.reset();
            resetSidechainListenMonitor();
            wasSidechainListening = true;
        }

        double monitorPeakIn = 0.0;
        double monitorPeakOut = 0.0;

        for (int i = 0; i < numSamples; ++i)
        {
            const double inputGainL = dbToLin(inputDbSmoothedL.getNextValue());
            const double inputGainR = dbToLin(inputDbSmoothedR.getNextValue());
            // Keep other smoothers advancing
            outputDbSmoothedL.getNextValue();
            outputDbSmoothedR.getNextValue();
            thresholdDbSmoothedL.getNextValue();
            thresholdDbSmoothedR.getNextValue();
            mixSmoothed.getNextValue();
            autoGainBlendSmoothed.getNextValue();
            linkAmountSmoothed.getNextValue();
            bypassBlendSmoothed.getNextValue();
            deltaBlendSmoothed.getNextValue();
            driveSmoothed.getNextValue();
            dynamicsMix.getNextValue();

            const double srcL = (sideChainOn && scL != nullptr) ? static_cast<double>(scL[i]) : delayedBlockL[static_cast<size_t>(i)];
            const double srcR = (sideChainOn && scR != nullptr) ? static_cast<double>(scR[i]) : delayedBlockR[static_cast<size_t>(i)];
            const double monitorInL = srcL * inputGainL;
            const double monitorInR = srcR * inputGainR;

            double rawLeft = 0.0;
            double rawRight = 0.0;

            if (msMode && !isMono)
            {
                const double monitorMid = detectorMonitorL.processSample(encodeMid(monitorInL, monitorInR));
                const double monitorSide = detectorMonitorR.processSample(encodeSide(monitorInL, monitorInR));
                rawLeft = decodeLeft(monitorMid, monitorSide);
                rawRight = decodeRight(monitorMid, monitorSide);
            }
            else
            {
                rawLeft = detectorMonitorL.processSample(monitorInL);
                rawRight = isMono ? rawLeft : detectorMonitorR.processSample(monitorInR);
            }

            // Align with oversampler latency so SC Listen never shifts timing in DAW
            double alignedMonL = 0.0;
            double alignedMonR = 0.0;
            processParallelDelaySample(rawLeft, rawRight, alignedMonL, alignedMonR);

            const double listenGain = applySidechainListenSafetyGain(alignedMonL, alignedMonR);
            const double outLeft = alignedMonL * listenGain;
            const double outRight = alignedMonR * listenGain;

            outL[i] = static_cast<float>(outLeft);
            if (outR != nullptr)
                outR[i] = static_cast<float>(outRight);

            monitorPeakIn = std::max(monitorPeakIn, std::max(std::fabs(monitorInL), std::fabs(monitorInR)));
            monitorPeakOut = std::max(monitorPeakOut, std::max(std::fabs(outLeft), std::fabs(outRight)));
        }

        meterL.store(0.0f);
        meterR.store(0.0f);
        uiGrLevelL.store(0.0f, std::memory_order_relaxed);
        uiGrLevelR.store(0.0f, std::memory_order_relaxed);
        transferInputDb.store(static_cast<float>(linToDb(std::max(monitorPeakIn, 1.0e-6))));
        transferOutputDb.store(static_cast<float>(linToDb(std::max(monitorPeakOut, 1.0e-6))));
        transferReductionDb.store(0.0f);
        return;
    }

    if (wasSidechainListening)
    {
        detectorMonitorL.reset();
        detectorMonitorR.reset();
        resetSidechainListenMonitor();
        wasSidechainListening = false;
    }

    // 3. Detection & Gain Reduction Envelope Computation
    double transferPeakInput = 0.0;
    double transferPeakOutput = 0.0;
    double transferPeakReduction = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const double inputGainL = dbToLin(inputDbSmoothedL.getNextValue());
        const double inputGainR = dbToLin(inputDbSmoothedR.getNextValue());
        const double outputGainL = dbToLin(outputDbSmoothedL.getNextValue());
        const double outputGainR = dbToLin(outputDbSmoothedR.getNextValue());
        const double thresholdNowL = thresholdDbSmoothedL.getNextValue();
        const double thresholdNowR = thresholdDbSmoothedR.getNextValue();
        const double mixNow = mixSmoothed.getNextValue();
        const double autoGainBlendNow = autoGainBlendSmoothed.getNextValue();
        const double linkAmountNow = linkAmountSmoothed.getNextValue();
        const double driveNow = driveSmoothed.getNextValue();

        outputGainBlockL[static_cast<size_t>(i)] = outputGainL;
        outputGainBlockR[static_cast<size_t>(i)] = outputGainR;
        autoGainBlendBlock[static_cast<size_t>(i)] = autoGainBlendNow;
        mixBlock[static_cast<size_t>(i)] = mixNow;

        comp1.setThresh(thresholdNowL);
        comp2.setThresh(thresholdNowR);

        const double keyMainL = static_cast<double>(inLRead[i]) * inputGainL;
        const double keyMainR = static_cast<double>(inRRead[i]) * inputGainR;
        const double inLOrigin = delayedBlockL[static_cast<size_t>(i)];
        const double inROrigin = delayedBlockR[static_cast<size_t>(i)];

        double grL = 0.0;
        double grR = 0.0;
        double dummyL = 1.0;
        double dummyR = 1.0;

        const auto applyLinkedKeys = [&](double independentKeyL, double independentKeyR)
        {
            const double dominantKey = std::max(independentKeyL, independentKeyR);
            const double energyKey = std::sqrt(0.5 * (independentKeyL * independentKeyL + independentKeyR * independentKeyR));
            const double linkedKey = stereoLinkPeakBlend * dominantKey + (1.0 - stereoLinkPeakBlend) * energyKey;
            const double linkedKeyL = independentKeyL + linkAmountNow * (linkedKey - independentKeyL);
            const double linkedKeyR = independentKeyR + linkAmountNow * (linkedKey - independentKeyR);

            if (compActiveL)
                grL = comp1.applyGainFromKeyLevel(dummyL, linkedKeyL);
            if (compActiveR)
                grR = comp2.applyGainFromKeyLevel(dummyR, linkedKeyR);
        };

        if (msMode && !isMono)
        {
            const double inMid = encodeMid(inLOrigin, inROrigin) * inputGainL;
            const double inSide = encodeSide(inLOrigin, inROrigin) * inputGainR;
            dryBlendBlockL[static_cast<size_t>(i)] = inMid;
            dryBlendBlockR[static_cast<size_t>(i)] = inSide;
            wetInputBlockL[static_cast<size_t>(i)] = inMid;
            wetInputBlockR[static_cast<size_t>(i)] = inSide;

            if (sideChainOn)
            {
                const double scInL = (scL != nullptr) ? static_cast<double>(scL[i]) : 0.0;
                const double scInR = (scR != nullptr) ? static_cast<double>(scR[i]) : 0.0;
                const double scMid = encodeMid(scInL, scInR) * inputGainL;
                const double scSide = encodeSide(scInL, scInR) * inputGainR;

                if (linkOn && (compActiveL || compActiveR))
                {
                    const double independentKeyM = comp1.detectKeyLevel(scMid, false);
                    const double independentKeyS = comp2.detectKeyLevel(scSide, false);
                    applyLinkedKeys(independentKeyM, independentKeyS);
                }
                else
                {
                    if (compActiveL)
                        grL = comp1.sidechain(dummyL, scMid, false);
                    if (compActiveR)
                        grR = comp2.sidechain(dummyR, scSide, false);
                }
            }
            else
            {
                const double keyMainMid = encodeMid(static_cast<double>(inLRead[i]), static_cast<double>(inRRead[i])) * inputGainL;
                const double keyMainSide = encodeSide(static_cast<double>(inLRead[i]), static_cast<double>(inRRead[i])) * inputGainR;

                if (linkOn && (compActiveL || compActiveR))
                {
                    const double independentKeyM = comp1.detectKeyLevel(keyMainMid, true);
                    const double independentKeyS = comp2.detectKeyLevel(keyMainSide, true);
                    applyLinkedKeys(independentKeyM, independentKeyS);
                }
                else
                {
                    if (compActiveL)
                        grL = comp1.sidechain(dummyL, keyMainMid, true);
                    if (compActiveR)
                        grR = comp2.sidechain(dummyR, keyMainSide, true);
                }
            }
        }
        else
        {
            const double inLFull = inLOrigin * inputGainL;
            const double inRFull = inROrigin * inputGainR;
            dryBlendBlockL[static_cast<size_t>(i)] = inLFull;
            dryBlendBlockR[static_cast<size_t>(i)] = inRFull;
            wetInputBlockL[static_cast<size_t>(i)] = inLFull;
            wetInputBlockR[static_cast<size_t>(i)] = inRFull;

            if (isMono)
            {
                const double keySrc = sideChainOn ? ((scL != nullptr) ? static_cast<double>(scL[i]) * inputGainL : 0.0) : keyMainL;
                if (compActiveL)
                    grL = comp1.sidechain(dummyL, keySrc, !sideChainOn);
                grR = grL;
                dummyR = dummyL;
            }
            else
            {
                if (sideChainOn)
                {
                    const double scInL = (scL != nullptr) ? static_cast<double>(scL[i]) : 0.0;
                    const double scInR = (scR != nullptr) ? static_cast<double>(scR[i]) : 0.0;
                    const double scLFull = scInL * inputGainL;
                    const double scRFull = scInR * inputGainR;

                    if (linkOn && (compActiveL || compActiveR))
                    {
                        const double independentKeyL = comp1.detectKeyLevel(scLFull, false);
                        const double independentKeyR = comp2.detectKeyLevel(scRFull, false);
                        applyLinkedKeys(independentKeyL, independentKeyR);
                    }
                    else
                    {
                        if (compActiveL)
                            grL = comp1.sidechain(dummyL, scLFull, false);
                        if (compActiveR)
                            grR = comp2.sidechain(dummyR, scRFull, false);
                    }
                }
                else
                {
                    if (linkOn && (compActiveL || compActiveR))
                    {
                        const double independentKeyL = comp1.detectKeyLevel(keyMainL, true);
                        const double independentKeyR = comp2.detectKeyLevel(keyMainR, true);
                        applyLinkedKeys(independentKeyL, independentKeyR);
                    }
                    else
                    {
                        if (compActiveL)
                            grL = comp1.sidechain(dummyL, keyMainL, true);
                        if (compActiveR)
                            grR = comp2.sidechain(dummyR, keyMainR, true);
                    }
                }
            }
        }

        const double rawRedDbL = compActiveL ? std::max(0.0, -grL) : 0.0;
        const double rawRedDbR = compActiveR ? std::max(0.0, -grR) : 0.0;

        // Smooth raised-cosine lookahead window over gain reduction (centered inside lookahead delay)
        double winRedDbL = rawRedDbL;
        double winRedDbR = rawRedDbR;
        processLookaheadGainWindow(rawRedDbL, rawRedDbR, winRedDbL, winRedDbR);

        // Keep the detector warm during Line mode. Fade the audible GR and
        // its meters together without changing host latency or dry alignment.
        const double dynamicsNow = dynamicsMix.getNextValue();
        winRedDbL *= dynamicsNow;
        winRedDbR *= dynamicsNow;
        const double compGainL = compActiveL ? dbToLin(-winRedDbL) : 1.0;
        const double compGainR = compActiveR ? dbToLin(-winRedDbR) : 1.0;
        compGainBlockL[static_cast<size_t>(i)] = compGainL;
        compGainBlockR[static_cast<size_t>(i)] = compGainR;

        // Sample-accurate Auto-Gain for SoftClip mode (eliminates 1-block lag before oversampled clipper)
        if (softClipActive)
        {
            const double mixedGainL = (1.0 - mixNow) + mixNow * compGainL;
            const double mixedGainR = (1.0 - mixNow) + mixNow * compGainR;
            const double guideComp = 1.0 / std::sqrt(0.5 * (mixedGainL * mixedGainL + mixedGainR * mixedGainR));
            double refL = dryBlendBlockL[static_cast<size_t>(i)];
            double refR = isMono ? refL : dryBlendBlockR[static_cast<size_t>(i)];
            double procL = refL * mixedGainL;
            double procR = refR * mixedGainR;
            if (msMode && !isMono)
            {
                const double dryM = refL, dryS = refR;
                const double prM = dryM * mixedGainL, prS = dryS * mixedGainR;
                refL = decodeLeft(dryM, dryS);
                refR = decodeRight(dryM, dryS);
                procL = decodeLeft(prM, prS);
                procR = decodeRight(prM, prS);
            }
            const double liveAutoGain = lerp(1.0,
                                             updateAutoGainCompensation(refL, refR, procL, procR, guideComp),
                                             autoGainBlendNow);
            postGainBlockL[static_cast<size_t>(i)] = liveAutoGain * outputGainL;
            postGainBlockR[static_cast<size_t>(i)] = liveAutoGain * outputGainR;
        }
        else
        {
            postGainBlockL[static_cast<size_t>(i)] = outputGainL;
            postGainBlockR[static_cast<size_t>(i)] = outputGainR;
        }

        const double reductionDbL = winRedDbL;
        const double reductionDbR = winRedDbR;
        const double colourReductionDb = std::max(reductionDbL, reductionDbR);
        driveAmountBlock[static_cast<size_t>(i)] = computeDriveAmount(colourReductionDb, driveNow, characterMode);

        const double inAbsL = std::fabs(dryBlendBlockL[static_cast<size_t>(i)]);
        const double inAbsR = std::fabs(dryBlendBlockR[static_cast<size_t>(i)]);
        transferPeakInput = std::max(transferPeakInput, std::max(inAbsL, inAbsR));
        transferPeakReduction = std::max(transferPeakReduction, colourReductionDb);

        // Sample-rate independent VU ballistics for GR and Input
        const double grNormL = juce::jlimit(0.0, 1.0, reductionDbL / 24.0);
        const double grNormR = juce::jlimit(0.0, 1.0, reductionDbR / 24.0);
        vuGrStateL = grNormL + (grNormL > vuGrStateL ? vuAttackCoef : vuReleaseCoef) * (vuGrStateL - grNormL);
        vuGrStateR = grNormR + (grNormR > vuGrStateR ? vuAttackCoef : vuReleaseCoef) * (vuGrStateR - grNormR);

        const double inDbNormL = juce::jlimit(0.0, 1.0, (linToDb(std::max(inAbsL, 1.0e-6)) + 48.0) / 48.0);
        const double inDbNormR = juce::jlimit(0.0, 1.0, (linToDb(std::max(inAbsR, 1.0e-6)) + 48.0) / 48.0);
        vuInStateL = inDbNormL + (inDbNormL > vuInStateL ? vuAttackCoef : vuReleaseCoef) * (vuInStateL - inDbNormL);
        vuInStateR = inDbNormR + (inDbNormR > vuInStateR ? vuAttackCoef : vuReleaseCoef) * (vuInStateR - inDbNormR);

        // Accumulate OLED history ring buffer (~60 Hz)
        historyAccumGrDb = std::max(historyAccumGrDb, colourReductionDb);
        historyAccumInLin = std::max(historyAccumInLin, std::max(inAbsL, inAbsR));
        if (++historySampleCounter >= historySamplesPerPoint)
        {
            const int wp = historyWriteIndex.load(std::memory_order_relaxed);
            historyGrDb[static_cast<size_t>(wp)].store(static_cast<float>(historyAccumGrDb), std::memory_order_relaxed);
            historyInDb[static_cast<size_t>(wp)].store(static_cast<float>(linToDb(std::max(historyAccumInLin, 1.0e-4))), std::memory_order_relaxed);
            historyWriteIndex.store((wp + 1) % kHistorySize, std::memory_order_release);
            historySampleCounter = 0;
            historyAccumGrDb = 0.0;
            historyAccumInLin = 0.0;
        }
    }

    // 4. Align dry reference & raw bypass paths with active oversampler latency
    for (int i = 0; i < numSamples; ++i)
    {
        double alignedL = 0.0;
        double alignedR = 0.0;
        processParallelDelaySample(dryBlendBlockL[static_cast<size_t>(i)],
                                   dryBlendBlockR[static_cast<size_t>(i)],
                                   alignedL,
                                   alignedR);
        alignedDryBlockL[static_cast<size_t>(i)] = alignedL;
        alignedDryBlockR[static_cast<size_t>(i)] = alignedR;

        double alignedBypassL = 0.0;
        double alignedBypassR = 0.0;
        processRawBypassDelaySample(delayedBlockL[static_cast<size_t>(i)],
                                    delayedBlockR[static_cast<size_t>(i)],
                                    alignedBypassL,
                                    alignedBypassR);
        alignedRawBypassBlockL[static_cast<size_t>(i)] = alignedBypassL;
        alignedRawBypassBlockR[static_cast<size_t>(i)] = alignedBypassR;
    }

    // 5. Oversampled Gain Application + AnalogStage Saturation + Oversampled SoftClipper
    overSampler.processBlock(saturatedBlockL.data(),
                             saturatedBlockR.data(),
                             wetInputBlockL.data(),
                             wetInputBlockR.data(),
                             compGainBlockL.data(),
                             compGainBlockR.data(),
                             driveAmountBlock.data(),
                             mixBlock.data(),
                             postGainBlockL.data(),
                             postGainBlockR.data(),
                             numSamples,
                             isMono,
                             msMode,
                             softClipActive,
                             analogStage,
                             tubeStage,
                             softClipper,
                             characterMode,
                             activeOsMode);

    // 6. Parallel Mix, Auto-Gain, Delta Audition, Output Trim, Smooth Bypass
    for (int i = 0; i < numSamples; ++i)
    {
        const double autoGainBlend = autoGainBlendBlock[static_cast<size_t>(i)];
        const double bypassBlend = bypassBlendSmoothed.getNextValue();
        const double deltaBlend = deltaBlendSmoothed.getNextValue();

        double msFade = 1.0;
        if (msCrossfadeSamplesRemaining > 0)
        {
            msFade = 1.0 - (static_cast<double>(msCrossfadeSamplesRemaining) / static_cast<double>(msCrossfadeTotalSamples));
            --msCrossfadeSamplesRemaining;
        }

        const double rawBypassL = alignedRawBypassBlockL[static_cast<size_t>(i)];
        const double rawBypassR = isMono ? rawBypassL : alignedRawBypassBlockR[static_cast<size_t>(i)];
        double processedOutL = 0.0;
        double processedOutR = 0.0;

        if (softClipActive)
        {
            // Oversampled path already performed phase-aligned Mix, sample-accurate Auto-Gain/Output Trim, M/S Decode, and SoftClip
            double referenceLeft = alignedDryBlockL[static_cast<size_t>(i)];
            double referenceRight = isMono ? referenceLeft : alignedDryBlockR[static_cast<size_t>(i)];
            if (msMode && !isMono)
            {
                const double dryMid = alignedDryBlockL[static_cast<size_t>(i)];
                const double drySide = alignedDryBlockR[static_cast<size_t>(i)];
                referenceLeft = decodeLeft(dryMid, drySide);
                referenceRight = decodeRight(dryMid, drySide);
            }

            const double clippedOutL = saturatedBlockL[static_cast<size_t>(i)];
            const double clippedOutR = isMono ? clippedOutL : saturatedBlockR[static_cast<size_t>(i)];

            const double deltaOutL = referenceLeft - clippedOutL;
            const double deltaOutR = referenceRight - clippedOutR;

            processedOutL = lerp(clippedOutL, deltaOutL, deltaBlend);
            processedOutR = lerp(clippedOutR, deltaOutR, deltaBlend);

            if (msFade < 1.0)
            {
                processedOutL = lerp(referenceLeft, processedOutL, msFade);
                processedOutR = lerp(referenceRight, processedOutR, msFade);
            }
        }
        else if (msMode && !isMono)
        {
            const double dryMid = alignedDryBlockL[static_cast<size_t>(i)];
            const double drySide = alignedDryBlockR[static_cast<size_t>(i)];
            // saturatedBlockL/R already contain phase-aligned dry/wet mixed Mid/Side from inside oversampler
            const double mixedMid = saturatedBlockL[static_cast<size_t>(i)];
            const double mixedSide = saturatedBlockR[static_cast<size_t>(i)];

            const double referenceLeft = decodeLeft(dryMid, drySide);
            const double referenceRight = decodeRight(dryMid, drySide);
            const double processedLeft = decodeLeft(mixedMid, mixedSide);
            const double processedRight = decodeRight(mixedMid, mixedSide);

            const double mixedGainMid = (1.0 - mixBlock[static_cast<size_t>(i)])
                                      + mixBlock[static_cast<size_t>(i)] * compGainBlockL[static_cast<size_t>(i)];
            const double mixedGainSide = (1.0 - mixBlock[static_cast<size_t>(i)])
                                       + mixBlock[static_cast<size_t>(i)] * compGainBlockR[static_cast<size_t>(i)];
            const double guideCompensation = 1.0 / std::sqrt(0.5 * (mixedGainMid * mixedGainMid + mixedGainSide * mixedGainSide));
            const double autoGainCompensation = lerp(1.0,
                                                     updateAutoGainCompensation(referenceLeft,
                                                                                referenceRight,
                                                                                processedLeft,
                                                                                processedRight,
                                                                                guideCompensation),
                                                     autoGainBlend);

            const double compensatedMid = mixedMid * autoGainCompensation * outputGainBlockL[static_cast<size_t>(i)];
            const double compensatedSide = mixedSide * autoGainCompensation * outputGainBlockR[static_cast<size_t>(i)];
            const double normalOutL = decodeLeft(compensatedMid, compensatedSide);
            const double normalOutR = decodeRight(compensatedMid, compensatedSide);

            const double deltaOutL = referenceLeft - processedLeft;
            const double deltaOutR = referenceRight - processedRight;

            processedOutL = lerp(normalOutL, deltaOutL, deltaBlend);
            processedOutR = lerp(normalOutR, deltaOutR, deltaBlend);

            if (msFade < 1.0)
            {
                processedOutL = lerp(referenceLeft, processedOutL, msFade);
                processedOutR = lerp(referenceRight, processedOutR, msFade);
            }
        }
        else
        {
            const double dryL = alignedDryBlockL[static_cast<size_t>(i)];
            // saturatedBlockL/R already contain phase-aligned dry/wet mixed audio from inside oversampler
            const double mixedLeft = saturatedBlockL[static_cast<size_t>(i)];
            double referenceRight = dryL;
            double mixedRight = mixedLeft;

            if (!isMono)
            {
                referenceRight = alignedDryBlockR[static_cast<size_t>(i)];
                mixedRight = saturatedBlockR[static_cast<size_t>(i)];
            }

            const double mixedGainLeft = (1.0 - mixBlock[static_cast<size_t>(i)])
                                       + mixBlock[static_cast<size_t>(i)] * compGainBlockL[static_cast<size_t>(i)];
            const double mixedGainRight = (1.0 - mixBlock[static_cast<size_t>(i)])
                                        + mixBlock[static_cast<size_t>(i)] * compGainBlockR[static_cast<size_t>(i)];
            const double guideCompensation = 1.0 / std::sqrt(0.5 * (mixedGainLeft * mixedGainLeft + mixedGainRight * mixedGainRight));
            const double autoGainCompensation = lerp(1.0,
                                                     updateAutoGainCompensation(dryL,
                                                                                referenceRight,
                                                                                mixedLeft,
                                                                                mixedRight,
                                                                                guideCompensation),
                                                     autoGainBlend);

            const double normalOutL = mixedLeft * autoGainCompensation * outputGainBlockL[static_cast<size_t>(i)];
            const double normalOutR = mixedRight * autoGainCompensation * outputGainBlockR[static_cast<size_t>(i)];

            const double deltaOutL = dryL - mixedLeft;
            const double deltaOutR = referenceRight - mixedRight;

            processedOutL = lerp(normalOutL, deltaOutL, deltaBlend);
            processedOutR = lerp(normalOutR, deltaOutR, deltaBlend);

            if (msFade < 1.0)
            {
                processedOutL = lerp(dryL, processedOutL, msFade);
                processedOutR = lerp(referenceRight, processedOutR, msFade);
            }
        }

        const double finalL = lerp(rawBypassL, processedOutL, bypassBlend);
        const double finalR = lerp(rawBypassR, processedOutR, bypassBlend);

        outL[i] = static_cast<float>(finalL);
        if (outR != nullptr)
            outR[i] = static_cast<float>(finalR);

        const double outAbsL = std::fabs(finalL);
        const double outAbsR = !isMono ? std::fabs(finalR) : outAbsL;
        transferPeakOutput = std::max(transferPeakOutput, std::max(outAbsL, outAbsR));

        const double outDbNormL = juce::jlimit(0.0, 1.0, (linToDb(std::max(outAbsL, 1.0e-6)) + 48.0) / 48.0);
        const double outDbNormR = juce::jlimit(0.0, 1.0, (linToDb(std::max(outAbsR, 1.0e-6)) + 48.0) / 48.0);
        vuOutStateL = outDbNormL + (outDbNormL > vuOutStateL ? vuAttackCoef : vuReleaseCoef) * (vuOutStateL - outDbNormL);
        vuOutStateR = outDbNormR + (outDbNormR > vuOutStateR ? vuAttackCoef : vuReleaseCoef) * (vuOutStateR - outDbNormR);
    }

    const float grLOut = powerOn ? static_cast<float>(vuGrStateL) : 0.0f;
    const float grROut = powerOn ? static_cast<float>(vuGrStateR) : 0.0f;
    const float inLOut = static_cast<float>(vuInStateL);
    const float inROut = static_cast<float>(vuInStateR);
    const float outLOut = static_cast<float>(vuOutStateL);
    const float outROut = static_cast<float>(vuOutStateR);

    uiGrLevelL.store(grLOut, std::memory_order_relaxed);
    uiGrLevelR.store(grROut, std::memory_order_relaxed);
    uiInputLevelL.store(inLOut, std::memory_order_relaxed);
    uiInputLevelR.store(inROut, std::memory_order_relaxed);
    uiOutputLevelL.store(outLOut, std::memory_order_relaxed);
    uiOutputLevelR.store(outROut, std::memory_order_relaxed);

    if (meterModeIdx == 1)
    {
        meterL.store(inLOut);
        meterR.store(inROut);
    }
    else if (meterModeIdx == 2)
    {
        meterL.store(outLOut);
        meterR.store(outROut);
    }
    else
    {
        meterL.store(grLOut);
        meterR.store(grROut);
    }

    transferInputDb.store(static_cast<float>(linToDb(std::max(transferPeakInput, 1.0e-6))));
    transferOutputDb.store(static_cast<float>(linToDb(std::max(transferPeakOutput, 1.0e-6))));
    transferReductionDb.store(powerOn ? static_cast<float>(transferPeakReduction) : 0.0f);
}
} // namespace NComp

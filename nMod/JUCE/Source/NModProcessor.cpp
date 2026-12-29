#include "NModProcessor.h"
#include <algorithm>
#include <cmath>

namespace NMod
{
namespace
{
constexpr double kMaxDelayMs    = 65.0;
constexpr double kTzRefDelayMs  = 2.6; // Constant dry reference delay in Through-Zero Flanger mode

inline double wrapTwoPi(double ph) noexcept
{
    ph = std::fmod(ph, nbundle::dsp::kTwoPi);
    if (ph < 0.0)
        ph += nbundle::dsp::kTwoPi;
    return ph;
}

inline double wrap01(double u) noexcept
{
    u -= std::floor(u);
    return (u < 0.0) ? (u + 1.0) : u;
}

inline double driftKnot(int idx) noexcept
{
    uint32_t x = static_cast<uint32_t>(idx & 1023);
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (static_cast<double>(x & 0xFFFFu) / 32767.5) - 1.0;
}

inline double evalDriftOctave(double u) noexcept
{
    const double f = std::floor(u);
    const int i1 = static_cast<int>(f);
    const double t = u - f;

    const double y0 = driftKnot(i1 - 1);
    const double y1 = driftKnot(i1);
    const double y2 = driftKnot(i1 + 1);
    const double y3 = driftKnot(i1 + 2);

    const double c0 = y1;
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return std::clamp(((c3 * t + c2) * t + c1) * t + c0, -1.0, 1.0);
}
} // namespace

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);

    const int maxSamples = static_cast<int>(std::ceil(kMaxDelayMs * 0.001 * sampleRate)) + 16;
    const int refSamples = static_cast<int>(std::ceil(12.0 * 0.001 * sampleRate)) + 16;

    for (int ch = 0; ch < 2; ++ch)
    {
        mainDelay[static_cast<size_t>(ch)].allocate(maxSamples);
        dryRefDelay[static_cast<size_t>(ch)].allocate(refSamples);
        dcBlock[static_cast<size_t>(ch)].prepare(sampleRate, 5.0);
    }
    subRefDelay.allocate(refSamples);

    smRate.reset(sampleRate, 0.025);
    smDepth.reset(sampleRate, 0.020);
    smFeedback.reset(sampleRate, 0.020);
    smEnvMod.reset(sampleRate, 0.020);
    smManual.reset(sampleRate, 0.020);
    smSpread.reset(sampleRate, 0.025);
    smWarmth.reset(sampleRate, 0.025);
    smWidth.reset(sampleRate, 0.020);
    smMix.reset(sampleRate, 0.015);
    smOutGain.reset(sampleRate, 0.015);
    smBypass.reset(sampleRate, 0.012);
    smTzfPolarity.reset(sampleRate, 0.025);

    smRate.setCurrentAndTargetValue(0.55);
    smDepth.setCurrentAndTargetValue(0.62);
    smFeedback.setCurrentAndTargetValue(0.14);
    smEnvMod.setCurrentAndTargetValue(0.0);
    smManual.setCurrentAndTargetValue(0.50);
    smSpread.setCurrentAndTargetValue(110.0 * nbundle::dsp::kPi / 180.0);
    smWarmth.setCurrentAndTargetValue(0.42);
    smWidth.setCurrentAndTargetValue(1.20);
    smMix.setCurrentAndTargetValue(0.50);
    smOutGain.setCurrentAndTargetValue(1.0);
    smBypass.setCurrentAndTargetValue(1.0);
    smTzfPolarity.setCurrentAndTargetValue(1.0);

    reset();
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    boundState = &state;
    pPower.bind(state,        params::power,        1.0f);
    pMode.bind(state,         params::mode,         0.0f);
    pSync.bind(state,         params::sync,         0.0f);
    pRate.bind(state,         params::rate,         0.55f);
    pSyncDiv.bind(state,      params::syncDiv,      8.0f);
    pDepth.bind(state,        params::depth,        62.0f);
    pFeedback.bind(state,     params::feedback,     14.0f);
    pEnvMod.bind(state,       params::envMod,       0.0f);
    pEnvInvert.bind(state,    params::envInvert,    0.0f);
    pExtSc.bind(state,        params::extSc,        0.0f);
    pTzf.bind(state,          params::tzf,          1.0f);
    pBarberpole.bind(state,   params::barberpole,   0.0f);
    pVoices.bind(state,       params::voices,       1.0f);
    pLfoShape.bind(state,     params::lfoShape,     0.0f);
    pCenterFreq.bind(state,   params::centerFreq,   50.0f);
    pHarmonicTrem.bind(state, params::harmonicTrem, 0.0f);
    pSpread.bind(state,       params::spread,       110.0f);
    pWarmth.bind(state,       params::warmth,       42.0f);
    pHpf.bind(state,          params::hpf,          95.0f);
    pWidth.bind(state,        params::width,        120.0f);
    pMix.bind(state,          params::mix,          50.0f);
    pOutput.bind(state,       params::output,       0.0f);
}

void Processor::reset() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto c = static_cast<size_t>(ch);
        mainDelay[c].reset();
        dryRefDelay[c].reset();
        for (auto& ap : phaserStages[c])
            ap.reset();
        for (int v = 0; v < kBarberpoleVoices; ++v)
        {
            for (auto& ap : barberStages[c][static_cast<size_t>(v)])
                ap.reset();
            barberFbState[c][static_cast<size_t>(v)] = 0.0;
            barberPrevU[c][static_cast<size_t>(v)]   = -1.0;
        }
        phaserFbState[c] = 0.0;
        delayFbState[c]  = 0.0;
        warmthLpf[c].reset();
        warmthPre[c].reset();
        bbdPreEmph[c].reset();
        bbdDeEmph[c].reset();
        bbdCompEnv[c] = 0.0;
        bbdExpEnv[c]  = 0.0;
        warmthSat[c].reset();
        fbSat[c].reset();
        dcBlock[c].reset();
        subHpfA[c].reset();
        subHpfB[c].reset();
        subLpfA[c].reset();
        subLpfB[c].reset();
    }
    subRefDelay.reset();

    lfoPhase        = 0.0;
    driftPos        = 0.0;
    lastCrossoverHz = -1.0;
    lastWarmth      = -1.0;
    lastMode        = -1;

    envInL = envInR = envOutL = envOutR = 1.0e-6;
    dynEnv = 0.0;
}

int Processor::computeLatencySamples(juce::AudioProcessorValueTreeState& state) const noexcept
{
    const bool powered = nbundle::dsp::loadBool(state, params::power, true);
    const int  mode    = std::clamp(nbundle::dsp::loadInt(state, params::mode, 0), 0, params::kModeCount - 1);
    const bool tzfOn   = nbundle::dsp::loadBool(state, params::tzf, true);
    return (powered && mode == params::kModeFlanger && tzfOn)
        ? static_cast<int>(std::lround(kTzRefDelayMs * 0.001 * sampleRate))
        : 0;
}

double Processor::evalLfoWave(double phaseRad, double driftCycles, int shapeIdx) noexcept
{
    switch (shapeIdx)
    {
        case params::kLfoTriangle:
        {
            const double p = wrapTwoPi(phaseRad);
            const double norm = p / nbundle::dsp::kTwoPi; // 0..1
            return (norm < 0.25) ? (norm * 4.0)
                 : (norm < 0.75) ? (2.0 - norm * 4.0)
                                 : (norm * 4.0 - 4.0);
        }

        case params::kLfoDrift:
        {
            const double n1 = evalDriftOctave(driftCycles * 1.5);
            const double n2 = evalDriftOctave(driftCycles * 3.17 + 19.7);
            return std::clamp(0.72 * n1 + 0.28 * n2, -1.0, 1.0);
        }

        case params::kLfoSine:
        default:
            return std::sin(phaseRad);
    }
}

double Processor::evalTremoloWave(double phaseRad, int shapeIdx) noexcept
{
    const double p = wrapTwoPi(phaseRad);
    const double s = std::sin(p);

    switch (shapeIdx)
    {
        case 0: // Optical Sine (classic smooth photocell)
            return s;

        case 1: // Tube Bias Warm (asymmetric rounded swell)
        {
            const double u = 0.5 + 0.5 * s;
            const double shaped = std::pow(std::clamp(u, 0.0, 1.0), 0.72);
            return shaped * 2.0 - 1.0;
        }

        case 2: // Vintage Triangle
        {
            const double norm = p / nbundle::dsp::kTwoPi; // 0..1
            const double tri = (norm < 0.25) ? (norm * 4.0)
                             : (norm < 0.75) ? (2.0 - norm * 4.0)
                                             : (norm * 4.0 - 4.0);
            return tri;
        }

        default: // Choppy Soft-Trapezoid (gated/rhythmic feel without clicks)
            return std::tanh(2.8 * s) / std::tanh(2.8);
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& state,
                        double hostBpm,
                        bool hostIsPlaying,
                        bool hasHostPpq,
                        double hostPpqPosition,
                        const juce::AudioBuffer<float>* sidechainBuffer) noexcept
{
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    const bool   powered        = pPower.loadBool();
    const int    mode           = std::clamp(pMode.loadInt(), 0, params::kModeCount - 1);
    const bool   syncOn         = pSync.loadBool();
    const double rateParam      = static_cast<double>(pRate.load());
    const int    divIdx         = std::clamp(pSyncDiv.loadInt(), 0, 11);
    const double depthPct       = static_cast<double>(pDepth.load());
    const double fbPct          = static_cast<double>(pFeedback.load());
    const double envModPct      = static_cast<double>(pEnvMod.load());
    const bool   envInvertOn    = pEnvInvert.loadBool();
    const bool   extScOn        = pExtSc.loadBool();
    const bool   tzfOn          = pTzf.loadBool();
    const int    barberpoleMode = std::clamp(pBarberpole.loadInt(), 0, params::kBarberpoleCount - 1);
    const int    voicesIdx      = std::clamp(pVoices.loadInt(), 0, params::kVoicesCount - 1);
    const int    lfoShapeIdx    = std::clamp(pLfoShape.loadInt(), 0, params::kLfoShapeCount - 1);
    const double centerFreqPct  = static_cast<double>(pCenterFreq.load());
    const bool   harmonicTremOn = pHarmonicTrem.loadBool();
    const double spreadDeg      = static_cast<double>(pSpread.load());
    const double warmthPct      = static_cast<double>(pWarmth.load());
    const double hpfHz          = static_cast<double>(pHpf.load());
    const double widthPct       = static_cast<double>(pWidth.load());
    const double mixPct         = static_cast<double>(pMix.load());
    const double outDb          = static_cast<double>(pOutput.load());

    const bool tzfLatencyActive   = (mode == params::kModeFlanger && tzfOn);
    const bool harmonicTremActive = (mode == params::kModeTremolo && harmonicTremOn);

    const int targetLatency = (powered && tzfLatencyActive)
        ? static_cast<int>(std::lround(kTzRefDelayMs * 0.001 * sampleRate))
        : 0;
    aLatencySamples.store(targetLatency, std::memory_order_relaxed);

    const double safeBpm = std::clamp(hostBpm > 10.0 ? hostBpm : 120.0, 30.0, 300.0);
    double targetRateHz = rateParam;
    if (syncOn)
    {
        const double periodMs = nbundle::dsp::syncDivisionToMs(divIdx, safeBpm);
        targetRateHz = std::clamp(1000.0 / std::max(25.0, periodMs), 0.05, 16.0);
    }

    // Lock synced LFO phase to host ppqPosition when transport is playing so rhythmic
    // modulation never drifts across loops or seeks.
    const bool ppqLocked = syncOn && hostIsPlaying && hasHostPpq
                        && std::isfinite(hostPpqPosition) && envModPct < 0.5;
    if (ppqLocked)
    {
        const double divBeats = nbundle::dsp::kSyncDivBeats[static_cast<size_t>(divIdx)];
        const double exactCycles = hostPpqPosition / std::max(1.0e-6, divBeats);
        lfoPhase = wrapTwoPi(std::fmod(exactCycles, 1.0) * nbundle::dsp::kTwoPi);
        double dMod = std::fmod(exactCycles, 1024.0);
        if (dMod < 0.0)
            dMod += 1024.0;
        driftPos = dMod;
    }

    smRate.setTargetValue(targetRateHz);
    smDepth.setTargetValue(std::clamp(depthPct * 0.01, 0.0, 1.0));
    smFeedback.setTargetValue(std::clamp(fbPct * 0.01, -0.95, 0.95));
    smEnvMod.setTargetValue(std::clamp(envModPct * 0.01, 0.0, 1.0));
    smManual.setTargetValue(std::clamp(centerFreqPct * 0.01, 0.0, 1.0));
    smSpread.setTargetValue(std::clamp(spreadDeg, 0.0, 180.0) * nbundle::dsp::kPi / 180.0);
    smWarmth.setTargetValue(std::clamp(warmthPct * 0.01, 0.0, 1.0));
    smWidth.setTargetValue(std::clamp(widthPct * 0.01, 0.0, 2.0));
    smMix.setTargetValue(std::clamp(mixPct * 0.01, 0.0, 1.0));
    smOutGain.setTargetValue(nbundle::dsp::dbToLin(outDb));
    smBypass.setTargetValue(powered ? 1.0 : 0.0);
    smTzfPolarity.setTargetValue((tzfLatencyActive && fbPct < -0.5) ? -1.0 : 1.0);

    // Update LR4 crossover (sub-bass protection OR Harmonic Tremolo low/high band split)
    const bool useSubSplit = (hpfHz > 21.0) || harmonicTremActive;
    const double crossoverTargetHz = harmonicTremActive
        ? (150.0 * std::pow(1200.0 / 150.0, std::clamp(centerFreqPct * 0.01, 0.0, 1.0)))
        : std::clamp(hpfHz, 20.0, 600.0);

    if (std::abs(crossoverTargetHz - lastCrossoverHz) > 0.25)
    {
        lastCrossoverHz = crossoverTargetHz;
        const double fc = std::clamp(crossoverTargetHz, 20.0, 2000.0);
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            // LR4 crossover: two cascaded 2nd-order Butterworth filters (Q = 0.70710678)
            subHpfA[c].setHighpass(sampleRate, fc, 0.70710678);
            subHpfB[c].setHighpass(sampleRate, fc, 0.70710678);
            subLpfA[c].setLowpass(sampleRate, fc, 0.70710678);
            subLpfB[c].setLowpass(sampleRate, fc, 0.70710678);
        }
    }

    // Update BBD / Analog Warmth tone filters when changed
    const bool isBbdMode = (mode == params::kModeChorus || mode == params::kModeDimension || mode == params::kModeFlanger);
    if (std::abs(warmthPct - lastWarmth) > 0.2 || mode != lastMode)
    {
        lastWarmth = warmthPct;
        lastMode   = mode;
        const double w = std::clamp(warmthPct * 0.01, 0.0, 1.0);
        // BBD HF rolloff: 19 kHz at 0% warmth down to ~2.9 kHz at 100% warmth
        const double lpfHz = 19000.0 * std::pow(2900.0 / 19000.0, w);
        const double lpfQ  = 0.7071 + w * 0.22; // gentle analog bump before rolloff
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            warmthLpf[c].setLowpass(sampleRate, lpfHz, lpfQ);
            // Gentle analog midrange/low-mid body shelf
            warmthPre[c].setShelf(sampleRate, 320.0, 0.7071, w * 1.4, false);
            if (isBbdMode && w > 0.005)
            {
                // Authentic NE570-style BBD compander pre-emphasis / de-emphasis tilt
                bbdPreEmph[c].setShelf(sampleRate, 1800.0, 0.7071,  w * 3.6, true);
                bbdDeEmph[c].setShelf(sampleRate,  1800.0, 0.7071, -w * 4.0, true);
            }
            else
            {
                bbdPreEmph[c].setUnity();
                bbdDeEmph[c].setUnity();
            }
        }
    }

    const int numVoices     = params::kVoiceCounts[static_cast<size_t>(voicesIdx)];
    const int numPhaserStg  = params::kPhaserStages[static_cast<size_t>(voicesIdx)];
    const double tzRefSamps = kTzRefDelayMs * 0.001 * sampleRate;
    const double msToSamps  = 0.001 * sampleRate;

    const double envCoeff    = std::exp(-1.0 / (0.045 * sampleRate));
    const double dynAttCoeff = std::exp(-1.0 / (0.008 * sampleRate));
    const double dynRelCoeff = std::exp(-1.0 / (0.120 * sampleRate));
    const double bbdAttCoeff = std::exp(-1.0 / (0.006 * sampleRate));
    const double bbdRelCoeff = std::exp(-1.0 / (0.070 * sampleRate));

    auto* leftPtr  = buffer.getWritePointer(0);
    auto* rightPtr = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    const float* scLeftPtr  = nullptr;
    const float* scRightPtr = nullptr;
    if (sidechainBuffer != nullptr && sidechainBuffer->getNumChannels() > 0 && sidechainBuffer->getNumSamples() >= numSamples)
    {
        scLeftPtr  = sidechainBuffer->getReadPointer(0);
        scRightPtr = (sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : scLeftPtr;
    }

    double lastLfoValL = 0.0;
    double lastLfoValR = 0.0;
    double lastPhaseL  = lfoPhase;
    double lastPhaseR  = lfoPhase;

    for (int i = 0; i < numSamples; ++i)
    {
        const double inL = static_cast<double>(leftPtr[i]);
        const double inR = rightPtr ? static_cast<double>(rightPtr[i]) : inL;

        // Input metering
        envInL = envInL * envCoeff + (inL * inL) * (1.0 - envCoeff);
        envInR = envInR * envCoeff + (inR * inR) * (1.0 - envCoeff);

        const double rateHz   = smRate.getNextValue();
        const double depth    = smDepth.getNextValue();
        const double fb       = smFeedback.getNextValue();
        const double envMod   = smEnvMod.getNextValue();
        const double manual   = smManual.getNextValue();
        const double spread   = smSpread.getNextValue();
        const double warmth   = smWarmth.getNextValue();
        const double width    = smWidth.getNextValue();
        const double mix      = smMix.getNextValue();
        const double outGain  = smOutGain.getNextValue();
        const double bypassW  = smBypass.getNextValue();
        const double tzfPol   = smTzfPolarity.getNextValue();

        const double manualOff = (manual - 0.5) * 2.0; // -1 .. +1 (0 at default 50%)

        // Envelope follower (fast 8 ms attack, smooth 120 ms release; internal or external sidechain)
        double detL = inL;
        double detR = inR;
        if (extScOn)
        {
            if (scLeftPtr != nullptr)
            {
                detL = static_cast<double>(scLeftPtr[i]);
                detR = scRightPtr ? static_cast<double>(scRightPtr[i]) : detL;
            }
            else
            {
                detL = 0.0;
                detR = 0.0;
            }
        }
        const double absDet   = std::max(std::abs(detL), std::abs(detR));
        const double dynCoeff = (absDet > dynEnv) ? dynAttCoeff : dynRelCoeff;
        dynEnv = dynEnv * dynCoeff + absDet * (1.0 - dynCoeff);
        const double envNorm  = std::clamp(dynEnv * 1.8, 0.0, 1.0);

        const double effDepth = envInvertOn
            ? std::clamp(depth * (1.0 - envNorm * envMod * 0.85), 0.0, 1.0)
            : std::clamp(depth * (1.0 - 0.55 * envMod) + envNorm * envMod * 0.65, 0.0, 1.0);
        const double effRateHz = ppqLocked
            ? targetRateHz
            : (envInvertOn
                   ? std::clamp(rateHz / (1.0 + envMod * envNorm * 1.25), 0.05, 16.0)
                   : std::clamp(rateHz * (1.0 + envMod * envNorm * 1.25), 0.05, 16.0));

        // Advance master LFO & continuous drift clock
        const double cycleInc = effRateHz / sampleRate;
        lfoPhase = wrapTwoPi(lfoPhase + nbundle::dsp::kTwoPi * cycleInc);
        driftPos += cycleInc;
        if (driftPos >= 1024.0)
            driftPos -= 1024.0;

        const double rawPhaseL = lfoPhase;
        const double rawPhaseR = wrapTwoPi(lfoPhase + spread);
        const double skewVal = static_cast<double>(lfoSkewAmt.load(std::memory_order_relaxed));
        auto skewPhase = [skewVal](double ph) noexcept -> double
        {
            if (std::abs(skewVal) < 1.0e-4)
                return ph;
            const double u = std::clamp(ph / nbundle::dsp::kTwoPi, 0.0, 1.0);
            const double gamma = std::pow(2.0, skewVal * 1.5);
            return std::pow(u, gamma) * nbundle::dsp::kTwoPi;
        };
        const double phaseL = skewPhase(rawPhaseL);
        const double phaseR = skewPhase(rawPhaseR);
        const double driftL = driftPos;
        const double driftR = driftPos + (spread / nbundle::dsp::kTwoPi) * 2.5;
        const double xFb = static_cast<double>(crossFbAmt.load(std::memory_order_relaxed));

        lastPhaseL = phaseL;
        lastPhaseR = phaseR;

        // LR4 crossover split (sub-bass mono protection OR Harmonic Tremolo low/high bands)
        double modInL = inL;
        double modInR = inR;
        double lowL = 0.0;
        double lowR = 0.0;
        double subMono = 0.0;
        if (useSubSplit)
        {
            lowL = subLpfB[0].process(subLpfA[0].process(inL));
            lowR = subLpfB[1].process(subLpfA[1].process(inR));
            subMono = 0.5 * (lowL + lowR);

            modInL = subHpfB[0].process(subHpfA[0].process(inL));
            modInR = subHpfB[1].process(subHpfA[1].process(inR));
        }

        // Push dry & sub references for Through-Zero Flanger phase coherence
        dryRefDelay[0].push(inL);
        dryRefDelay[1].push(inR);
        subRefDelay.push(subMono);

        // Authentic Roland/Boss MN3007 BBD compander front-end:
        // Run soft-knee NE570 compressor + HF pre-emphasis BEFORE the BBD delay line.
        double bbdInL = modInL;
        double bbdInR = modInR;
        if (isBbdMode && warmth > 0.005)
        {
            const double axL = std::abs(modInL);
            const double axR = std::abs(modInR);
            bbdCompEnv[0] = bbdCompEnv[0] * ((axL > bbdCompEnv[0]) ? bbdAttCoeff : bbdRelCoeff)
                          + axL * (1.0 - ((axL > bbdCompEnv[0]) ? bbdAttCoeff : bbdRelCoeff));
            bbdCompEnv[1] = bbdCompEnv[1] * ((axR > bbdCompEnv[1]) ? bbdAttCoeff : bbdRelCoeff)
                          + axR * (1.0 - ((axR > bbdCompEnv[1]) ? bbdAttCoeff : bbdRelCoeff));

            const double compGainL = 1.0 / (1.0 + warmth * 0.42 * bbdCompEnv[0]);
            const double compGainR = 1.0 / (1.0 + warmth * 0.42 * bbdCompEnv[1]);
            bbdInL = bbdPreEmph[0].process(modInL * compGainL);
            bbdInR = bbdPreEmph[1].process(modInR * compGainR);
        }

        double wetL = modInL;
        double wetR = modInR;

        if (mode == params::kModeChorus)
        {
            // Juno-style multi-voice BBD chorus
            const double fbAmt = fb * 0.48; // Musical chorus feedback ceiling
            const double writeL = bbdInL + fbSat[0].process(delayFbState[0] * fbAmt + delayFbState[1] * xFb);
            const double writeR = bbdInR + fbSat[1].process(delayFbState[1] * fbAmt + delayFbState[0] * xFb);
            mainDelay[0].push(writeL);
            mainDelay[1].push(writeR);

            double sumL = 0.0;
            double sumR = 0.0;
            const double invN = 1.0 / std::sqrt(static_cast<double>(numVoices));

            for (int v = 0; v < numVoices; ++v)
            {
                const double vNorm = static_cast<double>(v) / static_cast<double>(numVoices);
                const double vPhaseOffset = vNorm * nbundle::dsp::kTwoPi;
                const double vDriftOffset = static_cast<double>(v) * 3.73;
                const double lfoL = evalLfoWave(phaseL + vPhaseOffset, driftL + vDriftOffset, lfoShapeIdx);
                const double lfoR = evalLfoWave(phaseR + vPhaseOffset, driftR + vDriftOffset, lfoShapeIdx);

                // Slightly staggered base delays shifted by Manual control
                const double baseMs = std::clamp(6.2 + vNorm * 6.8 + manualOff * 4.5, 1.2, 24.0);
                const double modMs  = (effDepth * 4.4) * (0.85 + 0.3 * (v & 1));

                const double tapL = mainDelay[0].read((baseMs + lfoL * modMs) * msToSamps);
                const double tapR = mainDelay[1].read((baseMs + lfoR * modMs) * msToSamps);

                // Cross-pan subtle stereo bloom across multi-voices
                const double cross = (v & 1) ? 0.18 : 0.0;
                sumL += tapL * (1.0 - cross) + tapR * cross;
                sumR += tapR * (1.0 - cross) + tapL * cross;
            }

            wetL = sumL * invN;
            wetR = sumR * invN;
            delayFbState[0] = wetL;
            delayFbState[1] = wetR;

            lastLfoValL = evalLfoWave(phaseL, driftL, lfoShapeIdx);
            lastLfoValR = evalLfoWave(phaseR, driftR, lfoShapeIdx);
        }
        else if (mode == params::kModeDimension)
        {
            // Classic Roland Dimension D-style cross-coupled stereo widener with ultra-clean mono sum.
            const double fbAmt = fb * 0.30;
            mainDelay[0].push(bbdInL + fbSat[0].process(delayFbState[1] * fbAmt));
            mainDelay[1].push(bbdInR + fbSat[1].process(delayFbState[0] * fbAmt));

            const int pairs = std::max(1, numVoices / 2);
            const double invNorm = 1.0 / std::sqrt(static_cast<double>(pairs * 2));

            double sideAcc = 0.0;
            double midAcc  = 0.0;

            for (int p = 0; p < pairs; ++p)
            {
                const double pNorm = static_cast<double>(p) / static_cast<double>(pairs);
                const double pOff  = pNorm * nbundle::dsp::kPi;
                const double pDriftOff = static_cast<double>(p) * 4.19;
                const double lfoA  = evalLfoWave(phaseL + pOff, driftL + pDriftOff, lfoShapeIdx);
                const double lfoB  = evalLfoWave(phaseR + pOff, driftR + pDriftOff, lfoShapeIdx);

                const double baseA = std::clamp(4.6 + pNorm * 5.2 + manualOff * 3.0, 1.2, 18.0);
                const double baseB = std::clamp(5.4 + pNorm * 5.2 + manualOff * 3.0, 1.5, 19.0);
                const double exc   = 0.25 + effDepth * 3.1;

                const double tapL1 = mainDelay[0].read((baseA + lfoA * exc) * msToSamps);
                const double tapL2 = mainDelay[0].read((baseB - lfoA * exc) * msToSamps);
                const double tapR1 = mainDelay[1].read((baseA + lfoB * exc) * msToSamps);
                const double tapR2 = mainDelay[1].read((baseB - lfoB * exc) * msToSamps);

                midAcc  += 0.5 * ((tapL1 + tapL2) + (tapR1 + tapR2)) * 0.5;
                sideAcc += 0.5 * ((tapL1 - tapL2) + (tapR1 - tapR2)) * 0.72;
            }

            const double monoBlend = 0.5 * (modInL + modInR) * 0.45 + midAcc * invNorm * 0.55;
            const double stereoExp = sideAcc * invNorm * (0.75 + 0.55 * effDepth);
            wetL = monoBlend + stereoExp;
            wetR = monoBlend - stereoExp;

            delayFbState[0] = wetL;
            delayFbState[1] = wetR;

            lastLfoValL = evalLfoWave(phaseL, driftL, lfoShapeIdx);
            lastLfoValR = evalLfoWave(phaseR, driftR, lfoShapeIdx);
        }
        else if (mode == params::kModeFlanger)
        {
            // Through-Zero / Classic Jet Flanger with smooth bipolar feedback (zero click through 0%)
            const double fbGain = fb * 0.92;
            const double writeL = bbdInL + fbSat[0].process(delayFbState[0] * fbGain + delayFbState[1] * xFb);
            const double writeR = bbdInR + fbSat[1].process(delayFbState[1] * fbGain + delayFbState[0] * xFb);
            mainDelay[0].push(writeL);
            mainDelay[1].push(writeR);

            const double lfoL = evalLfoWave(phaseL, driftL, lfoShapeIdx);
            const double lfoR = evalLfoWave(phaseR, driftR, lfoShapeIdx);

            // Multi-voice flanging adds subtle dual/quad harmonic thickening when voices > 2
            const int flgTaps = (numVoices <= 2) ? 1 : (numVoices / 2);
            double sumL = 0.0;
            double sumR = 0.0;

            const double tzfBaseMs     = kTzRefDelayMs + manualOff * 2.1;
            const double classicBaseMs = 0.25 + manual * 4.8;

            for (int v = 0; v < flgTaps; ++v)
            {
                const double vOff = static_cast<double>(v) * (0.45 / static_cast<double>(flgTaps));
                const double vDriftOff = static_cast<double>(v) * 3.11;
                const double mL = evalLfoWave(phaseL + vOff * nbundle::dsp::kTwoPi, driftL + vDriftOff, lfoShapeIdx);
                const double mR = evalLfoWave(phaseR + vOff * nbundle::dsp::kTwoPi, driftR + vDriftOff, lfoShapeIdx);

                // In TZF mode, sweep symmetrically around kTzRefDelayMs (2.6 ms) at 50% Manual.
                // At 0% depth, Manual sweeps a parked comb filter cleanly across the full range.
                const double dMsL = tzfOn
                    ? std::clamp(tzfBaseMs + mL * (effDepth * 2.35), 0.20, 12.0)
                    : std::clamp(classicBaseMs + mL * (effDepth * 2.40), 0.20, 12.0);
                const double dMsR = tzfOn
                    ? std::clamp(tzfBaseMs + mR * (effDepth * 2.35), 0.20, 12.0)
                    : std::clamp(classicBaseMs + mR * (effDepth * 2.40), 0.20, 12.0);

                sumL += mainDelay[0].read(dMsL * msToSamps);
                sumR += mainDelay[1].read(dMsR * msToSamps);
            }

            const double invT = 1.0 / static_cast<double>(flgTaps);
            wetL = sumL * invT;
            wetR = sumR * invT;

            delayFbState[0] = wetL;
            delayFbState[1] = wetR;

            lastLfoValL = lfoL;
            lastLfoValR = lfoR;
        }
        else if (mode == params::kModePhaser)
        {
            // Logarithmic center frequency: 150 Hz .. 4056 Hz (exact 780 Hz at default 50%)
            // Plus signed envelope sweep (BOOST up / DUCK down) so Depth=0% + Env>0% gives a pure Envelope-Phaser!
            const double centerHz  = 150.0 * std::pow(4056.0 / 150.0, manual);
            const double envSign   = envInvertOn ? -1.0 : 1.0;
            const double envSweep  = envSign * envNorm * envMod * 1.65;
            const double centerLog = std::log(centerHz) + envSweep;
            const double fbGain    = fb * 0.88;

            if (barberpoleMode != params::kBarberpoleOff)
            {
                // True Shepard-tone Barberpole Phaser: 4 quadrature phase-staggered allpass banks
                // with raised-cosine (sin^2) crossfade windows (sum of 4 windows == 2.0 exactly).
                const bool sweepUp = (barberpoleMode == params::kBarberpoleUp);
                const double uBaseL = phaseL / nbundle::dsp::kTwoPi;
                const double uBaseR = phaseR / nbundle::dsp::kTwoPi;
                const double spanLog = depth * 2.15;

                double apSumL = 0.0;
                double apSumR = 0.0;

                for (int v = 0; v < kBarberpoleVoices; ++v)
                {
                    const auto vi = static_cast<size_t>(v);
                    const double vOff = static_cast<double>(v) * 0.25;
                    const double uL = sweepUp ? wrap01(uBaseL + vOff) : wrap01(vOff - uBaseL);
                    const double uR = sweepUp ? wrap01(uBaseR + vOff) : wrap01(vOff - uBaseR);

                    // Detect phase wrap at u=0/1 (where raised-cosine window == 0) and cleanly reset
                    // allpass & feedback state so frequency jump never rings into the rising crossfade.
                    if (barberPrevU[0][vi] >= 0.0 && std::abs(uL - barberPrevU[0][vi]) > 0.5)
                    {
                        for (auto& ap : barberStages[0][vi])
                            ap.reset();
                        barberFbState[0][vi] = 0.0;
                    }
                    if (barberPrevU[1][vi] >= 0.0 && std::abs(uR - barberPrevU[1][vi]) > 0.5)
                    {
                        for (auto& ap : barberStages[1][vi])
                            ap.reset();
                        barberFbState[1][vi] = 0.0;
                    }
                    barberPrevU[0][vi] = uL;
                    barberPrevU[1][vi] = uR;

                    // Raised-cosine window: 0 at wrap edges (u=0, 1) with zero derivative, 1 at center (u=0.5)
                    const double wL = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * uL));
                    const double wR = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * uR));

                    const double fL = std::clamp(std::exp(centerLog + (uL * 2.0 - 1.0) * spanLog), 70.0, sampleRate * 0.36);
                    const double fR = std::clamp(std::exp(centerLog + (uR * 2.0 - 1.0) * spanLog), 70.0, sampleRate * 0.36);

                    const double tanL = std::tan(nbundle::dsp::kPi * fL / sampleRate);
                    const double tanR = std::tan(nbundle::dsp::kPi * fR / sampleRate);
                    const double aL   = (tanL - 1.0) / (tanL + 1.0);
                    const double aR   = (tanR - 1.0) / (tanR + 1.0);

                    // Smoothly crossfade voice input & feedback from zero after reset for pop-free wraparound
                    const double fbScaleL = std::sqrt(wL);
                    const double fbScaleR = std::sqrt(wR);
                    const double inFadeL  = std::min(1.0, fbScaleL * 4.0);
                    const double inFadeR  = std::min(1.0, fbScaleR * 4.0);
                    double xL = modInL * inFadeL + std::tanh(barberFbState[0][vi] * fbGain * fbScaleL);
                    double xR = modInR * inFadeR + std::tanh(barberFbState[1][vi] * fbGain * fbScaleR);

                    for (int st = 0; st < numPhaserStg; ++st)
                    {
                        xL = barberStages[0][vi][static_cast<size_t>(st)].process(xL, aL);
                        xR = barberStages[1][vi][static_cast<size_t>(st)].process(xR, aR);
                    }

                    barberFbState[0][vi] = xL * fbScaleL;
                    barberFbState[1][vi] = xR * fbScaleR;

                    apSumL += wL * xL;
                    apSumR += wR * xR;
                }

                // Exact constant-gain normalization (sum of 4 quadrature Hann windows == 2.0)
                wetL = 0.55 * modInL + 0.65 * (0.5 * apSumL);
                wetR = 0.55 * modInR + 0.65 * (0.5 * apSumR);

                lastLfoValL = sweepUp ? (uBaseL * 2.0 - 1.0) : (1.0 - uBaseL * 2.0);
                lastLfoValR = sweepUp ? (uBaseR * 2.0 - 1.0) : (1.0 - uBaseR * 2.0);
            }
            else
            {
                // 4 / 6 / 8 / 12-stage optical allpass phaser with warm resonance
                const double lfoL = evalLfoWave(phaseL, driftL, lfoShapeIdx);
                const double lfoR = evalLfoWave(phaseR, driftR, lfoShapeIdx);

                const double spanLog = depth * 1.75;
                const double fL = std::clamp(std::exp(centerLog + lfoL * spanLog), 90.0, sampleRate * 0.36);
                const double fR = std::clamp(std::exp(centerLog + lfoR * spanLog), 90.0, sampleRate * 0.36);

                const double tanL = std::tan(nbundle::dsp::kPi * fL / sampleRate);
                const double tanR = std::tan(nbundle::dsp::kPi * fR / sampleRate);
                const double aL   = (tanL - 1.0) / (tanL + 1.0);
                const double aR   = (tanR - 1.0) / (tanR + 1.0);

                double xL = modInL + fbSat[0].process(phaserFbState[0] * fbGain + phaserFbState[1] * xFb);
                double xR = modInR + fbSat[1].process(phaserFbState[1] * fbGain + phaserFbState[0] * xFb);

                for (int st = 0; st < numPhaserStg; ++st)
                {
                    xL = phaserStages[0][static_cast<size_t>(st)].process(xL, aL);
                    xR = phaserStages[1][static_cast<size_t>(st)].process(xR, aR);
                }

                phaserFbState[0] = xL;
                phaserFbState[1] = xR;

                // Classic phaser notch requires blending phase-shifted signal with input inside wet path
                // so even at 100% Mix the phaser notches remain vivid and musical!
                wetL = 0.55 * modInL + 0.65 * xL;
                wetR = 0.55 * modInR + 0.65 * xR;

                lastLfoValL = lfoL;
                lastLfoValR = lfoR;
            }
        }
        else // params::kModeTremolo
        {
            // Optical / Bias / Harmonic Tremolo & Stereo Auto-Pan
            const double wL = evalTremoloWave(phaseL, voicesIdx);
            const double wR = evalTremoloWave(phaseR, voicesIdx);

            // Feedback acts as subtle optical pulse accent / harmonic shimmer in Tremolo mode
            const double accent = 1.0 + std::abs(fb) * 0.25;
            const double makeup = 1.0 + effDepth * 0.32;

            if (harmonicTremActive)
            {
                // Fender brownface Harmonic Tremolo: opposite-phase modulation of highs (+w) vs lows (-w)
                const double modHiL = 0.5 * (1.0 - wL);
                const double modHiR = 0.5 * (1.0 - wR);
                const double modLoL = 0.5 * (1.0 + wL);
                const double modLoR = 0.5 * (1.0 + wR);

                const double gHiL = std::clamp(1.0 - effDepth * std::pow(modHiL, 1.0 / accent), 0.0, 1.25);
                const double gHiR = std::clamp(1.0 - effDepth * std::pow(modHiR, 1.0 / accent), 0.0, 1.25);
                const double gLoL = std::clamp(1.0 - effDepth * std::pow(modLoL, 1.0 / accent), 0.0, 1.25);
                const double gLoR = std::clamp(1.0 - effDepth * std::pow(modLoR, 1.0 / accent), 0.0, 1.25);

                wetL = (lowL * gLoL + modInL * gHiL) * makeup;
                wetR = (lowR * gLoR + modInR * gHiR) * makeup;
            }
            else
            {
                const double modL = 0.5 * (1.0 - wL);
                const double modR = 0.5 * (1.0 - wR);

                const double gainL = std::clamp(1.0 - effDepth * std::pow(modL, 1.0 / accent), 0.0, 1.25);
                const double gainR = std::clamp(1.0 - effDepth * std::pow(modR, 1.0 / accent), 0.0, 1.25);

                wetL = modInL * gainL * makeup;
                wetR = modInR * gainR * makeup;
            }

            lastLfoValL = wL;
            lastLfoValR = wR;
        }

        // Analog Warmth stage (ADAA1 tanh saturation + post-BBD expander/de-emphasis + BBD LPF)
        if (warmth > 0.005)
        {
            wetL = warmthPre[0].process(wetL);
            wetR = warmthPre[1].process(wetR);

            const double drive = 1.0 + warmth * 1.45;
            const double bias  = (mode == params::kModeTremolo) ? (warmth * 0.14) : (warmth * 0.05);
            const double invD  = 1.0 / std::tanh(drive);
            wetL = warmthSat[0].process(wetL * drive, bias) * invD * (1.0 - warmth * 0.06)
                 + wetL * (warmth * 0.06);
            wetR = warmthSat[1].process(wetR * drive, bias) * invD * (1.0 - warmth * 0.06)
                 + wetR * (warmth * 0.06);

            if (isBbdMode)
            {
                // Post-BBD expander + complementary HF de-emphasis (authentic MN3007/NE570 compander tail)
                const double exL = std::abs(wetL);
                const double exR = std::abs(wetR);
                bbdExpEnv[0] = bbdExpEnv[0] * ((exL > bbdExpEnv[0]) ? bbdAttCoeff : bbdRelCoeff)
                             + exL * (1.0 - ((exL > bbdExpEnv[0]) ? bbdAttCoeff : bbdRelCoeff));
                bbdExpEnv[1] = bbdExpEnv[1] * ((exR > bbdExpEnv[1]) ? bbdAttCoeff : bbdRelCoeff)
                             + exR * (1.0 - ((exR > bbdExpEnv[1]) ? bbdAttCoeff : bbdRelCoeff));
                const double expGainL = 1.0 + warmth * 0.24 * bbdExpEnv[0];
                const double expGainR = 1.0 + warmth * 0.24 * bbdExpEnv[1];
                wetL = bbdDeEmph[0].process(wetL) * expGainL;
                wetR = bbdDeEmph[1].process(wetR) * expGainR;
            }

            wetL = warmthLpf[0].process(wetL);
            wetR = warmthLpf[1].process(wetR);
        }

        wetL = dcBlock[0].process(wetL);
        wetR = dcBlock[1].process(wetR);

        // Stereo Width M/S processing on the modulated wet band
        {
            const double mid  = 0.5 * (wetL + wetR);
            const double side = 0.5 * (wetL - wetR) * width;
            wetL = mid + side;
            wetR = mid - side;
        }

        // Smooth polarity inversion for Through-Zero Flanger negative-feedback null cancellation
        wetL *= tzfPol;
        wetR *= tzfPol;

        // Recombine clean mono sub-bass below HPF into the wet path (time-aligned in TZF mode)
        if (useSubSplit && !harmonicTremActive)
        {
            const double alignedSub = tzfLatencyActive ? subRefDelay.read(tzRefSamps) : subMono;
            wetL += alignedSub;
            wetR += alignedSub;
        }

        // Dry reference (time-aligned in TZF Flanger mode for true Through-Zero cancellation)
        const double dryL = tzfLatencyActive ? dryRefDelay[0].read(tzRefSamps) : inL;
        const double dryR = tzfLatencyActive ? dryRefDelay[1].read(tzRefSamps) : inR;

        // Wet/Dry mix + output gain + smooth bypass crossfade
        const double procL = (dryL * (1.0 - mix) + wetL * mix) * outGain;
        const double procR = (dryR * (1.0 - mix) + wetR * mix) * outGain;

        const double finalL = inL * (1.0 - bypassW) + procL * bypassW;
        const double finalR = inR * (1.0 - bypassW) + procR * bypassW;

        leftPtr[i] = static_cast<float>(finalL);
        if (rightPtr)
            rightPtr[i] = static_cast<float>(finalR);

        envOutL = envOutL * envCoeff + (finalL * finalL) * (1.0 - envCoeff);
        envOutR = envOutR * envCoeff + (finalR * finalR) * (1.0 - envCoeff);
    }

    const float inDbL  = static_cast<float>(std::clamp(nbundle::dsp::linToDb(std::sqrt(envInL)),  -60.0, 6.0));
    const float inDbR  = static_cast<float>(std::clamp(nbundle::dsp::linToDb(std::sqrt(envInR)),  -60.0, 6.0));
    const float outDbL = static_cast<float>(std::clamp(nbundle::dsp::linToDb(std::sqrt(envOutL)), -60.0, 6.0));
    const float outDbR = static_cast<float>(std::clamp(nbundle::dsp::linToDb(std::sqrt(envOutR)), -60.0, 6.0));

    aInDbL.store(inDbL, std::memory_order_relaxed);
    aInDbR.store(inDbR, std::memory_order_relaxed);
    aOutDbL.store(outDbL, std::memory_order_relaxed);
    aOutDbR.store(outDbR, std::memory_order_relaxed);

    aLfoPhaseL.store(static_cast<float>(lastPhaseL), std::memory_order_relaxed);
    aLfoPhaseR.store(static_cast<float>(lastPhaseR), std::memory_order_relaxed);
    aLfoValL.store(static_cast<float>(lastLfoValL), std::memory_order_relaxed);
    aLfoValR.store(static_cast<float>(lastLfoValR), std::memory_order_relaxed);

    const float activity = static_cast<float>(std::clamp(depthPct * 0.01 * mixPct * 0.01 * (powered ? 1.0 : 0.0), 0.0, 1.0));
    aModActivity.store(activity, std::memory_order_relaxed);
    aEffectiveRateHz.store(static_cast<float>(targetRateHz), std::memory_order_relaxed);
    aBpm.store(static_cast<float>(safeBpm), std::memory_order_relaxed);
    aSyncActive.store(syncOn, std::memory_order_relaxed);
    aMode.store(mode, std::memory_order_relaxed);
    aVoicesIdx.store(voicesIdx, std::memory_order_relaxed);
    aDepthPct.store(static_cast<float>(depthPct), std::memory_order_relaxed);
    aFeedbackPct.store(static_cast<float>(fbPct), std::memory_order_relaxed);
    aEnvModPct.store(static_cast<float>(envModPct), std::memory_order_relaxed);
    aDynEnv.store(static_cast<float>(std::clamp(dynEnv * 1.8, 0.0, 1.0)), std::memory_order_relaxed);
    aEnvInvert.store(envInvertOn, std::memory_order_relaxed);
    aExtSc.store(extScOn, std::memory_order_relaxed);
    aTzfActive.store(tzfOn, std::memory_order_relaxed);
    aBarberpole.store(barberpoleMode, std::memory_order_relaxed);
    aLfoShape.store(lfoShapeIdx, std::memory_order_relaxed);
    aCenterFreqPct.store(static_cast<float>(centerFreqPct), std::memory_order_relaxed);
    aHarmonicTrem.store(harmonicTremOn, std::memory_order_relaxed);
    aDriftPos.store(static_cast<float>(driftPos), std::memory_order_relaxed);
    aSpreadDeg.store(static_cast<float>(spreadDeg), std::memory_order_relaxed);
    aWarmthPct.store(static_cast<float>(warmthPct), std::memory_order_relaxed);
    aHpfHz.store(static_cast<float>(hpfHz), std::memory_order_relaxed);
    aWidthPct.store(static_cast<float>(widthPct), std::memory_order_relaxed);
    aMixPct.store(static_cast<float>(mixPct), std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeters() const noexcept
{
    MeterSnapshot m;
    m.inDbL           = aInDbL.load(std::memory_order_relaxed);
    m.inDbR           = aInDbR.load(std::memory_order_relaxed);
    m.outDbL          = aOutDbL.load(std::memory_order_relaxed);
    m.outDbR          = aOutDbR.load(std::memory_order_relaxed);
    m.lfoPhaseL       = aLfoPhaseL.load(std::memory_order_relaxed);
    m.lfoPhaseR       = aLfoPhaseR.load(std::memory_order_relaxed);
    m.lfoValL         = aLfoValL.load(std::memory_order_relaxed);
    m.lfoValR         = aLfoValR.load(std::memory_order_relaxed);
    m.modActivity     = aModActivity.load(std::memory_order_relaxed);
    m.effectiveRateHz = aEffectiveRateHz.load(std::memory_order_relaxed);
    m.bpm             = aBpm.load(std::memory_order_relaxed);
    m.syncActive      = aSyncActive.load(std::memory_order_relaxed);
    m.mode            = aMode.load(std::memory_order_relaxed);
    m.voicesIdx       = aVoicesIdx.load(std::memory_order_relaxed);
    m.depthPct        = aDepthPct.load(std::memory_order_relaxed);
    m.feedbackPct     = aFeedbackPct.load(std::memory_order_relaxed);
    m.envModPct       = aEnvModPct.load(std::memory_order_relaxed);
    m.dynEnv          = aDynEnv.load(std::memory_order_relaxed);
    m.envInvert       = aEnvInvert.load(std::memory_order_relaxed);
    m.extSc           = aExtSc.load(std::memory_order_relaxed);
    m.tzfActive       = aTzfActive.load(std::memory_order_relaxed);
    m.barberpole      = aBarberpole.load(std::memory_order_relaxed);
    m.lfoShape        = aLfoShape.load(std::memory_order_relaxed);
    m.centerFreqPct   = aCenterFreqPct.load(std::memory_order_relaxed);
    m.harmonicTrem    = aHarmonicTrem.load(std::memory_order_relaxed);
    m.driftPos        = aDriftPos.load(std::memory_order_relaxed);
    m.spreadDeg       = aSpreadDeg.load(std::memory_order_relaxed);
    m.warmthPct       = aWarmthPct.load(std::memory_order_relaxed);
    m.hpfHz           = aHpfHz.load(std::memory_order_relaxed);
    m.widthPct        = aWidthPct.load(std::memory_order_relaxed);
    m.mixPct          = aMixPct.load(std::memory_order_relaxed);
    return m;
}
} // namespace NMod

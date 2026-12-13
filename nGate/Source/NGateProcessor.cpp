#include "NGateProcessor.h"
#include <algorithm>
#include <cmath>

namespace NGate
{
void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    const int maxLookahead = static_cast<int>(std::ceil(sr * 0.015)) + 16;
    for (auto& dl : lookaheadDelay)
        dl.allocate(maxLookahead);

    detAttCoeff = 1.0 - std::exp(-1.0 / (sr * 0.0001)); // 0.1 ms fast peak capture
    detRelCoeff = 1.0 - std::exp(-1.0 / (sr * 0.008));  // 8 ms smooth release to prevent zero-crossing chatter
    historyHopSamples = std::max(64, static_cast<int>(std::round(sr / 125.0))); // ~8 ms per history point

    lastScHpfHz = -1.0;
    lastScLpfHz = -1.0;
    reset();
}

void Processor::reset() noexcept
{
    for (auto& dl : lookaheadDelay)
        dl.clear();
    for (auto& f : scHpfFilter)
        f.reset();
    for (auto& f : scLpfFilter)
        f.reset();
    for (auto& f : dynCloseLpf)
        f.reset();

    smoothedLookaheadSamples = 0.0;
    detectorEnv = 0.0;
    currentGainDb = 0.0;
    gateState = 0;
    holdCounter = 0;
    bypassBlend = 1.0;

    meterInL = meterInR = 0.0f;
    meterOutL = meterOutR = 0.0f;
    historySampleCounter = 0;
    blockInPeak = 0.0f;
    blockOutPeak = 0.0f;
    historyRing.fill({});
    historyWriteIdx.store(0, std::memory_order_relaxed);
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        const juce::AudioBuffer<float>* sidechainBuffer) noexcept
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool power       = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const int mode         = std::clamp(nbundle::dsp::loadInt(apvts, params::kMode, 0), 0, params::kModeCount - 1);
    const double threshDb  = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kThreshold, -36.0f));
    const double hystDb    = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kHysteresis, 4.0f));
    const double rawRange  = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kRange, -60.0f));
    const double attackMs  = std::max(0.05, static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kAttack, 1.5f)));
    const double holdMs    = std::max(0.0, static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kHold, 80.0f)));
    const double relMs     = std::max(5.0, static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kRelease, 180.0f)));
    const double lookMs    = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kLookahead, 2.0f)), 0.0, 10.0);
    const double scHpfHz   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kScHpf, 60.0f)), 20.0, 2000.0);
    const double scLpfHz   = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kScLpf, 16000.0f)), 500.0, 20000.0);
    const bool scListen    = nbundle::dsp::loadBool(apvts, params::kScListen, false);
    const bool extScReq    = nbundle::dsp::loadBool(apvts, params::kExtSc, false);
    const bool delta       = nbundle::dsp::loadBool(apvts, params::kDelta, false);
    const double dynClose  = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kDynClose, 0.0f)) * 0.01, 0.0, 1.0);
    const double mix       = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f)) * 0.01, 0.0, 1.0);
    const double outGain   = nbundle::dsp::dbToLin(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kOutput, 0.0f)));

    if (std::abs(scHpfHz - lastScHpfHz) > 0.5)
    {
        lastScHpfHz = scHpfHz;
        for (auto& f : scHpfFilter)
            f.setHighpass(sr, scHpfHz, 0.70710678);
    }
    if (std::abs(scLpfHz - lastScLpfHz) > 0.5)
    {
        lastScLpfHz = scLpfHz;
        for (auto& f : scLpfFilter)
            f.setLowpass(sr, scLpfHz, 0.70710678);
    }

    const bool hasExtSc = extScReq && (sidechainBuffer != nullptr)
                          && (sidechainBuffer->getNumChannels() > 0)
                          && (sidechainBuffer->getNumSamples() == numSamples);

    const double targetLookSamples = lookMs * 0.001 * sr;
    const double attCoeff = 1.0 - std::exp(-1.0 / (sr * attackMs * 0.001));
    const double relCoeff = 1.0 - std::exp(-1.0 / (sr * relMs * 0.001));
    const int holdSamples = static_cast<int>(std::round(holdMs * 0.001 * sr));
    const double closeThreshDb = threshDb - hystDb;

    const double rangeFloorDb = std::clamp(rawRange, -80.0, 0.0);
    const double upwardMaxBoostDb = (rawRange >= 0.0)
                                        ? std::clamp(rawRange, 0.0, 18.0)
                                        : std::clamp(-rawRange, 0.0, 18.0);

    const double bypassTarget = power ? 1.0 : 0.0;
    const double bypassCoeff = 1.0 - std::exp(-1.0 / (sr * 0.005));
    const double lookSmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.015));

    float maxInL = 0.0f, maxInR = 0.0f;
    float maxOutL = 0.0f, maxOutR = 0.0f;
    double lastKeyDb = -72.0;

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    const float* sc0 = hasExtSc ? sidechainBuffer->getReadPointer(0) : ch0;
    const float* sc1 = hasExtSc
                           ? ((sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : sc0)
                           : (ch1 != nullptr ? ch1 : ch0);

    for (int i = 0; i < numSamples; ++i)
    {
        bypassBlend += bypassCoeff * (bypassTarget - bypassBlend);
        smoothedLookaheadSamples += lookSmoothCoeff * (targetLookSamples - smoothedLookaheadSamples);

        const double inL = static_cast<double>(ch0[i]);
        const double inR = (ch1 != nullptr) ? static_cast<double>(ch1[i]) : inL;

        maxInL = std::max(maxInL, static_cast<float>(std::abs(inL)));
        maxInR = std::max(maxInR, static_cast<float>(std::abs(inR)));

        // Write main audio into lookahead delay lines
        lookaheadDelay[0].write(inL);
        if (numCh > 1)
            lookaheadDelay[1].write(inR);

        const double dryL = lookaheadDelay[0].readLinear(smoothedLookaheadSamples);
        const double dryR = (numCh > 1) ? lookaheadDelay[1].readLinear(smoothedLookaheadSamples) : dryL;

        // Sidechain filtering (un-delayed key)
        const double rawKeyL = static_cast<double>(sc0[i]);
        const double rawKeyR = static_cast<double>(sc1[i]);
        const double filtKeyL = scLpfFilter[0].process(scHpfFilter[0].process(rawKeyL));
        const double filtKeyR = scLpfFilter[1].process(scHpfFilter[1].process(rawKeyR));

        const double detAbs = std::max(std::abs(filtKeyL), std::abs(filtKeyR));
        const double detC = (detAbs > detectorEnv) ? detAttCoeff : detRelCoeff;
        detectorEnv += detC * (detAbs - detectorEnv);

        const double keyDb = std::clamp(nbundle::dsp::linToDb(detectorEnv), -96.0, 12.0);
        lastKeyDb = keyDb;

        // Gate / Expander state machine
        double targetGainDb = 0.0;

        if (mode == params::kUpwardExp)
        {
            if (keyDb < threshDb && keyDb > -75.0)
            {
                const double below = threshDb - keyDb;
                double boost = std::min(upwardMaxBoostDb, below * 0.65);
                if (keyDb < -65.0)
                    boost *= std::clamp((keyDb + 75.0) / 10.0, 0.0, 1.0);
                targetGainDb = boost;
                gateState = 1; // BOOST / ACTIVE
            }
            else
            {
                targetGainDb = 0.0;
                gateState = (keyDb >= threshDb) ? 1 : 0;
            }
        }
        else
        {
            if (keyDb >= threshDb)
            {
                gateState = 1; // OPEN
                holdCounter = holdSamples;
            }
            else if (gateState == 1 || gateState == 2)
            {
                if (keyDb >= closeThreshDb)
                {
                    gateState = 1; // Inside hysteresis window: stay open
                    holdCounter = holdSamples;
                }
                else if (holdCounter > 0)
                {
                    --holdCounter;
                    gateState = 2; // HOLD
                }
                else
                {
                    gateState = 0; // CLOSED
                }
            }

            if (mode == params::kGate)
            {
                targetGainDb = (gateState != 0) ? 0.0 : rangeFloorDb;
            }
            else if (mode == params::kExpander)
            {
                if (gateState != 0)
                {
                    targetGainDb = 0.0;
                }
                else
                {
                    const double below = std::max(0.0, closeThreshDb - keyDb);
                    targetGainDb = std::max(rangeFloorDb, -below * 2.0); // 3:1 downward expansion
                }
            }
            else // params::kDuckGate
            {
                targetGainDb = (gateState != 0) ? rangeFloorDb : 0.0;
            }
        }

        // Ballistics
        double envCoeff = relCoeff;
        if (mode == params::kDuckGate)
            envCoeff = (targetGainDb < currentGainDb) ? attCoeff : relCoeff;
        else
            envCoeff = (targetGainDb > currentGainDb) ? attCoeff : relCoeff;

        currentGainDb += envCoeff * (targetGainDb - currentGainDb);

        const double gainLin = nbundle::dsp::dbToLin(currentGainDb);

        double filteredL = dryL;
        double filteredR = dryR;
        if (dynClose > 1.0e-4)
        {
            const double closeAmount = std::clamp((1.0 - std::clamp(gainLin, 0.0, 1.0)) * dynClose, 0.0, 1.0);
            const double fc = std::clamp(20000.0 * std::pow(600.0 / 20000.0, closeAmount), 20.0, sr * 0.45);
            const double lpfCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * fc / sr);
            filteredL = dynCloseLpf[0].process(dryL, lpfCoeff);
            filteredR = dynCloseLpf[1].process(dryR, lpfCoeff);
        }
        else
        {
            dynCloseLpf[0].z1 = dryL;
            dynCloseLpf[1].z1 = dryR;
        }

        const double wetL = filteredL * gainLin * outGain;
        const double wetR = filteredR * gainLin * outGain;

        double procL = dryL * (1.0 - mix) + wetL * mix;
        double procR = dryR * (1.0 - mix) + wetR * mix;

        if (scListen)
        {
            procL = filtKeyL;
            procR = filtKeyR;
        }
        else if (delta)
        {
            procL = dryL - procL;
            procR = dryR - procR;
        }

        const double outL = dryL * (1.0 - bypassBlend) + procL * bypassBlend;
        const double outR = dryR * (1.0 - bypassBlend) + procR * bypassBlend;

        ch0[i] = static_cast<float>(outL);
        if (ch1 != nullptr)
            ch1[i] = static_cast<float>(outR);

        maxOutL = std::max(maxOutL, static_cast<float>(std::abs(outL)));
        maxOutR = std::max(maxOutR, static_cast<float>(std::abs(outR)));

        blockInPeak = std::max(blockInPeak, static_cast<float>(std::max(std::abs(inL), std::abs(inR))));
        blockOutPeak = std::max(blockOutPeak, static_cast<float>(std::max(std::abs(outL), std::abs(outR))));

        if (++historySampleCounter >= historyHopSamples)
        {
            historySampleCounter = 0;
            const uint32_t w = historyWriteIdx.load(std::memory_order_relaxed);
            historyRing[w % static_cast<uint32_t>(kHistorySize)] = {
                std::clamp(blockInPeak, 0.0f, 1.0f),
                std::clamp(blockOutPeak, 0.0f, 1.0f),
                static_cast<float>(currentGainDb),
                static_cast<float>(keyDb)
            };
            historyWriteIdx.store(w + 1, std::memory_order_release);
            blockInPeak = 0.0f;
            blockOutPeak = 0.0f;
        }
    }

    const float meterDecay = 0.85f;
    meterInL  = std::max(maxInL,  meterInL  * meterDecay);
    meterInR  = std::max(maxInR,  meterInR  * meterDecay);
    meterOutL = std::max(maxOutL, meterOutL * meterDecay);
    meterOutR = std::max(maxOutR, meterOutR * meterDecay);

    atomicInLDb.store(static_cast<float>(nbundle::dsp::linToDb(meterInL)), std::memory_order_relaxed);
    atomicInRDb.store(static_cast<float>(nbundle::dsp::linToDb(meterInR)), std::memory_order_relaxed);
    atomicOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(meterOutL)), std::memory_order_relaxed);
    atomicOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(meterOutR)), std::memory_order_relaxed);
    atomicGrDb.store(static_cast<float>(std::abs(currentGainDb)), std::memory_order_relaxed);
    atomicSignedGainDb.store(static_cast<float>(currentGainDb), std::memory_order_relaxed);
    atomicKeyDb.store(static_cast<float>(lastKeyDb), std::memory_order_relaxed);
    atomicGateState.store(gateState, std::memory_order_relaxed);
    atomicScListen.store(scListen, std::memory_order_relaxed);
    atomicExtScActive.store(hasExtSc, std::memory_order_relaxed);
    atomicDelta.store(delta, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inLDb        = atomicInLDb.load(std::memory_order_relaxed);
    s.inRDb        = atomicInRDb.load(std::memory_order_relaxed);
    s.outLDb       = atomicOutLDb.load(std::memory_order_relaxed);
    s.outRDb       = atomicOutRDb.load(std::memory_order_relaxed);
    s.grDb         = atomicGrDb.load(std::memory_order_relaxed);
    s.signedGainDb = atomicSignedGainDb.load(std::memory_order_relaxed);
    s.keyDb        = atomicKeyDb.load(std::memory_order_relaxed);
    s.gateState    = atomicGateState.load(std::memory_order_relaxed);
    s.scListen     = atomicScListen.load(std::memory_order_relaxed);
    s.extScActive  = atomicExtScActive.load(std::memory_order_relaxed);
    s.delta        = atomicDelta.load(std::memory_order_relaxed);
    return s;
}

std::array<HistoryPoint, Processor::kHistorySize> Processor::getHistory() const noexcept
{
    std::array<HistoryPoint, kHistorySize> out {};
    const uint32_t w = historyWriteIdx.load(std::memory_order_acquire);
    for (int i = 0; i < kHistorySize; ++i)
    {
        const uint32_t idx = (w + static_cast<uint32_t>(i)) % static_cast<uint32_t>(kHistorySize);
        out[static_cast<size_t>(i)] = historyRing[idx];
    }
    return out;
}
} // namespace NGate

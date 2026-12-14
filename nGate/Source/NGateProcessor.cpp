#include "NGateProcessor.h"
#include <algorithm>
#include <cmath>

namespace NGate
{
namespace
{
constexpr double kInvSqrt2 = 0.70710678118654752440;
constexpr double kButterworth4Q1 = 0.5411961001461970;
constexpr double kButterworth4Q2 = 1.3065629648763766;
} // namespace

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    const int maxLookahead = static_cast<int>(std::ceil(sr * 0.015)) + 16;
    for (auto& dl : lookaheadDelay)
        dl.allocate(maxLookahead);

    detAttCoeff = 1.0 - std::exp(-1.0 / (sr * 0.0001)); // 0.1 ms fast peak capture
    detRelCoeff = 1.0 - std::exp(-1.0 / (sr * 0.008));  // 8 ms smooth release to prevent zero-crossing chatter
    transFastCoeff = 1.0 - std::exp(-1.0 / (sr * 0.0004)); // 0.4 ms fast envelope tracker
    transSlowCoeff = 1.0 - std::exp(-1.0 / (sr * 0.018));  // 18 ms slow reference tracker
    historyHopSamples = std::max(64, static_cast<int>(std::round(sr / 125.0))); // ~8 ms per history point

    midiOutScratch.ensureSize(1024);

    lastScHpfHz = -1.0;
    lastScLpfHz = -1.0;
    lastScSlope = -1;
    lastSplitFreqHz = -1.0;
    reset();
}

void Processor::reset() noexcept
{
    for (auto& dl : lookaheadDelay)
        dl.clear();
    for (auto& f : scHpfA) f.reset();
    for (auto& f : scHpfB) f.reset();
    for (auto& f : scLpfA) f.reset();
    for (auto& f : scLpfB) f.reset();
    for (auto& f : dynCloseLpf)
        f.reset();
    for (auto& f : splitLpfA) f.reset();
    for (auto& f : splitLpfB) f.reset();
    for (auto& f : splitHpfA) f.reset();
    for (auto& f : splitHpfB) f.reset();
    for (auto& ch : gateCh)
        ch.reset();

    wasHpfActive = false;
    wasLpfActive = false;
    wasSplitGateActive = false;
    smoothedSplitGate = 0.0;

    smoothedLookaheadSamples = 0.0;
    bypassBlend = 1.0;
    smoothedScListen = 0.0;
    smoothedDelta = 0.0;
    smoothedMix = 1.0;
    smoothedOutGain = 1.0;
    smoothersInitialized = false;

    midiActiveNoteCount = 0;
    midiOutNoteActive = false;
    midiOutLastNote = 36;
    midiOutScratch.clear();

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
                        const juce::AudioBuffer<float>* sidechainBuffer,
                        juce::MidiBuffer* midiMessages) noexcept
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

    const double ratio     = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kRatio, 3.0f)), 1.2, 10.0);
    const double kneeDb    = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kKnee, 0.0f)), 0.0, 18.0);
    const int scSlope      = std::clamp(nbundle::dsp::loadInt(apvts, params::kScSlope, 1), 0, 1); // 0=12 dB/oct, 1=24 dB/oct
    const int stereoMode   = std::clamp(nbundle::dsp::loadInt(apvts, params::kStereoMode, 0), 0, params::kStereoModeCount - 1);
    const bool midiTrigger = nbundle::dsp::loadBool(apvts, params::kMidiTrigger, false);
    const bool midiOut     = nbundle::dsp::loadBool(apvts, params::kMidiOut, false);
    const int midiNote     = std::clamp(nbundle::dsp::loadInt(apvts, params::kMidiNote, 36), 0, 127);
    const int trigMode     = std::clamp(nbundle::dsp::loadInt(apvts, params::kTrigMode, 0), 0, params::kTrigModeCount - 1);
    const bool splitGate   = nbundle::dsp::loadBool(apvts, params::kSplitGate, false);
    const double splitFreqHz = std::clamp(static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kSplitFreq, 800.0f)), 150.0, 4000.0);

    const bool sc24dB = (scSlope == 1);
    const bool hpfActive = (scHpfHz > 21.0);
    const bool lpfActive = (scLpfHz < 19500.0);

    if (std::abs(scHpfHz - lastScHpfHz) > 0.5 || scSlope != lastScSlope)
    {
        lastScHpfHz = scHpfHz;
        for (int c = 0; c < 2; ++c)
        {
            if (sc24dB)
            {
                scHpfA[static_cast<size_t>(c)].setHighpass(sr, scHpfHz, kButterworth4Q1);
                scHpfB[static_cast<size_t>(c)].setHighpass(sr, scHpfHz, kButterworth4Q2);
            }
            else
            {
                scHpfA[static_cast<size_t>(c)].setHighpass(sr, scHpfHz, kInvSqrt2);
                scHpfB[static_cast<size_t>(c)].setUnity();
            }
        }
    }
    if (std::abs(scLpfHz - lastScLpfHz) > 0.5 || scSlope != lastScSlope)
    {
        lastScLpfHz = scLpfHz;
        for (int c = 0; c < 2; ++c)
        {
            if (sc24dB)
            {
                scLpfA[static_cast<size_t>(c)].setLowpass(sr, scLpfHz, kButterworth4Q1);
                scLpfB[static_cast<size_t>(c)].setLowpass(sr, scLpfHz, kButterworth4Q2);
            }
            else
            {
                scLpfA[static_cast<size_t>(c)].setLowpass(sr, scLpfHz, kInvSqrt2);
                scLpfB[static_cast<size_t>(c)].setUnity();
            }
        }
    }
    lastScSlope = scSlope;

    if (!hpfActive && wasHpfActive)
    {
        for (auto& f : scHpfA) f.reset();
        for (auto& f : scHpfB) f.reset();
    }
    if (!lpfActive && wasLpfActive)
    {
        for (auto& f : scLpfA) f.reset();
        for (auto& f : scLpfB) f.reset();
    }
    wasHpfActive = hpfActive;
    wasLpfActive = lpfActive;

    // Update LR4 Split-Band crossover coefficients (two cascaded 2nd-order Butterworth stages -> phase-coherent unity sum)
    if (std::abs(splitFreqHz - lastSplitFreqHz) > 0.5)
    {
        lastSplitFreqHz = splitFreqHz;
        for (int c = 0; c < 2; ++c)
        {
            splitLpfA[static_cast<size_t>(c)].setLowpass(sr, splitFreqHz, kInvSqrt2);
            splitLpfB[static_cast<size_t>(c)].setLowpass(sr, splitFreqHz, kInvSqrt2);
            splitHpfA[static_cast<size_t>(c)].setHighpass(sr, splitFreqHz, kInvSqrt2);
            splitHpfB[static_cast<size_t>(c)].setHighpass(sr, splitFreqHz, kInvSqrt2);
        }
    }
    if (splitGate && !wasSplitGateActive)
    {
        for (auto& f : splitLpfA) f.reset();
        for (auto& f : splitLpfB) f.reset();
        for (auto& f : splitHpfA) f.reset();
        for (auto& f : splitHpfB) f.reset();
    }
    wasSplitGateActive = splitGate;

    const bool hasExtSc = extScReq && (sidechainBuffer != nullptr)
                          && (sidechainBuffer->getNumChannels() > 0)
                          && (sidechainBuffer->getNumSamples() == numSamples);

    const double targetLookSamples = lookMs * 0.001 * sr;
    const double attCoeff = 1.0 - std::exp(-1.0 / (sr * attackMs * 0.001));
    const double relCoeff = 1.0 - std::exp(-1.0 / (sr * relMs * 0.001));
    const double highRelMs = std::max(2.0, relMs * 0.35);
    const double highRelCoeff = 1.0 - std::exp(-1.0 / (sr * highRelMs * 0.001));
    const int holdSamples = static_cast<int>(std::round(holdMs * 0.001 * sr));
    const double closeThreshDb = threshDb - hystDb;

    const double rangeFloorDb = std::clamp(rawRange, -80.0, 0.0);
    const double upwardMaxBoostDb = (rawRange >= 0.0)
                                        ? std::clamp(rawRange, 0.0, 18.0)
                                        : std::clamp(-rawRange, 0.0, 18.0);

    const double bypassTarget = power ? 1.0 : 0.0;
    const double scListenTarget = scListen ? 1.0 : 0.0;
    const double deltaTarget = delta ? 1.0 : 0.0;
    const double splitGateTarget = splitGate ? 1.0 : 0.0;
    const double smoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.005)); // 5 ms click-free smoothing
    const double lookSmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.015));

    if (!smoothersInitialized)
    {
        bypassBlend = bypassTarget;
        smoothedScListen = scListenTarget;
        smoothedDelta = deltaTarget;
        smoothedSplitGate = splitGateTarget;
        smoothedMix = mix;
        smoothedOutGain = outGain;
        smoothedLookaheadSamples = targetLookSamples;
        smoothersInitialized = true;
    }

    midiOutScratch.clear();
    if (!midiOut && midiOutNoteActive && midiMessages != nullptr)
    {
        midiOutScratch.addEvent(juce::MidiMessage::noteOff(1, midiOutLastNote), 0);
        midiOutNoteActive = false;
    }

    const bool hasMidiIn = (midiMessages != nullptr) && !midiMessages->isEmpty();
    auto midiIt  = hasMidiIn ? midiMessages->cbegin() : midiOutScratch.cbegin();
    auto midiEnd = hasMidiIn ? midiMessages->cend()   : midiOutScratch.cend();

    auto updateGateChannel = [&](GateChannelState& ch, double detAbs, bool midiOpen) noexcept -> double
    {
        const double detC = (detAbs > ch.detectorEnv) ? detAttCoeff : detRelCoeff;
        ch.detectorEnv += detC * (detAbs - ch.detectorEnv);

        // Dual-time-constant transient slope detector (0.4 ms fast vs 18 ms slow on peak-captured envelope)
        ch.envFast += transFastCoeff * (ch.detectorEnv - ch.envFast);
        ch.envSlow += transSlowCoeff * (ch.detectorEnv - ch.envSlow);

        double keyDb = std::clamp(nbundle::dsp::linToDb(ch.detectorEnv), -96.0, 12.0);
        if (trigMode == params::kTrigTransient)
        {
            const double fastDb = nbundle::dsp::linToDb(std::max(1.0e-4, ch.envFast));
            const double slowDb = nbundle::dsp::linToDb(std::max(1.0e-4, ch.envSlow));
            const double deltaDb = std::max(0.0, fastDb - slowDb);
            // Map positive attack slope (envFast - envSlow) onto intuitive -72..0 dB trigger scale
            // (+2.25 dB transient jump -> -36 dB default threshold; steady bleed ~0 dB -> -72 dB)
            keyDb = std::clamp(-72.0 + deltaDb * 16.0, -80.0, 0.0);
        }
        double targetGainDb = 0.0;

        if (midiTrigger)
        {
            if (midiOpen)
            {
                ch.gateState = 1;
                ch.holdCounter = holdSamples;
            }
            else if (ch.gateState == 1 || ch.gateState == 2)
            {
                if (ch.holdCounter > 0)
                {
                    --ch.holdCounter;
                    ch.gateState = 2;
                }
                else
                {
                    ch.gateState = 0;
                }
            }

            if (mode == params::kDuckGate)
                targetGainDb = (ch.gateState != 0) ? rangeFloorDb : 0.0;
            else if (mode == params::kUpwardExp)
                targetGainDb = (ch.gateState != 0) ? upwardMaxBoostDb : 0.0;
            else
                targetGainDb = (ch.gateState != 0) ? 0.0 : rangeFloorDb;
        }
        else if (mode == params::kUpwardExp)
        {
            const double slope = 1.0 - (1.0 / ratio);
            const double d = threshDb - keyDb; // positive when below threshold
            double rawBoost = 0.0;
            if (kneeDb <= 0.01)
            {
                rawBoost = (d > 0.0) ? (d * slope) : 0.0;
            }
            else
            {
                const double halfK = 0.5 * kneeDb;
                if (d <= -halfK)
                    rawBoost = 0.0;
                else if (d >= halfK)
                    rawBoost = d * slope;
                else
                {
                    const double u = d + halfK;
                    rawBoost = slope * (u * u) / (2.0 * kneeDb);
                }
            }

            if (keyDb > -75.0 && rawBoost > 0.0)
            {
                double boost = std::min(upwardMaxBoostDb, rawBoost);
                if (keyDb < -65.0)
                    boost *= std::clamp((keyDb + 75.0) / 10.0, 0.0, 1.0);
                targetGainDb = boost;
                ch.gateState = 1; // BOOST / ACTIVE
            }
            else
            {
                targetGainDb = 0.0;
                ch.gateState = (keyDb >= threshDb) ? 1 : 0;
            }
        }
        else
        {
            if (keyDb >= threshDb)
            {
                ch.gateState = 1; // OPEN
                ch.holdCounter = holdSamples;
            }
            else if (ch.gateState == 1 || ch.gateState == 2)
            {
                if (keyDb >= closeThreshDb)
                {
                    ch.gateState = 1; // Inside hysteresis window: stay open
                    ch.holdCounter = holdSamples;
                }
                else if (ch.holdCounter > 0)
                {
                    --ch.holdCounter;
                    ch.gateState = 2; // HOLD
                }
                else
                {
                    ch.gateState = 0; // CLOSED
                }
            }

            if (mode == params::kGate)
            {
                targetGainDb = (ch.gateState != 0) ? 0.0 : rangeFloorDb;
            }
            else if (mode == params::kExpander)
            {
                if (ch.gateState != 0)
                {
                    targetGainDb = 0.0;
                }
                else
                {
                    const double below = std::max(0.0, closeThreshDb - keyDb);
                    const double slope = ratio - 1.0;
                    double attenDb = 0.0;
                    if (kneeDb <= 0.01)
                    {
                        attenDb = -below * slope;
                    }
                    else if (below < kneeDb)
                    {
                        attenDb = -slope * (below * below) / (2.0 * kneeDb);
                    }
                    else
                    {
                        attenDb = -slope * (below - 0.5 * kneeDb);
                    }
                    targetGainDb = std::max(rangeFloorDb, attenDb);
                }
            }
            else // params::kDuckGate
            {
                targetGainDb = (ch.gateState != 0) ? rangeFloorDb : 0.0;
            }
        }

        // Ballistics (Low/full-band uses 1.0x release; High split-band uses 0.35x release)
        double envCoeff = relCoeff;
        double envCoeffHigh = highRelCoeff;
        if (mode == params::kDuckGate)
        {
            envCoeff     = (targetGainDb < ch.currentGainDb) ? attCoeff : relCoeff;
            envCoeffHigh = (targetGainDb < ch.highGainDb)    ? attCoeff : highRelCoeff;
        }
        else
        {
            envCoeff     = (targetGainDb > ch.currentGainDb) ? attCoeff : relCoeff;
            envCoeffHigh = (targetGainDb > ch.highGainDb)    ? attCoeff : highRelCoeff;
        }

        ch.currentGainDb += envCoeff     * (targetGainDb - ch.currentGainDb);
        ch.highGainDb    += envCoeffHigh * (targetGainDb - ch.highGainDb);
        return keyDb;
    };

    const bool isStereo = (numCh > 1);
    const bool isDualMono = isStereo && (stereoMode == params::kDualMono);
    const bool isMidSide = isStereo && (stereoMode == params::kMidSide);

    float maxInL = 0.0f, maxInR = 0.0f;
    float maxOutL = 0.0f, maxOutR = 0.0f;
    double lastKeyDb = -72.0;
    double lastDisplayGainDb = 0.0;
    int lastDisplayState = 0;

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = isStereo ? buffer.getWritePointer(1) : nullptr;
    const float* sc0 = hasExtSc ? sidechainBuffer->getReadPointer(0) : ch0;
    const float* sc1 = hasExtSc
                           ? ((sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : sc0)
                           : (ch1 != nullptr ? ch1 : ch0);

    for (int i = 0; i < numSamples; ++i)
    {
        // Process sample-accurate incoming MIDI triggers
        if (hasMidiIn)
        {
            while (midiIt != midiEnd && (*midiIt).samplePosition <= i)
            {
                const auto msg = (*midiIt).getMessage();
                if (msg.isNoteOn())
                    ++midiActiveNoteCount;
                else if (msg.isNoteOff())
                    midiActiveNoteCount = std::max(0, midiActiveNoteCount - 1);
                else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                    midiActiveNoteCount = 0;
                ++midiIt;
            }
        }
        const bool midiOpen = (midiActiveNoteCount > 0);

        bypassBlend              += smoothCoeff * (bypassTarget - bypassBlend);
        smoothedScListen         += smoothCoeff * (scListenTarget - smoothedScListen);
        smoothedDelta            += smoothCoeff * (deltaTarget - smoothedDelta);
        smoothedSplitGate        += smoothCoeff * (splitGateTarget - smoothedSplitGate);
        smoothedMix              += smoothCoeff * (mix - smoothedMix);
        smoothedOutGain          += smoothCoeff * (outGain - smoothedOutGain);
        smoothedLookaheadSamples += lookSmoothCoeff * (targetLookSamples - smoothedLookaheadSamples);

        const double inL = static_cast<double>(ch0[i]);
        const double inR = (ch1 != nullptr) ? static_cast<double>(ch1[i]) : inL;

        maxInL = std::max(maxInL, static_cast<float>(std::abs(inL)));
        maxInR = std::max(maxInR, static_cast<float>(std::abs(inR)));

        // Write main audio into lookahead delay lines
        lookaheadDelay[0].write(inL);
        if (isStereo)
            lookaheadDelay[1].write(inR);

        const double dryL = lookaheadDelay[0].readLinear(smoothedLookaheadSamples);
        const double dryR = isStereo ? lookaheadDelay[1].readLinear(smoothedLookaheadSamples) : dryL;

        // Sidechain filtering (un-delayed key, 12 or 24 dB/oct Butterworth, true bypass at extremes)
        double filtKeyL = static_cast<double>(sc0[i]);
        double filtKeyR = static_cast<double>(sc1[i]);
        if (hpfActive)
        {
            filtKeyL = scHpfA[0].process(filtKeyL);
            filtKeyR = scHpfA[1].process(filtKeyR);
            if (sc24dB)
            {
                filtKeyL = scHpfB[0].process(filtKeyL);
                filtKeyR = scHpfB[1].process(filtKeyR);
            }
        }
        if (lpfActive)
        {
            filtKeyL = scLpfA[0].process(filtKeyL);
            filtKeyR = scLpfA[1].process(filtKeyR);
            if (sc24dB)
            {
                filtKeyL = scLpfB[0].process(filtKeyL);
                filtKeyR = scLpfB[1].process(filtKeyR);
            }
        }

        double wetL = dryL;
        double wetR = dryR;
        double keyDb = -72.0;
        double dispGainDb = 0.0;
        int dispState = 0;

        auto applyDynClose = [&](double x, double gainLin, OnePoleLpf& lpf) noexcept -> double
        {
            if (dynClose > 1.0e-4)
            {
                const double closeAmount = std::clamp((1.0 - std::clamp(gainLin, 0.0, 1.0)) * dynClose, 0.0, 1.0);
                const double fc = std::clamp(20000.0 * std::pow(600.0 / 20000.0, closeAmount), 20.0, sr * 0.45);
                const double lpfCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * fc / sr);
                return lpf.process(x, lpfCoeff);
            }
            lpf.z1 = x;
            return x;
        };

        auto applyGateChannel = [&](int chIdx, double x, double gainLinLow, double gainLinHigh) noexcept -> double
        {
            const size_t idx = static_cast<size_t>(chIdx);
            const double filtered = applyDynClose(x, gainLinLow, dynCloseLpf[idx]);
            const double fullOut = filtered * gainLinLow;
            if (smoothedSplitGate > 1.0e-5)
            {
                const double lowBand  = splitLpfB[idx].process(splitLpfA[idx].process(filtered));
                const double highBand = splitHpfB[idx].process(splitHpfA[idx].process(filtered));
                const double splitOut = lowBand * gainLinLow + highBand * gainLinHigh;
                return fullOut + smoothedSplitGate * (splitOut - fullOut);
            }
            return fullOut;
        };

        if (isMidSide)
        {
            const double dryM = (dryL + dryR) * kInvSqrt2;
            const double dryS = (dryL - dryR) * kInvSqrt2;
            const double keyM = (filtKeyL + filtKeyR) * kInvSqrt2;
            const double keyS = (filtKeyL - filtKeyR) * kInvSqrt2;

            const double keyDbM = updateGateChannel(gateCh[0], std::abs(keyM), midiOpen);
            const double keyDbS = updateGateChannel(gateCh[1], std::abs(keyS), midiOpen);

            const double gainLinM  = nbundle::dsp::dbToLin(gateCh[0].currentGainDb);
            const double gainLinMH = nbundle::dsp::dbToLin(gateCh[0].highGainDb);
            const double gainLinS  = nbundle::dsp::dbToLin(gateCh[1].currentGainDb);
            const double gainLinSH = nbundle::dsp::dbToLin(gateCh[1].highGainDb);

            const double outM = applyGateChannel(0, dryM, gainLinM, gainLinMH);
            const double outS = applyGateChannel(1, dryS, gainLinS, gainLinSH);

            wetL = (outM + outS) * kInvSqrt2 * smoothedOutGain;
            wetR = (outM - outS) * kInvSqrt2 * smoothedOutGain;

            keyDb = std::max(keyDbM, keyDbS);
            dispGainDb = 0.5 * (gateCh[0].currentGainDb + gateCh[1].currentGainDb);
            dispState = (gateCh[0].gateState == 1 || gateCh[1].gateState == 1)
                            ? 1
                            : std::max(gateCh[0].gateState, gateCh[1].gateState);
        }
        else if (isDualMono)
        {
            const double keyDbL = updateGateChannel(gateCh[0], std::abs(filtKeyL), midiOpen);
            const double keyDbR = updateGateChannel(gateCh[1], std::abs(filtKeyR), midiOpen);

            const double gainLinL  = nbundle::dsp::dbToLin(gateCh[0].currentGainDb);
            const double gainLinLH = nbundle::dsp::dbToLin(gateCh[0].highGainDb);
            const double gainLinR  = nbundle::dsp::dbToLin(gateCh[1].currentGainDb);
            const double gainLinRH = nbundle::dsp::dbToLin(gateCh[1].highGainDb);

            wetL = applyGateChannel(0, dryL, gainLinL, gainLinLH) * smoothedOutGain;
            wetR = applyGateChannel(1, dryR, gainLinR, gainLinRH) * smoothedOutGain;

            keyDb = std::max(keyDbL, keyDbR);
            dispGainDb = 0.5 * (gateCh[0].currentGainDb + gateCh[1].currentGainDb);
            dispState = (gateCh[0].gateState == 1 || gateCh[1].gateState == 1)
                            ? 1
                            : std::max(gateCh[0].gateState, gateCh[1].gateState);
        }
        else // LINKED (or mono)
        {
            const double detAbs = isStereo ? std::max(std::abs(filtKeyL), std::abs(filtKeyR)) : std::abs(filtKeyL);
            keyDb = updateGateChannel(gateCh[0], detAbs, midiOpen);
            gateCh[1] = gateCh[0];

            const double gainLin     = nbundle::dsp::dbToLin(gateCh[0].currentGainDb);
            const double gainLinHigh = nbundle::dsp::dbToLin(gateCh[0].highGainDb);

            wetL = applyGateChannel(0, dryL, gainLin, gainLinHigh) * smoothedOutGain;
            wetR = isStereo ? (applyGateChannel(1, dryR, gainLin, gainLinHigh) * smoothedOutGain) : wetL;

            dispGainDb = gateCh[0].currentGainDb;
            dispState = gateCh[0].gateState;
        }

        lastKeyDb = keyDb;
        lastDisplayGainDb = dispGainDb;
        lastDisplayState = dispState;

        // Sample-accurate MIDI Note Output on gate open/close
        if (midiOut && midiMessages != nullptr)
        {
            const bool isGateOpen = (dispState != 0);
            if (isGateOpen && !midiOutNoteActive)
            {
                const double normVel = std::clamp((keyDb + 48.0) / 48.0, 0.0, 1.0);
                const int vel = std::clamp(static_cast<int>(std::lround(40.0 + normVel * 87.0)), 1, 127);
                midiOutScratch.addEvent(juce::MidiMessage::noteOn(1, midiNote, static_cast<juce::uint8>(vel)), i);
                midiOutNoteActive = true;
                midiOutLastNote = midiNote;
            }
            else if (!isGateOpen && midiOutNoteActive)
            {
                midiOutScratch.addEvent(juce::MidiMessage::noteOff(1, midiOutLastNote), i);
                midiOutNoteActive = false;
            }
            else if (midiOutNoteActive && midiNote != midiOutLastNote)
            {
                midiOutScratch.addEvent(juce::MidiMessage::noteOff(1, midiOutLastNote), i);
                const double normVel = std::clamp((keyDb + 48.0) / 48.0, 0.0, 1.0);
                const int vel = std::clamp(static_cast<int>(std::lround(40.0 + normVel * 87.0)), 1, 127);
                midiOutScratch.addEvent(juce::MidiMessage::noteOn(1, midiNote, static_cast<juce::uint8>(vel)), i);
                midiOutLastNote = midiNote;
            }
        }

        const double gatedL = dryL * (1.0 - smoothedMix) + wetL * smoothedMix;
        const double gatedR = dryR * (1.0 - smoothedMix) + wetR * smoothedMix;

        // Click-free smoothed Delta and SC Listen crossfades
        const double deltaL = dryL - gatedL;
        const double deltaR = dryR - gatedR;
        double procL = gatedL + smoothedDelta * (deltaL - gatedL);
        double procR = gatedR + smoothedDelta * (deltaR - gatedR);

        procL = procL + smoothedScListen * (filtKeyL - procL);
        procR = procR + smoothedScListen * (filtKeyR - procR);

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
                static_cast<float>(dispGainDb),
                static_cast<float>(keyDb)
            };
            historyWriteIdx.store(w + 1, std::memory_order_release);
            blockInPeak = 0.0f;
            blockOutPeak = 0.0f;
        }
    }

    // Consume any remaining MIDI events whose samplePosition >= numSamples
    if (hasMidiIn)
    {
        while (midiIt != midiEnd)
        {
            const auto msg = (*midiIt).getMessage();
            if (msg.isNoteOn())
                ++midiActiveNoteCount;
            else if (msg.isNoteOff())
                midiActiveNoteCount = std::max(0, midiActiveNoteCount - 1);
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                midiActiveNoteCount = 0;
            ++midiIt;
        }
    }

    if (midiMessages != nullptr && !midiOutScratch.isEmpty())
        midiMessages->addEvents(midiOutScratch, 0, numSamples, 0);

    const float meterDecay = 0.85f;
    meterInL  = std::max(maxInL,  meterInL  * meterDecay);
    meterInR  = std::max(maxInR,  meterInR  * meterDecay);
    meterOutL = std::max(maxOutL, meterOutL * meterDecay);
    meterOutR = std::max(maxOutR, meterOutR * meterDecay);

    atomicInLDb.store(static_cast<float>(nbundle::dsp::linToDb(meterInL)), std::memory_order_relaxed);
    atomicInRDb.store(static_cast<float>(nbundle::dsp::linToDb(meterInR)), std::memory_order_relaxed);
    atomicOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(meterOutL)), std::memory_order_relaxed);
    atomicOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(meterOutR)), std::memory_order_relaxed);
    atomicGrDb.store(static_cast<float>(std::abs(lastDisplayGainDb)), std::memory_order_relaxed);
    atomicSignedGainDb.store(static_cast<float>(lastDisplayGainDb), std::memory_order_relaxed);
    atomicKeyDb.store(static_cast<float>(lastKeyDb), std::memory_order_relaxed);
    atomicGateState.store(lastDisplayState, std::memory_order_relaxed);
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

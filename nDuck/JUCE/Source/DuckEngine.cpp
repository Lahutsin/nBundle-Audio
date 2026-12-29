#include "DuckEngine.h"

#include <cmath>

namespace NDuck
{
namespace
{
inline double wrapUnit(double value) noexcept
{
    return value - std::floor(value);
}

inline float readMono(const juce::AudioBuffer<float>& buffer, int sample) noexcept
{
    const int channels = buffer.getNumChannels();
    if (channels == 0 || sample >= buffer.getNumSamples())
        return 0.0f;

    float sum = 0.0f;
    for (int ch = 0; ch < channels; ++ch)
        sum += buffer.getSample(ch, sample);
    return sum / static_cast<float>(channels);
}
} // namespace

void DuckEngine::prepare(double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    envelopeRelease = static_cast<float>(std::exp(-1.0 / (kEnvelopeReleaseMs * 0.001 * sampleRate)));

    maxLookaheadSamples = static_cast<int>(std::ceil(kMaxLookaheadMs * 0.001 * sampleRate)) + 2;
    lookaheadBufSize = maxLookaheadSamples + 8;
    for (auto& buf : lookaheadBuf)
        buf.assign(static_cast<size_t>(lookaheadBufSize), 0.0f);

    for (auto* ramp : { &powerRamp, &depthRamp, &midDepthRamp, &highDepthRamp, &mixRamp, &outputRamp,
                        &rotateMixRamp, &rotateCosRamp, &rotateSinRamp, &monoRamp, &listenRamp,
                        &splitMixRamp, &threeBandMixRamp, &midWeightRamp, &sideWeightRamp, &deltaRamp, &lookaheadSamplesRamp })
        ramp->reset(sampleRate, kRampMs * 0.001);

    for (auto& r : rotators)
        r.prepare(sampleRate);

    analysis.prepare(sampleRate);
    reset();
}

void DuckEngine::reset()
{
    freePhase = 0.0;
    freeQn = 0.0;
    oneShotPos = 2.0;
    qnSinceTrigger = 1.0e9;
    oneShotPending = false;
    lastSyncPhase = 0.0f;

    scFilter.reset();
    scFilterFreq = scFilterQ = -1.0f;
    envelope = 0.0f;
    triggerArmed = true;
    samplesSinceTrigger = 1 << 30;

    for (auto& r : rotators) r.reset();
    monoSplitSide.reset();
    monoAllpassMid.reset();
    monoWasActive = false;
    for (auto& f : splitFilters) f.reset();
    for (auto& f : splitHighFilters) f.reset();
    for (auto& f : splitLowAllpass) f.reset();
    splitWasActive = false;
    threeBandWasActive = false;

    for (auto& buf : lookaheadBuf)
        std::fill(buf.begin(), buf.end(), 0.0f);
    lookaheadWriteIdx = 0;
    reportedLatencySamples = 0;

    smoothedGain = 1.0f;
    smoothedMidGain = 1.0f;
    smoothedHighGain = 1.0f;
    lastCurveValue = transitionFrom = 1.0f;
    lastMidCurveValue = transitionMidFrom = 1.0f;
    lastHighCurveValue = transitionHighFrom = 1.0f;
    samplesSinceCycleStart = 1.0e9;
    firstBlock = true;
    firstSample = true;
    displayPhase = 0.0f;
    currentDuckGain = 1.0f;
    blockMinGain = 1.0f;
    detectorPeak = 0.0f;
    analysis.reset();
}

void DuckEngine::updateFilters(const Settings& s) noexcept
{
    if (s.scFilter != scFilterType || s.scFreq != scFilterFreq || s.scQ != scFilterQ)
    {
        scFilterType = s.scFilter;
        scFilterFreq = s.scFreq;
        scFilterQ = s.scQ;

        switch (scFilterType)
        {
            case params::ScFilterType::lowPass:  scFilter.design(dsp::Biquad::Type::lowPass, sampleRate, s.scFreq, s.scQ); break;
            case params::ScFilterType::bandPass: scFilter.design(dsp::Biquad::Type::bandPass, sampleRate, s.scFreq, s.scQ); break;
            case params::ScFilterType::highPass: scFilter.design(dsp::Biquad::Type::highPass, sampleRate, s.scFreq, s.scQ); break;
            case params::ScFilterType::off: break;
        }
    }

    monoSplitSide.setFrequency(sampleRate, s.bassMonoFreq);
    monoAllpassMid.setFrequency(sampleRate, s.bassMonoFreq);
    const double lowXover = juce::jlimit(20.0, sampleRate * 0.42, static_cast<double>(s.splitFreq));
    const double highXover = juce::jlimit(lowXover * 1.25, sampleRate * 0.45, static_cast<double>(s.splitHighFreq));
    for (auto& f : splitFilters)
        f.setFrequency(sampleRate, lowXover);
    for (auto& f : splitHighFilters)
        f.setFrequency(sampleRate, highXover);
    for (auto& f : splitLowAllpass)
        f.setFrequency(sampleRate, highXover);
}

void DuckEngine::process(juce::AudioBuffer<float>& main,
                         const juce::AudioBuffer<float>* sidechain,
                         const juce::MidiBuffer& midi,
                         const Settings& s,
                         const Transport& transport) noexcept
{
    const int numSamples = main.getNumSamples();
    const int numChannels = juce::jmin(main.getNumChannels(), kMaxChannels);

    if (numSamples == 0 || numChannels == 0)
        return;

    updateFilters(s);
    analysis.setDownstreamChain(s.bassMono && numChannels == 2, s.bassMonoFreq);
    analysis.setMatchFrequency(s.matchFreq);

    // Timing ------------------------------------------------------------------------------
    const double bpm = transport.bpm > 1.0 ? transport.bpm : kFallbackBpm;
    const double qnPerSample = bpm / 60.0 / sampleRate;
    const double cycle = juce::jmax(1.0e-3, s.cycleQuarterNotes);
    const double cycleIncrement = qnPerSample / cycle;
    const bool syncMode = s.mode == params::TriggerMode::sync;
    const bool synced = syncMode && transport.isPlaying && transport.hasPpq;
    const double offset = static_cast<double>(juce::jlimit(-0.5f, 0.5f, s.offset));
    const int holdSamples = static_cast<int>(s.holdMs * 0.001 * sampleRate);

    // Ramps -------------------------------------------------------------------------------
    const float angle = juce::degreesToRadians(s.rotateDeg);
    const auto setTarget = [this] (juce::SmoothedValue<float>& ramp, float target)
    {
        if (firstBlock)
            ramp.setCurrentAndTargetValue(target);
        else
            ramp.setTargetValue(target);
    };

    const int targetLatencySamples = (s.mode == params::TriggerMode::audio || s.mode == params::TriggerMode::midi)
        ? juce::jlimit(0, maxLookaheadSamples, juce::roundToInt(juce::jlimit(0.0f, static_cast<float>(kMaxLookaheadMs), s.lookaheadMs) * 0.001 * sampleRate))
        : 0;
    reportedLatencySamples = targetLatencySamples;

    const int reqBank = juce::jlimit(0, kNumBanks - 1, s.curveBank);
    if (reqBank != lastSettingsBank)
    {
        lastSettingsBank = reqBank;
        activeBank = reqBank;
    }

    const float targetMidWeight = (s.channelMode == params::ChannelMode::side) ? 0.0f : 1.0f;
    const float targetSideWeight = (s.channelMode == params::ChannelMode::mid) ? 0.0f : 1.0f;

    setTarget(powerRamp, s.power ? 1.0f : 0.0f);
    setTarget(depthRamp, juce::jlimit(0.0f, 1.0f, s.depth));
    setTarget(midDepthRamp, juce::jlimit(0.0f, 1.0f, s.midDepth));
    setTarget(highDepthRamp, juce::jlimit(0.0f, 1.0f, s.highDepth));
    setTarget(mixRamp, juce::jlimit(0.0f, 1.0f, s.mix));
    setTarget(outputRamp, juce::Decibels::decibelsToGain(s.outputDb));
    setTarget(rotateMixRamp, s.rotateOn ? 1.0f : 0.0f);
    setTarget(rotateCosRamp, std::cos(angle));
    setTarget(rotateSinRamp, std::sin(angle));
    setTarget(monoRamp, s.bassMono && numChannels == 2 ? 1.0f : 0.0f);
    setTarget(listenRamp, s.scListen ? 1.0f : 0.0f);
    setTarget(splitMixRamp, (s.splitMode || s.threeBandMode) ? 1.0f : 0.0f);
    setTarget(threeBandMixRamp, s.threeBandMode ? 1.0f : 0.0f);
    setTarget(midWeightRamp, targetMidWeight);
    setTarget(sideWeightRamp, targetSideWeight);
    setTarget(deltaRamp, s.delta ? 1.0f : 0.0f);
    setTarget(lookaheadSamplesRamp, static_cast<float>(targetLatencySamples));
    firstBlock = false;

    // Fade length in samples, at most half a cycle so short rates still reach the curve.
    const double cycleSamples = 1.0 / juce::jmax(1.0e-9, cycleIncrement);
    const double fadeSamples = juce::jmin(static_cast<double>(s.fadeMs) * 0.001 * sampleRate, cycleSamples * 0.5);
    const auto raisedCosine = [] (double t) { return static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::pi * juce::jlimit(0.0, 1.0, t))); };

    // Minimum ~0.35 ms anti-click slew floor when smoothMs == 0 so vertical steps never click.
    const double effectiveSmoothMs = juce::jmax(0.35, static_cast<double>(s.smoothMs));
    const float smoothCoeff = static_cast<float>(std::exp(-1.0 / (effectiveSmoothMs * 0.001 * sampleRate)));

    const float scGain = juce::Decibels::decibelsToGain(s.scGainDb);
    const float thresholdGain = juce::Decibels::decibelsToGain(s.thresholdDb);
    const float rearmGain = juce::Decibels::decibelsToGain(s.thresholdDb - kTriggerHysteresisDb);
    const bool scActive = sidechain != nullptr && sidechain->getNumChannels() > 0;
    const juce::AudioBuffer<float>& detectorSource = scActive ? *sidechain : main;

    auto midiIterator = midi.cbegin();
    const auto midiEnd = midi.cend();

    float* const* data = main.getArrayOfWritePointers();
    float minGain = 1.0f;
    float peak = 0.0f;
    float phaseForDisplay = displayPhase;

    for (int i = 0; i < numSamples; ++i)
    {
        // 1. Triggers & MIDI Pattern Bank Switching --------------------------------------
        for (; midiIterator != midiEnd && (*midiIterator).samplePosition <= i; ++midiIterator)
        {
            const auto msg = (*midiIterator).getMessage();
            if (!msg.isNoteOn())
                continue;
            if (s.midiBankSwitch)
            {
                const int bankIdx = msg.getNoteNumber() - kMidiBankBaseNote;
                if (bankIdx >= 0 && bankIdx < kNumBanks)
                    activeBank = bankIdx;
            }
            if (s.mode == params::TriggerMode::midi)
                oneShotPending = true;
        }

        // Read the detector before the main buffer is modified at this sample.
        const float detector = readMono(detectorSource, i) * scGain;
        const float scForAnalysis = scActive ? detector : 0.0f;
        const float filtered = scFilterType == params::ScFilterType::off ? detector : static_cast<float>(scFilter.process(detector));
        const float level = std::abs(filtered);
        envelope = level > envelope ? level : envelope * envelopeRelease;
        peak = juce::jmax(peak, envelope);

        if (samplesSinceTrigger < (1 << 30))
            ++samplesSinceTrigger;

        if (s.mode == params::TriggerMode::audio)
        {
            if (triggerArmed && envelope >= thresholdGain && samplesSinceTrigger >= holdSamples)
            {
                oneShotPending = true;
                triggerArmed = false;
                samplesSinceTrigger = 0;
            }
            else if (!triggerArmed && envelope < rearmGain)
            {
                triggerArmed = true;
            }
        }

        // 2. Curve position (supports 8 MIDI-switchable banks & independent 3-band curves)
        const auto& activeLut = bankLutSet[static_cast<size_t>(activeBank)]
            ? bankLuts[static_cast<size_t>(activeBank)]
            : lut;
        const auto& lutLow  = (s.useBandCurves && bandLutSet[0]) ? bandLuts[0] : activeLut;
        const auto& lutMid  = (s.useBandCurves && bandLutSet[1]) ? bandLuts[1] : activeLut;
        const auto& lutHigh = (s.useBandCurves && bandLutSet[2]) ? bandLuts[2] : activeLut;

        float curveValue, midCurveValue, highCurveValue;
        double scopeQn;

        if (syncMode)
        {
            const double qn = synced ? transport.ppqPosition + static_cast<double>(i) * qnPerSample : freeQn;
            const double raw = synced ? qn / cycle : freePhase;
            const auto phase = static_cast<float>(wrapUnit(raw + offset));
            curveValue     = lookupLut(lutLow, phase);
            midCurveValue  = lookupLut(lutMid, phase);
            highCurveValue = lookupLut(lutHigh, phase);

            // Anticipate the jump to the next cycle: blend into curve(0) so it is reached exactly
            // on the beat instead of stepping there (a step "chews" the bass waveform).
            if (fadeSamples >= 1.0)
            {
                const double samplesToWrap = (1.0 - static_cast<double>(phase)) * cycleSamples;
                if (samplesToWrap < fadeSamples)
                {
                    const float w = raisedCosine(samplesToWrap / fadeSamples);
                    curveValue     = lutLow.front()  + (curveValue     - lutLow.front())  * w;
                    midCurveValue  = lutMid.front()  + (midCurveValue  - lutMid.front())  * w;
                    highCurveValue = lutHigh.front() + (highCurveValue - lutHigh.front()) * w;
                }
            }

            phaseForDisplay = phase;
            scopeQn = qn;

            if (phase < lastSyncPhase)
                ++cycleStartCount;
            lastSyncPhase = phase;

            if (!synced)
            {
                freePhase = wrapUnit(freePhase + cycleIncrement);
                freeQn += qnPerSample;
            }
        }
        else
        {
            if (oneShotPending)
            {
                // Positive offset skips into the curve, negative offset delays the start.
                oneShotPos = offset;
                oneShotPending = false;
                qnSinceTrigger = 0.0;
                ++cycleStartCount;
                transitionFrom     = lastCurveValue;
                transitionMidFrom  = lastMidCurveValue;
                transitionHighFrom = lastHighCurveValue;
                samplesSinceCycleStart = 0.0;
            }

            const bool running = oneShotPos >= 0.0 && oneShotPos < 1.0;
            const float posF = static_cast<float>(oneShotPos);
            curveValue     = running ? lookupLut(lutLow,  posF) : lutLow.back();
            midCurveValue  = running ? lookupLut(lutMid,  posF) : lutMid.back();
            highCurveValue = running ? lookupLut(lutHigh, posF) : lutHigh.back();

            // The hit cannot be predicted: glide from where the gain was into the curve.
            if (fadeSamples >= 1.0 && samplesSinceCycleStart < fadeSamples)
            {
                const float w = raisedCosine(samplesSinceCycleStart / fadeSamples);
                curveValue     = transitionFrom     + (curveValue     - transitionFrom)     * w;
                midCurveValue  = transitionMidFrom  + (midCurveValue  - transitionMidFrom)  * w;
                highCurveValue = transitionHighFrom + (highCurveValue - transitionHighFrom) * w;
            }
            samplesSinceCycleStart += 1.0;
            phaseForDisplay = static_cast<float>(juce::jlimit(0.0, 0.9999, oneShotPos));
            scopeQn = qnSinceTrigger;

            if (oneShotPos < 1.0)
                oneShotPos = juce::jmin(2.0, oneShotPos + cycleIncrement);
            qnSinceTrigger = juce::jmin(1.0e9, qnSinceTrigger + qnPerSample);
        }

        lastCurveValue     = curveValue;
        lastMidCurveValue  = midCurveValue;
        lastHighCurveValue = highCurveValue;

        // 3. Gains -----------------------------------------------------------------------
        const float depth = depthRamp.getNextValue();
        const float target = 1.0f - depth * (1.0f - curveValue);
        const float midDepth = midDepthRamp.getNextValue();
        const float midTarget = 1.0f - midDepth * (1.0f - midCurveValue);
        const float highDepth = highDepthRamp.getNextValue();
        const float highTarget = 1.0f - highDepth * (1.0f - highCurveValue);

        if (firstSample)
        {
            smoothedGain     = target;
            smoothedMidGain  = midTarget;
            smoothedHighGain = highTarget;
            firstSample = false;
        }
        else
        {
            smoothedGain     = target     + smoothCoeff * (smoothedGain     - target);
            smoothedMidGain  = midTarget  + smoothCoeff * (smoothedMidGain  - midTarget);
            smoothedHighGain = highTarget + smoothCoeff * (smoothedHighGain - highTarget);
        }

        const float reduction     = 1.0f - smoothedGain;
        const float midReduction  = 1.0f - smoothedMidGain;
        const float highReduction = 1.0f - smoothedHighGain;

        const float mix = mixRamp.getNextValue();
        const float fullGain = 1.0f - mix * reduction;
        const float midGain  = 1.0f - mix * midReduction;
        const float highGain = 1.0f - mix * highReduction;

        const float power = powerRamp.getNextValue();
        const float outputGain = outputRamp.getNextValue();
        const float rotateMix = rotateMixRamp.getNextValue();
        const float rotateCos = rotateCosRamp.getNextValue();
        const float rotateSin = rotateSinRamp.getNextValue();
        const float monoAmount = monoRamp.getNextValue();
        const float listen = listenRamp.getNextValue();
        const float splitMix = splitMixRamp.getNextValue();
        const float threeBandMix = threeBandMixRamp.getNextValue();
        const float midW = midWeightRamp.getNextValue();
        const float sideW = sideWeightRamp.getNextValue();
        const float deltaMix = deltaRamp.getNextValue();
        const float delaySamples = lookaheadSamplesRamp.getNextValue();

        // 4. Audio (4-point Catmull-Rom cubic fractional lookahead on main path) ---------
        std::array<float, kMaxChannels> raw {}, branchA {}, x {};
        const bool useDelay = delaySamples > 1.0e-4f && lookaheadBufSize > 4;
        const int d0 = useDelay ? static_cast<int>(delaySamples) : 0;
        const float t = useDelay ? (delaySamples - static_cast<float>(d0)) : 0.0f;
        const auto wrapIdx = [this](int idx) noexcept -> size_t
        {
            while (idx < 0) idx += lookaheadBufSize;
            while (idx >= lookaheadBufSize) idx -= lookaheadBufSize;
            return static_cast<size_t>(idx);
        };
        const size_t idxM1 = wrapIdx(lookaheadWriteIdx - d0 + 1);
        const size_t idx0  = wrapIdx(lookaheadWriteIdx - d0);
        const size_t idxP1 = wrapIdx(lookaheadWriteIdx - d0 - 1);
        const size_t idxP2 = wrapIdx(lookaheadWriteIdx - d0 - 2);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            const float inSample = data[ch][i];
            if (lookaheadBufSize > 1)
                lookaheadBuf[c][static_cast<size_t>(lookaheadWriteIdx)] = inSample;

            if (!useDelay)
            {
                raw[c] = inSample;
            }
            else if (d0 == 0)
            {
                // Causal quadratic interpolation for sub-1-sample lookahead ramp
                const float x0  = lookaheadBuf[c][idx0];
                const float xp1 = lookaheadBuf[c][idxP1];
                const float xp2 = lookaheadBuf[c][idxP2];
                raw[c] = 0.5f * (1.0f - t) * (2.0f - t) * x0
                       + t * (2.0f - t) * xp1
                       - 0.5f * t * (1.0f - t) * xp2;
            }
            else
            {
                const float xm1 = lookaheadBuf[c][idxM1];
                const float x0  = lookaheadBuf[c][idx0];
                const float xp1 = lookaheadBuf[c][idxP1];
                const float xp2 = lookaheadBuf[c][idxP2];
                const float t2 = t * t;
                const float t3 = t2 * t;
                raw[c] = 0.5f * ((2.0f * x0)
                               + (-xm1 + xp1) * t
                               + (2.0f * xm1 - 5.0f * x0 + 4.0f * xp1 - xp2) * t2
                               + (-xm1 + 3.0f * x0 - 3.0f * xp1 + xp2) * t3);
            }

            double re = 0.0, im = 0.0;
            rotators[c].process(static_cast<double>(raw[c]), re, im);
            branchA[c] = static_cast<float>(re);
            if (rotateMix > 1.0e-6f)
            {
                const double rotated = static_cast<double>(rotateCos) * re + static_cast<double>(rotateSin) * im;
                // Blend between 0-deg branchA and rotated (identical Hilbert group delay -> zero comb notches).
                x[c] = static_cast<float>(re + static_cast<double>(rotateMix) * (rotated - re));
            }
            else
            {
                x[c] = raw[c];
            }
        }

        if (lookaheadBufSize > 1)
        {
            ++lookaheadWriteIdx;
            if (lookaheadWriteIdx >= lookaheadBufSize)
                lookaheadWriteIdx = 0;
        }

        if (numChannels == 2)
        {
            if (monoAmount > 1.0e-6f)
            {
                const double mid = 0.5 * (static_cast<double>(x[0]) + static_cast<double>(x[1]));
                const double side = 0.5 * (static_cast<double>(x[0]) - static_cast<double>(x[1]));
                const double midAligned = monoAllpassMid.allpass(mid);
                double sideLow = 0.0, sideHigh = 0.0;
                monoSplitSide.split(side, sideLow, sideHigh);
                // Phase-coherent crossfade: low-side fades out while mid and high-side stay LR4-aligned.
                const double sideOut = sideHigh + (1.0 - static_cast<double>(monoAmount)) * sideLow;
                x[0] = static_cast<float>(midAligned + sideOut);
                x[1] = static_cast<float>(midAligned - sideOut);
                monoWasActive = true;
            }
            else if (monoWasActive)
            {
                monoSplitSide.reset();
                monoAllpassMid.reset();
                monoSplitSide.setFrequency(sampleRate, s.bassMonoFreq);
                monoAllpassMid.setFrequency(sampleRate, s.bassMonoFreq);
                monoWasActive = false;
            }
        }

        // 2-Band / 3-Band Phase-Coherent LR4 Split (skipped when fully in FULL mode)
        std::array<float, kMaxChannels> low {}, mid {}, high {}, dryForDelta {}, duckedPreOut {};
        if (splitMix > 1.0e-6f)
        {
            if (threeBandMix > 1.0e-6f)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const auto c = static_cast<size_t>(ch);
                    float rawLow = 0.0f, midHigh = 0.0f;
                    splitFilters[c].split(x[c], rawLow, midHigh);
                    low[c] = static_cast<float>(splitLowAllpass[c].allpass(static_cast<double>(rawLow)));
                    splitHighFilters[c].split(midHigh, mid[c], high[c]);
                    dryForDelta[c] = low[c] + mid[c] + high[c];
                }
                threeBandWasActive = true;
            }
            else
            {
                if (threeBandWasActive)
                {
                    const double lowXover = juce::jlimit(20.0, sampleRate * 0.42, static_cast<double>(s.splitFreq));
                    const double highXover = juce::jlimit(lowXover * 1.25, sampleRate * 0.45, static_cast<double>(s.splitHighFreq));
                    for (auto& f : splitHighFilters) { f.reset(); f.setFrequency(sampleRate, highXover); }
                    for (auto& f : splitLowAllpass)  { f.reset(); f.setFrequency(sampleRate, highXover); }
                    threeBandWasActive = false;
                }
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const auto c = static_cast<size_t>(ch);
                    splitFilters[c].split(x[c], low[c], high[c]);
                    mid[c] = 0.0f;
                    dryForDelta[c] = low[c] + high[c];
                }
            }
            splitWasActive = true;
        }
        else
        {
            if (splitWasActive)
            {
                const double lowXover = juce::jlimit(20.0, sampleRate * 0.42, static_cast<double>(s.splitFreq));
                const double highXover = juce::jlimit(lowXover * 1.25, sampleRate * 0.45, static_cast<double>(s.splitHighFreq));
                for (auto& f : splitFilters)     { f.reset(); f.setFrequency(sampleRate, lowXover); }
                for (auto& f : splitHighFilters) { f.reset(); f.setFrequency(sampleRate, highXover); }
                for (auto& f : splitLowAllpass)  { f.reset(); f.setFrequency(sampleRate, highXover); }
                splitWasActive = false;
                threeBandWasActive = false;
            }
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto c = static_cast<size_t>(ch);
                low[c] = x[c];
                mid[c] = 0.0f;
                high[c] = 0.0f;
                dryForDelta[c] = x[c];
            }
        }

        const float bandLowGain  = fullGain;
        const float bandMidGain  = fullGain + threeBandMix * (midGain - fullGain);
        const float bandHighGain = fullGain + splitMix * (highGain - fullGain);

        if (numChannels == 2 && (midW < 0.9999f || sideW < 0.9999f))
        {
            const float midLowGain  = 1.0f + midW  * (bandLowGain  - 1.0f);
            const float midMidGain  = 1.0f + midW  * (bandMidGain  - 1.0f);
            const float midHighGain = 1.0f + midW  * (bandHighGain - 1.0f);
            const float sideLowGain  = 1.0f + sideW * (bandLowGain  - 1.0f);
            const float sideMidGain  = 1.0f + sideW * (bandMidGain  - 1.0f);
            const float sideHighGain = 1.0f + sideW * (bandHighGain - 1.0f);

            const float lowMid   = 0.5f * (low[0]  + low[1]);
            const float lowSide  = 0.5f * (low[0]  - low[1]);
            const float midMid   = 0.5f * (mid[0]  + mid[1]);
            const float midSide  = 0.5f * (mid[0]  - mid[1]);
            const float highMid  = 0.5f * (high[0] + high[1]);
            const float highSide = 0.5f * (high[0] - high[1]);

            const float outMid  = lowMid  * midLowGain  + midMid  * midMidGain  + highMid  * midHighGain;
            const float outSide = lowSide * sideLowGain + midSide * sideMidGain + highSide * sideHighGain;
            duckedPreOut[0] = outMid + outSide;
            duckedPreOut[1] = outMid - outSide;
        }
        else
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto c = static_cast<size_t>(ch);
                duckedPreOut[c] = low[c] * bandLowGain + mid[c] * bandMidGain + high[c] * bandHighGain;
            }
        }

        float monoRaw = 0.0f, monoPre = 0.0f, monoPost = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            const float in = x[c];
            const float ducked = duckedPreOut[c] * outputGain;

            const float dryBypass = (rotateMix > 1.0e-6f && power > 1.0e-6f) ? branchA[c] : raw[c];
            float out = dryBypass + power * (ducked - dryBypass);
            const float deltaOut = power * (dryForDelta[c] - duckedPreOut[c]) * outputGain;
            out += deltaMix * (deltaOut - out);
            out += listen * (filtered - out);
            data[ch][i] = out;

            monoRaw += raw[c];
            monoPre += in;
            monoPost += out;
        }

        const float channelScale = 1.0f / static_cast<float>(numChannels);
        const float meteredDuck = 1.0f + power * (fullGain - 1.0f);
        minGain = juce::jmin(minGain, meteredDuck);
        currentDuckGain = meteredDuck;

        const float trackGain = 1.0f + power * (fullGain * outputGain - 1.0f);
        analysis.push({ scForAnalysis, monoRaw * channelScale, monoPre * channelScale, monoPost * channelScale,
                        meteredDuck, trackGain, phaseForDisplay, scopeQn },
                      scActive);
    }

    if (synced)
    {
        const double endQn = transport.ppqPosition + static_cast<double>(numSamples) * qnPerSample;
        freePhase = wrapUnit(endQn / cycle);
        freeQn = endQn;
    }

    analysis.endBlock();
    displayPhase = phaseForDisplay;
    blockMinGain = minGain;
    detectorPeak = peak;
}
} // namespace NDuck

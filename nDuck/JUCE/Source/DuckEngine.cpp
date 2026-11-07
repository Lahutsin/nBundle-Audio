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

    for (auto* ramp : { &powerRamp, &depthRamp, &mixRamp, &outputRamp, &rotateMixRamp, &rotateCosRamp, &rotateSinRamp,
                        &monoRamp, &listenRamp })
        ramp->reset(sampleRate, kRampMs * 0.001);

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

    smoothedGain = 1.0f;
    lastCurveValue = transitionFrom = 1.0f;
    samplesSinceCycleStart = 1.0e9;
    firstBlock = true;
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

    setTarget(powerRamp, s.power ? 1.0f : 0.0f);
    setTarget(depthRamp, juce::jlimit(0.0f, 1.0f, s.depth));
    setTarget(mixRamp, juce::jlimit(0.0f, 1.0f, s.mix));
    setTarget(outputRamp, juce::Decibels::decibelsToGain(s.outputDb));
    setTarget(rotateMixRamp, s.rotateOn ? 1.0f : 0.0f);
    setTarget(rotateCosRamp, std::cos(angle));
    setTarget(rotateSinRamp, std::sin(angle));
    setTarget(monoRamp, s.bassMono && numChannels == 2 ? 1.0f : 0.0f);
    setTarget(listenRamp, s.scListen ? 1.0f : 0.0f);
    firstBlock = false;

    // Fade length in samples, at most half a cycle so short rates still reach the curve.
    const double cycleSamples = 1.0 / juce::jmax(1.0e-9, cycleIncrement);
    const double fadeSamples = juce::jmin(static_cast<double>(s.fadeMs) * 0.001 * sampleRate, cycleSamples * 0.5);
    const auto raisedCosine = [] (double t) { return static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::pi * juce::jlimit(0.0, 1.0, t))); };

    const float smoothCoeff = s.smoothMs > 0.01f
        ? static_cast<float>(std::exp(-1.0 / (static_cast<double>(s.smoothMs) * 0.001 * sampleRate)))
        : 0.0f;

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
        // 1. Triggers --------------------------------------------------------------------
        for (; midiIterator != midiEnd && (*midiIterator).samplePosition <= i; ++midiIterator)
            if (s.mode == params::TriggerMode::midi && (*midiIterator).getMessage().isNoteOn())
                oneShotPending = true;

        // Read the detector before the main buffer is modified at this sample.
        const float detector = readMono(detectorSource, i) * scGain;
        const float scForAnalysis = scActive ? detector : 0.0f;
        const float filtered = scFilterType == params::ScFilterType::off ? detector : scFilter.process(detector);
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

        // 2. Curve position --------------------------------------------------------------
        float curveValue;
        double scopeQn;

        if (syncMode)
        {
            const double qn = synced ? transport.ppqPosition + static_cast<double>(i) * qnPerSample : freeQn;
            const double raw = synced ? qn / cycle : freePhase;
            const auto phase = static_cast<float>(wrapUnit(raw + offset));
            curveValue = lookupLut(lut, phase);

            // Anticipate the jump to the next cycle: blend into curve(0) so it is reached exactly
            // on the beat instead of stepping there (a step "chews" the bass waveform).
            if (fadeSamples >= 1.0)
            {
                const double samplesToWrap = (1.0 - static_cast<double>(phase)) * cycleSamples;
                if (samplesToWrap < fadeSamples)
                {
                    const float w = raisedCosine(samplesToWrap / fadeSamples);
                    curveValue = lut.front() + (curveValue - lut.front()) * w;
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
                transitionFrom = lastCurveValue;
                samplesSinceCycleStart = 0.0;
            }

            const bool running = oneShotPos >= 0.0 && oneShotPos < 1.0;
            curveValue = running ? lookupLut(lut, static_cast<float>(oneShotPos)) : lut.back();

            // The hit cannot be predicted: glide from where the gain was into the curve.
            if (fadeSamples >= 1.0 && samplesSinceCycleStart < fadeSamples)
                curveValue = transitionFrom + (curveValue - transitionFrom) * raisedCosine(samplesSinceCycleStart / fadeSamples);
            samplesSinceCycleStart += 1.0;
            phaseForDisplay = static_cast<float>(juce::jlimit(0.0, 0.9999, oneShotPos));
            scopeQn = qnSinceTrigger;

            if (oneShotPos < 1.0)
                oneShotPos = juce::jmin(2.0, oneShotPos + cycleIncrement);
            qnSinceTrigger = juce::jmin(1.0e9, qnSinceTrigger + qnPerSample);
        }

        lastCurveValue = curveValue;

        // 3. Gains -----------------------------------------------------------------------
        const float depth = depthRamp.getNextValue();
        const float target = 1.0f - depth * (1.0f - curveValue);
        smoothedGain = target + smoothCoeff * (smoothedGain - target);
        const float reduction = 1.0f - smoothedGain;

        const float mix = mixRamp.getNextValue();
        const float fullGain = 1.0f - mix * reduction;

        const float power = powerRamp.getNextValue();
        const float outputGain = outputRamp.getNextValue();
        const float rotateMix = rotateMixRamp.getNextValue();
        const float rotateCos = rotateCosRamp.getNextValue();
        const float rotateSin = rotateSinRamp.getNextValue();
        const float monoAmount = monoRamp.getNextValue();
        const float listen = listenRamp.getNextValue();

        // 4. Audio -----------------------------------------------------------------------
        std::array<float, kMaxChannels> raw {}, x {};
        for (int ch = 0; ch < numChannels; ++ch)
        {
            raw[static_cast<size_t>(ch)] = data[ch][i];
            float re, im;
            rotators[static_cast<size_t>(ch)].process(raw[static_cast<size_t>(ch)], re, im);
            const float rotated = rotateCos * re + rotateSin * im;
            x[static_cast<size_t>(ch)] = raw[static_cast<size_t>(ch)] + rotateMix * (rotated - raw[static_cast<size_t>(ch)]);
        }

        if (numChannels == 2)
        {
            const float mid = 0.5f * (x[0] + x[1]);
            const float side = 0.5f * (x[0] - x[1]);
            const float midAligned = monoAllpassMid.allpass(mid);
            float sideLow, sideHigh;
            monoSplitSide.split(side, sideLow, sideHigh);
            x[0] += monoAmount * ((midAligned + sideHigh) - x[0]);
            x[1] += monoAmount * ((midAligned - sideHigh) - x[1]);
        }

        float monoRaw = 0.0f, monoPre = 0.0f, monoPost = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            const float in = x[c];
            const float ducked = in * fullGain * outputGain;

            float out = raw[c] + power * (ducked - raw[c]);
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

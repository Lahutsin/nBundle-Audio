#include "NDelayProcessor.h"
#include <algorithm>

namespace NDelay
{
// ============================================================================
// FractionalDelayLine
// ============================================================================
void FractionalDelayLine::prepare(double sampleRate, double maxDelaySeconds)
{
    const int minSize = static_cast<int>(std::ceil(sampleRate * maxDelaySeconds)) + 16;
    int pow2 = 1024;
    while (pow2 < minSize)
        pow2 <<= 1;

    buffer.assign(static_cast<size_t>(pow2), 0.0f);
    mask = pow2 - 1;
    writePos = 0;
    maxDelaySamples = static_cast<float>(sampleRate * (maxDelaySeconds - 0.05));
}

void FractionalDelayLine::reset() noexcept
{
    std::fill(buffer.begin(), buffer.end(), 0.0f);
    writePos = 0;
}

// ============================================================================
// Processor
// ============================================================================
void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    delayL.prepare(sampleRate, 2.65);
    delayR.prepare(sampleRate, 2.65);
    dcL.prepare(sampleRate, 5.0);
    dcR.prepare(sampleRate, 5.0);
    diffL.prepare(sampleRate, { 4.37, 7.19, 11.53, 17.89 });
    diffR.prepare(sampleRate, { 4.73, 7.61, 12.17, 18.71 });
    pitchL.prepare(sampleRate);
    pitchR.prepare(sampleRate);

    reset();
    prepared = true;
}

void Processor::reset() noexcept
{
    delayL.reset();
    delayR.reset();
    hpfL.reset();
    hpfR.reset();
    lpfL.reset();
    lpfR.reset();
    modeLpfL.reset();
    modeLpfR.reset();
    satL.reset();
    satR.reset();
    dcL.reset();
    dcR.reset();
    diffL.reset();
    diffR.reset();
    pitchL.reset();
    pitchR.reset();

    lfoPhase = 0.0;
    flutterPhase = 0.0;
    wowPhase = 0.0;
    duckEnv = 0.0f;
    duckGainSmooth = 1.0f;

    smoothDelaySamplesL = 0.375 * sampleRate;
    smoothDelaySamplesR = 0.375 * sampleRate;
    fadeL.reset(smoothDelaySamplesL);
    fadeR.reset(smoothDelaySamplesR);
    smoothOutputGain = 1.0f;
    smoothCrossFb = 0.0f;
    smoothDiffusion = 0.0f;
    smoothFreeze = 0.0f;
    smoothKillDry = 0.0f;
    smoothMsMode = 0.0f;
    smoothPitchMix = 0.0f;
    freezeRmsSq = 0.0f;
    freezeTargetRms = 0.25f;
    freezeStabGain = 1.0f;
}

float Processor::toDb(float linear) noexcept
{
    return linear > 1.0e-5f ? std::max(-60.0f, 20.0f * std::log10(linear)) : -60.0f;
}

float Processor::safetySoftLimit(float x) noexcept
{
    // Musical soft-ceiling around +-1.15 that guarantees absolute stability even at 110% feedback
    constexpr float ceiling = 1.15f;
    const float y = ceiling * std::tanh(x / ceiling);
    return juce::jlimit(-1.5f, 1.5f, y);
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm,
                        const juce::AudioBuffer<float>* sidechainBuffer)
{
    if (!prepared)
        return;

    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const double safeBpm = (hostBpm >= 20.0 && hostBpm <= 300.0) ? hostBpm : 120.0;

    // Read parameters via shared NBundleDsp helpers
    const bool powerOn     = nbundle::dsp::loadBool(apvts, params::power, true);
    const int  modeIdx     = juce::jlimit(0, params::kModeCount - 1,
                                          nbundle::dsp::loadInt(apvts, params::mode, params::kModeTape));
    const bool pingPongOn  = nbundle::dsp::loadBool(apvts, params::pingPong, false);
    const bool syncOn      = nbundle::dsp::loadBool(apvts, params::sync, false);
    const bool linkOn      = nbundle::dsp::loadBool(apvts, params::link, true);
    const bool freezeOn    = nbundle::dsp::loadBool(apvts, params::freeze, false);
    const int  timeModeIdx = juce::jlimit(0, params::kTimeModeCount - 1,
                                          nbundle::dsp::loadInt(apvts, params::timeMode, params::kTimeModeRepitch));
    const int  tapPatternIdx = juce::jlimit(0, params::kTapPatternCount - 1,
                                            nbundle::dsp::loadInt(apvts, params::tapPattern, params::kTapPatternSingle));
    const int  pitchFbIdx    = juce::jlimit(0, params::kPitchFbCount - 1,
                                            nbundle::dsp::loadInt(apvts, params::pitchFb, params::kPitchFbOff));
    const bool msModeOn      = nbundle::dsp::loadBool(apvts, params::msMode, false);
    const bool isFadeMode        = (timeModeIdx == params::kTimeModeFade);
    const bool effectivePingPong = pingPongOn || (modeIdx == params::kModePingPong);
    const bool useMultiTap       = (tapPatternIdx != params::kTapPatternSingle);
    const auto& tapSpec          = params::getTapPatternSpec(tapPatternIdx);

    std::array<float, 5> tapGainL {}, tapGainR {};
    if (useMultiTap)
    {
        for (int t = 0; t < tapSpec.count; ++t)
        {
            const auto& td = tapSpec.taps[static_cast<size_t>(t)];
            const float panAngle = (td.pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
            tapGainL[static_cast<size_t>(t)] = td.gain * std::cos(panAngle) * tapSpec.normGain;
            tapGainR[static_cast<size_t>(t)] = td.gain * std::sin(panAngle) * tapSpec.normGain;
        }
    }

    float pitchRatioL = 1.0f;
    float pitchRatioR = 1.0f;
    switch (pitchFbIdx)
    {
        case params::kPitchFbOctUp:   pitchRatioL = 2.0f;         pitchRatioR = 2.0f;         break;
        case params::kPitchFbOctDown: pitchRatioL = 0.5f;         pitchRatioR = 0.5f;         break;
        case params::kPitchFbFifthUp: pitchRatioL = 1.49830708f;  pitchRatioR = 1.49830708f;  break;
        case params::kPitchFbDetune:  pitchRatioL = 1.00521216f;  pitchRatioR = 0.99481487f;  break;
        default: break;
    }

    const float rawTimeL  = nbundle::dsp::loadFloat(apvts, params::timeL, 375.0f);
    const float rawTimeR  = nbundle::dsp::loadFloat(apvts, params::timeR, 375.0f);
    const int   divLIdx   = juce::jlimit(0, params::kNoteDivCount - 1,
                                         nbundle::dsp::loadInt(apvts, params::divL, 8));
    const int   divRIdx   = juce::jlimit(0, params::kNoteDivCount - 1,
                                         nbundle::dsp::loadInt(apvts, params::divR, 6));
    const float offsetPct = juce::jlimit(-20.0f, 20.0f, nbundle::dsp::loadFloat(apvts, params::offset, 0.0f));

    const float targetTimeLMs = syncOn ? params::divisionToMs(divLIdx, safeBpm)
                                       : juce::jlimit(1.0f, 2000.0f, rawTimeL);
    const float baseTimeRMs   = linkOn ? targetTimeLMs
                                       : (syncOn ? params::divisionToMs(divRIdx, safeBpm)
                                                 : juce::jlimit(1.0f, 2000.0f, rawTimeR));
    // Apply Offset / Swing (-20..+20%) to the Right channel delay time
    const float targetTimeRMs = juce::jlimit(1.0f, 2000.0f, baseTimeRMs * (1.0f + offsetPct * 0.01f));

    const float targetFbPct = juce::jlimit(0.0f,   110.0f,   nbundle::dsp::loadFloat(apvts, params::feedback, 42.0f));
    const float crossFbPct  = juce::jlimit(0.0f,   100.0f,   nbundle::dsp::loadFloat(apvts, params::crossFb, 0.0f));
    const float drivePct    = juce::jlimit(0.0f,   100.0f,   nbundle::dsp::loadFloat(apvts, params::drive, 18.0f));
    const float hpfHz       = juce::jlimit(20.0f,  2000.0f,  nbundle::dsp::loadFloat(apvts, params::hpf, 120.0f));
    const float lpfHz       = juce::jlimit(500.0f, 20000.0f, nbundle::dsp::loadFloat(apvts, params::lpf, 8500.0f));
    const float diffPct     = juce::jlimit(0.0f,   100.0f,   nbundle::dsp::loadFloat(apvts, params::diffusion, 0.0f));
    const float modRateHz   = juce::jlimit(0.05f,  8.0f,     nbundle::dsp::loadFloat(apvts, params::modRate, 0.65f));
    const float modDepthPct = juce::jlimit(0.0f,   100.0f,   nbundle::dsp::loadFloat(apvts, params::modDepth, 16.0f));
    const float duckPct     = juce::jlimit(0.0f,   100.0f,   nbundle::dsp::loadFloat(apvts, params::duck, 22.0f));
    const float duckThrDb   = juce::jlimit(-48.0f, 0.0f,     nbundle::dsp::loadFloat(apvts, params::duckThr, -24.0f));
    const float duckRelMs   = juce::jlimit(20.0f,  500.0f,   nbundle::dsp::loadFloat(apvts, params::duckRel, 180.0f));
    const bool  extScOn     = nbundle::dsp::loadBool(apvts, params::extSc, false);
    const float widthPct    = juce::jlimit(0.0f,   200.0f,   nbundle::dsp::loadFloat(apvts, params::width, 100.0f));
    const float mixPct      = juce::jlimit(0.0f,   100.0f,   nbundle::dsp::loadFloat(apvts, params::mix, 32.0f));
    const float outputDb    = juce::jlimit(-12.0f, 12.0f,    nbundle::dsp::loadFloat(apvts, params::output, 0.0f));
    const bool  killDryOn   = nbundle::dsp::loadBool(apvts, params::killDry, false);

    const bool useHpf = (hpfHz > 20.5f);
    const bool useLpf = (lpfHz < 19950.0f);

    if (useHpf)
    {
        hpfL.setCutoff(hpfHz, 0.7071f, sampleRate);
        hpfR.setCutoff(hpfHz, 0.7071f, sampleRate);
    }
    if (useLpf)
    {
        lpfL.setCutoff(lpfHz, 0.7071f, sampleRate);
        lpfR.setCutoff(lpfHz, 0.7071f, sampleRate);
    }

    // Mode-specific character filter
    const bool applyModeLpf = (modeIdx == params::kModeTape || modeIdx == params::kModeBbd);
    if (modeIdx == params::kModeTape)
    {
        modeLpfL.setCutoff(10200.0f, 0.82f, sampleRate);
        modeLpfR.setCutoff(10200.0f, 0.82f, sampleRate);
    }
    else if (modeIdx == params::kModeBbd)
    {
        modeLpfL.setCutoff(4800.0f, 0.95f, sampleRate);
        modeLpfR.setCutoff(4800.0f, 0.95f, sampleRate);
    }

    // Smoothing coefficients
    const float srF = static_cast<float>(sampleRate);
    const float timeGlideSec = (modeIdx == params::kModeTape) ? 0.085f
                             : (modeIdx == params::kModeBbd)  ? 0.045f
                                                              : 0.015f;
    const double timeCoeff  = 1.0 - std::exp(-1.0 / std::max(1.0, static_cast<double>(timeGlideSec) * sampleRate));
    const float  paramCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.012f * srF));
    const float  fadeInc    = 1.0f / std::max(1.0f, 0.035f * srF); // 35 ms pitch-free crossfade
    const float  freezeRmsCoeff  = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.045f * srF));
    const float  freezeStabCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.180f * srF));

    const double targetDelayL  = static_cast<double>(targetTimeLMs) * 0.001 * sampleRate;
    const double targetDelayR  = static_cast<double>(targetTimeRMs) * 0.001 * sampleRate;
    const float targetFb      = targetFbPct * 0.01f;
    const float targetCrossFb = crossFbPct * 0.01f;
    const float targetDrive   = drivePct * 0.01f;
    const float targetDiff    = diffPct * 0.01f;
    const float targetModMs   = (modDepthPct * 0.01f) * 9.0f; // up to +-9 ms excursion
    const float targetMix     = mixPct * 0.01f;
    const float targetWidth   = widthPct * 0.01f;
    const float targetOutGain = static_cast<float>(nbundle::dsp::dbToLin(outputDb));
    const float targetPower   = powerOn ? 1.0f : 0.0f;
    const float targetFreeze  = freezeOn ? 1.0f : 0.0f;
    const float targetKillDry = killDryOn ? 1.0f : 0.0f;
    const float targetMsMode  = msModeOn ? 1.0f : 0.0f;
    const float targetPitchMix = (pitchFbIdx != params::kPitchFbOff) ? 1.0f : 0.0f;

    const double lfoInc     = nbundle::dsp::kTwoPi * static_cast<double>(modRateHz) / sampleRate;
    const double flutterInc = nbundle::dsp::kTwoPi * 5.73 / sampleRate;
    const double wowInc     = nbundle::dsp::kTwoPi * 0.37 / sampleRate;

    // Ducking envelope coefficients
    const float duckAtkCoeff  = 1.0f - std::exp(-1.0f / std::max(1.0f, 0.004f * srF));
    const float duckRelCoeff  = 1.0f - std::exp(-1.0f / std::max(1.0f, duckRelMs * 0.001f * srF));
    const float duckDepth     = duckPct * 0.01f;
    const float duckThreshLin = static_cast<float>(nbundle::dsp::dbToLin(duckThrDb));

    const bool useExtSc = extScOn
                       && sidechainBuffer != nullptr
                       && sidechainBuffer->getNumChannels() > 0
                       && sidechainBuffer->getNumSamples() == numSamples;
    const float* scL = useExtSc ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* scR = (useExtSc && sidechainBuffer->getNumChannels() > 1)
                     ? sidechainBuffer->getReadPointer(1)
                     : scL;

    auto* chL = buffer.getWritePointer(0);
    auto* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    float blockInPeakL = 0.0f, blockInPeakR = 0.0f;
    float blockOutPeakL = 0.0f, blockOutPeakR = 0.0f;
    float blockWetPeakL = 0.0f, blockWetPeakR = 0.0f;
    float maxDuckGrDb = 0.0f;

    const float maxDelaySmp = delayL.getMaxDelaySamples();
    const bool useDcBlock   = (modeIdx == params::kModeTape || modeIdx == params::kModeBbd || targetDrive > 0.001f);

    auto readFadeTap = [&](const FractionalDelayLine& dl, FadeTapState& st, double targetDel, float modSmp) noexcept -> float
    {
        if (!st.active && std::abs(targetDel - st.tapA) > 0.5)
        {
            st.tapB = targetDel;
            st.fadePos = 0.0f;
            st.active = true;
        }
        if (st.active)
        {
            st.fadePos += fadeInc;
            if (st.fadePos >= 1.0f)
            {
                st.tapA = st.tapB;
                st.fadePos = 0.0f;
                if (std::abs(targetDel - st.tapA) > 0.5)
                {
                    st.tapB = targetDel;
                    st.active = true;
                }
                else
                {
                    st.active = false;
                }
            }
        }
        if (st.active)
        {
            const float readA = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(st.tapA) + modSmp);
            const float readB = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(st.tapB) + modSmp);
            const float angle = st.fadePos * juce::MathConstants<float>::halfPi;
            return std::cos(angle) * dl.read(readA) + std::sin(angle) * dl.read(readB);
        }
        const float readA = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(st.tapA) + modSmp);
        return dl.read(readA);
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = chL[i];
        const float inR = (chR != nullptr) ? chR[i] : inL;

        blockInPeakL = std::max(blockInPeakL, std::abs(inL));
        blockInPeakR = std::max(blockInPeakR, std::abs(inR));

        // Smooth parameters per sample
        smoothFeedback      += paramCoeff * (targetFb      - smoothFeedback);
        smoothCrossFb       += paramCoeff * (targetCrossFb - smoothCrossFb);
        smoothDrive         += paramCoeff * (targetDrive   - smoothDrive);
        smoothDiffusion     += paramCoeff * (targetDiff    - smoothDiffusion);
        smoothModDepthMs    += paramCoeff * (targetModMs   - smoothModDepthMs);
        smoothMix           += paramCoeff * (targetMix     - smoothMix);
        smoothWidth         += paramCoeff * (targetWidth   - smoothWidth);
        smoothOutputGain    += paramCoeff * (targetOutGain - smoothOutputGain);
        smoothPower         += paramCoeff * (targetPower   - smoothPower);
        smoothFreeze        += paramCoeff * (targetFreeze   - smoothFreeze);
        smoothKillDry       += paramCoeff * (targetKillDry  - smoothKillDry);
        smoothMsMode        += paramCoeff * (targetMsMode   - smoothMsMode);
        smoothPitchMix      += paramCoeff * (targetPitchMix - smoothPitchMix);

        // Optional Mid / Side input encoding (Channel L -> Mid, Channel R -> Side)
        const float encM = 0.5f * (inL + inR);
        const float encS = 0.5f * (inL - inR);
        const float engInL = inL + smoothMsMode * (encM - inL);
        const float engInR = inR + smoothMsMode * (encS - inR);

        // Quadrature LFO + authentic mode-specific modulation
        const float lfoL = static_cast<float>(std::sin(lfoPhase));
        const float lfoR = static_cast<float>(std::cos(lfoPhase));
        lfoPhase += lfoInc;
        if (lfoPhase >= nbundle::dsp::kTwoPi)
            lfoPhase -= nbundle::dsp::kTwoPi;

        float modSmpL = lfoL * smoothModDepthMs * 0.001f * srF;
        float modSmpR = lfoR * smoothModDepthMs * 0.001f * srF;

        if (modeIdx == params::kModeTape)
        {
            const float wow     = static_cast<float>(std::sin(wowPhase))     * 0.55f * 0.001f * srF;
            const float flutter = static_cast<float>(std::sin(flutterPhase)) * 0.30f * 0.001f * srF;
            modSmpL += wow + flutter;
            modSmpR += wow * 0.85f - flutter * 0.7f;
            wowPhase     += wowInc;
            flutterPhase += flutterInc;
            if (wowPhase >= nbundle::dsp::kTwoPi)     wowPhase     -= nbundle::dsp::kTwoPi;
            if (flutterPhase >= nbundle::dsp::kTwoPi) flutterPhase -= nbundle::dsp::kTwoPi;
        }
        else if (modeIdx == params::kModeBbd)
        {
            // BBD chorus shimmer & clock drift
            const float shimmerL = static_cast<float>(std::sin(flutterPhase * 0.31)) * 0.45f * 0.001f * srF;
            const float shimmerR = static_cast<float>(std::cos(flutterPhase * 0.31)) * 0.45f * 0.001f * srF;
            modSmpL += shimmerL;
            modSmpR += shimmerR;
            flutterPhase += flutterInc;
            if (flutterPhase >= nbundle::dsp::kTwoPi)
                flutterPhase -= nbundle::dsp::kTwoPi;
        }

        // Read delayed taps: REPITCH glide vs FADE pitch-free dual-tap crossfade
        float tapL = 0.0f;
        float tapR = 0.0f;
        if (isFadeMode)
        {
            tapL = readFadeTap(delayL, fadeL, targetDelayL, modSmpL);
            tapR = readFadeTap(delayR, fadeR, targetDelayR, modSmpR);
            smoothDelaySamplesL = fadeL.active ? fadeL.tapB : fadeL.tapA;
            smoothDelaySamplesR = fadeR.active ? fadeR.tapB : fadeR.tapA;
        }
        else
        {
            smoothDelaySamplesL += timeCoeff * (targetDelayL - smoothDelaySamplesL);
            smoothDelaySamplesR += timeCoeff * (targetDelayR - smoothDelaySamplesR);
            const float readDelL = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(smoothDelaySamplesL) + modSmpL);
            const float readDelR = juce::jlimit(2.0f, maxDelaySmp, static_cast<float>(smoothDelaySamplesR) + modSmpR);
            tapL = delayL.read(readDelL);
            tapR = delayR.read(readDelR);
            fadeL.reset(smoothDelaySamplesL);
            fadeR.reset(smoothDelaySamplesR);
        }

        // Multi-Tap Rhythmic Pattern Engine (reads stereo-panned Hermite taps from existing delay lines)
        float mtWetL = 0.0f;
        float mtWetR = 0.0f;
        if (useMultiTap)
        {
            const float baseL = static_cast<float>(smoothDelaySamplesL);
            const float baseR = static_cast<float>(smoothDelaySamplesR);
            for (int t = 0; t < tapSpec.count; ++t)
            {
                const auto& td = tapSpec.taps[static_cast<size_t>(t)];
                const float dL = juce::jlimit(2.0f, maxDelaySmp, baseL * td.ratio + modSmpL);
                const float dR = juce::jlimit(2.0f, maxDelaySmp, baseR * td.ratio + modSmpR);
                const float sL = delayL.read(dL);
                const float sR = delayR.read(dR);
                if (msModeOn)
                {
                    mtWetL += sL * td.gain * tapSpec.normGain;
                    mtWetR += sR * td.gain * tapSpec.normGain;
                }
                else
                {
                    const float monoTap = 0.5f * (sL + sR);
                    mtWetL += monoTap * tapGainL[static_cast<size_t>(t)];
                    mtWetR += monoTap * tapGainR[static_cast<size_t>(t)];
                }
            }
        }

        // Tone shaping inside feedback/wet path
        float filtL = tapL;
        float filtR = tapR;
        if (useHpf)
        {
            filtL = hpfL.processHighpass(filtL);
            filtR = hpfR.processHighpass(filtR);
        }
        if (useLpf)
        {
            filtL = lpfL.processLowpass(filtL);
            filtR = lpfR.processLowpass(filtR);
        }
        if (applyModeLpf)
        {
            filtL = modeLpfL.processLowpass(filtL);
            filtR = modeLpfR.processLowpass(filtR);
        }

        // ADAA1 tanh saturation inside the feedback loop (mode-flavored + user Drive)
        float modeDriveBias = 0.0f;
        if (modeIdx == params::kModeTape)      modeDriveBias = 0.22f;
        else if (modeIdx == params::kModeBbd)  modeDriveBias = 0.16f;

        const float effDrive = juce::jlimit(0.0f, 1.0f, smoothDrive + modeDriveBias);
        float satOutL = filtL;
        float satOutR = filtR;
        if (effDrive > 0.001f)
        {
            const double preGain  = 1.0 + 4.0 * static_cast<double>(effDrive);
            const double invNorm  = 1.0 / std::tanh(preGain);
            const double tapeBias = (modeIdx == params::kModeTape) ? (0.045 * static_cast<double>(effDrive)) : 0.0;
            satOutL = static_cast<float>(satL.process(static_cast<double>(filtL) * preGain, tapeBias) * invNorm);
            satOutR = static_cast<float>(satR.process(static_cast<double>(filtR) * preGain, tapeBias) * invNorm);
        }

        // DC block + soft safety ceiling in normal feedback path
        const float dcOutL = useDcBlock ? static_cast<float>(dcL.process(satOutL)) : satOutL;
        const float dcOutR = useDcBlock ? static_cast<float>(dcR.process(satOutR)) : satOutR;

        const float fbLimitedL = (std::abs(dcOutL) > 1.05f || effDrive > 0.001f || smoothFeedback > 0.95f)
                               ? safetySoftLimit(dcOutL)
                               : dcOutL;
        const float fbLimitedR = (std::abs(dcOutR) > 1.05f || effDrive > 0.001f || smoothFeedback > 0.95f)
                               ? safetySoftLimit(dcOutR)
                               : dcOutR;

        // 4-stage cascaded allpass diffusion in the feedback path (bypassed cleanly at 0%)
        float fbNormalL = fbLimitedL;
        float fbNormalR = fbLimitedR;
        if (smoothDiffusion > 0.0005f)
        {
            const float apG = 0.38f + 0.28f * smoothDiffusion;
            const float diffOutL = diffL.process(fbLimitedL, apG);
            const float diffOutR = diffR.process(fbLimitedR, apG);
            const float diffAngle = smoothDiffusion * juce::MathConstants<float>::halfPi;
            const float dDry = std::cos(diffAngle);
            const float dWet = std::sin(diffAngle);
            fbNormalL = dDry * fbLimitedL + dWet * diffOutL;
            fbNormalR = dDry * fbLimitedR + dWet * diffOutR;
        }

        // Dual-Hann granular pitch shifter / micro-detuner in the feedback loop
        // (bypassed cleanly at OFF and during FREEZE)
        float fbLoopL = fbNormalL;
        float fbLoopR = fbNormalR;
        if (pitchFbIdx != params::kPitchFbOff || smoothPitchMix > 0.0005f)
        {
            const float pL = pitchL.process(fbNormalL, pitchRatioL);
            const float pR = pitchR.process(fbNormalR, pitchRatioR);
            const float effPitchMix = smoothPitchMix * (1.0f - smoothFreeze);
            fbLoopL = fbNormalL + effPitchMix * (pL - fbNormalL);
            fbLoopR = fbNormalR + effPitchMix * (pR - fbNormalR);
        }

        // True Clean Freeze: smoothly bypass filters, saturation, diffusion, pitch-shift & soft-limiting
        // inside the feedback loop and apply gentle RMS stabilization so frozen loops sustain cleanly.
        const float tapEnergy = 0.5f * (tapL * tapL + tapR * tapR);
        freezeRmsSq += freezeRmsCoeff * (tapEnergy - freezeRmsSq);
        const float curFreezeRms = std::sqrt(std::max(0.0f, freezeRmsSq));
        if (smoothFreeze < 0.5f)
        {
            freezeTargetRms = juce::jlimit(0.02f, 0.70f, curFreezeRms);
            freezeStabGain  = 1.0f;
        }
        else
        {
            float desiredStab = 1.0f;
            if (curFreezeRms > 1.0e-4f)
            {
                const float ratio = freezeTargetRms / curFreezeRms;
                desiredStab = juce::jlimit(0.992f, 1.008f, 1.0f + 0.08f * (ratio - 1.0f));
            }
            freezeStabGain += freezeStabCoeff * (desiredStab - freezeStabGain);
        }

        const float fbCleanL    = fbNormalL + smoothFreeze * (tapL * freezeStabGain - fbNormalL);
        const float fbCleanR    = fbNormalR + smoothFreeze * (tapR * freezeStabGain - fbNormalR);
        const float fbWriteSrcL = fbLoopL   + smoothFreeze * (tapL * freezeStabGain - fbLoopL);
        const float fbWriteSrcR = fbLoopR   + smoothFreeze * (tapR * freezeStabGain - fbLoopR);

        // Compute feedback & input injection per routing (decoupled Ping-Pong / Cross-FB) & freeze state
        const float inFeedGain = 1.0f - smoothFreeze;
        const float effFb      = smoothFeedback * (1.0f - smoothFreeze) + 1.0f * smoothFreeze;

        float writeL = 0.0f;
        float writeR = 0.0f;

        if (effectivePingPong)
        {
            // True L -> R -> L stereo ping-pong alternation (works with Tape, BBD, Digital, or legacy Ping-Pong)
            const float monoIn = 0.5f * (engInL + engInR) * inFeedGain;
            writeL = monoIn + effFb * fbWriteSrcR;
            writeR = effFb * fbWriteSrcL;
        }
        else
        {
            // Stereo / Dual with optional Tape/BBD natural cross-bleed + user Cross-FB (0..100%)
            // Smoothly bypass cross-bleed during Freeze or M/S mode to preserve channel separation.
            const float baseCf = msModeOn ? 0.0f
                               : (modeIdx == params::kModeTape) ? 0.08f
                               : (modeIdx == params::kModeBbd)  ? 0.12f
                                                                : 0.0f;
            const float cf = juce::jlimit(0.0f, 1.0f, baseCf + smoothCrossFb * (1.0f - baseCf))
                           * (1.0f - smoothFreeze);
            const float fbMatL = (1.0f - cf) * fbWriteSrcL + cf * fbWriteSrcR;
            const float fbMatR = (1.0f - cf) * fbWriteSrcR + cf * fbWriteSrcL;
            writeL = engInL * inFeedGain + effFb * fbMatL;
            writeR = engInR * inFeedGain + effFb * fbMatR;
        }

        if (smoothFreeze < 0.99f && (std::abs(writeL) > 1.05f || smoothFeedback > 0.95f))
            writeL = writeL * smoothFreeze + safetySoftLimit(writeL) * (1.0f - smoothFreeze);
        if (smoothFreeze < 0.99f && (std::abs(writeR) > 1.05f || smoothFeedback > 0.95f))
            writeR = writeR * smoothFreeze + safetySoftLimit(writeR) * (1.0f - smoothFreeze);
        writeL = juce::jlimit(-2.5f, 2.5f, writeL);
        writeR = juce::jlimit(-2.5f, 2.5f, writeR);

        delayL.write(writeL);
        delayR.write(writeR);

        // Built-in Ducking (keyed by dry input or external sidechain)
        const float keyL = useExtSc ? scL[i] : inL;
        const float keyR = useExtSc ? scR[i] : inR;
        const float det = std::max(std::abs(keyL), std::abs(keyR));
        const float envCoeff = (det > duckEnv) ? duckAtkCoeff : duckRelCoeff;
        duckEnv += envCoeff * (det - duckEnv);

        float targetDuckGain = 1.0f;
        if (duckDepth > 0.001f && duckEnv > duckThreshLin)
        {
            const float overDb = 20.0f * std::log10(duckEnv / std::max(1.0e-6f, duckThreshLin));
            const float grDb   = juce::jlimit(0.0f, 24.0f, overDb * duckDepth * 0.95f);
            targetDuckGain = std::pow(10.0f, -grDb / 20.0f);
        }
        duckGainSmooth += paramCoeff * (targetDuckGain - duckGainSmooth);
        const float currentGrDb = (duckGainSmooth < 0.999f)
            ? juce::jlimit(0.0f, 24.0f, -20.0f * std::log10(std::max(1.0e-4f, duckGainSmooth)))
            : 0.0f;
        maxDuckGrDb = std::max(maxDuckGrDb, currentGrDb);

        // Wet output with ducking, M/S matrix decode, and stereo width
        const float wetChL = (useMultiTap ? mtWetL : fbCleanL) * duckGainSmooth;
        const float wetChR = (useMultiTap ? mtWetR : fbCleanR) * duckGainSmooth;

        const float decL = wetChL + wetChR;
        const float decR = wetChL - wetChR;
        float wetL = wetChL + smoothMsMode * (decL - wetChL);
        float wetR = wetChR + smoothMsMode * (decR - wetChR);

        const float mid  = 0.5f * (wetL + wetR);
        const float side = 0.5f * (wetL - wetR) * smoothWidth;
        wetL = mid + side;
        wetR = mid - side;

        blockWetPeakL = std::max(blockWetPeakL, std::abs(wetL));
        blockWetPeakR = std::max(blockWetPeakR, std::abs(wetR));

        // Equal-power Dry/Wet mix (with Kill Dry aux mode), Output gain & Power bypass crossfade
        const float baseDryGain = std::cos(smoothMix * juce::MathConstants<float>::halfPi);
        const float baseWetGain = std::sin(smoothMix * juce::MathConstants<float>::halfPi);
        const float dryGain     = baseDryGain * (1.0f - smoothKillDry);
        const float wetGain     = baseWetGain + smoothKillDry * (1.0f - baseWetGain);

        const float procL = (inL * dryGain + wetL * wetGain) * smoothOutputGain;
        const float procR = (inR * dryGain + wetR * wetGain) * smoothOutputGain;

        const float outL = inL + smoothPower * (procL - inL);
        const float outR = inR + smoothPower * (procR - inR);

        chL[i] = outL;
        if (chR != nullptr)
            chR[i] = outR;

        blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));
    }

    // Publish metering snapshot
    mInPeakL.store(toDb(blockInPeakL), std::memory_order_relaxed);
    mInPeakR.store(toDb(blockInPeakR), std::memory_order_relaxed);
    mOutPeakL.store(toDb(blockOutPeakL), std::memory_order_relaxed);
    mOutPeakR.store(toDb(blockOutPeakR), std::memory_order_relaxed);
    mDuckGrDb.store(maxDuckGrDb, std::memory_order_relaxed);
    mEffTimeLMs.store(targetTimeLMs, std::memory_order_relaxed);
    mEffTimeRMs.store(targetTimeRMs, std::memory_order_relaxed);
    mOffsetPct.store(offsetPct, std::memory_order_relaxed);
    mFeedbackPct.store(targetFbPct, std::memory_order_relaxed);
    mHpfHz.store(hpfHz, std::memory_order_relaxed);
    mLpfHz.store(lpfHz, std::memory_order_relaxed);
    mDrivePct.store(drivePct, std::memory_order_relaxed);
    mModDepthPct.store(modDepthPct, std::memory_order_relaxed);
    mMixPct.store(mixPct, std::memory_order_relaxed);
    mOutputDb.store(outputDb, std::memory_order_relaxed);
    mWetLevelL.store(juce::jlimit(0.0f, 1.0f, blockWetPeakL), std::memory_order_relaxed);
    mWetLevelR.store(juce::jlimit(0.0f, 1.0f, blockWetPeakR), std::memory_order_relaxed);
    mBpm.store(static_cast<float>(safeBpm), std::memory_order_relaxed);
    mMode.store(modeIdx, std::memory_order_relaxed);
    mPingPong.store(effectivePingPong, std::memory_order_relaxed);
    mFreeze.store(freezeOn, std::memory_order_relaxed);
    mSync.store(syncOn, std::memory_order_relaxed);
    mPower.store(powerOn, std::memory_order_relaxed);
    mExtSc.store(extScOn, std::memory_order_relaxed);
    mKillDry.store(killDryOn, std::memory_order_relaxed);
    mTimeMode.store(timeModeIdx, std::memory_order_relaxed);
    mDuckThrDb.store(duckThrDb, std::memory_order_relaxed);
    mCrossFbPct.store(crossFbPct, std::memory_order_relaxed);
    mDiffPct.store(diffPct, std::memory_order_relaxed);
    mTapPattern.store(tapPatternIdx, std::memory_order_relaxed);
    mPitchFb.store(pitchFbIdx, std::memory_order_relaxed);
    mMsMode.store(msModeOn, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inPeakL          = mInPeakL.load(std::memory_order_relaxed);
    s.inPeakR          = mInPeakR.load(std::memory_order_relaxed);
    s.outPeakL         = mOutPeakL.load(std::memory_order_relaxed);
    s.outPeakR         = mOutPeakR.load(std::memory_order_relaxed);
    s.duckGrDb         = mDuckGrDb.load(std::memory_order_relaxed);
    s.effectiveTimeLMs = mEffTimeLMs.load(std::memory_order_relaxed);
    s.effectiveTimeRMs = mEffTimeRMs.load(std::memory_order_relaxed);
    s.offsetPct        = mOffsetPct.load(std::memory_order_relaxed);
    s.feedbackPct      = mFeedbackPct.load(std::memory_order_relaxed);
    s.hpfHz            = mHpfHz.load(std::memory_order_relaxed);
    s.lpfHz            = mLpfHz.load(std::memory_order_relaxed);
    s.drivePct         = mDrivePct.load(std::memory_order_relaxed);
    s.modDepthPct      = mModDepthPct.load(std::memory_order_relaxed);
    s.mixPct           = mMixPct.load(std::memory_order_relaxed);
    s.outputDb         = mOutputDb.load(std::memory_order_relaxed);
    s.wetLevelL        = mWetLevelL.load(std::memory_order_relaxed);
    s.wetLevelR        = mWetLevelR.load(std::memory_order_relaxed);
    s.bpm              = mBpm.load(std::memory_order_relaxed);
    s.mode             = mMode.load(std::memory_order_relaxed);
    s.pingPongActive   = mPingPong.load(std::memory_order_relaxed);
    s.freezeActive     = mFreeze.load(std::memory_order_relaxed);
    s.syncActive       = mSync.load(std::memory_order_relaxed);
    s.powerActive      = mPower.load(std::memory_order_relaxed);
    s.extScActive      = mExtSc.load(std::memory_order_relaxed);
    s.killDryActive    = mKillDry.load(std::memory_order_relaxed);
    s.timeMode         = mTimeMode.load(std::memory_order_relaxed);
    s.duckThrDb        = mDuckThrDb.load(std::memory_order_relaxed);
    s.crossFbPct       = mCrossFbPct.load(std::memory_order_relaxed);
    s.diffusionPct     = mDiffPct.load(std::memory_order_relaxed);
    s.tapPattern       = mTapPattern.load(std::memory_order_relaxed);
    s.pitchFb          = mPitchFb.load(std::memory_order_relaxed);
    s.msModeActive     = mMsMode.load(std::memory_order_relaxed);
    return s;
}
} // namespace NDelay

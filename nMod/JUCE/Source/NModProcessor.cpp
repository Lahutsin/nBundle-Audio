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
    while (ph >= nbundle::dsp::kTwoPi)
        ph -= nbundle::dsp::kTwoPi;
    while (ph < 0.0)
        ph += nbundle::dsp::kTwoPi;
    return ph;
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

    smRate.reset(sampleRate, 0.025);
    smDepth.reset(sampleRate, 0.020);
    smFeedback.reset(sampleRate, 0.020);
    smEnvMod.reset(sampleRate, 0.020);
    smSpread.reset(sampleRate, 0.025);
    smWarmth.reset(sampleRate, 0.025);
    smWidth.reset(sampleRate, 0.020);
    smMix.reset(sampleRate, 0.015);
    smOutGain.reset(sampleRate, 0.015);
    smBypass.reset(sampleRate, 0.012);

    smRate.setCurrentAndTargetValue(0.55);
    smDepth.setCurrentAndTargetValue(0.62);
    smFeedback.setCurrentAndTargetValue(0.14);
    smEnvMod.setCurrentAndTargetValue(0.0);
    smSpread.setCurrentAndTargetValue(110.0 * nbundle::dsp::kPi / 180.0);
    smWarmth.setCurrentAndTargetValue(0.42);
    smWidth.setCurrentAndTargetValue(1.20);
    smMix.setCurrentAndTargetValue(0.50);
    smOutGain.setCurrentAndTargetValue(1.0);
    smBypass.setCurrentAndTargetValue(1.0);

    reset();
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
        phaserFbState[c] = 0.0;
        delayFbState[c]  = 0.0;
        warmthLpf[c].reset();
        warmthPre[c].reset();
        warmthSat[c].reset();
        fbSat[c].reset();
        dcBlock[c].reset();
        subHpfA[c].reset();
        subHpfB[c].reset();
        subLpfA[c].reset();
        subLpfB[c].reset();
    }

    lfoPhase   = 0.0;
    lastHpfHz  = -1.0;
    lastWarmth = -1.0;
    lastMode   = -1;

    envInL = envInR = envOutL = envOutR = 1.0e-6;
    dynEnv = 0.0;
}

inline double Processor::evalTremoloWave(double phaseRad, int shapeIdx) noexcept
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
                        double hostBpm) noexcept
{
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const bool   powered     = nbundle::dsp::loadBool(state, params::power, true);
    const int    mode        = std::clamp(nbundle::dsp::loadInt(state, params::mode, 0), 0, params::kModeCount - 1);
    const bool   syncOn      = nbundle::dsp::loadBool(state, params::sync, false);
    const double rateParam   = static_cast<double>(nbundle::dsp::loadFloat(state, params::rate, 0.55f));
    const int    divIdx      = std::clamp(nbundle::dsp::loadInt(state, params::syncDiv, 8), 0, 11);
    const double depthPct    = static_cast<double>(nbundle::dsp::loadFloat(state, params::depth, 62.0f));
    const double fbPct       = static_cast<double>(nbundle::dsp::loadFloat(state, params::feedback, 14.0f));
    const double envModPct   = static_cast<double>(nbundle::dsp::loadFloat(state, params::envMod, 0.0f));
    const bool   tzfOn       = nbundle::dsp::loadBool(state, params::tzf, true);
    const int    voicesIdx   = std::clamp(nbundle::dsp::loadInt(state, params::voices, 1), 0, params::kVoicesCount - 1);
    const double spreadDeg   = static_cast<double>(nbundle::dsp::loadFloat(state, params::spread, 110.0f));
    const double warmthPct   = static_cast<double>(nbundle::dsp::loadFloat(state, params::warmth, 42.0f));
    const double hpfHz       = static_cast<double>(nbundle::dsp::loadFloat(state, params::hpf, 95.0f));
    const double widthPct    = static_cast<double>(nbundle::dsp::loadFloat(state, params::width, 120.0f));
    const double mixPct      = static_cast<double>(nbundle::dsp::loadFloat(state, params::mix, 50.0f));
    const double outDb       = static_cast<double>(nbundle::dsp::loadFloat(state, params::output, 0.0f));

    const double safeBpm = std::clamp(hostBpm > 10.0 ? hostBpm : 120.0, 30.0, 300.0);
    double targetRateHz = rateParam;
    if (syncOn)
    {
        const double periodMs = nbundle::dsp::syncDivisionToMs(divIdx, safeBpm);
        targetRateHz = std::clamp(1000.0 / std::max(25.0, periodMs), 0.05, 16.0);
    }

    smRate.setTargetValue(targetRateHz);
    smDepth.setTargetValue(std::clamp(depthPct * 0.01, 0.0, 1.0));
    smFeedback.setTargetValue(std::clamp(fbPct * 0.01, -0.95, 0.95));
    smEnvMod.setTargetValue(std::clamp(envModPct * 0.01, 0.0, 1.0));
    smSpread.setTargetValue(std::clamp(spreadDeg, 0.0, 180.0) * nbundle::dsp::kPi / 180.0);
    smWarmth.setTargetValue(std::clamp(warmthPct * 0.01, 0.0, 1.0));
    smWidth.setTargetValue(std::clamp(widthPct * 0.01, 0.0, 2.0));
    smMix.setTargetValue(std::clamp(mixPct * 0.01, 0.0, 1.0));
    smOutGain.setTargetValue(nbundle::dsp::dbToLin(outDb));
    smBypass.setTargetValue(powered ? 1.0 : 0.0);

    // Update HPF/LPF sub-bass crossover when changed
    const bool useSubSplit = (hpfHz > 21.0);
    if (std::abs(hpfHz - lastHpfHz) > 0.25)
    {
        lastHpfHz = hpfHz;
        const double fc = std::clamp(hpfHz, 20.0, 600.0);
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            // 2nd-order Linkwitz-Riley (two cascaded 1st/2nd-order Butterworth? LR4 uses two 2nd-order Butterworth with Q=0.7071)
            subHpfA[c].setHighpass(sampleRate, fc, 0.70710678);
            subHpfB[c].setHighpass(sampleRate, fc, 0.70710678);
            subLpfA[c].setLowpass(sampleRate, fc, 0.70710678);
            subLpfB[c].setLowpass(sampleRate, fc, 0.70710678);
        }
    }

    // Update BBD / Analog Warmth tone filters when changed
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
        }
    }

    const int numVoices     = params::kVoiceCounts[static_cast<size_t>(voicesIdx)];
    const int numPhaserStg  = params::kPhaserStages[static_cast<size_t>(voicesIdx)];
    const double tzRefSamps = kTzRefDelayMs * 0.001 * sampleRate;
    const double msToSamps  = 0.001 * sampleRate;

    const double envCoeff    = std::exp(-1.0 / (0.045 * sampleRate));
    const double dynAttCoeff = std::exp(-1.0 / (0.008 * sampleRate));
    const double dynRelCoeff = std::exp(-1.0 / (0.120 * sampleRate));

    auto* leftPtr  = buffer.getWritePointer(0);
    auto* rightPtr = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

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
        const double spread   = smSpread.getNextValue();
        const double warmth   = smWarmth.getNextValue();
        const double width    = smWidth.getNextValue();
        const double mix      = smMix.getNextValue();
        const double outGain  = smOutGain.getNextValue();
        const double bypassW  = smBypass.getNextValue();

        // Envelope follower (fast 8 ms attack, smooth 120 ms release)
        const double absIn    = std::max(std::abs(inL), std::abs(inR));
        const double dynCoeff = (absIn > dynEnv) ? dynAttCoeff : dynRelCoeff;
        dynEnv = dynEnv * dynCoeff + absIn * (1.0 - dynCoeff);
        const double envNorm  = std::clamp(dynEnv * 1.8, 0.0, 1.0);

        const double effDepth  = std::clamp(depth * (1.0 - 0.55 * envMod) + envNorm * envMod * 0.65, 0.0, 1.0);
        const double effRateHz = std::clamp(rateHz * (1.0 + envMod * envNorm * 1.25), 0.05, 16.0);

        // Advance master LFO
        lfoPhase = wrapTwoPi(lfoPhase + nbundle::dsp::kTwoPi * effRateHz / sampleRate);
        const double phaseL = lfoPhase;
        const double phaseR = wrapTwoPi(lfoPhase + spread);

        lastPhaseL = phaseL;
        lastPhaseR = phaseR;

        // Sub-bass mono protection split
        double modInL = inL;
        double modInR = inR;
        double subMono = 0.0;
        if (useSubSplit)
        {
            const double lowL = subLpfB[0].process(subLpfA[0].process(inL));
            const double lowR = subLpfB[1].process(subLpfA[1].process(inR));
            subMono = 0.5 * (lowL + lowR);

            modInL = subHpfB[0].process(subHpfA[0].process(inL));
            modInR = subHpfB[1].process(subHpfA[1].process(inR));
        }

        // Push dry reference for Through-Zero Flanger coherence
        dryRefDelay[0].push(inL);
        dryRefDelay[1].push(inR);

        double wetL = modInL;
        double wetR = modInR;

        if (mode == params::kModeChorus)
        {
            // Juno-style multi-voice BBD chorus
            const double fbAmt = fb * 0.48; // Musical chorus feedback ceiling
            const double writeL = modInL + fbSat[0].process(delayFbState[0] * fbAmt);
            const double writeR = modInR + fbSat[1].process(delayFbState[1] * fbAmt);
            mainDelay[0].push(writeL);
            mainDelay[1].push(writeR);

            double sumL = 0.0;
            double sumR = 0.0;
            const double invN = 1.0 / std::sqrt(static_cast<double>(numVoices));

            for (int v = 0; v < numVoices; ++v)
            {
                const double vNorm = static_cast<double>(v) / static_cast<double>(numVoices);
                const double vPhaseOffset = vNorm * nbundle::dsp::kTwoPi;
                const double lfoL = std::sin(phaseL + vPhaseOffset);
                const double lfoR = std::sin(phaseR + vPhaseOffset);

                // Slightly staggered base delays (5.5 .. 13.5 ms) so voices never stack identically
                const double baseMs = 6.2 + vNorm * 6.8;
                const double modMs  = (0.35 + effDepth * 4.4) * (0.85 + 0.3 * (v & 1));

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

            lastLfoValL = std::sin(phaseL);
            lastLfoValR = std::sin(phaseR);
        }
        else if (mode == params::kModeDimension)
        {
            // Classic Roland Dimension D-style cross-coupled stereo widener with ultra-clean mono sum.
            // Complementary voice pairs move in opposite directions (+lfo / -lfo) and cross-couple
            // with anti-phase Side injection so L+R sums smoothly without hollow comb notches.
            const double fbAmt = fb * 0.30;
            mainDelay[0].push(modInL + fbSat[0].process(delayFbState[1] * fbAmt));
            mainDelay[1].push(modInR + fbSat[1].process(delayFbState[0] * fbAmt));

            const int pairs = std::max(1, numVoices / 2);
            const double invNorm = 1.0 / std::sqrt(static_cast<double>(pairs * 2));

            double sideAcc = 0.0;
            double midAcc  = 0.0;

            for (int p = 0; p < pairs; ++p)
            {
                const double pNorm = static_cast<double>(p) / static_cast<double>(pairs);
                const double pOff  = pNorm * nbundle::dsp::kPi;
                const double lfoA  = std::sin(phaseL + pOff);
                const double lfoB  = std::sin(phaseR + pOff);

                const double baseA = 4.6 + pNorm * 5.2;
                const double baseB = 5.4 + pNorm * 5.2;
                const double exc   = 0.25 + effDepth * 3.1;

                const double tapL1 = mainDelay[0].read((baseA + lfoA * exc) * msToSamps);
                const double tapL2 = mainDelay[0].read((baseB - lfoA * exc) * msToSamps);
                const double tapR1 = mainDelay[1].read((baseA + lfoB * exc) * msToSamps);
                const double tapR2 = mainDelay[1].read((baseB - lfoB * exc) * msToSamps);

                // Complementary pairs: sum preserves clean mid, anti-phase cross-coupled side yields lush Dimension width
                midAcc  += 0.5 * ((tapL1 + tapL2) + (tapR1 + tapR2)) * 0.5;
                sideAcc += 0.5 * ((tapL1 - tapL2) + (tapR1 - tapR2)) * 0.72;
            }

            const double monoBlend = 0.5 * (modInL + modInR) * 0.45 + midAcc * invNorm * 0.55;
            const double stereoExp = sideAcc * invNorm * (0.75 + 0.55 * effDepth);
            wetL = monoBlend + stereoExp;
            wetR = monoBlend - stereoExp;

            delayFbState[0] = wetL;
            delayFbState[1] = wetR;

            lastLfoValL = std::sin(phaseL);
            lastLfoValR = std::sin(phaseR);
        }
        else if (mode == params::kModeFlanger)
        {
            // Through-Zero / Classic Jet Flanger with positive & negative feedback
            const double fbGain = fb * 0.92;
            const double writeL = modInL + fbSat[0].process(delayFbState[0] * fbGain);
            const double writeR = modInR + fbSat[1].process(delayFbState[1] * fbGain);
            mainDelay[0].push(writeL);
            mainDelay[1].push(writeR);

            // Exponential-feel jet sweep around kTzRefDelayMs (2.6 ms), crossing right through zero!
            const double lfoL = std::sin(phaseL);
            const double lfoR = std::sin(phaseR);

            // Multi-voice flanging adds subtle dual/quad harmonic thickening when voices > 2
            const int flgTaps = (numVoices <= 2) ? 1 : (numVoices / 2);
            double sumL = 0.0;
            double sumR = 0.0;

            for (int v = 0; v < flgTaps; ++v)
            {
                const double vOff = static_cast<double>(v) * (0.45 / static_cast<double>(flgTaps));
                const double mL = std::sin(phaseL + vOff * nbundle::dsp::kTwoPi);
                const double mR = std::sin(phaseR + vOff * nbundle::dsp::kTwoPi);

                // In TZF mode, sweep symmetrically around kTzRefDelayMs (2.6 ms) so m=0 crosses exact 0 ms relative to delayed dry!
                const double dMsL = tzfOn
                    ? std::clamp(kTzRefDelayMs + mL * (0.15 + effDepth * 2.35), 0.20, 12.0)
                    : std::clamp(0.25 + (0.5 + 0.5 * mL) * (0.40 + effDepth * 5.20), 0.20, 12.0);
                const double dMsR = tzfOn
                    ? std::clamp(kTzRefDelayMs + mR * (0.15 + effDepth * 2.35), 0.20, 12.0)
                    : std::clamp(0.25 + (0.5 + 0.5 * mR) * (0.40 + effDepth * 5.20), 0.20, 12.0);

                sumL += mainDelay[0].read(dMsL * msToSamps);
                sumR += mainDelay[1].read(dMsR * msToSamps);
            }

            const double invT = 1.0 / static_cast<double>(flgTaps);
            wetL = sumL * invT;
            wetR = sumR * invT;

            // Invert polarity slightly for negative feedback through-zero hollow nulling
            const double wetPol = (fb < -0.02) ? -1.0 : 1.0;
            delayFbState[0] = wetL;
            delayFbState[1] = wetR;
            wetL *= wetPol;
            wetR *= wetPol;

            lastLfoValL = lfoL;
            lastLfoValR = lfoR;
        }
        else if (mode == params::kModePhaser)
        {
            // 4 / 6 / 8 / 12-stage optical allpass phaser with warm resonance
            const double lfoL = std::sin(phaseL);
            const double lfoR = std::sin(phaseR);

            // Logarithmic sweep 150 Hz .. 4400 Hz
            const double centerLog = std::log(780.0);
            const double spanLog   = (0.15 + effDepth * 1.65);
            const double fL = std::clamp(std::exp(centerLog + lfoL * spanLog), 90.0, sampleRate * 0.36);
            const double fR = std::clamp(std::exp(centerLog + lfoR * spanLog), 90.0, sampleRate * 0.36);

            const double tanL = std::tan(nbundle::dsp::kPi * fL / sampleRate);
            const double tanR = std::tan(nbundle::dsp::kPi * fR / sampleRate);
            const double aL   = (tanL - 1.0) / (tanL + 1.0);
            const double aR   = (tanR - 1.0) / (tanR + 1.0);

            const double fbGain = fb * 0.88;
            double xL = modInL + fbSat[0].process(phaserFbState[0] * fbGain);
            double xR = modInR + fbSat[1].process(phaserFbState[1] * fbGain);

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
        else // params::kModeTremolo
        {
            // Optical / Bias Tremolo & Stereo Auto-Pan
            const double wL = evalTremoloWave(phaseL, voicesIdx);
            const double wR = evalTremoloWave(phaseR, voicesIdx);

            // Convert -1..+1 wave to smooth optical gain 1.0 down to (1 - depth)
            const double modL = 0.5 * (1.0 - wL); // 0..1 attenuation
            const double modR = 0.5 * (1.0 - wR);

            // Feedback acts as subtle optical pulse accent / harmonic shimmer in Tremolo mode
            const double accent = 1.0 + std::abs(fb) * 0.25;
            const double gainL = std::clamp(1.0 - effDepth * std::pow(modL, 1.0 / accent), 0.0, 1.25);
            const double gainR = std::clamp(1.0 - effDepth * std::pow(modR, 1.0 / accent), 0.0, 1.25);

            // Make-up gain so tremolo stays perceptually level-matched
            const double makeup = 1.0 + effDepth * 0.32;
            wetL = modInL * gainL * makeup;
            wetR = modInR * gainR * makeup;

            lastLfoValL = wL;
            lastLfoValR = wR;
        }

        // Analog Warmth stage (BBD HF rolloff + subtle ADAA1 tanh saturation + DC blocker)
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

        // Recombine clean mono sub-bass below HPF into the wet path
        if (useSubSplit)
        {
            wetL += subMono;
            wetR += subMono;
        }

        // Dry reference (time-aligned in TZF Flanger mode for true Through-Zero cancellation)
        const double dryL = (mode == params::kModeFlanger && tzfOn) ? dryRefDelay[0].read(tzRefSamps) : inL;
        const double dryR = (mode == params::kModeFlanger && tzfOn) ? dryRefDelay[1].read(tzRefSamps) : inR;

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
    aTzfActive.store(tzfOn, std::memory_order_relaxed);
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
    m.tzfActive       = aTzfActive.load(std::memory_order_relaxed);
    m.spreadDeg       = aSpreadDeg.load(std::memory_order_relaxed);
    m.warmthPct       = aWarmthPct.load(std::memory_order_relaxed);
    m.hpfHz           = aHpfHz.load(std::memory_order_relaxed);
    m.widthPct        = aWidthPct.load(std::memory_order_relaxed);
    m.mixPct          = aMixPct.load(std::memory_order_relaxed);
    return m;
}
} // namespace NMod

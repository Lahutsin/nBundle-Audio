#include "NFilterProcessor.h"
#include <algorithm>
#include <cmath>

namespace NFilter
{
void Processor::prepare(double sampleRate, int maxBlockSize)
{
    sr = std::max(8000.0, sampleRate);
    srOs = sr * 2.0;

    preparedMaxBlockSize = std::max(64, maxBlockSize);
    oversampler.initProcessing(static_cast<size_t>(preparedMaxBlockSize));
    latencySamples = static_cast<int>(std::lround(oversampler.getLatencyInSamples()));

    osWorkBuffer.setSize(2, preparedMaxBlockSize, false, true, true);
    modFcL.assign(static_cast<size_t>(preparedMaxBlockSize), 1200.0);
    modFcR.assign(static_cast<size_t>(preparedMaxBlockSize), 1200.0);
    modFcBL.assign(static_cast<size_t>(preparedMaxBlockSize), 1200.0);
    modFcBR.assign(static_cast<size_t>(preparedMaxBlockSize), 1200.0);
    modRes.assign(static_cast<size_t>(preparedMaxBlockSize), 0.25);
    modDrive.assign(static_cast<size_t>(preparedMaxBlockSize), 0.12);
    modMix.assign(static_cast<size_t>(preparedMaxBlockSize), 1.0);
    modOutGain.assign(static_cast<size_t>(preparedMaxBlockSize), 1.0);
    modPower.assign(static_cast<size_t>(preparedMaxBlockSize), 1.0);

    const int maxCombSamples = static_cast<int>(std::ceil(srOs / 18.0)) + 16;
    filterA.prepare(maxCombSamples);
    filterB.prepare(maxCombSamples);
    reset();
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    boundState = &apvts;
    pPower.bind(apvts,         params::kPower,         1.0f);
    pFilterMode.bind(apvts,    params::kFilterMode,    0.0f);
    pFilterRouting.bind(apvts, params::kFilterRouting, 0.0f);
    pFilterBMode.bind(apvts,   params::kFilterBMode,   2.0f);
    pFilterBMorph.bind(apvts,  params::kFilterBMorph,  0.0f);
    pCutoff.bind(apvts,        params::kCutoff,        1200.0f);
    pResonance.bind(apvts,     params::kResonance,     25.0f);
    pDrive.bind(apvts,         params::kDrive,         12.0f);
    pDrivePos.bind(apvts,      params::kDrivePos,      0.0f);
    pSpread.bind(apvts,        params::kSpread,        0.0f);
    pMix.bind(apvts,           params::kMix,           100.0f);
    pOutput.bind(apvts,        params::kOutput,        0.0f);
    pLfoShape.bind(apvts,      params::kLfoShape,      0.0f);
    pLfoSync.bind(apvts,       params::kLfoSync,       0.0f);
    pLfoRate.bind(apvts,       params::kLfoRate,       1.2f);
    pLfoSyncDiv.bind(apvts,    params::kLfoSyncDiv,    5.0f);
    pLfoDepth.bind(apvts,      params::kLfoDepth,      30.0f);
    pLfoStereo.bind(apvts,     params::kLfoStereo,     0.0f);
    pEnvDepth.bind(apvts,      params::kEnvDepth,      0.0f);
    pEnvAttack.bind(apvts,     params::kEnvAttack,     10.0f);
    pEnvRelease.bind(apvts,    params::kEnvRelease,    150.0f);
    pStepDepth.bind(apvts,     params::kStepDepth,     0.0f);
    pStepSync.bind(apvts,      params::kStepSync,      1.0f);
    pStepRate.bind(apvts,      params::kStepRate,      4.0f);
    pStepSyncDiv.bind(apvts,   params::kStepSyncDiv,   2.0f);
    pStepSmooth.bind(apvts,    params::kStepSmooth,    10.0f);
    pStepLength.bind(apvts,    params::kStepLength,    8.0f);
    pTrigReset.bind(apvts,     params::kTrigReset,     0.0f);
    pTrigThresh.bind(apvts,    params::kTrigThresh,    -18.0f);
    pExtSc.bind(apvts,         params::kExtSc,         0.0f);
    pMidiTrack.bind(apvts,     params::kMidiTrack,     0.0f);
    pMidiVel.bind(apvts,       params::kMidiVel,       0.0f);
    pMidiRetrig.bind(apvts,    params::kMidiRetrig,    0.0f);
    pMidiEnv.bind(apvts,       params::kMidiEnv,       0.0f);
    for (int s = 0; s < 8; ++s)
        pSteps[static_cast<size_t>(s)].bind(apvts, params::kStepIds[static_cast<size_t>(s)], 0.5f);
}

void Processor::reset()
{
    oversampler.reset();
    filterA.reset();
    filterB.reset();
    lfoPhase = 0.0;
    prevLfoPhaseL = 0.0;
    prevLfoPhaseR = 0.0;
    shHoldL = 0.0;
    shHoldR = 0.0;
    envFollower = 0.0;
    stepPhase = 0.0;
    lfoPpqOffset = 0.0;
    stepPpqOffset = 0.0;
    wasPlaying = false;
    lastMidiNote = 60.0;
    lastMidiVel = 0.0;
    hasMidiNote = false;
    midiNotesHeld = 0;
    midiEnvStage = MidiEnvStage::Idle;
    midiEnvVal = 0.0;
    smMidiOct = 0.0;
    smMidiVelOct = 0.0;
    trigEnv = 0.0;
    trigWasAbove = false;
    trigHoldoff = 0;
    trigFlashSamples = 0;
    driftStateL = 0.0;
    driftStateR = 0.0;
}

Processor::FormantParams Processor::computeFormantParams(double cutoffHz, double res01) noexcept
{
    // Vocal tract formants (F1, F2, F3 in Hz) across A -> E -> I -> O -> U
    static constexpr double kF[5][3] = {
        { 730.0, 1090.0, 2440.0 }, // A
        { 530.0, 1840.0, 2480.0 }, // E
        { 270.0, 2290.0, 3010.0 }, // I
        { 570.0,  840.0, 2410.0 }, // O
        { 300.0,  870.0, 2240.0 }  // U
    };
    static constexpr double kG[5][3] = {
        { 1.00, 0.72, 0.36 }, // A
        { 1.00, 0.76, 0.42 }, // E
        { 1.00, 0.74, 0.44 }, // I
        { 1.00, 0.66, 0.32 }, // O
        { 1.00, 0.62, 0.30 }  // U
    };

    const double fcClamped = std::clamp(cutoffHz, 20.0, 20000.0);
    const double logNorm = (std::log10(fcClamped) - std::log10(20.0))
                         / (std::log10(20000.0) - std::log10(20.0));
    const double morph = std::clamp(logNorm, 0.0, 1.0) * 4.0;
    const int idx0 = std::clamp(static_cast<int>(std::floor(morph)), 0, 3);
    const int idx1 = idx0 + 1;
    const double frac = std::clamp(morph - static_cast<double>(idx0), 0.0, 1.0);
    const double res = std::clamp(res01, 0.0, 1.0);

    FormantParams fp;
    fp.morphPos = morph;
    for (int b = 0; b < 3; ++b)
    {
        fp.freq[static_cast<size_t>(b)] = kF[idx0][b] * std::pow(kF[idx1][b] / kF[idx0][b], frac);
        fp.gain[static_cast<size_t>(b)] = kG[idx0][b] + (kG[idx1][b] - kG[idx0][b]) * frac;
    }
    fp.k[0] = std::max(0.055, 0.34 - res * 0.285);
    fp.k[1] = std::max(0.048, 0.28 - res * 0.232);
    fp.k[2] = std::max(0.045, 0.24 - res * 0.195);
    fp.boost = 1.10 + res * 1.45;
    return fp;
}

const char* Processor::getVowelLabel(double cutoffHz) noexcept
{
    static constexpr const char* kLabels[9] = {
        "A", "A-E", "E", "E-I", "I", "I-O", "O", "O-U", "U"
    };
    const double fcClamped = std::clamp(cutoffHz, 20.0, 20000.0);
    const double logNorm = (std::log10(fcClamped) - std::log10(20.0))
                         / (std::log10(20000.0) - std::log10(20.0));
    const int idx = std::clamp(static_cast<int>(std::lround(std::clamp(logNorm, 0.0, 1.0) * 8.0)), 0, 8);
    return kLabels[idx];
}

double Processor::processFilterUnit(FilterUnit& unit,
                                    int ch,
                                    int mode,
                                    int drivePos,
                                    double x,
                                    double g,
                                    double kSvf,
                                    double fc,
                                    double drive,
                                    double res,
                                    double maxFreq,
                                    double effSr) noexcept
{
    const size_t c = static_cast<size_t>(ch);
    const bool doPre  = (drivePos == 0 || drivePos == 2);
    const bool doPost = (drivePos == 1 || drivePos == 2);

    // Antialiased ADAA1 PRE-filter drive stage
    double inDriven = x;
    if (doPre && drive > 1.0e-4)
    {
        const double drvGain = 1.0 + drive * 2.5;
        inDriven = unit.driveSat[c].process(x * drvGain) / (1.0 + drive * 0.85);
    }
    else
    {
        unit.driveSat[c].xPrev = x;
    }

    const double intDrive = doPre ? drive : 0.0;
    double lp = 0.0, bp = 0.0, hp = 0.0, notch = 0.0;
    double out = 0.0;

    if (mode == 0) // LP 24dB: Nonlinear 4-Pole ZDF Transistor Ladder
    {
        out = unit.ladder[c].process(inDriven, g, res, intDrive);
    }
    else if (mode == 1) // LP 12dB
    {
        unit.stage1[c].process(inDriven, g, kSvf, intDrive, lp, bp, hp, notch);
        out = lp;
    }
    else if (mode == 2) // HP 24dB: Staggered-Q 4-Pole (Butterworth -> Resonant Self-Oscillation)
    {
        const double kHp1 = 1.847759 - res * 1.25;
        const double kHp2 = std::max(0.008, 0.765367 * (1.0 - res * 0.992));
        unit.stage1[c].process(inDriven, g, kHp1, intDrive * 0.65, lp, bp, hp, notch);
        unit.stage2[c].process(hp,       g, kHp2, intDrive * 0.50, lp, bp, hp, notch);
        out = hp;
    }
    else if (mode == 3) // BP 12dB
    {
        unit.stage1[c].process(inDriven, g, kSvf, intDrive, lp, bp, hp, notch);
        out = bp * (1.0 + res * 0.65);
    }
    else if (mode == 4) // NOTCH
    {
        unit.stage1[c].process(inDriven, g, kSvf, intDrive, lp, bp, hp, notch);
        out = notch;
    }
    else if (mode == 5) // COMB with 4-point Hermite cubic interpolation
    {
        auto& cb = unit.comb[c];
        const int bufLen = static_cast<int>(cb.delayBuf.size());
        const double delaySamples = std::clamp(effSr / std::max(20.0, fc), 2.0, static_cast<double>(bufLen - 4));
        double readPos = static_cast<double>(cb.writeIdx) - delaySamples;
        while (readPos < 0.0)
            readPos += static_cast<double>(bufLen);

        const double baseFloor = std::floor(readPos);
        const int i0  = static_cast<int>(baseFloor) % bufLen;
        const int im1 = (i0 - 1 + bufLen) % bufLen;
        const int i1  = (i0 + 1) % bufLen;
        const int i2  = (i0 + 2) % bufLen;
        const double t = readPos - baseFloor;

        const double ym1 = cb.delayBuf[static_cast<size_t>(im1)];
        const double y0  = cb.delayBuf[static_cast<size_t>(i0)];
        const double y1  = cb.delayBuf[static_cast<size_t>(i1)];
        const double y2  = cb.delayBuf[static_cast<size_t>(i2)];

        const double c0 = y0;
        const double c1 = 0.5 * (y1 - ym1);
        const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
        const double delayed = ((c3 * t + c2) * t + c1) * t + c0;

        // Sample-rate-scaled 1-pole comb damping (~9.15 kHz cutoff across all sample rates)
        const double dampAlpha = 1.0 - std::exp(-nbundle::dsp::kTwoPi * std::min(9150.0, effSr * 0.42) / effSr);
        cb.lpState = dampAlpha * delayed + (1.0 - dampAlpha) * cb.lpState;
        const double fb = std::clamp(0.18 + res * 0.78, 0.0, 0.96);
        double combNext = inDriven + fb * cb.lpState;
        if (intDrive > 1.0e-4 || fb > 0.90)
        {
            const double combDrv = 1.0 + intDrive * 1.8;
            combNext = unit.combSat[c].process(combNext * combDrv);
        }
        else
        {
            unit.combSat[c].xPrev = combNext;
        }

        cb.delayBuf[static_cast<size_t>(cb.writeIdx)] = combNext;
        cb.writeIdx = (cb.writeIdx + 1) % bufLen;

        const double gF1 = std::tan(nbundle::dsp::kPi * std::clamp(fc * 0.9, 40.0, maxFreq) / effSr);
        const double gF2 = std::tan(nbundle::dsp::kPi * std::clamp(fc * 2.35, 80.0, maxFreq) / effSr);
        double fLp1, fBp1, fHp1, fN1;
        double fLp2, fBp2, fHp2, fN2;
        cb.formantBp1.process(inDriven, gF1, 0.35, intDrive * 0.5, fLp1, fBp1, fHp1, fN1);
        cb.formantBp2.process(inDriven, gF2, 0.42, intDrive * 0.5, fLp2, fBp2, fHp2, fN2);

        out = 0.65 * (0.5 * inDriven + 0.5 * delayed) + 0.45 * (fBp1 + 0.65 * fBp2);
    }
    else // Mode 6: Dedicated 3-Band Parallel ZDF SVF Vowel Formant (A -> E -> I -> O -> U)
    {
        const FormantParams fp = computeFormantParams(fc, res);
        double sum = 0.0;
        for (int b = 0; b < 3; ++b)
        {
            const size_t bs = static_cast<size_t>(b);
            const double gf = std::tan(nbundle::dsp::kPi * std::clamp(fp.freq[bs], 40.0, maxFreq) / effSr);
            double flp = 0.0, fbp = 0.0, fhp = 0.0, fn = 0.0;
            unit.formant[c][bs].process(inDriven, gf, fp.k[bs], intDrive * 0.45, flp, fbp, fhp, fn);
            sum += fp.gain[bs] * fp.k[bs] * fp.boost * fbp;
        }
        out = sum;
    }

    // Antialiased ADAA1 POST-filter drive stage
    if (doPost && drive > 1.0e-4)
    {
        const double postGain = (drivePos == 1) ? (1.0 + drive * 2.8) : (1.0 + drive * 2.0);
        const double postNorm = (drivePos == 1) ? (1.0 + drive * 0.90) : (1.0 + drive * 0.70);
        out = unit.postDriveSat[c].process(out * postGain) / postNorm;
    }
    else
    {
        unit.postDriveSat[c].xPrev = out;
    }

    return out;
}

double Processor::evalLfoWave(int shape, double phase01, double& shHold, double prevPhase01, uint32_t& rng) noexcept
{
    const double p = phase01 - std::floor(phase01);
    switch (shape)
    {
        case 0: // Sine
            return std::sin(nbundle::dsp::kTwoPi * p);
        case 1: // Triangle
            return 1.0 - 4.0 * std::abs(std::round(p - 0.25) - (p - 0.25));
        case 2: // Saw
            return 2.0 * p - 1.0;
        case 3: // Square
            return (p < 0.5) ? 1.0 : -1.0;
        case 4: // S&H
        default:
            if (p < prevPhase01)
            {
                rng = rng * 1664525u + 1013904223u;
                shHold = (static_cast<double>(rng & 0xFFFFu) / 32767.5) - 1.0;
            }
            return shHold;
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        const juce::AudioBuffer<float>* sidechainBuffer,
                        const juce::MidiBuffer& midiMessages,
                        juce::AudioProcessorValueTreeState& apvts,
                        const TransportInfo& transport)
{
    const int numChannels = buffer.getNumChannels();
    const int totalSamples = buffer.getNumSamples();
    if (numChannels <= 0 || totalSamples <= 0)
        return;

    if (boundState != &apvts)
        bindParameters(apvts);

    const bool powerOn = pPower.loadBool();
    meterPower.store(powerOn, std::memory_order_relaxed);

    const double hostBpm = std::clamp(transport.bpm, 30.0, 300.0);

    const int    filterMode    = std::clamp(pFilterMode.loadInt(), 0, params::kFilterModeCount - 1);
    const int    filterRouting = std::clamp(pFilterRouting.loadInt(), 0, params::kFilterRoutingCount - 1);
    const int    filterBMode   = std::clamp(pFilterBMode.loadInt(), 0, params::kFilterModeCount - 1);
    const double tgtBMorph     = std::clamp(static_cast<double>(pFilterBMorph.load()), -36.0, 36.0);
    const double tgtCutoff     = std::clamp(static_cast<double>(pCutoff.load()), 20.0, 20000.0);
    const double tgtRes        = std::clamp(static_cast<double>(pResonance.load()) * 0.01, 0.0, 1.0);
    const double tgtDrive      = std::clamp(static_cast<double>(pDrive.load()) * 0.01, 0.0, 1.0);
    const int    drivePos      = std::clamp(pDrivePos.loadInt(), 0, params::kDrivePosCount - 1);
    const double tgtSpread     = std::clamp(static_cast<double>(pSpread.load()) * 0.01, -1.0, 1.0);
    const double tgtMix        = std::clamp(static_cast<double>(pMix.load()) * 0.01, 0.0, 1.0);
    const double outDb         = std::clamp(static_cast<double>(pOutput.load()), -12.0, 12.0);
    const double tgtOutGain    = nbundle::dsp::dbToLin(outDb);

    const int    lfoShape      = std::clamp(pLfoShape.loadInt(), 0, params::kLfoShapeCount - 1);
    const bool   lfoSync       = pLfoSync.loadBool();
    const int    lfoSyncDiv    = std::clamp(pLfoSyncDiv.loadInt(), 0, static_cast<int>(nbundle::dsp::kSyncDivBeats.size()) - 1);
    const double lfoRateHz     = lfoSync
        ? (1000.0 / std::max(10.0, nbundle::dsp::syncDivisionToMs(lfoSyncDiv, hostBpm)))
        : std::clamp(static_cast<double>(pLfoRate.load()), 0.05, 20.0);
    const double lfoDepth      = std::clamp(static_cast<double>(pLfoDepth.load()) * 0.01, -1.0, 1.0);
    const double lfoStereo     = std::clamp(static_cast<double>(pLfoStereo.load()) / 360.0, 0.0, 0.5);

    const double envDepth      = std::clamp(static_cast<double>(pEnvDepth.load()) * 0.01, -1.0, 1.0);
    const double envAtkMs      = std::clamp(static_cast<double>(pEnvAttack.load()), 1.0, 100.0);
    const double envRelMs      = std::clamp(static_cast<double>(pEnvRelease.load()), 10.0, 1000.0);
    const double atkCoeff      = std::exp(-1.0 / (0.001 * envAtkMs * sr));
    const double relCoeff      = std::exp(-1.0 / (0.001 * envRelMs * sr));

    const double stepDepth     = std::clamp(static_cast<double>(pStepDepth.load()) * 0.01, -1.0, 1.0);
    const bool   stepSync      = pStepSync.loadBool();
    const int    stepSyncDiv   = std::clamp(pStepSyncDiv.loadInt(), 0, static_cast<int>(nbundle::dsp::kSyncDivBeats.size()) - 1);
    const double stepRateHz    = stepSync
        ? (1000.0 / std::max(10.0, nbundle::dsp::syncDivisionToMs(stepSyncDiv, hostBpm)))
        : std::clamp(static_cast<double>(pStepRate.load()), 0.25, 20.0);
    const double stepSmoothPct = std::clamp(static_cast<double>(pStepSmooth.load()), 0.0, 100.0);
    const int    stepLen       = std::clamp(pStepLength.loadInt(), 2, 8);
    const double stepLenD      = static_cast<double>(stepLen);

    const bool   trigReset     = pTrigReset.loadBool();
    const double trigThreshDb  = std::clamp(static_cast<double>(pTrigThresh.load()), -48.0, 0.0);
    const double trigThreshLin = nbundle::dsp::dbToLin(trigThreshDb);

    const bool   extSc         = pExtSc.loadBool();
    const double midiTrack     = std::clamp(static_cast<double>(pMidiTrack.load()) * 0.01, 0.0, 1.0);
    const double midiVel       = std::clamp(static_cast<double>(pMidiVel.load()) * 0.01, 0.0, 1.0);
    const bool   midiRetrig    = pMidiRetrig.loadBool();
    const bool   midiEnv       = pMidiEnv.loadBool();

    std::array<double, 8> stepLevels {};
    for (int s = 0; s < 8; ++s)
        stepLevels[static_cast<size_t>(s)] = std::clamp(
            static_cast<double>(pSteps[static_cast<size_t>(s)].load()), 0.0, 1.0);

    // Host ppqPosition phase lock when DAW transport is playing
    if (transport.isPlaying && transport.hasPpq)
    {
        if (!wasPlaying)
        {
            lfoPpqOffset = 0.0;
            stepPpqOffset = 0.0;
        }
        if (lfoSync)
        {
            const double lfoDivBeats = nbundle::dsp::kSyncDivBeats[static_cast<size_t>(lfoSyncDiv)];
            const double relPpq = transport.ppqPosition - (trigReset || midiRetrig ? lfoPpqOffset : 0.0);
            double locked = std::fmod(relPpq / lfoDivBeats, 1.0);
            if (locked < 0.0) locked += 1.0;
            lfoPhase = locked;
        }
        if (stepSync)
        {
            const double stepDivBeats = nbundle::dsp::kSyncDivBeats[static_cast<size_t>(stepSyncDiv)];
            const double relPpq = transport.ppqPosition - (trigReset || midiRetrig ? stepPpqOffset : 0.0);
            double locked = std::fmod(relPpq / stepDivBeats, stepLenD);
            if (locked < 0.0) locked += stepLenD;
            stepPhase = locked;
        }
    }
    wasPlaying = transport.isPlaying;

    double inPeakL = 0.0, inPeakR = 0.0;
    double outPeakL = 0.0, outPeakR = 0.0;
    double lastFcL = tgtCutoff, lastFcR = tgtCutoff;
    double lastFcBL = tgtCutoff, lastFcBR = tgtCutoff;
    double lastLfo = 0.0, lastEnv = 0.0, lastStepV = 0.0;
    int lastStepIdx = 0;

    // Zero-allocation chunking: oversized host blocks are split to preparedMaxBlockSize
    const int maxChunk = std::max(1, std::min(preparedMaxBlockSize, osWorkBuffer.getNumSamples()));
    for (int offset = 0; offset < totalSamples; offset += maxChunk)
    {
        const int chunkLen = std::min(maxChunk, totalSamples - offset);
        processChunk(buffer, offset, chunkLen, sidechainBuffer, midiMessages, transport,
                     hostBpm, powerOn, filterMode, filterRouting, filterBMode,
                     tgtBMorph, tgtCutoff, tgtRes, tgtDrive, drivePos, tgtSpread, tgtMix, tgtOutGain,
                     lfoShape, lfoSync, lfoSyncDiv, lfoRateHz, lfoDepth, lfoStereo,
                     envDepth, atkCoeff, relCoeff,
                     stepDepth, stepSync, stepSyncDiv, stepRateHz, stepSmoothPct, stepLen,
                     trigReset, trigThreshLin, extSc, midiTrack, midiVel, midiRetrig, midiEnv,
                     stepLevels, inPeakL, inPeakR, outPeakL, outPeakR,
                     lastFcL, lastFcR, lastFcBL, lastFcBR, lastLfo, lastEnv, lastStepV, lastStepIdx);
    }

    meterInL.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
    meterInR.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
    meterOutL.store(static_cast<float>(nbundle::dsp::linToDb(outPeakL)), std::memory_order_relaxed);
    meterOutR.store(static_cast<float>(nbundle::dsp::linToDb(outPeakR)), std::memory_order_relaxed);
    meterModCutoffL.store(static_cast<float>(lastFcL), std::memory_order_relaxed);
    meterModCutoffR.store(static_cast<float>(lastFcR), std::memory_order_relaxed);
    meterModCutoffBL.store(static_cast<float>(lastFcBL), std::memory_order_relaxed);
    meterModCutoffBR.store(static_cast<float>(lastFcBR), std::memory_order_relaxed);
    meterLfo.store(static_cast<float>(lastLfo), std::memory_order_relaxed);
    meterEnv.store(static_cast<float>(lastEnv), std::memory_order_relaxed);
    meterStepVal.store(static_cast<float>(lastStepV), std::memory_order_relaxed);
    meterStepIdx.store(lastStepIdx, std::memory_order_relaxed);
    meterTrigActive.store(trigFlashSamples > 0, std::memory_order_relaxed);
}

void Processor::processChunk(juce::AudioBuffer<float>& buffer,
                             int sampleOffset,
                             int numSamples,
                             const juce::AudioBuffer<float>* sidechainBuffer,
                             const juce::MidiBuffer& midiMessages,
                             const TransportInfo& transport,
                             double hostBpm,
                             bool powerOn,
                             int filterMode,
                             int filterRouting,
                             int filterBMode,
                             double tgtBMorph,
                             double tgtCutoff,
                             double tgtRes,
                             double tgtDrive,
                             int drivePos,
                             double tgtSpread,
                             double tgtMix,
                             double tgtOutGain,
                             int lfoShape,
                             bool /*lfoSync*/,
                             int /*lfoSyncDiv*/,
                             double lfoRateHz,
                             double lfoDepth,
                             double lfoStereo,
                             double envDepth,
                             double atkCoeff,
                             double relCoeff,
                             double stepDepth,
                             bool /*stepSync*/,
                             int /*stepSyncDiv*/,
                             double stepRateHz,
                             double stepSmoothPct,
                             int stepLen,
                             bool trigReset,
                             double trigThreshLin,
                             bool extSc,
                             double midiTrack,
                             double midiVel,
                             bool midiRetrig,
                             bool midiEnv,
                             const std::array<double, 8>& stepLevels,
                             double& inPeakL,
                             double& inPeakR,
                             double& outPeakL,
                             double& outPeakR,
                             double& lastFcL,
                             double& lastFcR,
                             double& lastFcBL,
                             double& lastFcBR,
                             double& lastLfo,
                             double& lastEnv,
                             double& lastStepV,
                             int& lastStepIdx) noexcept
{
    const int numChannels = buffer.getNumChannels();
    const double stepLenD = static_cast<double>(stepLen);
    const double ppqPerSample = hostBpm / (60.0 * sr);
    const double trigRelCoeff = std::exp(-1.0 / (0.030 * sr));
    const int trigHoldoffSamples  = static_cast<int>(0.025 * sr);
    const int trigFlashMaxSamples = static_cast<int>(0.085 * sr);
    const double midiAtkAlpha = 1.0 - atkCoeff;
    const double midiDecAlpha = 1.0 - relCoeff;

    const double smoothAlpha   = 1.0 - std::exp(-1.0 / (0.004 * sr));
    const double midiAlpha     = 1.0 - std::exp(-1.0 / (0.0015 * sr));
    const double powerRampStep = 1.0 / std::max(1.0, 0.010 * sr); // ~10 ms click-free bypass crossfade

    // Step smooth: 0% -> 0.2ms, 10% (default) -> 2.5ms, 100% -> 131ms liquid glide
    const double smoothNorm = stepSmoothPct * 0.01;
    const double stepSlewSec = 0.0002 + 0.011 * smoothNorm + 0.12 * smoothNorm * smoothNorm;
    const double stepSlewAlpha = 1.0 - std::exp(-1.0 / (stepSlewSec * sr));

    const double lfoInc    = lfoRateHz / sr;
    const double stepInc   = stepRateHz / sr;
    const double maxFreq   = std::min(20000.0, sr * 0.45);
    const double maxFreqOs = std::min(20000.0, srOs * 0.45);

    const double fmAmt       = std::clamp(static_cast<double>(audioRateFmAmt.load(std::memory_order_relaxed)), 0.0, 1.0);
    const double swingNorm   = std::clamp(static_cast<double>(stepSwingPct.load(std::memory_order_relaxed)) / 50.0, -1.0, 1.0);
    const double driftAmt    = std::clamp(static_cast<double>(analogDriftAmt.load(std::memory_order_relaxed)), 0.0, 1.0);
    const double driftAlpha  = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 0.35 / sr);

    float* chL = buffer.getWritePointer(0) + sampleOffset;
    float* chR = (numChannels > 1) ? (buffer.getWritePointer(1) + sampleOffset) : nullptr;

    const bool useSc = extSc && sidechainBuffer != nullptr
                    && sidechainBuffer->getNumChannels() > 0
                    && sidechainBuffer->getNumSamples() >= (sampleOffset + numSamples);
    const float* scL = useSc ? (sidechainBuffer->getReadPointer(0) + sampleOffset) : nullptr;
    const float* scR = (useSc && sidechainBuffer->getNumChannels() > 1)
        ? (sidechainBuffer->getReadPointer(1) + sampleOffset)
        : scL;

    double* workL = osWorkBuffer.getWritePointer(0);
    double* workR = osWorkBuffer.getWritePointer(1);

    bool anyActive = false;

    auto midiIt = midiMessages.findNextSamplePosition(sampleOffset);
    const auto midiEnd = midiMessages.cend();

    // Pass 1 (1x rate): MIDI, parameter smoothing, modulation, sidechain detection, & copy to OS buffer
    for (int i = 0; i < numSamples; ++i)
    {
        const int absSample = sampleOffset + i;
        // Sample-accurate MIDI handling (Key-Tracking, Velocity-to-Cutoff, ADSR Env, & Retrigger)
        while (midiIt != midiEnd && (*midiIt).samplePosition <= absSample)
        {
            const auto msg = (*midiIt).getMessage();
            if (msg.isNoteOn())
            {
                lastMidiNote = static_cast<double>(msg.getNoteNumber());
                lastMidiVel = std::clamp(static_cast<double>(msg.getFloatVelocity()), 0.0, 1.0);
                hasMidiNote = true;
                ++midiNotesHeld;
                midiEnvStage = MidiEnvStage::Attack;
                if (midiRetrig)
                {
                    lfoPhase = 0.0;
                    prevLfoPhaseL = 0.0;
                    prevLfoPhaseR = 0.0;
                    stepPhase = 0.0;
                    trigFlashSamples = trigFlashMaxSamples;
                    if (transport.isPlaying && transport.hasPpq)
                    {
                        const double curPpq = transport.ppqPosition + static_cast<double>(absSample) * ppqPerSample;
                        lfoPpqOffset = curPpq;
                        stepPpqOffset = curPpq;
                    }
                }
            }
            else if (msg.isNoteOff())
            {
                midiNotesHeld = std::max(0, midiNotesHeld - 1);
                if (midiNotesHeld == 0 && midiEnvStage != MidiEnvStage::Idle)
                    midiEnvStage = MidiEnvStage::Release;
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                midiNotesHeld = 0;
                if (midiEnvStage != MidiEnvStage::Idle)
                    midiEnvStage = MidiEnvStage::Release;
            }
            ++midiIt;
        }

        // Click-free 10ms power crossfade
        if (powerOn)
            smPower = std::min(1.0, smPower + powerRampStep);
        else
            smPower = std::max(0.0, smPower - powerRampStep);

        if (smPower > 1.0e-6)
            anyActive = true;

        smCutoff  += (tgtCutoff  - smCutoff)  * smoothAlpha;
        smRes     += (tgtRes     - smRes)     * smoothAlpha;
        smDrive   += (tgtDrive   - smDrive)   * smoothAlpha;
        smSpread  += (tgtSpread  - smSpread)  * smoothAlpha;
        smMix     += (tgtMix     - smMix)     * smoothAlpha;
        smOutGain += (tgtOutGain - smOutGain) * smoothAlpha;
        smBMorph  += (tgtBMorph  - smBMorph)  * smoothAlpha;

        const double tgtMidiOct = (hasMidiNote && midiTrack > 1.0e-4)
            ? (((lastMidiNote - 60.0) / 12.0) * midiTrack)
            : 0.0;
        smMidiOct += (tgtMidiOct - smMidiOct) * midiAlpha;

        const double tgtMidiVelOct = (hasMidiNote && midiVel > 1.0e-4)
            ? (lastMidiVel * midiVel * 3.0)
            : 0.0;
        smMidiVelOct += (tgtMidiVelOct - smMidiVelOct) * midiAlpha;

        // MIDI ADSR Envelope (reuses Env Attack & Release times)
        switch (midiEnvStage)
        {
            case MidiEnvStage::Attack:
                midiEnvVal += (1.05 - midiEnvVal) * midiAtkAlpha;
                if (midiEnvVal >= 1.0)
                {
                    midiEnvVal = 1.0;
                    midiEnvStage = MidiEnvStage::Decay;
                }
                break;
            case MidiEnvStage::Decay:
                midiEnvVal += (0.25 - midiEnvVal) * midiDecAlpha;
                break;
            case MidiEnvStage::Release:
                midiEnvVal *= relCoeff;
                if (midiEnvVal < 1.0e-5)
                {
                    midiEnvVal = 0.0;
                    midiEnvStage = MidiEnvStage::Idle;
                }
                break;
            case MidiEnvStage::Idle:
            default:
                midiEnvVal = 0.0;
                break;
        }

        const double dryL = static_cast<double>(chL[i]);
        const double dryR = chR ? static_cast<double>(chR[i]) : dryL;
        workL[i] = dryL;
        workR[i] = dryR;

        inPeakL = std::max(inPeakL, std::abs(dryL));
        inPeakR = std::max(inPeakR, std::abs(dryR));

        // Detection signal: External Sidechain if extSc enabled, otherwise main input
        double detL = dryL;
        double detR = dryR;
        if (extSc)
        {
            if (useSc)
            {
                detL = static_cast<double>(scL[i]);
                detR = static_cast<double>(scR[i]);
            }
            else
            {
                detL = 0.0;
                detR = 0.0;
            }
        }
        const double rect = std::max(std::abs(detL), std::abs(detR));

        // 0. Transient Trigger Reset (rising edge above trigThreshLin with holdoff & hysteresis)
        trigEnv = (rect > trigEnv) ? rect : (trigRelCoeff * trigEnv + (1.0 - trigRelCoeff) * rect);
        if (trigHoldoff > 0)
            --trigHoldoff;
        if (trigFlashSamples > 0)
            --trigFlashSamples;

        if (trigReset)
        {
            if (trigHoldoff <= 0 && !trigWasAbove && rect >= trigThreshLin)
            {
                lfoPhase = 0.0;
                prevLfoPhaseL = 0.0;
                prevLfoPhaseR = 0.0;
                stepPhase = 0.0;
                trigWasAbove = true;
                trigHoldoff = trigHoldoffSamples;
                trigFlashSamples = trigFlashMaxSamples;
                if (transport.isPlaying && transport.hasPpq)
                {
                    const double curPpq = transport.ppqPosition + static_cast<double>(absSample) * ppqPerSample;
                    lfoPpqOffset = curPpq;
                    stepPpqOffset = curPpq;
                }
            }
            else if (trigWasAbove && trigEnv < trigThreshLin * 0.65)
            {
                trigWasAbove = false;
            }
        }
        else
        {
            trigWasAbove = false;
        }

        // 1. Envelope follower
        const double envCoeff = (rect > envFollower) ? atkCoeff : relCoeff;
        envFollower = envCoeff * envFollower + (1.0 - envCoeff) * rect;
        const double envNorm = std::clamp(envFollower * 2.2, 0.0, 1.0);

        // 2. LFO (L + R with stereo phase offset)
        const double phL = lfoPhase;
        const double phR = lfoPhase + lfoStereo - std::floor(lfoPhase + lfoStereo);
        const double lfoL = evalLfoWave(lfoShape, phL, shHoldL, prevLfoPhaseL, rngStateL);
        const double lfoR = evalLfoWave(lfoShape, phR, shHoldR, prevLfoPhaseR, rngStateR);
        prevLfoPhaseL = phL;
        prevLfoPhaseR = phR;
        lfoPhase += lfoInc;
        if (lfoPhase >= 1.0)
            lfoPhase -= std::floor(lfoPhase);

        // 3. Polymetric Step Sequencer (2..8 steps + swing + variable glide/smooth)
        if (stepPhase >= stepLenD)
            stepPhase -= stepLenD * std::floor(stepPhase / stepLenD);
        double effStepPos = stepPhase;
        if (std::abs(swingNorm) > 1.0e-4 && stepLen >= 2)
        {
            const double pairIdx = std::floor(stepPhase * 0.5);
            const double pairFrac = stepPhase - pairIdx * 2.0; // in [0, 2)
            const double split = 1.0 + swingNorm * 0.33;       // 0.67 .. 1.33
            effStepPos = pairIdx * 2.0 + ((pairFrac < split) ? (pairFrac / split) : (1.0 + (pairFrac - split) / (2.0 - split)));
        }
        const int curStep = std::clamp(static_cast<int>(std::floor(effStepPos)), 0, stepLen - 1);
        const double tgtStep = stepLevels[static_cast<size_t>(curStep)];
        smStepVal += (tgtStep - smStepVal) * stepSlewAlpha;
        stepPhase += stepInc;
        if (stepPhase >= stepLenD)
            stepPhase -= stepLenD * std::floor(stepPhase / stepLenD);

        // Optional vintage analog per-channel component micro-drift (+/-18 cents)
        double driftOctL = 0.0, driftOctR = 0.0;
        if (driftAmt > 1.0e-4)
        {
            driftRngL = driftRngL * 1664525u + 1013904223u;
            driftRngR = driftRngR * 1664525u + 1013904223u;
            const double nL = (static_cast<double>(driftRngL >> 16) / 32767.5) - 1.0;
            const double nR = (static_cast<double>(driftRngR >> 16) / 32767.5) - 1.0;
            driftStateL += driftAlpha * (nL - driftStateL);
            driftStateR += driftAlpha * (nR - driftStateR);
            driftOctL = std::clamp(driftStateL * 12.0, -1.0, 1.0) * driftAmt * 0.015;
            driftOctR = std::clamp(driftStateR * 12.0, -1.0, 1.0) * driftAmt * 0.015;
        }

        // Sum modulation in octaves
        constexpr double kModOctRange = 3.8;
        const double activeEnv = midiEnv ? midiEnvVal : envNorm;
        const double envOct  = activeEnv * envDepth  * kModOctRange;
        const double stepOct = smStepVal * stepDepth * kModOctRange;
        const double lfoOctL = lfoL      * lfoDepth  * kModOctRange;
        const double lfoOctR = lfoR      * lfoDepth  * kModOctRange;
        const double sprOct  = smSpread  * 1.25;

        const double fcL = std::clamp(smCutoff * std::pow(2.0, lfoOctL + envOct + stepOct + smMidiOct + smMidiVelOct - sprOct + driftOctL), 20.0, maxFreq);
        const double fcR = std::clamp(smCutoff * std::pow(2.0, lfoOctR + envOct + stepOct + smMidiOct + smMidiVelOct + sprOct + driftOctR), 20.0, maxFreq);
        const double morphRatio = std::pow(2.0, smBMorph / 12.0);
        const double fcBL = std::clamp(fcL * morphRatio, 20.0, maxFreq);
        const double fcBR = std::clamp(fcR * morphRatio, 20.0, maxFreq);

        const size_t idx = static_cast<size_t>(i);
        modFcL[idx]     = fcL;
        modFcR[idx]     = fcR;
        modFcBL[idx]    = fcBL;
        modFcBR[idx]    = fcBR;
        modRes[idx]     = smRes;
        modDrive[idx]   = smDrive;
        modMix[idx]     = smMix;
        modOutGain[idx] = smOutGain;
        modPower[idx]   = smPower;

        lastFcL = fcL;
        lastFcR = fcR;
        lastFcBL = fcBL;
        lastFcBR = fcBR;
        lastLfo = lfoL;
        lastEnv = activeEnv;
        lastStepV = smStepVal;
        lastStepIdx = curStep;
    }

    // Pass 2 (2x oversampled rate): Drive + Nonlinear Filter Core + Phase-Coherent Dry/Wet & Power Crossfade
    juce::dsp::AudioBlock<double> fullBlock(osWorkBuffer);
    auto baseBlock = fullBlock.getSubBlock(0, static_cast<size_t>(numSamples));
    auto osBlock   = oversampler.processSamplesUp(baseBlock);

    if (anyActive)
    {
        const size_t osSamples = osBlock.getNumSamples();
        double* osL = osBlock.getChannelPointer(0);
        double* osR = osBlock.getChannelPointer(1);
        const bool isStereo = (chR != nullptr);

        auto processRouted = [&](int ch, double dry, double gA, double fcA, double gB, double fcB,
                                 double kSvf, double drive, double res) -> double
        {
            const double outA = processFilterUnit(filterA, ch, filterMode, drivePos, dry, gA, kSvf, fcA, drive, res, maxFreqOs, srOs);
            if (filterRouting == 1) // SERIAL: A -> B
                return processFilterUnit(filterB, ch, filterBMode, drivePos, outA, gB, kSvf, fcB, drive * 0.35, res, maxFreqOs, srOs);
            if (filterRouting == 2) // PARALLEL: 0.5 * (A + B)
            {
                const double outB = processFilterUnit(filterB, ch, filterBMode, drivePos, dry, gB, kSvf, fcB, drive, res, maxFreqOs, srOs);
                return 0.5 * (outA + outB);
            }
            return outA; // SINGLE
        };

        for (size_t j = 0; j < osSamples; ++j)
        {
            const size_t i = std::min(j >> 1, static_cast<size_t>(numSamples - 1));
            const double pw = modPower[i];
            if (pw <= 1.0e-6)
                continue;

            const double res     = modRes[i];
            const double drive   = modDrive[i];
            const double mix     = modMix[i];
            const double outGain = modOutGain[i];
            const double kSvf    = std::max(0.010, 2.0 * (1.0 - res * 0.995));

            const double dry2L = osL[j];
            double fcL  = modFcL[i];
            double fcBL = modFcBL[i];
            if (fmAmt > 1.0e-5)
            {
                const double fmMul = std::pow(2.0, std::clamp(dry2L, -1.5, 1.5) * fmAmt * 2.2);
                fcL  = std::clamp(fcL  * fmMul, 20.0, maxFreqOs);
                fcBL = std::clamp(fcBL * fmMul, 20.0, maxFreqOs);
            }
            const double gL   = std::tan(nbundle::dsp::kPi * fcL  / srOs);
            const double gBL  = std::tan(nbundle::dsp::kPi * fcBL / srOs);

            const double wet2L = processRouted(0, dry2L, gL, fcL, gBL, fcBL, kSvf, drive, res);
            const double out2L = (dry2L * (1.0 - mix) + wet2L * mix) * outGain;
            osL[j] = dry2L * (1.0 - pw) + out2L * pw;

            if (isStereo)
            {
                const double dry2R = osR[j];
                double fcR  = modFcR[i];
                double fcBR = modFcBR[i];
                if (fmAmt > 1.0e-5)
                {
                    const double fmMul = std::pow(2.0, std::clamp(dry2R, -1.5, 1.5) * fmAmt * 2.2);
                    fcR  = std::clamp(fcR  * fmMul, 20.0, maxFreqOs);
                    fcBR = std::clamp(fcBR * fmMul, 20.0, maxFreqOs);
                }
                const double gR   = std::tan(nbundle::dsp::kPi * fcR  / srOs);
                const double gBR  = std::tan(nbundle::dsp::kPi * fcBR / srOs);

                const double wet2R = processRouted(1, dry2R, gR, fcR, gBR, fcBR, kSvf, drive, res);
                const double out2R = (dry2R * (1.0 - mix) + wet2R * mix) * outGain;
                osR[j] = dry2R * (1.0 - pw) + out2R * pw;
            }
            else
            {
                osR[j] = osL[j];
            }
        }
    }

    oversampler.processSamplesDown(baseBlock);

    for (int i = 0; i < numSamples; ++i)
    {
        const double outL = workL[i];
        chL[i] = static_cast<float>(outL);
        outPeakL = std::max(outPeakL, std::abs(outL));

        if (chR)
        {
            const double outR = workR[i];
            chR[i] = static_cast<float>(outR);
            outPeakR = std::max(outPeakR, std::abs(outR));
        }
        else
        {
            outPeakR = outPeakL;
        }
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inLDb       = meterInL.load(std::memory_order_relaxed);
    m.inRDb       = meterInR.load(std::memory_order_relaxed);
    m.outLDb      = meterOutL.load(std::memory_order_relaxed);
    m.outRDb      = meterOutR.load(std::memory_order_relaxed);
    m.modCutoffL  = meterModCutoffL.load(std::memory_order_relaxed);
    m.modCutoffR  = meterModCutoffR.load(std::memory_order_relaxed);
    m.modCutoffBL = meterModCutoffBL.load(std::memory_order_relaxed);
    m.modCutoffBR = meterModCutoffBR.load(std::memory_order_relaxed);
    m.lfoValue    = meterLfo.load(std::memory_order_relaxed);
    m.envValue    = meterEnv.load(std::memory_order_relaxed);
    m.stepValue   = meterStepVal.load(std::memory_order_relaxed);
    m.stepIndex   = meterStepIdx.load(std::memory_order_relaxed);
    m.trigActive  = meterTrigActive.load(std::memory_order_relaxed);
    m.powerOn     = meterPower.load(std::memory_order_relaxed);
    return m;
}

double Processor::evaluateResponseDb(int mode,
                                     double freqHz,
                                     double cutoffHz,
                                     double resonancePct,
                                     double sampleRate) noexcept
{
    const double fs = std::max(8000.0, sampleRate);
    const double fc = std::clamp(cutoffHz, 20.0, fs * 0.45);
    const double f  = std::clamp(freqHz, 10.0, fs * 0.48);
    const double res = std::clamp(resonancePct * 0.01, 0.0, 1.0);
    const double kSvfPlot = std::max(0.04, 2.0 * (1.0 - res * 0.98));
    const double q = 1.0 / kSvfPlot;

    if (mode == 6) // Dedicated 3-Band Vowel Formant (A -> E -> I -> O -> U)
    {
        const FormantParams fp = computeFormantParams(fc, res);
        double reSum = 0.0;
        double imSum = 0.0;
        for (int b = 0; b < 3; ++b)
        {
            const size_t bs = static_cast<size_t>(b);
            const double r = f / std::max(40.0, fp.freq[bs]);
            const double reD = 1.0 - r * r;
            const double imD = fp.k[bs] * r;
            const double denSq = std::max(1.0e-8, reD * reD + imD * imD);
            const double num = fp.gain[bs] * fp.k[bs] * fp.boost * r;
            reSum += (num * imD) / denSq;
            imSum += (num * reD) / denSq;
        }
        const double mag = std::sqrt(reSum * reSum + imSum * imSum);
        return std::clamp(20.0 * std::log10(std::max(1.0e-5, mag)), -36.0, 24.0);
    }

    if (mode == 5) // COMB
    {
        const double delaySamples = std::clamp(fs / fc, 2.0, fs / 18.0);
        const double w = nbundle::dsp::kTwoPi * f / fs;
        const double fb = std::clamp(0.18 + res * 0.78, 0.0, 0.96);
        const double cosWd = std::cos(w * delaySamples);
        const double combMagSq = 1.0 / std::max(0.02, 1.0 + fb * fb - 2.0 * fb * cosWd);
        const double combDb = 10.0 * std::log10(combMagSq);
        const double r1 = f / std::max(40.0, fc * 0.9);
        const double r2 = f / std::max(80.0, fc * 2.35);
        const double fBump = 4.5 / (1.0 + 3.0 * (r1 - 1.0 / r1) * (r1 - 1.0 / r1))
                           + 3.0 / (1.0 + 3.0 * (r2 - 1.0 / r2) * (r2 - 1.0 / r2));
        return std::clamp(combDb * 0.55 + fBump - 2.0, -36.0, 24.0);
    }

    const double ratio = f / fc;
    const double r2 = ratio * ratio;

    double mag = 1.0;
    switch (mode)
    {
        case 0: // LP 24dB: 4-Pole ZDF Ladder
        {
            const double kPlot = std::min(3.92, res * 4.0);
            const double re = (1.0 - 6.0 * r2 + r2 * r2) + kPlot;
            const double im = 4.0 * ratio * (1.0 - r2);
            mag = (1.0 + kPlot * 0.95) / std::sqrt(std::max(1.0e-8, re * re + im * im));
            break;
        }
        case 1: // LP 12dB
        {
            const double denom = std::sqrt(std::max(1.0e-8, (1.0 - r2) * (1.0 - r2) + (ratio / q) * (ratio / q)));
            mag = 1.0 / denom;
            break;
        }
        case 2: // HP 24dB: Staggered-Q 4-Pole
        {
            const double k1 = 1.847759 - res * 1.25;
            const double k2 = std::max(0.03, 0.765367 * (1.0 - res * 0.96));
            const double d1 = std::sqrt(std::max(1.0e-8, (1.0 - r2) * (1.0 - r2) + (ratio * k1) * (ratio * k1)));
            const double d2 = std::sqrt(std::max(1.0e-8, (1.0 - r2) * (1.0 - r2) + (ratio * k2) * (ratio * k2)));
            mag = (r2 * r2) / (d1 * d2);
            break;
        }
        case 3: // BP 12dB
        {
            const double denom = std::sqrt(std::max(1.0e-8, (1.0 - r2) * (1.0 - r2) + (ratio / q) * (ratio / q)));
            mag = ((ratio / q) / denom) * (1.0 + res * 0.65);
            break;
        }
        case 4: // NOTCH
        {
            const double denom = std::sqrt(std::max(1.0e-8, (1.0 - r2) * (1.0 - r2) + (ratio / q) * (ratio / q)));
            mag = std::abs(1.0 - r2) / denom;
            break;
        }
        default:
            break;
    }
    return std::clamp(20.0 * std::log10(std::max(1.0e-5, mag)), -36.0, 24.0);
}
} // namespace NFilter

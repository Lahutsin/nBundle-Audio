#include "NImageProcessor.h"
#include <algorithm>
#include <cmath>

namespace NImage
{
namespace
{
inline float computeCorrelation(double num, double l2, double r2) noexcept
{
    const double denom = std::sqrt(std::max(1.0e-18, l2 * r2));
    if (denom < 1.0e-12)
        return 1.0f;
    return static_cast<float>(std::clamp(num / denom, -1.0, 1.0));
}

inline float computeWidthRatio(double m2, double s2) noexcept
{
    const double total = m2 + s2;
    if (total < 1.0e-12)
        return 0.0f;
    // 0.0 = mono, 0.5 = balanced stereo, 1.0 = pure side
    return static_cast<float>(std::clamp(s2 / total, 0.0, 1.0));
}
} // namespace

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);

    stereoizeHpf.setHighpass(sr, 200.0, 0.70710678);
    stereoizeAp[0].set(sr, 370.0, 0.70710678);
    stereoizeAp[1].set(sr, 890.0, 0.70710678);
    stereoizeAp[2].set(sr, 2100.0, 0.70710678);
    stereoizeAp[3].set(sr, 4800.0, 0.70710678);

    haasDelaySamples = std::clamp(static_cast<int>(std::lround(sr * 0.0042)), 8, 2048);
    const int maxHaasBuf = std::max(2048, static_cast<int>(std::ceil(sr * 0.030)) + 16);
    haasDelayBuf.assign(static_cast<size_t>(maxHaasBuf), 0.0);
    haasWritePos = 0;
    smHaasDelaySmp.reset(sr, 0.025);
    smHaasDelaySmp.setCurrentAndTargetValue(static_cast<float>(haasDelaySamples));

    sideTiltLowShelf.setShelf(sr, 300.0, 0.70710678, 0.0, false);
    sideTiltHighShelf.setShelf(sr, 2200.0, 0.70710678, 0.0, true);
    lastSideTiltDb = 0.0;

    lastXoverLow = -1.0;
    lastXoverHigh = -1.0;
    lastMonoMakerFreq = -1.0;
    xoverL.setCrossovers(sr, 200.0, 2800.0);
    xoverR.setCrossovers(sr, 200.0, 2800.0);
    mmLpL1.setLowpass(sr, 100.0, 0.70710678);
    mmLpL2.setLowpass(sr, 100.0, 0.70710678);
    mmHpL1.setHighpass(sr, 100.0, 0.70710678);
    mmHpL2.setHighpass(sr, 100.0, 0.70710678);
    mmLpR1.setLowpass(sr, 100.0, 0.70710678);
    mmLpR2.setLowpass(sr, 100.0, 0.70710678);
    mmHpR1.setHighpass(sr, 100.0, 0.70710678);
    mmHpR2.setHighpass(sr, 100.0, 0.70710678);

    const double rampSec = 0.015;
    smPower.reset(sr, 0.010);
    smMonoMaker.reset(sr, rampSec);
    smStereoize.reset(sr, rampSec);
    smHaasBlend.reset(sr, rampSec);
    smDynWidth.reset(sr, rampSec);
    smOutGain.reset(sr, rampSec);
    smMonLL.reset(sr, 0.010);
    smMonLR.reset(sr, 0.010);
    smMonRL.reset(sr, 0.010);
    smMonRR.reset(sr, 0.010);
    for (size_t b = 0; b < 3; ++b)
    {
        smWidth[b].reset(sr, rampSec);
        smPan[b].reset(sr, rampSec);
        smSoloGain[b].reset(sr, rampSec);
    }

    historyStrideSamples = std::max(1, static_cast<int>(std::lround(sr * 0.015)));

    // ITU-R BS.1770 K-weighting filters for RMS Auto-Gain
    agInShelfL.setShelf(sr, 1681.97, 0.70710678, 4.0, true);
    agInShelfR.setShelf(sr, 1681.97, 0.70710678, 4.0, true);
    agInHpL.setHighpass(sr, 38.135, 0.5003);
    agInHpR.setHighpass(sr, 38.135, 0.5003);
    agOutShelfL.setShelf(sr, 1681.97, 0.70710678, 4.0, true);
    agOutShelfR.setShelf(sr, 1681.97, 0.70710678, 4.0, true);
    agOutHpL.setHighpass(sr, 38.135, 0.5003);
    agOutHpR.setHighpass(sr, 38.135, 0.5003);

    fastEnvCoeff = 1.0 - std::exp(-1.0 / (sr * 0.0015)); // 1.5 ms fast symmetric envelope
    slowEnvCoeff = 1.0 - std::exp(-1.0 / (sr * 0.035));  // 35 ms slow symmetric envelope
    dynAttCoeff  = 1.0 - std::exp(-1.0 / (sr * 0.0005)); // 0.5 ms gain reduction attack
    dynRelCoeff  = 1.0 - std::exp(-1.0 / (sr * 0.045));  // 45 ms smooth release

    cgDetCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.025));  // 25 ms per-band correlation detector
    cgAttCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.005));  // 5 ms phase-safe ducking attack
    cgRelCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.080));  // 80 ms smooth release

    agEnvCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.250));  // 250 ms K-weighted RMS integration
    agGainCoeff  = 1.0 - std::exp(-1.0 / (sr * 0.120));  // 120 ms smooth auto-gain slew

    meterCoeff = 1.0 - std::exp(-1.0 / (sr * 0.080)); // 80 ms RMS/correlation window
    reset();
}

void Processor::reset() noexcept
{
    stereoizeHpf.reset();
    for (auto& ap : stereoizeAp)
        ap.reset();
    std::fill(haasDelayBuf.begin(), haasDelayBuf.end(), 0.0);
    haasWritePos = 0;
    sideTiltLowShelf.reset();
    sideTiltHighShelf.reset();

    xoverL.reset();
    xoverR.reset();

    mmLpL1.reset(); mmLpL2.reset(); mmHpL1.reset(); mmHpL2.reset();
    mmLpR1.reset(); mmLpR2.reset(); mmHpR1.reset(); mmHpR2.reset();

    agInShelfL.reset(); agInShelfR.reset(); agInHpL.reset(); agInHpR.reset();
    agOutShelfL.reset(); agOutShelfR.reset(); agOutHpL.reset(); agOutHpR.reset();
    agInPow = 0.0;
    agOutPow = 0.0;
    agGainEnv = 1.0;

    firstBlockAfterReset = true;
    smPower.setCurrentAndTargetValue(1.0f);
    smMonoMaker.setCurrentAndTargetValue(0.0f);
    smHaasBlend.setCurrentAndTargetValue(1.0f);
    smMonLL.setCurrentAndTargetValue(1.0f);
    smMonLR.setCurrentAndTargetValue(0.0f);
    smMonRL.setCurrentAndTargetValue(0.0f);
    smMonRR.setCurrentAndTargetValue(1.0f);

    corrEnvNum = 0.0; corrEnvL2 = 0.0; corrEnvR2 = 0.0;
    fastEnv.fill(0.0); slowEnv.fill(0.0); dynGainEnv.fill(0.0);
    cgNum.fill(0.0); cgL2.fill(0.0); cgR2.fill(0.0); cgM2.fill(0.0); cgS2.fill(0.0); cgMS.fill(0.0);
    cgGainEnv.fill(1.0);
    cgActive.fill(false);
    bandNum.fill(0.0); bandL2.fill(0.0); bandR2.fill(0.0);
    bandM2.fill(0.0); bandS2.fill(0.0);

    gonioDecimCounter = 0;
    gonioWriteIdx = 0;
    atGonioWriteIdx.store(0, std::memory_order_relaxed);
    historySampleCounter = 0;
    historyWriteIdx = 0;
    atHistoryWriteIdx.store(0, std::memory_order_relaxed);

    atInLDb.store(-72.0f, std::memory_order_relaxed);
    atInRDb.store(-72.0f, std::memory_order_relaxed);
    atOutLDb.store(-72.0f, std::memory_order_relaxed);
    atOutRDb.store(-72.0f, std::memory_order_relaxed);
    atOverallCorr.store(1.0f, std::memory_order_relaxed);
    atDynReduction.store(0.0f, std::memory_order_relaxed);
    atAutoGainDb.store(0.0f, std::memory_order_relaxed);
    for (size_t b = 0; b < 3; ++b)
    {
        atBandCorr[b].store(1.0f, std::memory_order_relaxed);
        atBandWidth[b].store(0.0f, std::memory_order_relaxed);
        atBandCorrGuardGr[b].store(0.0f, std::memory_order_relaxed);
        for (int i = 0; i < kHistorySize; ++i)
            atBandWidthHistory[b][static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
    }
    for (int i = 0; i < kGoniometerPoints; ++i)
    {
        atGonioX[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        atGonioY[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::AudioProcessorValueTreeState& apvts) noexcept
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool powerOn = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const double xoverLowHz = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kXoverLow, 200.0f));
    const double xoverHighHz = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kXoverHigh, 2800.0f));
    const bool monoMakerOn = nbundle::dsp::loadBool(apvts, params::kMonoMaker, false);
    const double monoMakerHz = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kMonoMakerFreq, 100.0f));
    const float stereoizePct = nbundle::dsp::loadFloat(apvts, params::kStereoize, 0.0f);
    const float dynWidthPct = nbundle::dsp::loadFloat(apvts, params::kDynWidth, 0.0f);
    const bool monoCheckOn = nbundle::dsp::loadBool(apvts, params::kMonoCheck, false);
    const int monitorModeRaw = std::clamp(nbundle::dsp::loadInt(apvts, params::kMonitorMode, 0), 0, 5);
    const int effectiveMonitorMode = (monitorModeRaw == 0 && monoCheckOn) ? 1 : monitorModeRaw;
    const int corrGuardIdx = std::clamp(nbundle::dsp::loadInt(apvts, params::kCorrGuard, 0), 0, 3);
    const bool corrGuardOn = (corrGuardIdx > 0);
    static constexpr double kCorrThresholds[4] = { -1.0, 0.0, 0.2, 0.4 };
    const double corrGuardThresh = kCorrThresholds[corrGuardIdx];
    const int stereoizeModeIdx = std::clamp(nbundle::dsp::loadInt(apvts, params::kStereoizeMode, 0), 0, 1);
    const bool autoGainOn = nbundle::dsp::loadBool(apvts, params::kAutoGain, false);

    const float lowW  = nbundle::dsp::loadFloat(apvts, params::kLowWidth, 100.0f) * 0.01f;
    const float midW  = nbundle::dsp::loadFloat(apvts, params::kMidWidth, 100.0f) * 0.01f;
    const float highW = nbundle::dsp::loadFloat(apvts, params::kHighWidth, 100.0f) * 0.01f;

    const float lowP  = nbundle::dsp::loadFloat(apvts, params::kLowPan, 0.0f) * 0.01f;
    const float midP  = nbundle::dsp::loadFloat(apvts, params::kMidPan, 0.0f) * 0.01f;
    const float highP = nbundle::dsp::loadFloat(apvts, params::kHighPan, 0.0f) * 0.01f;

    const bool lowS  = nbundle::dsp::loadBool(apvts, params::kLowSolo, false);
    const bool midS  = nbundle::dsp::loadBool(apvts, params::kMidSolo, false);
    const bool highS = nbundle::dsp::loadBool(apvts, params::kHighSolo, false);
    const bool anySolo = lowS || midS || highS;

    const float outDb = nbundle::dsp::loadFloat(apvts, params::kOutput, 0.0f);
    const float outLin = static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(outDb)));

    const double targetHaasMs = std::clamp(static_cast<double>(stereoizeDelayMs.load(std::memory_order_relaxed)), 0.5, 25.0);
    const float targetHaasSmp = static_cast<float>(std::clamp(targetHaasMs * 0.001 * sr, 2.0, static_cast<double>(haasDelayBuf.size()) - 6.0));
    const double curSideTiltDb = std::clamp(static_cast<double>(sideTiltDb.load(std::memory_order_relaxed)), -6.0, 6.0);
    const bool sideTiltActive = std::abs(curSideTiltDb) > 0.01;
    if (std::abs(curSideTiltDb - lastSideTiltDb) > 0.01)
    {
        lastSideTiltDb = curSideTiltDb;
        sideTiltLowShelf.setShelf(sr, 300.0, 0.70710678, -curSideTiltDb * 0.65, false);
        sideTiltHighShelf.setShelf(sr, 2200.0, 0.70710678, curSideTiltDb * 0.65, true);
    }

    if (std::abs(xoverLowHz - lastXoverLow) > 0.1 || std::abs(xoverHighHz - lastXoverHigh) > 0.1)
    {
        lastXoverLow = xoverLowHz;
        lastXoverHigh = xoverHighHz;
        xoverL.setCrossovers(sr, xoverLowHz, xoverHighHz);
        xoverR.setCrossovers(sr, xoverLowHz, xoverHighHz);
    }

    if (std::abs(monoMakerHz - lastMonoMakerFreq) > 0.1)
    {
        lastMonoMakerFreq = monoMakerHz;
        const double fc = std::clamp(monoMakerHz, 20.0, std::min(300.0, sr * 0.4));
        mmLpL1.setLowpass(sr, fc, 0.70710678);
        mmLpL2.setLowpass(sr, fc, 0.70710678);
        mmHpL1.setHighpass(sr, fc, 0.70710678);
        mmHpL2.setHighpass(sr, fc, 0.70710678);
        mmLpR1.setLowpass(sr, fc, 0.70710678);
        mmLpR2.setLowpass(sr, fc, 0.70710678);
        mmHpR1.setHighpass(sr, fc, 0.70710678);
        mmHpR2.setHighpass(sr, fc, 0.70710678);
    }

    // Monitor audition matrix targets: STEREO, MONO, SIDE, LEFT, RIGHT, SWAP
    float tLL = 1.0f, tLR = 0.0f, tRL = 0.0f, tRR = 1.0f;
    switch (effectiveMonitorMode)
    {
        case 1: tLL = 0.5f; tLR =  0.5f; tRL = 0.5f; tRR =  0.5f; break; // MONO
        case 2: tLL = 0.5f; tLR = -0.5f; tRL = 0.5f; tRR = -0.5f; break; // SIDE
        case 3: tLL = 1.0f; tLR =  0.0f; tRL = 1.0f; tRR =  0.0f; break; // LEFT
        case 4: tLL = 0.0f; tLR =  1.0f; tRL = 0.0f; tRR =  1.0f; break; // RIGHT
        case 5: tLL = 0.0f; tLR =  1.0f; tRL = 1.0f; tRR =  0.0f; break; // SWAP
        default: break; // STEREO
    }

    const float pwrTarget = powerOn ? 1.0f : 0.0f;
    const float mmTarget = monoMakerOn ? 1.0f : 0.0f;
    const float haasTarget = (stereoizeModeIdx == 0) ? 1.0f : 0.0f;
    const float stTarget = stereoizePct * 0.01f;
    const float dynTarget = dynWidthPct * 0.01f;
    const float soloTarget0 = (!anySolo || lowS) ? 1.0f : 0.0f;
    const float soloTarget1 = (!anySolo || midS) ? 1.0f : 0.0f;
    const float soloTarget2 = (!anySolo || highS) ? 1.0f : 0.0f;

    if (firstBlockAfterReset)
    {
        firstBlockAfterReset = false;
        smPower.setCurrentAndTargetValue(pwrTarget);
        smMonoMaker.setCurrentAndTargetValue(mmTarget);
        smStereoize.setCurrentAndTargetValue(stTarget);
        smHaasBlend.setCurrentAndTargetValue(haasTarget);
        smDynWidth.setCurrentAndTargetValue(dynTarget);
        smWidth[0].setCurrentAndTargetValue(lowW);
        smWidth[1].setCurrentAndTargetValue(midW);
        smWidth[2].setCurrentAndTargetValue(highW);
        smPan[0].setCurrentAndTargetValue(lowP);
        smPan[1].setCurrentAndTargetValue(midP);
        smPan[2].setCurrentAndTargetValue(highP);
        smSoloGain[0].setCurrentAndTargetValue(soloTarget0);
        smSoloGain[1].setCurrentAndTargetValue(soloTarget1);
        smSoloGain[2].setCurrentAndTargetValue(soloTarget2);
        smOutGain.setCurrentAndTargetValue(outLin);
        smMonLL.setCurrentAndTargetValue(tLL);
        smMonLR.setCurrentAndTargetValue(tLR);
        smMonRL.setCurrentAndTargetValue(tRL);
        smMonRR.setCurrentAndTargetValue(tRR);
        smHaasDelaySmp.setCurrentAndTargetValue(targetHaasSmp);
    }
    else
    {
        smPower.setTargetValue(pwrTarget);
        smMonoMaker.setTargetValue(mmTarget);
        smStereoize.setTargetValue(stTarget);
        smHaasBlend.setTargetValue(haasTarget);
        smDynWidth.setTargetValue(dynTarget);
        smWidth[0].setTargetValue(lowW);
        smWidth[1].setTargetValue(midW);
        smWidth[2].setTargetValue(highW);
        smPan[0].setTargetValue(lowP);
        smPan[1].setTargetValue(midP);
        smPan[2].setTargetValue(highP);
        smSoloGain[0].setTargetValue(soloTarget0);
        smSoloGain[1].setTargetValue(soloTarget1);
        smSoloGain[2].setTargetValue(soloTarget2);
        smOutGain.setTargetValue(outLin);
        smMonLL.setTargetValue(tLL);
        smMonLR.setTargetValue(tLR);
        smMonRL.setTargetValue(tRL);
        smMonRR.setTargetValue(tRR);
        smHaasDelaySmp.setTargetValue(targetHaasSmp);
    }

    float* chL = buffer.getWritePointer(0);
    float* chR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    float inPeakL = 0.0f, inPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;
    float maxDynRed = 0.0f;
    std::array<float, 3> maxBandCgGr { 0.0f, 0.0f, 0.0f };

    const int haasBufSize = static_cast<int>(haasDelayBuf.size());
    const int gonioStride = std::max(1, static_cast<int>(sr / 12000.0)); // ~12 kHz point sampling

    for (int i = 0; i < numSamples; ++i)
    {
        const double inL = static_cast<double>(chL[i]);
        const double inR = chR ? static_cast<double>(chR[i]) : inL;

        inPeakL = std::max(inPeakL, static_cast<float>(std::abs(inL)));
        inPeakR = std::max(inPeakR, static_cast<float>(std::abs(inR)));

        const double pwrBlend = static_cast<double>(smPower.getNextValue());
        const double mmBlend = static_cast<double>(smMonoMaker.getNextValue());
        const double stAmt = static_cast<double>(smStereoize.getNextValue());
        const double haasBlend = static_cast<double>(smHaasBlend.getNextValue());
        const double dynAmt = static_cast<double>(smDynWidth.getNextValue());
        const double w0 = static_cast<double>(smWidth[0].getNextValue());
        const double w1 = static_cast<double>(smWidth[1].getNextValue());
        const double w2 = static_cast<double>(smWidth[2].getNextValue());
        const double p0 = static_cast<double>(smPan[0].getNextValue());
        const double p1 = static_cast<double>(smPan[1].getNextValue());
        const double p2 = static_cast<double>(smPan[2].getNextValue());
        const double sg0 = static_cast<double>(smSoloGain[0].getNextValue());
        const double sg1 = static_cast<double>(smSoloGain[1].getNextValue());
        const double sg2 = static_cast<double>(smSoloGain[2].getNextValue());
        const double gOut = static_cast<double>(smOutGain.getNextValue());
        const double monLL = static_cast<double>(smMonLL.getNextValue());
        const double monLR = static_cast<double>(smMonLR.getNextValue());
        const double monRL = static_cast<double>(smMonRL.getNextValue());
        const double monRR = static_cast<double>(smMonRR.getNextValue());

        // 1. Stereoize (always kept warm so engaging/automating is click-free)
        const double midIn = 0.5 * (inL + inR);
        const double hpMid = stereoizeHpf.process(midIn);
        double ap = hpMid;
        for (auto& stage : stereoizeAp)
            ap = stage.process(ap);

        const double haasDelF = static_cast<double>(smHaasDelaySmp.getNextValue());
        const int hInt = static_cast<int>(haasDelF);
        const double hFrac = haasDelF - static_cast<double>(hInt);
        const int readPos0 = (haasWritePos - hInt + haasBufSize) % haasBufSize;
        const int readPos1 = (haasWritePos - (hInt + 1) + haasBufSize) % haasBufSize;
        const double delayed = haasDelayBuf[static_cast<size_t>(readPos0)] * (1.0 - hFrac)
                             + haasDelayBuf[static_cast<size_t>(readPos1)] * hFrac;
        haasDelayBuf[static_cast<size_t>(haasWritePos)] = hpMid;
        haasWritePos = (haasWritePos + 1) % haasBufSize;

        double lSt = inL;
        double rSt = inR;
        if (stAmt > 1.0e-5 && pwrBlend > 1.0e-5)
        {
            // CLASSIC (haasBlend=1): all-pass cascade + micro-Haas difference
            // CLEAN   (haasBlend=0): pure phase-dispersed all-pass cascade (zero Haas comb-filtering)
            const double cleanPart = 0.85 * ap;
            const double classicPart = 0.55 * ap + 0.45 * (delayed - hpMid);
            const double sSynth = (cleanPart + haasBlend * (classicPart - cleanPart)) * (stAmt * 0.72);
            lSt += sSynth;
            rSt -= sSynth;
        }

        // 2. 3-Band LR4 Phase-Coherent Crossover (always kept warm)
        double bL[3], bR[3];
        xoverL.process(lSt, bL[0], bL[1], bL[2]);
        xoverR.process(rSt, bR[0], bR[1], bR[2]);

        const double widths[3] = { w0, w1, w2 };
        const double pans[3]   = { p0, p1, p2 };
        const double solos[3]  = { sg0, sg1, sg2 };

        double sumL = 0.0, sumR = 0.0;
        for (int b = 0; b < 3; ++b)
        {
            const size_t bi = static_cast<size_t>(b);
            const double m = 0.5 * (bL[b] + bR[b]);

            // Per-band Dynamic / Transient-Safe Width detector on this band's Mid signal
            const double midDet = std::abs(m);
            fastEnv[bi] += fastEnvCoeff * (midDet - fastEnv[bi]);
            slowEnv[bi] += slowEnvCoeff * (midDet - slowEnv[bi]);
            const double excess = std::max(0.0, fastEnv[bi] - slowEnv[bi]);
            const double transientNorm = std::clamp(excess / std::max(1.0e-5, slowEnv[bi] * 0.35 + 0.015), 0.0, 1.0);
            const double targetRed = dynAmt * transientNorm;
            dynGainEnv[bi] += (targetRed > dynGainEnv[bi] ? dynAttCoeff : dynRelCoeff) * (targetRed - dynGainEnv[bi]);
            const double dynWidthScale = std::clamp(1.0 - dynGainEnv[bi], 0.0, 1.0);
            if (pwrBlend > 1.0e-5)
                maxDynRed = std::max(maxDynRed, static_cast<float>(dynGainEnv[bi]));

            const double sRaw = 0.5 * (bL[b] - bR[b]) * widths[b] * dynWidthScale;

            // Per-band Correlation Guard (exact quadratic E[MS] solver + hysteresis so panned sources aren't mis-ducked)
            const double blPre = m + sRaw;
            const double brPre = m - sRaw;
            cgNum[bi] += cgDetCoeff * (blPre * brPre - cgNum[bi]);
            cgL2[bi]  += cgDetCoeff * (blPre * blPre - cgL2[bi]);
            cgR2[bi]  += cgDetCoeff * (brPre * brPre - cgR2[bi]);
            cgM2[bi]  += cgDetCoeff * (m * m - cgM2[bi]);
            cgS2[bi]  += cgDetCoeff * (sRaw * sRaw - cgS2[bi]);
            cgMS[bi]  += cgDetCoeff * (m * sRaw - cgMS[bi]);

            double cgTarget = 1.0;
            const bool hasBothSides = (cgL2[bi] > 1.0e-11) && (cgR2[bi] > 1.0e-11);
            if (corrGuardOn && hasBothSides)
            {
                const double preCorr = static_cast<double>(computeCorrelation(cgNum[bi], cgL2[bi], cgR2[bi]));
                if (!cgActive[bi] && preCorr < corrGuardThresh)
                    cgActive[bi] = true;
                else if (cgActive[bi] && preCorr > corrGuardThresh + 0.04)
                    cgActive[bi] = false;

                if (cgActive[bi])
                {
                    const double M2 = std::max(0.0, cgM2[bi]);
                    const double S2 = std::max(1.0e-18, cgS2[bi]);
                    const double P  = M2 * S2;
                    const double Q  = std::min(P, cgMS[bi] * cgMS[bi]);
                    const double T  = std::max(0.0, corrGuardThresh);
                    const double T2 = T * T;
                    const double halfNegB = P * (1.0 + T2) - 2.0 * T2 * Q;
                    const double disc = 4.0 * T2 * std::max(0.0, P - Q) * std::max(0.0, P - T2 * Q);
                    const double denom = std::max(1.0e-30, S2 * S2 * (1.0 - T2));
                    const double u = std::max(0.0, (halfNegB - std::sqrt(disc)) / denom);
                    cgTarget = std::clamp(std::sqrt(u), 0.0, 1.0);
                }
            }
            else
            {
                cgActive[bi] = false;
            }
            cgGainEnv[bi] += (cgTarget < cgGainEnv[bi] ? cgAttCoeff : cgRelCoeff) * (cgTarget - cgGainEnv[bi]);
            if (pwrBlend > 1.0e-5)
                maxBandCgGr[bi] = std::max(maxBandCgGr[bi], static_cast<float>(1.0 - cgGainEnv[bi]));

            const double s = sRaw * cgGainEnv[bi];
            double bl = m + s;
            double br = m - s;

            if (std::abs(pans[b]) > 1.0e-5)
            {
                const double angle = (pans[b] + 1.0) * (nbundle::dsp::kPi * 0.25);
                constexpr double kSqrt2 = 1.4142135623730950488;
                bl *= std::cos(angle) * kSqrt2;
                br *= std::sin(angle) * kSqrt2;
            }

            // Track per-band correlation & width before solo mute (reflect active or bypassed state)
            const double metL = bL[b] + pwrBlend * (bl - bL[b]);
            const double metR = bR[b] + pwrBlend * (br - bR[b]);
            const double postM = 0.5 * (metL + metR);
            const double postS = 0.5 * (metL - metR);
            bandNum[bi] += meterCoeff * (metL * metR - bandNum[bi]);
            bandL2[bi]  += meterCoeff * (metL * metL - bandL2[bi]);
            bandR2[bi]  += meterCoeff * (metR * metR - bandR2[bi]);
            bandM2[bi]  += meterCoeff * (postM * postM - bandM2[bi]);
            bandS2[bi]  += meterCoeff * (postS * postS - bandS2[bi]);

            sumL += bl * solos[b];
            sumR += br * solos[b];
        }

        // 2b. Side-Channel Tilt EQ (sculpts stereo air vs low-mid sides cleanly without altering Mid)
        if (sideTiltActive)
        {
            const double sumM = 0.5 * (sumL + sumR);
            const double sumS = sideTiltHighShelf.process(sideTiltLowShelf.process(0.5 * (sumL - sumR)));
            sumL = sumM + sumS;
            sumR = sumM - sumS;
        }

        // 3. Dedicated Mono Maker (TPT SVF LR4 sub-bass collapse, always kept warm + smooth crossfade)
        const double subL = mmLpL2.process(mmLpL1.process(sumL));
        const double subR = mmLpR2.process(mmLpR1.process(sumR));
        const double mainL = mmHpL2.process(mmHpL1.process(sumL));
        const double mainR = mmHpR2.process(mmHpR1.process(sumR));
        if (mmBlend > 1.0e-5)
        {
            const double subMono = 0.5 * (subL + subR);
            const double mmL = subMono + mainL;
            const double mmR = subMono + mainR;
            sumL += mmBlend * (mmL - sumL);
            sumR += mmBlend * (mmR - sumR);
        }

        // 4. K-Weighted RMS Auto-Gain (loudness matching pre-Output trim)
        const double kwInL  = agInHpL.process(agInShelfL.process(inL));
        const double kwInR  = agInHpR.process(agInShelfR.process(inR));
        const double kwOutL = agOutHpL.process(agOutShelfL.process(sumL));
        const double kwOutR = agOutHpR.process(agOutShelfR.process(sumR));
        agInPow  += agEnvCoeff * (0.5 * (kwInL * kwInL + kwInR * kwInR) - agInPow);
        agOutPow += agEnvCoeff * (0.5 * (kwOutL * kwOutL + kwOutR * kwOutR) - agOutPow);

        double agTarget = 1.0;
        if (powerOn && autoGainOn && agInPow > 1.0e-8 && agOutPow > 1.0e-8)
            agTarget = std::clamp(std::sqrt(agInPow / agOutPow), 0.25, 4.0);
        agGainEnv += agGainCoeff * (agTarget - agGainEnv);

        const double wetL = sumL * agGainEnv * gOut;
        const double wetR = sumR * agGainEnv * gOut;
        double outL = inL + pwrBlend * (wetL - inL);
        double outR = inR + pwrBlend * (wetR - inR);

        // 5. Click-free Monitor Audition Matrix (STEREO / MONO / SIDE / L / R / SWAP)
        const double monL = monLL * outL + monLR * outR;
        const double monR = monRL * outL + monRR * outR;
        outL = monL;
        outR = monR;

        // Overall correlation & goniometer
        corrEnvNum += meterCoeff * (outL * outR - corrEnvNum);
        corrEnvL2  += meterCoeff * (outL * outL - corrEnvL2);
        corrEnvR2  += meterCoeff * (outR * outR - corrEnvR2);

        if (++gonioDecimCounter >= gonioStride)
        {
            gonioDecimCounter = 0;
            constexpr float kInvSqrt2 = 0.70710678f;
            const float gx = static_cast<float>(outL - outR) * kInvSqrt2;
            const float gy = static_cast<float>(outL + outR) * kInvSqrt2;
            atGonioX[static_cast<size_t>(gonioWriteIdx)].store(std::clamp(gx, -1.5f, 1.5f), std::memory_order_relaxed);
            atGonioY[static_cast<size_t>(gonioWriteIdx)].store(std::clamp(gy, -1.5f, 1.5f), std::memory_order_relaxed);
            gonioWriteIdx = (gonioWriteIdx + 1) % kGoniometerPoints;
            atGonioWriteIdx.store(gonioWriteIdx, std::memory_order_relaxed);
        }

        if (++historySampleCounter >= historyStrideSamples)
        {
            historySampleCounter = 0;
            const int histIdx = (historyWriteIdx + 1) % kHistorySize;
            for (size_t b = 0; b < 3; ++b)
            {
                const float widthR = computeWidthRatio(bandM2[b], bandS2[b]);
                atBandWidthHistory[b][static_cast<size_t>(histIdx)].store(widthR, std::memory_order_relaxed);
            }
            historyWriteIdx = histIdx;
            atHistoryWriteIdx.store(histIdx, std::memory_order_relaxed);
        }

        chL[i] = static_cast<float>(outL);
        if (chR)
            chR[i] = static_cast<float>(outR);

        outPeakL = std::max(outPeakL, static_cast<float>(std::abs(outL)));
        outPeakR = std::max(outPeakR, static_cast<float>(std::abs(outR)));
    }

    atInLDb.store(static_cast<float>(nbundle::dsp::linToDb(inPeakL)), std::memory_order_relaxed);
    atInRDb.store(static_cast<float>(nbundle::dsp::linToDb(inPeakR)), std::memory_order_relaxed);
    atOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(outPeakL)), std::memory_order_relaxed);
    atOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(outPeakR)), std::memory_order_relaxed);
    atOverallCorr.store(computeCorrelation(corrEnvNum, corrEnvL2, corrEnvR2), std::memory_order_relaxed);
    atDynReduction.store(maxDynRed, std::memory_order_relaxed);
    atAutoGainDb.store(static_cast<float>(nbundle::dsp::linToDb(agGainEnv)), std::memory_order_relaxed);

    for (size_t b = 0; b < 3; ++b)
    {
        const float corr = computeCorrelation(bandNum[b], bandL2[b], bandR2[b]);
        const float widthR = computeWidthRatio(bandM2[b], bandS2[b]);
        atBandCorr[b].store(corr, std::memory_order_relaxed);
        atBandWidth[b].store(widthR, std::memory_order_relaxed);
        atBandCorrGuardGr[b].store(maxBandCgGr[b], std::memory_order_relaxed);
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inLDb = atInLDb.load(std::memory_order_relaxed);
    s.inRDb = atInRDb.load(std::memory_order_relaxed);
    s.outLDb = atOutLDb.load(std::memory_order_relaxed);
    s.outRDb = atOutRDb.load(std::memory_order_relaxed);
    s.overallCorr = atOverallCorr.load(std::memory_order_relaxed);
    s.dynReduction = atDynReduction.load(std::memory_order_relaxed);
    s.autoGainDb = atAutoGainDb.load(std::memory_order_relaxed);

    const int head = atHistoryWriteIdx.load(std::memory_order_relaxed);
    for (size_t b = 0; b < 3; ++b)
    {
        s.bandCorr[b] = atBandCorr[b].load(std::memory_order_relaxed);
        s.bandWidth[b] = atBandWidth[b].load(std::memory_order_relaxed);
        s.bandCorrGuardGr[b] = atBandCorrGuardGr[b].load(std::memory_order_relaxed);
        for (int i = 0; i < kHistorySize; ++i)
        {
            const int src = (head + 1 + i) % kHistorySize;
            s.bandWidthHistory[b][static_cast<size_t>(i)] =
                atBandWidthHistory[b][static_cast<size_t>(src)].load(std::memory_order_relaxed);
        }
    }

    s.gonioWriteIdx = atGonioWriteIdx.load(std::memory_order_relaxed);
    for (int i = 0; i < kGoniometerPoints; ++i)
    {
        s.gonioX[static_cast<size_t>(i)] = atGonioX[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        s.gonioY[static_cast<size_t>(i)] = atGonioY[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    }
    return s;
}
} // namespace NImage

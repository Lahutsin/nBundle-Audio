#include "NMBDuckProcessor.h"
#include <algorithm>
#include <cmath>

namespace NMBDuck
{
DspProcessor::DspProcessor()
{
    DuckCurve::Lut defaultLut {};
    DuckCurve().renderLut(defaultLut);
    for (int slot = 0; slot < 2; ++slot)
        for (int bank = 0; bank < kNumBanks; ++bank)
            for (int b = 0; b < kNumBands; ++b)
                lutSlots[static_cast<size_t>(slot)].luts[static_cast<size_t>(bank)][static_cast<size_t>(b)] = defaultLut;

    telemetry.bandGain.fill(1.0f);
    telemetry.bandPhase.fill(0.0f);
    telemetry.bandGrDb.fill(0.0f);
    telemetry.wavePre.fill(0.0f);
    telemetry.wavePost.fill(0.0f);
    telemetry.waveSc.fill(0.0f);
}

void DspProcessor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    using namespace NMBDuck::params;
    pPower.bind(apvts, kPower, 1.0f);
    pTriggerMode.bind(apvts, kTriggerMode, 0.0f);
    pGlobalRate.bind(apvts, kGlobalRate, static_cast<float>(kDefaultRateIndex));
    pFadeMs.bind(apvts, kFadeMs, 8.0f);
    pMix.bind(apvts, kMix, 100.0f);
    pOutputDb.bind(apvts, kOutputDb, 0.0f);
    pDelta.bind(apvts, kDelta, 0.0f);
    pBassMono.bind(apvts, kBassMono, 0.0f);
    pBassMonoFreq.bind(apvts, kBassMonoFreq, 120.0f);
    pXoverLowHz.bind(apvts, kXoverLowHz, 180.0f);
    pXoverHighHz.bind(apvts, kXoverHighHz, 2500.0f);
    pCurveBank.bind(apvts, kCurveBank, 0.0f);
    pMidiBankSwitch.bind(apvts, kMidiBankSwitch, 0.0f);

    pScThreshold.bind(apvts, kScThreshold, -18.0f);
    pScHoldMs.bind(apvts, kScHoldMs, 60.0f);
    pScLookaheadMs.bind(apvts, kScLookaheadMs, 0.0f);
    pScGainDb.bind(apvts, kScGainDb, 0.0f);
    pScFilter.bind(apvts, kScFilter, 0.0f);
    pScFreqHz.bind(apvts, kScFreqHz, 150.0f);
    pScQ.bind(apvts, kScQ, 0.71f);
    pScListen.bind(apvts, kScListen, 0.0f);
    pEnvReleaseMs.bind(apvts, kEnvReleaseMs, 85.0f);

    constexpr std::array<float, params::kNumBands> defDepth { 100.0f, 65.0f, 0.0f };
    for (int b = 0; b < params::kNumBands; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        pBandDepth[bs].bind(apvts, kBandDepth[bs], defDepth[bs]);
        pBandRateLink[bs].bind(apvts, kBandRateLink[bs], 1.0f);
        pBandRate[bs].bind(apvts, kBandRate[bs], static_cast<float>(kDefaultRateIndex));
        pBandOffset[bs].bind(apvts, kBandOffset[bs], 0.0f);
        pBandSmooth[bs].bind(apvts, kBandSmooth[bs], 1.5f);
        pBandGainDb[bs].bind(apvts, kBandGainDb[bs], 0.0f);
        pBandChMode[bs].bind(apvts, kBandChMode[bs], 0.0f);
        pBandBypass[bs].bind(apvts, kBandBypass[bs], 0.0f);
        pBandSolo[bs].bind(apvts, kBandSolo[bs], 0.0f);
    }
    paramsBound = true;
}

void DspProcessor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    paramAlpha = 1.0 - std::exp(-1.0 / (sr * 0.008)); // 8 ms click-free smoothing
    triggerEnvRel = 1.0 - std::exp(-1.0 / (sr * 0.050)); // 50 ms detector release
    maxLookaheadSamples = std::max(1, static_cast<int>(std::ceil(kMaxLookaheadMs * 0.001 * sr)));
    lookaheadBufSize = 1;
    while (lookaheadBufSize <= maxLookaheadSamples + 16)
        lookaheadBufSize <<= 1;

    for (int ch = 0; ch < 2; ++ch)
        lookaheadBuf[static_cast<size_t>(ch)].assign(static_cast<size_t>(lookaheadBufSize), 0.0f);

    // Target ~0.5s across kScopePoints for OLED visual scrolling
    scopeDecimStep = std::max(16, static_cast<int>(std::round((sr * 0.5) / static_cast<double>(kScopePoints))));
    reset();
}

void DspProcessor::reset() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        mainXover[static_cast<size_t>(ch)].reset();
        scXover[static_cast<size_t>(ch)].reset();
        std::fill(lookaheadBuf[static_cast<size_t>(ch)].begin(), lookaheadBuf[static_cast<size_t>(ch)].end(), 0.0f);
    }
    bassMonoHp1.reset();
    bassMonoHp2.reset();
    bassMonoAp.reset();
    scFilterSvf.reset();

    lastXoverLow = -1.0f;
    lastXoverHigh = -1.0f;
    lastBassMonoHz = -1.0f;
    lastScFilterType = -1;
    lastScFreq = -1.0f;
    lastScQ = -1.0f;

    lookaheadWriteIdx = 0;
    freeQn = 0.0;
    bandOneShotPos.fill(2.0);
    lastBandPhase.fill(0.0f);
    smoothedBandGain.fill(1.0f);
    lastCurveVal.fill(1.0f);
    transitionFrom.fill(1.0f);
    samplesSinceCycleStart.fill(1.0e9);
    scBandEnv.fill(0.0);
    bandMakeupSmooth.fill(1.0);
    bandSoloWeight.fill(1.0);

    triggerEnv = 0.0;
    triggerArmed = true;
    samplesSinceTrigger = 1 << 29;

    powerSmooth = paramsBound ? (pPower.loadBool() ? 1.0 : 0.0) : 1.0;
    mixSmooth = paramsBound ? std::clamp(static_cast<double>(pMix.load()) * 0.01, 0.0, 1.0) : 1.0;
    outGainSmooth = paramsBound ? nbundle::dsp::dbToLin(static_cast<double>(pOutputDb.load())) : 1.0;
    deltaSmooth = 0.0;
    scListenSmooth = 0.0;
    bassMonoSmooth = paramsBound ? (pBassMono.loadBool() ? 1.0 : 0.0) : 0.0;

    scopePre.fill(0.0f);
    scopePost.fill(0.0f);
    scopeSc.fill(0.0f);
    scopeWritePos = 0;
    scopeDecimCounter = 0;
    scopePeakPre = scopePeakPost = scopePeakSc = 0.0f;

    const juce::SpinLock::ScopedLockType sl(telemetryLock);
    telemetry = MeterSnapshot {};
    telemetry.bandGain.fill(1.0f);
}

void DspProcessor::publishBankBandLut(int bankIndex, int bandIndex, const DuckCurve::Lut& lut) noexcept
{
    if (bankIndex < 0 || bankIndex >= kNumBanks || bandIndex < 0 || bandIndex >= kNumBands)
        return;
    const juce::SpinLock::ScopedLockType sl(lutWriteLock);
    const int cur = activeLutSlot.load(std::memory_order_relaxed);
    const int nxt = 1 - cur;
    lutSlots[static_cast<size_t>(nxt)] = lutSlots[static_cast<size_t>(cur)];
    lutSlots[static_cast<size_t>(nxt)].luts[static_cast<size_t>(bankIndex)][static_cast<size_t>(bandIndex)] = lut;
    activeLutSlot.store(nxt, std::memory_order_release);
}

void DspProcessor::publishBandLut(int bandIndex, const DuckCurve::Lut& lut) noexcept
{
    publishBankBandLut(activeBankAtomic.load(std::memory_order_relaxed), bandIndex, lut);
}

void DspProcessor::updateFilters(float xoverLowHz, float xoverHighHz,
                                 int scFilterType, float scFreqHz, float scQ,
                                 float bassMonoFreqHz) noexcept
{
    const float lo = std::clamp(xoverLowHz, 40.0f, 1000.0f);
    const float hi = std::clamp(xoverHighHz, std::max(600.0f, lo * 1.6f), 12000.0f);
    if (std::abs(lo - lastXoverLow) > 0.25f || std::abs(hi - lastXoverHigh) > 0.25f)
    {
        lastXoverLow = lo;
        lastXoverHigh = hi;
        for (int ch = 0; ch < 2; ++ch)
        {
            mainXover[static_cast<size_t>(ch)].setCrossovers(sr, static_cast<double>(lo), static_cast<double>(hi));
            scXover[static_cast<size_t>(ch)].setCrossovers(sr, static_cast<double>(lo), static_cast<double>(hi));
        }
    }

    const float bm = std::clamp(bassMonoFreqHz, 20.0f, 500.0f);
    if (std::abs(bm - lastBassMonoHz) > 0.25f)
    {
        lastBassMonoHz = bm;
        bassMonoHp1.setHighpass(sr, static_cast<double>(bm), 0.70710678);
        bassMonoHp2.setHighpass(sr, static_cast<double>(bm), 0.70710678);
        bassMonoAp.setAllpass(sr, static_cast<double>(bm), 0.70710678);
    }

    if (scFilterType != lastScFilterType || std::abs(scFreqHz - lastScFreq) > 0.25f || std::abs(scQ - lastScQ) > 0.005f)
    {
        lastScFilterType = scFilterType;
        lastScFreq = scFreqHz;
        lastScQ = scQ;
        const double f = std::clamp(static_cast<double>(scFreqHz), 20.0, std::min(20000.0, sr * 0.45));
        const double q = std::clamp(static_cast<double>(scQ), 0.3, 10.0);
        switch (scFilterType)
        {
            case 1: scFilterSvf.setLowpass(sr, f, q); break;
            case 2: scFilterSvf.setBandpass(sr, f, q); break;
            case 3: scFilterSvf.setHighpass(sr, f, q); break;
            default: scFilterSvf.setUnity(); break;
        }
    }
}

void DspProcessor::process(juce::AudioBuffer<float>& main,
                           const juce::AudioBuffer<float>* sidechain,
                           const juce::MidiBuffer& midi,
                           const TransportInfo& transport,
                           int numInputChannels) noexcept
{
    const int numOutCh = main.getNumChannels();
    const int numSamples = main.getNumSamples();
    if (numOutCh <= 0 || numSamples <= 0)
        return;

    const int safeInCh = std::clamp(numInputChannels, 1, numOutCh);
    if (safeInCh == 1 && numOutCh >= 2)
        main.copyFrom(1, 0, main, 0, 0, numSamples);
    const int activeCh = std::min(2, numOutCh);

    // Load cached atomic parameters
    const bool powerOn        = pPower.loadBool();
    const int trigMode        = std::clamp(pTriggerMode.loadInt(), 0, params::kTriggerModeCount - 1);
    const int globalRateIdx   = pGlobalRate.loadInt();
    const double globalQn     = params::rateQuarterNotes(globalRateIdx);
    const float fadeMs        = std::clamp(pFadeMs.load(), 0.0f, 50.0f);
    const double mixTarget    = std::clamp(static_cast<double>(pMix.load()) * 0.01, 0.0, 1.0);
    const double outGainTgt   = nbundle::dsp::dbToLin(static_cast<double>(std::clamp(pOutputDb.load(), -24.0f, 24.0f)));
    const double deltaTarget  = pDelta.loadBool() ? 1.0 : 0.0;
    const double bassMonoTgt  = pBassMono.loadBool() ? 1.0 : 0.0;
    const float bassMonoHz    = pBassMonoFreq.load();
    const float xoverLowHz    = pXoverLowHz.load();
    const float xoverHighHz   = pXoverHighHz.load();
    const int paramBank       = std::clamp(pCurveBank.loadInt(), 0, kNumBanks - 1);
    const bool midiBankSw     = pMidiBankSwitch.loadBool();

    const double scThreshLin  = nbundle::dsp::dbToLin(static_cast<double>(std::clamp(pScThreshold.load(), -60.0f, 0.0f)));
    const double scHystLin    = scThreshLin * nbundle::dsp::dbToLin(-3.0);
    const int scHoldSamples   = std::max(1, static_cast<int>(std::round(static_cast<double>(pScHoldMs.load()) * 0.001 * sr)));
    const float lookaheadMs   = (trigMode == 2 || trigMode == 3) ? std::clamp(pScLookaheadMs.load(), 0.0f, static_cast<float>(kMaxLookaheadMs)) : 0.0f;
    const int lookaheadSmp    = std::clamp(static_cast<int>(std::round(static_cast<double>(lookaheadMs) * 0.001 * sr)), 0, maxLookaheadSamples);
    reportedLatencySamples.store(lookaheadSmp, std::memory_order_relaxed);

    const double scGainLin    = nbundle::dsp::dbToLin(static_cast<double>(std::clamp(pScGainDb.load(), -24.0f, 24.0f)));
    const int scFilterType    = std::clamp(pScFilter.loadInt(), 0, params::kScFilterCount - 1);
    const float scFreqHz      = pScFreqHz.load();
    const float scQ           = pScQ.load();
    const double scListenTgt  = pScListen.loadBool() ? 1.0 : 0.0;
    const double envRelMs     = std::clamp(static_cast<double>(pEnvReleaseMs.load()), 10.0, 500.0);
    const double envAtkCoeff  = 1.0 - std::exp(-1.0 / (sr * 0.0015));
    const double envRelCoeff  = 1.0 - std::exp(-1.0 / (sr * (envRelMs * 0.001)));

    if (paramBank != lastParamBank)
    {
        lastParamBank = paramBank;
        activeBank = paramBank;
    }

    updateFilters(xoverLowHz, xoverHighHz, scFilterType, scFreqHz, scQ, bassMonoHz);

    // Per-band parameters
    std::array<float, kNumBands> bDepth {};
    std::array<double, kNumBands> bCycleQn {};
    std::array<float, kNumBands> bOffset {};
    std::array<float, kNumBands> bSmoothAlpha {};
    std::array<double, kNumBands> bMakeupLin {};
    std::array<int, kNumBands> bChMode {};
    std::array<bool, kNumBands> bBypass {};
    std::array<bool, kNumBands> bSolo {};
    bool anySolo = false;

    for (int b = 0; b < kNumBands; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        bDepth[bs]     = std::clamp(pBandDepth[bs].load() * 0.01f, 0.0f, 1.0f);
        const bool lnk = pBandRateLink[bs].loadBool();
        bCycleQn[bs]   = lnk ? globalQn : params::rateQuarterNotes(pBandRate[bs].loadInt());
        bOffset[bs]    = std::clamp(pBandOffset[bs].load() * 0.01f, -0.5f, 0.5f);
        const double smMs = std::max(0.35, static_cast<double>(pBandSmooth[bs].load())); // 0.35 ms anti-click slew floor
        bSmoothAlpha[bs] = static_cast<float>(1.0 - std::exp(-1.0 / (sr * (smMs * 0.001))));
        bMakeupLin[bs] = nbundle::dsp::dbToLin(static_cast<double>(std::clamp(pBandGainDb[bs].load(), -12.0f, 12.0f)));
        bChMode[bs]    = std::clamp(pBandChMode[bs].loadInt(), 0, params::kChannelModeCount - 1);
        bBypass[bs]    = pBandBypass[bs].loadBool();
        bSolo[bs]      = pBandSolo[bs].loadBool();
        anySolo        = anySolo || bSolo[bs];
    }

    const double bpm = (transport.bpm > 20.0 && transport.bpm < 400.0) ? transport.bpm : kFallbackBpm;
    const double qnPerSample = (bpm / 60.0) / sr;
    const double fadeSamples = static_cast<double>(fadeMs) * 0.001 * sr;

    // Collect sample-accurate MIDI trigger & bank-switch events
    auto midiIt = midi.begin();
    const auto midiEnd = midi.end();

    const auto& curLutSnap = lutSlots[static_cast<size_t>(activeLutSlot.load(std::memory_order_acquire))];
    const int laMask = lookaheadBufSize - 1;

    const bool hasExtSc = (sidechain != nullptr && sidechain->getNumChannels() > 0 && sidechain->getNumSamples() >= numSamples);
    const float* scPtr0 = hasExtSc ? sidechain->getReadPointer(0) : nullptr;
    const float* scPtr1 = (hasExtSc && sidechain->getNumChannels() > 1) ? sidechain->getReadPointer(1) : scPtr0;

    float* ch0 = main.getWritePointer(0);
    float* ch1 = (activeCh > 1) ? main.getWritePointer(1) : nullptr;

    float inPeakL = 0.0f, inPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;
    float scPeak = 0.0f;
    std::array<float, kNumBands> minBandGain { 1.0f, 1.0f, 1.0f };
    std::array<float, kNumBands> endBandPhase {};
    std::array<float, kNumBands> endBandGain { 1.0f, 1.0f, 1.0f };

    const double targetPower = powerOn ? 1.0 : 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        // 1) Process sample-accurate MIDI events
        bool midiTrig = false;
        while (midiIt != midiEnd && (*midiIt).samplePosition <= i)
        {
            const auto msg = (*midiIt).getMessage();
            if (msg.isNoteOn() && msg.getVelocity() > 0)
            {
                const int note = msg.getNoteNumber();
                if (midiBankSw && note >= kMidiBankBaseNote && note < kMidiBankBaseNote + kNumBanks)
                    activeBank = note - kMidiBankBaseNote;
                else if (trigMode == 1)
                    midiTrig = true;
            }
            ++midiIt;
        }
        const auto& bankLuts = curLutSnap.luts[static_cast<size_t>(std::clamp(activeBank, 0, kNumBanks - 1))];

        // 2) Smooth global & per-band ramps
        powerSmooth    += paramAlpha * (targetPower - powerSmooth);
        mixSmooth      += paramAlpha * (mixTarget - mixSmooth);
        outGainSmooth  += paramAlpha * (outGainTgt - outGainSmooth);
        deltaSmooth    += paramAlpha * (deltaTarget - deltaSmooth);
        scListenSmooth += paramAlpha * (scListenTgt - scListenSmooth);
        bassMonoSmooth += paramAlpha * (bassMonoTgt - bassMonoSmooth);

        for (int b = 0; b < kNumBands; ++b)
        {
            const auto bs = static_cast<size_t>(b);
            bandMakeupSmooth[bs] += paramAlpha * (bMakeupLin[bs] - bandMakeupSmooth[bs]);
            const double swTgt = (!anySolo || bSolo[bs]) ? 1.0 : 0.0;
            bandSoloWeight[bs] += paramAlpha * (swTgt - bandSoloWeight[bs]);
        }

        const float rawL = ch0[i];
        const float rawR = (ch1 != nullptr) ? ch1[i] : rawL;
        inPeakL = std::max(inPeakL, std::abs(rawL));
        inPeakR = std::max(inPeakR, std::abs(rawR));

        // 3) Sidechain signal (un-delayed for Lookahead!)
        const double scRawL = (hasExtSc ? static_cast<double>(scPtr0[i]) : static_cast<double>(rawL)) * scGainLin;
        const double scRawR = (hasExtSc ? static_cast<double>(scPtr1[i]) : static_cast<double>(rawR)) * scGainLin;
        const double scMonoPre = 0.5 * (scRawL + scRawR);
        const double scFiltered = (scFilterType > 0) ? scFilterSvf.process(scMonoPre) : scMonoPre;
        const float absSc = static_cast<float>(std::abs(scFiltered));
        scPeak = std::max(scPeak, absSc);

        // 4) Audio Sidechain Trigger Detector (mode == 2) & 3-Band Sidechain Envelope Follower (mode == 3)
        bool audioTrig = false;
        if (trigMode == 2)
        {
            const double absV = std::abs(scFiltered);
            if (absV > triggerEnv)
                triggerEnv = absV;
            else
                triggerEnv += triggerEnvRel * (absV - triggerEnv);

            ++samplesSinceTrigger;
            if (!triggerArmed && triggerEnv < scHystLin)
                triggerArmed = true;

            if (triggerArmed && triggerEnv >= scThreshLin && samplesSinceTrigger >= scHoldSamples)
            {
                audioTrig = true;
                triggerArmed = false;
                samplesSinceTrigger = 0;
            }
        }
        else if (trigMode == 3)
        {
            // 3-band LR4 sidechain envelope follower (Trackspacer-style multiband dynamic ducking!)
            double scB[2][3] {};
            scXover[0].process(scRawL, scB[0][0], scB[0][1], scB[0][2]);
            scXover[1].process(scRawR, scB[1][0], scB[1][1], scB[1][2]);
            for (int b = 0; b < kNumBands; ++b)
            {
                const auto bs = static_cast<size_t>(b);
                const double envIn = std::max(std::abs(scB[0][b]), std::abs(scB[1][b]));
                const double c = (envIn > scBandEnv[bs]) ? envAtkCoeff : envRelCoeff;
                scBandEnv[bs] += c * (envIn - scBandEnv[bs]);
            }
        }

        // 5) Lookahead delay on main audio (0 samples when lookahead == 0)
        lookaheadBuf[0][static_cast<size_t>(lookaheadWriteIdx)] = rawL;
        lookaheadBuf[1][static_cast<size_t>(lookaheadWriteIdx)] = rawR;
        const int readLaIdx = (lookaheadWriteIdx - lookaheadSmp) & laMask;
        double inL = static_cast<double>(lookaheadBuf[0][static_cast<size_t>(readLaIdx)]);
        double inR = static_cast<double>(lookaheadBuf[1][static_cast<size_t>(readLaIdx)]);
        lookaheadWriteIdx = (lookaheadWriteIdx + 1) & laMask;

        // 6) Optional Bass Mono (< bassMonoFreq collapses Side cleanly to Mono with matched Mid allpass)
        if (bassMonoSmooth > 1.0e-5)
        {
            const double m = 0.5 * (inL + inR);
            const double s = 0.5 * (inL - inR);
            const double mAp = bassMonoAp.process(m);
            const double sHp = bassMonoHp2.process(bassMonoHp1.process(s));
            const double monoL = mAp + sHp;
            const double monoR = mAp - sHp;
            inL = inL + bassMonoSmooth * (monoL - inL);
            inR = inR + bassMonoSmooth * (monoR - inR);
        }

        // 7) 3-Band Phase-Coherent LR4 Split
        double bandL[3] {};
        double bandR[3] {};
        mainXover[0].process(inL, bandL[0], bandL[1], bandL[2]);
        mainXover[1].process(inR, bandR[0], bandR[1], bandR[2]);

        const double drySumL = bandL[0] + bandL[1] + bandL[2];
        const double drySumR = bandR[0] + bandR[1] + bandR[2];

        // 8) Per-Band Envelope / Phase / Duck Gain Computation
        double curQn = freeQn;
        if (transport.hasPpq && transport.isPlaying)
            curQn = transport.ppqPosition + static_cast<double>(i) * qnPerSample;
        freeQn += qnPerSample;

        const bool fireOneShot = (trigMode == 1 && midiTrig) || (trigMode == 2 && audioTrig);

        double wetSumL = 0.0;
        double wetSumR = 0.0;

        for (int b = 0; b < kNumBands; ++b)
        {
            const auto bs = static_cast<size_t>(b);
            const double cycleQn = std::max(1.0 / 32.0, bCycleQn[bs]);
            float phase = 0.0f;
            float rawGain = 1.0f;

            if (trigMode == 0) // SYNC
            {
                const double cycles = curQn / cycleQn + static_cast<double>(bOffset[bs]);
                double frac = cycles - std::floor(cycles);
                if (frac < 0.0) frac += 1.0;
                phase = static_cast<float>(frac);

                if (phase < lastBandPhase[bs] - 0.5f)
                {
                    transitionFrom[bs] = lastCurveVal[bs];
                    samplesSinceCycleStart[bs] = 0.0;
                }
                lastBandPhase[bs] = phase;
                rawGain = lookupLut(bankLuts[bs], phase);
            }
            else if (trigMode == 1 || trigMode == 2) // MIDI or AUDIO One-Shot
            {
                if (fireOneShot)
                {
                    bandOneShotPos[bs] = 0.0;
                    transitionFrom[bs] = lastCurveVal[bs];
                    samplesSinceCycleStart[bs] = 0.0;
                }
                if (bandOneShotPos[bs] < 1.0)
                {
                    double p = bandOneShotPos[bs] + static_cast<double>(bOffset[bs]);
                    if (p < 0.0) p += 1.0;
                    if (p >= 1.0) p -= 1.0;
                    phase = static_cast<float>(std::clamp(p, 0.0, 1.0));
                    rawGain = lookupLut(bankLuts[bs], phase);
                    bandOneShotPos[bs] += qnPerSample / cycleQn;
                }
                else
                {
                    phase = 1.0f;
                    rawGain = 1.0f;
                }
                lastBandPhase[bs] = phase;
            }
            else // ENV FOLLOW (3-band Trackspacer-style dynamic sidechain)
            {
                const double ratio = scBandEnv[bs] / std::max(1.0e-5, scThreshLin);
                const double excess = std::max(0.0, ratio - 1.0);
                rawGain = static_cast<float>(1.0 / (1.0 + 3.5 * excess));
                phase = std::clamp(1.0f - rawGain, 0.0f, 1.0f);
                lastBandPhase[bs] = phase;
            }

            // Anti-click raised-cosine cycle wrap fade
            float shaped = rawGain;
            if (trigMode != 3 && fadeSamples > 1.0 && samplesSinceCycleStart[bs] < fadeSamples)
            {
                const double t = samplesSinceCycleStart[bs] / fadeSamples;
                const float w = static_cast<float>(0.5 - 0.5 * std::cos(nbundle::dsp::kPi * t));
                shaped = transitionFrom[bs] + w * (rawGain - transitionFrom[bs]);
                samplesSinceCycleStart[bs] += 1.0;
            }
            lastCurveVal[bs] = shaped;

            // Depth & Bypass
            const float effDepth = bBypass[bs] ? 0.0f : bDepth[bs];
            const float targetG = 1.0f - effDepth * (1.0f - shaped);
            smoothedBandGain[bs] += bSmoothAlpha[bs] * (targetG - smoothedBandGain[bs]);

            const double g = static_cast<double>(smoothedBandGain[bs]);
            const double mk = bBypass[bs] ? 1.0 : bandMakeupSmooth[bs];
            const double sw = bandSoloWeight[bs];

            // Per-band M/S channel target
            double bOutL = bandL[b];
            double bOutR = bandR[b];
            if (bChMode[bs] == 0) // STEREO
            {
                bOutL *= g * mk * sw;
                bOutR *= g * mk * sw;
            }
            else
            {
                const double m = 0.5 * (bOutL + bOutR);
                const double s = 0.5 * (bOutL - bOutR);
                const double mProc = (bChMode[bs] == 1) ? (m * g) : m;
                const double sProc = (bChMode[bs] == 2) ? (s * g) : s;
                bOutL = (mProc + sProc) * mk * sw;
                bOutR = (mProc - sProc) * mk * sw;
            }

            wetSumL += bOutL;
            wetSumR += bOutR;

            minBandGain[bs] = std::min(minBandGain[bs], smoothedBandGain[bs]);
            endBandPhase[bs] = phase;
            endBandGain[bs] = smoothedBandGain[bs];
        }

        // 9) Delta / Mix / SC Listen / Power / Output Gain
        const double deltaL = drySumL - wetSumL;
        const double deltaR = drySumR - wetSumR;

        const double mixedL = drySumL + mixSmooth * (wetSumL - drySumL);
        const double mixedR = drySumR + mixSmooth * (wetSumR - drySumR);

        const double audL = mixedL + deltaSmooth * (deltaL - mixedL);
        const double audR = mixedR + deltaSmooth * (deltaR - mixedR);

        const double scAudL = audL + scListenSmooth * (scFiltered - audL);
        const double scAudR = audR + scListenSmooth * (scFiltered - audR);

        const double finalL = drySumL + powerSmooth * (scAudL * outGainSmooth - drySumL);
        const double finalR = drySumR + powerSmooth * (scAudR * outGainSmooth - drySumR);

        ch0[i] = static_cast<float>(finalL);
        if (ch1 != nullptr)
            ch1[i] = static_cast<float>(finalR);

        const float absOutL = std::abs(ch0[i]);
        const float absOutR = (ch1 != nullptr) ? std::abs(ch1[i]) : absOutL;
        outPeakL = std::max(outPeakL, absOutL);
        outPeakR = std::max(outPeakR, absOutR);

        // Downsampled scope ring for OLED display
        scopePeakPre  = std::max(scopePeakPre,  static_cast<float>(std::max(std::abs(drySumL), std::abs(drySumR))));
        scopePeakPost = std::max(scopePeakPost, std::max(absOutL, absOutR));
        scopePeakSc   = std::max(scopePeakSc,   absSc);
        if (++scopeDecimCounter >= scopeDecimStep)
        {
            scopeDecimCounter = 0;
            scopePre[static_cast<size_t>(scopeWritePos)]  = scopePeakPre;
            scopePost[static_cast<size_t>(scopeWritePos)] = scopePeakPost;
            scopeSc[static_cast<size_t>(scopeWritePos)]   = scopePeakSc;
            scopeWritePos = (scopeWritePos + 1) % kScopePoints;
            scopePeakPre = scopePeakPost = scopePeakSc = 0.0f;
        }
    }

    for (int ch = 2; ch < numOutCh; ++ch)
        main.clear(ch, 0, numSamples);

    activeBankAtomic.store(activeBank, std::memory_order_relaxed);

    const juce::SpinLock::ScopedTryLockType tl(telemetryLock);
    if (tl.isLocked())
    {
        telemetry.inPeakDbL = static_cast<float>(nbundle::dsp::linToDb(inPeakL));
        telemetry.inPeakDbR = static_cast<float>(nbundle::dsp::linToDb(inPeakR));
        telemetry.outPeakDbL = static_cast<float>(nbundle::dsp::linToDb(outPeakL));
        telemetry.outPeakDbR = static_cast<float>(nbundle::dsp::linToDb(outPeakR));
        telemetry.scPeakDb = static_cast<float>(nbundle::dsp::linToDb(scPeak));
        telemetry.activeBank = activeBank;
        telemetry.latencySamples = lookaheadSmp;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto bs = static_cast<size_t>(b);
            telemetry.bandPhase[bs] = endBandPhase[bs];
            telemetry.bandGain[bs]  = endBandGain[bs];
            telemetry.bandGrDb[bs]  = static_cast<float>(std::clamp(-nbundle::dsp::linToDb(std::max(1.0e-4f, minBandGain[bs])), 0.0, 48.0));
        }
        // Unwrap circular scope ring oldest -> newest
        for (int k = 0; k < kScopePoints; ++k)
        {
            const int src = (scopeWritePos + k) % kScopePoints;
            telemetry.wavePre[static_cast<size_t>(k)]  = scopePre[static_cast<size_t>(src)];
            telemetry.wavePost[static_cast<size_t>(k)] = scopePost[static_cast<size_t>(src)];
            telemetry.waveSc[static_cast<size_t>(k)]   = scopeSc[static_cast<size_t>(src)];
        }
    }
}

MeterSnapshot DspProcessor::getMeterSnapshot() const noexcept
{
    const juce::SpinLock::ScopedLockType sl(telemetryLock);
    return telemetry;
}
} // namespace NMBDuck

#include "NRassEngine.h"
#include <algorithm>
#include <cmath>

namespace NRass
{
namespace
{
constexpr double kSpeedOfSoundMps = 343.0; // 20 C dry air
constexpr double kMrNormScale = 1.0 / (256.0 * 256.0 * 1.5); // 1 / ((N/4)^2 * ENBW_Hann) for N=1024

inline float powerToDb(double p, float floorDb = -100.0f) noexcept
{
    if (p <= 1.0e-12)
        return floorDb;
    return std::max(floorDb, static_cast<float>(10.0 * std::log10(p)));
}

// Packs two 1st-order bilinear highpasses s/(s + 2*pi*fA) * s/(s + 2*pi*fB) into a single Biquad64
void setTwoPoleBilinearHighpass(nbundle::dsp::Biquad64& bq, double sr, double fA, double fB) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double kA = std::tan(nbundle::dsp::kPi * std::clamp(fA, 1.0, fs * 0.46) / fs);
    const double kB = std::tan(nbundle::dsp::kPi * std::clamp(fB, 1.0, fs * 0.46) / fs);
    const double gA = 1.0 / (1.0 + kA);
    const double pA = (kA - 1.0) / (kA + 1.0);
    const double gB = 1.0 / (1.0 + kB);
    const double pB = (kB - 1.0) / (kB + 1.0);

    bq.b0 = gA * gB;
    bq.b1 = -2.0 * bq.b0;
    bq.b2 = bq.b0;
    bq.a1 = pA + pB;
    bq.a2 = pA * pB;
}

// Packs two 1st-order bilinear lowpasses wA/(s + wA) * wB/(s + wB) into a single Biquad64
void setTwoPoleBilinearLowpass(nbundle::dsp::Biquad64& bq, double sr, double fA, double fB) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double kA = std::tan(nbundle::dsp::kPi * std::clamp(fA, 10.0, fs * 0.46) / fs);
    const double kB = std::tan(nbundle::dsp::kPi * std::clamp(fB, 10.0, fs * 0.46) / fs);
    const double gA = kA / (1.0 + kA);
    const double pA = (kA - 1.0) / (kA + 1.0);
    const double gB = kB / (1.0 + kB);
    const double pB = (kB - 1.0) / (kB + 1.0);

    bq.b0 = gA * gB;
    bq.b1 = 2.0 * bq.b0;
    bq.b2 = bq.b0;
    bq.a1 = pA + pB;
    bq.a2 = pA * pB;
}

// Analytical IEC 61672 A- and C-weighting dB offset for RTA spectrum weighting
double iecWeightDbAt(double freqHz, int splWeightMode) noexcept
{
    if (splWeightMode == 2) // Z-FLAT
        return 0.0;

    const double f2 = freqHz * freqHz;
    constexpr double f1Sq = 20.598997 * 20.598997;
    constexpr double f2Sq = 107.65265 * 107.65265;
    constexpr double f3Sq = 737.86223 * 737.86223;
    constexpr double f4Sq = 12194.217 * 12194.217;

    if (splWeightMode == 1) // C-WT
    {
        const double rc = (f4Sq * f2) / ((f2 + f1Sq) * (f2 + f4Sq));
        return 20.0 * std::log10(std::max(1.0e-9, rc)) + 0.0619;
    }
    // A-WT
    const double ra = (f4Sq * f2 * f2) / ((f2 + f1Sq) * std::sqrt((f2 + f2Sq) * (f2 + f3Sq)) * (f2 + f4Sq));
    return 20.0 * std::log10(std::max(1.0e-9, ra)) + 2.000;
}
} // namespace

//==============================================================================
// Worker Thread (low priority, sleeps when idle)
//==============================================================================
void Engine::Worker::run()
{
    while (!threadShouldExit())
    {
        const uint32_t w = owner.fifoWritePos.load(std::memory_order_acquire);
        bool didWork = false;
        {
            std::lock_guard<std::mutex> lock(owner.analysisMutex);
            if (owner.atomClearReq.load(std::memory_order_relaxed)
                || static_cast<uint32_t>(w - owner.mrReadPos) >= 512u)
            {
                owner.runWorkerIterationLocked();
                didWork = true;
            }
        }
        if (!didWork)
            wait(15);
        else
            wait(4);
    }
}

//==============================================================================
// Engine
//==============================================================================
Engine::Engine()
    : fifoRef(kFifoSize, 0.0f),
      fifoMeas(kFifoSize, 0.0f),
      worker(*this)
{
    for (int n = 0; n < kMrFftSize; ++n)
    {
        mrHann[static_cast<size_t>(n)] = static_cast<float>(
            0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(n) / static_cast<double>(kMrFftSize))));
    }

    rtaPeakHoldDb.fill(-100.0f);
    mixPeakHoldDb.fill(-100.0f);
    curEtcDb.fill(-60.0f);
    curSchroederDb.fill(-60.0f);
    latestSnapshot.tfMagDb.fill(0.0f);
    latestSnapshot.tfPhaseDeg.fill(0.0f);
    latestSnapshot.coherence.fill(0.0f);
    latestSnapshot.rtaMeasDb.fill(-100.0f);
    latestSnapshot.rtaRefDb.fill(-100.0f);
    latestSnapshot.rtaPeakDb.fill(-100.0f);
    latestSnapshot.mixTotalDb.fill(-100.0f);
    latestSnapshot.mixMidDb.fill(-100.0f);
    latestSnapshot.mixSideDb.fill(-100.0f);
    latestSnapshot.mixPeakDb.fill(-100.0f);
    latestSnapshot.mixStereoCorr.fill(0.0f);
    latestSnapshot.etcDb.fill(-60.0f);
    latestSnapshot.schroederDb.fill(-60.0f);
    latestSnapshot.splHistA.fill(35.0f);
    latestSnapshot.splHistC.fill(35.0f);
    latestSnapshot.splHistLeq.fill(35.0f);

    for (auto& v : atomSplHistA)   v.store(35.0f, std::memory_order_relaxed);
    for (auto& v : atomSplHistC)   v.store(35.0f, std::memory_order_relaxed);
    for (auto& v : atomSplHistLeq) v.store(35.0f, std::memory_order_relaxed);

    configureWeightingFilters(48000.0);
    configureMrStagesLocked(48000.0);
}

Engine::~Engine()
{
    worker.stopThread(500);
}

void Engine::bindParameters(juce::AudioProcessorValueTreeState& apvts)
{
    pPower.bind(apvts, params::kPower, 1.0f);
    pViewMode.bind(apvts, params::kViewMode, 4.0f);
    pRouteMode.bind(apvts, params::kRouteMode, 0.0f);
    pLinkBus.bind(apvts, params::kLinkBus, 0.0f);
    pRefDelayMs.bind(apvts, params::kRefDelayMs, 0.0f);
    pFineSamples.bind(apvts, params::kFineSamples, 0.0f);
    pInvertMeas.bind(apvts, params::kInvertMeas, 0.0f);
    pDelayTrack.bind(apvts, params::kDelayTrack, 0.0f);
    pAutoNorm.bind(apvts, params::kAutoNorm, 0.0f);
    pSmoothOct.bind(apvts, params::kSmoothOct, 0.0f);
    pAvgMode.bind(apvts, params::kAvgMode, 0.0f);
    pCohWeight.bind(apvts, params::kCohWeight, 1.0f);
    pAvgTimeSec.bind(apvts, params::kAvgTimeSec, 1.5f);
    pCohBlankPct.bind(apvts, params::kCohBlankPct, 25.0f);
    pMagRangeDb.bind(apvts, params::kMagRangeDb, 0.0f);
    pRtaTilt.bind(apvts, params::kRtaTilt, 4.5f);
    pGenMode.bind(apvts, params::kGenMode, 0.0f);
    pGenToRef.bind(apvts, params::kGenToRef, 1.0f);
    pGenLevelDb.bind(apvts, params::kGenLevelDb, -18.0f);
    pGenFreqHz.bind(apvts, params::kGenFreqHz, 1000.0f);
    pSplWeight.bind(apvts, params::kSplWeight, 2.0f);
    pSplCalDb.bind(apvts, params::kSplCalDb, 105.0f);
}

void Engine::configureWeightingFilters(double sampleRate) noexcept
{
    const double fs = std::max(8000.0, sampleRate);
    // IEC 61672-1 C-Weighting: 2 poles @ 20.598997 Hz + 2 poles @ 12194.217 Hz, normalized to 0.000 dB @ 1 kHz
    setTwoPoleBilinearHighpass(cWtHp, fs, 20.598997, 20.598997);
    setTwoPoleBilinearLowpass(cWtLp,  fs, 12194.217, 12194.217);
    cWtHp.reset();
    cWtLp.reset();
    const double magC1k = cWtHp.magnitudeAt(1000.0, fs) * cWtLp.magnitudeAt(1000.0, fs);
    cWtGain = (magC1k > 1.0e-9) ? (1.0 / magC1k) : 1.0;

    // IEC 61672-1 A-Weighting = C-Weighting * 2 extra HP poles @ 107.65265 Hz & 737.86223 Hz, normalized @ 1 kHz
    setTwoPoleBilinearHighpass(aWtExtraHp, fs, 107.65265, 737.86223);
    aWtExtraHp.reset();
    const double magA1k = aWtExtraHp.magnitudeAt(1000.0, fs);
    aWtExtraGain = (magA1k > 1.0e-9) ? (1.0 / magA1k) : 1.0;
}

void Engine::configureMrStagesLocked(double sampleRate)
{
    const double fs = std::max(8000.0, sampleRate);
    numActiveStages = (fs > 70000.0) ? 8 : 7;

    // 6th-order Butterworth Q cascade
    constexpr std::array<double, 3> kButterQ { 0.51763809, 0.70710678, 1.93185165 };

    for (int k = 0; k < kMaxMrStages; ++k)
    {
        auto& st = stages[static_cast<size_t>(k)];
        st.stageSr = fs / static_cast<double>(1 << k);
        st.hopSize = (k >= 5) ? 128 : ((k >= 3) ? 256 : 512);
        st.ownedBins.clear();
        // Use normalized reference SR (48 kHz) so Biquad64's 8 kHz SR floor never alters fc/stageSr = 0.175
        constexpr double kNormSr = 48000.0;
        constexpr double kNormFc = 0.175 * kNormSr;
        for (size_t qIdx = 0; qIdx < 3; ++qIdx)
        {
            st.aaRef[qIdx].setLowpass(kNormSr, kNormFc, kButterQ[qIdx]);
            st.aaMeas[qIdx].setLowpass(kNormSr, kNormFc, kButterQ[qIdx]);
        }
        st.reset();
    }

    // Assign each of the 481 1/48-octave frequencies to its finest valid multirate octave stage
    const double halfStep = std::pow(2.0, 1.0 / 96.0);
    for (int i = 0; i < kNumFreqBins; ++i)
    {
        const double fc = binToFreqHz(i);
        int chosen = 0;
        for (int k = numActiveStages - 1; k >= 1; --k)
        {
            if (fc <= 0.1875 * stages[static_cast<size_t>(k)].stageSr)
            {
                chosen = k;
                break;
            }
        }
        const double stSr = stages[static_cast<size_t>(chosen)].stageSr;
        const double df = stSr / static_cast<double>(kMrFftSize);

        auto& bm = binMap[static_cast<size_t>(i)];
        bm.stage   = chosen;
        bm.uCenter = static_cast<float>(fc / df);
        bm.uLo     = static_cast<float>((fc / halfStep) / df);
        bm.uHi     = static_cast<float>((fc * halfStep) / df);

        if (fc <= 0.485 * fs)
            stages[static_cast<size_t>(chosen)].ownedBins.push_back(i);
    }

    // Wide-range Live IR / Delay Finder (covers -100 .. +500 ms up to ~171 m for arena delay towers)
    const int targetIrOrder = (fs > 110000.0) ? 18 : ((fs > 55000.0) ? 17 : 16);
    if (!irFft || irFftOrder != targetIrOrder)
    {
        irFftOrder = targetIrOrder;
        irFftSize  = 1 << irFftOrder;
        irWinSize  = irFftSize / 2;
        irFft = std::make_unique<juce::dsp::FFT>(irFftOrder);
        irHann.resize(static_cast<size_t>(irWinSize));
        for (int n = 0; n < irWinSize; ++n)
        {
            irHann[static_cast<size_t>(n)] = static_cast<float>(
                0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(n) / static_cast<double>(irWinSize - 1))));
        }
        irBufRef.assign(static_cast<size_t>(irFftSize * 2), 0.0f);
        irBufMeas.assign(static_cast<size_t>(irFftSize * 2), 0.0f);
        irTimeOut.assign(static_cast<size_t>(irFftSize * 2), 0.0f);
        irAvgGxx.assign(static_cast<size_t>(irFftSize / 2 + 1), 0.0);
        irAvgGxy.assign(static_cast<size_t>(irFftSize / 2 + 1), { 0.0, 0.0 });
    }
    irFrameCount = 0;

    // Dedicated High-Definition 8192/16384/32768-pt 4-term Blackman-Harris Mastering FFT (~5.4 Hz narrowband bins)
    const int targetMixOrder = (fs > 110000.0) ? 15 : ((fs > 55000.0) ? 14 : 13);
    if (!mixFft || mixFftOrder != targetMixOrder)
    {
        mixFftOrder = targetMixOrder;
        mixFftSize  = 1 << mixFftOrder;
        mixFft = std::make_unique<juce::dsp::FFT>(mixFftOrder);
        mixBhWindow.resize(static_cast<size_t>(mixFftSize));
        double coherentSum = 0.0;
        for (int n = 0; n < mixFftSize; ++n)
        {
            const double ph = nbundle::dsp::kTwoPi * static_cast<double>(n) / static_cast<double>(mixFftSize);
            const double w = 0.35875 - 0.48829 * std::cos(ph) + 0.14128 * std::cos(2.0 * ph) - 0.01168 * std::cos(3.0 * ph);
            mixBhWindow[static_cast<size_t>(n)] = static_cast<float>(w);
            coherentSum += w;
        }
        // Exact coherent sine amplitude normalization: a 0 dBFS pure sine produces peak bin power == 1.0
        const double halfCoh = 0.5 * coherentSum;
        mixBinNormScale = 1.0 / std::max(1.0, halfCoh * halfCoh);
        mixBufMid.assign(static_cast<size_t>(mixFftSize * 2), 0.0f);
        mixBufSide.assign(static_cast<size_t>(mixFftSize * 2), 0.0f);
        mixBinAvgMid.assign(static_cast<size_t>(mixFftSize / 2 + 1), 0.0);
        mixBinAvgSide.assign(static_cast<size_t>(mixFftSize / 2 + 1), 0.0);
    }
    mixFftFrameCount = 0;
    lastMixFftWritePos = 0;
    mixGridMid.fill(0.0);
    mixGridSide.fill(0.0);
}

void Engine::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    genSmoothCoeff = 1.0 - std::exp(-1.0 / (sr * 0.005));
    fastRmsCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.125)); // IEC 61672 Fast 125 ms time constant
    splHistIntervalSamples = std::max(512, static_cast<int>(std::round(sr * 0.25)));
    splLogPowA.assign(static_cast<size_t>(kSplLogCapacity), 0.0f);
    splLogWrite = 0;
    splLogCount = 0;
    splAlarmSecAcc = 0.0;

    configureWeightingFilters(sr);

    {
        std::lock_guard<std::mutex> lock(analysisMutex);
        configureMrStagesLocked(sr);
    }

    reset();

    if (!worker.isThreadRunning())
        worker.startThread(juce::Thread::Priority::low);
}

void Engine::reset()
{
    pink0 = pink1 = pink2 = pink3 = pink4 = pink5 = pink6 = 0.0;
    genPhase = 0.0;
    sweepPos = 0.0;
    smoothedGenGain = 0.0;

    cWtHp.reset();
    cWtLp.reset();
    aWtExtraHp.reset();
    envSqA = envSqC = envSqZ = 0.0;
    leqSumA = leqSumC = 0.0;
    leqCount = 0;
    peakAbsC = 0.0;
    splHistSampleCounter = 0;
    std::fill(splLogPowA.begin(), splLogPowA.end(), 0.0f);
    splLogWrite = 0;
    splLogCount = 0;
    splAlarmSecAcc = 0.0;
    atomSplLeq1mDb.store(-90.0f, std::memory_order_relaxed);
    atomSplLeq15mDb.store(-90.0f, std::memory_order_relaxed);
    atomSplAlarmSec.store(0.0f, std::memory_order_relaxed);
    atomSplAlarmActive.store(false, std::memory_order_relaxed);
    linkActiveHoldBlocks = 0;

    {
        std::lock_guard<std::mutex> lock(analysisMutex);
        std::fill(fifoRef.begin(), fifoRef.end(), 0.0f);
        std::fill(fifoMeas.begin(), fifoMeas.end(), 0.0f);
        fifoWritePos.store(0u, std::memory_order_release);
        mrReadPos = 0u;
        lastIrWritePos = 0u;

        for (auto& st : stages)
            st.reset();
        avgGxx.fill(0.0);
        avgGyy.fill(0.0);
        avgGxy.fill({ 0.0, 0.0 });
        avgPolarMagSq.fill(0.0);
        avgPolarPhasor.fill({ 0.0, 0.0 });
        rtaPeakHoldDb.fill(-100.0f);
        mixPeakHoldDb.fill(-100.0f);
        std::fill(mixBinAvgMid.begin(), mixBinAvgMid.end(), 0.0);
        std::fill(mixBinAvgSide.begin(), mixBinAvgSide.end(), 0.0);
        mixGridMid.fill(0.0);
        mixGridSide.fill(0.0);
        mixFftFrameCount = 0;
        lastMixFftWritePos = 0;

        std::fill(irAvgGxx.begin(), irAvgGxx.end(), 0.0);
        std::fill(irAvgGxy.begin(), irAvgGxy.end(), std::complex<double>(0.0, 0.0));
        irFrameCount = 0;
        curIrWave.fill(0.0f);
        curEtcDb.fill(-60.0f);
        curSchroederDb.fill(-60.0f);
        curEdtSec = 0.0f;
        curRt60Sec = 0.0f;
        curRt60Valid = false;
        curDetDelayMs = 0.0f;
        curDetDistM = 0.0f;
        curDetInvert = false;
        curDelayValid = false;
    }

    {
        std::lock_guard<std::mutex> sLock(snapshotMutex);
        spectroGrid.fill(0);
        spectroWriteRow = 0;
        latestSnapshot.sampleRate = sr;
    }
}

void Engine::clearAveragesAndPeaks()
{
    atomClearReq.store(true, std::memory_order_release);
    worker.notify();
}

void Engine::process(juce::AudioBuffer<float>& mainBuffer,
                     const juce::AudioBuffer<float>* sidechainBuffer,
                     juce::AudioPlayHead* playHead)
{
    const int numCh = mainBuffer.getNumChannels();
    const int numSamples = mainBuffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool powerOn   = pPower.loadBool();
    const int  viewMode  = std::clamp(pViewMode.loadInt(), 0, 4);
    const bool mixSpecOn = (viewMode == 4);
    const int  routeMode = std::clamp(pRouteMode.loadInt(), 0, 3);
    const int  busIdx    = std::clamp(pLinkBus.loadInt(), 0, 3);
    const int  genMode   = powerOn ? std::clamp(pGenMode.loadInt(), 0, 4) : 0;
    const bool genToRef  = pGenToRef.loadBool();
    const double targetGenGain = (genMode != 0) ? nbundle::dsp::dbToLin(static_cast<double>(pGenLevelDb.load())) : 0.0;
    const double sineInc = nbundle::dsp::kTwoPi * std::clamp(static_cast<double>(pGenFreqHz.load()), 20.0, sr * 0.48) / sr;
    const double sweepRate = 1.0 / (2.0 * sr); // 2.0-second periodic 20 Hz..20 kHz log sweep

    const bool hasSc = (sidechainBuffer != nullptr && sidechainBuffer->getNumChannels() > 0
                        && sidechainBuffer->getNumSamples() == numSamples);
    atomExtSc.store(hasSc, std::memory_order_relaxed);

    // Optional DAW timeline position for inter-instance LINK TX/RX alignment
    bool hasTimelinePos = false;
    int64_t timelineStart = 0;
    if (playHead != nullptr)
    {
        if (const auto pos = playHead->getPosition())
        {
            if (const auto timeSmp = pos->getTimeInSamples())
            {
                timelineStart = *timeSmp;
                hasTimelinePos = true;
            }
        }
    }

    auto& linkBus = linkHub->buses[static_cast<size_t>(busIdx)];
    uint32_t txFreeBase = 0;
    uint32_t rxFreeBase = 0;
    bool rxUseTimeline = false;

    if (routeMode == 2) // LINK TX
    {
        txFreeBase = linkBus.freeRunWritePos.load(std::memory_order_relaxed);
    }
    else if (routeMode == 3) // LINK RX
    {
        const uint32_t hb = linkBus.txHeartbeat.load(std::memory_order_acquire);
        if (hb != lastSeenLinkHeartbeat)
        {
            lastSeenLinkHeartbeat = hb;
            linkActiveHoldBlocks = 32;
        }
        else if (linkActiveHoldBlocks > 0)
        {
            --linkActiveHoldBlocks;
        }

        const bool busTl = linkBus.timelineValid.load(std::memory_order_relaxed);
        const int64_t busTlStart = linkBus.lastTimelineStart.load(std::memory_order_relaxed);
        if (hasTimelinePos && busTl && std::abs(timelineStart - busTlStart) < 32768)
            rxUseTimeline = true;
        else
            rxFreeBase = linkBus.freeRunWritePos.load(std::memory_order_acquire) - static_cast<uint32_t>(numSamples);
    }
    atomLinkRx.store(routeMode == 3 && linkActiveHoldBlocks > 0, std::memory_order_relaxed);

    float* ch0 = mainBuffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? mainBuffer.getWritePointer(1) : nullptr;
    const float* sc0 = hasSc ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* sc1 = (hasSc && sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : nullptr;

    float peakInL = 0.0f, peakInR = 0.0f, peakOutL = 0.0f, peakOutR = 0.0f;
    uint32_t wPos = fifoWritePos.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = ch0[i];
        const float inR = (ch1 != nullptr) ? ch1[i] : inL;
        peakInL = std::max(peakInL, std::abs(inL));
        peakInR = std::max(peakInR, std::abs(inR));

        // 1) Optional built-in Signal Generator (strictly untouched passthrough when genMode==0 && smoothedGenGain==0)
        float genSmp = 0.0f;
        if (genMode != 0 || smoothedGenGain > 1.0e-7)
        {
            smoothedGenGain += genSmoothCoeff * (targetGenGain - smoothedGenGain);
            if (genMode == 0 && smoothedGenGain < 1.0e-7)
                smoothedGenGain = 0.0;

            double rawGen = 0.0;
            if (genMode == 1) // Paul Kellet Pink Noise
            {
                uint32_t x = rngState;
                x ^= x << 13; x ^= x >> 17; x ^= x << 5;
                rngState = x;
                const double w = static_cast<double>(static_cast<int32_t>(x)) * (1.0 / 2147483648.0);
                pink0 = 0.99886 * pink0 + w * 0.0555179;
                pink1 = 0.99332 * pink1 + w * 0.0750759;
                pink2 = 0.96900 * pink2 + w * 0.1538520;
                pink3 = 0.86650 * pink3 + w * 0.3104856;
                pink4 = 0.55000 * pink4 + w * 0.5329522;
                pink5 = -0.7616 * pink5 - w * 0.0168980;
                rawGen = (pink0 + pink1 + pink2 + pink3 + pink4 + pink5 + pink6 + w * 0.5362) * 0.16;
                pink6 = w * 0.115926;
            }
            else if (genMode == 2) // White Noise
            {
                uint32_t x = rngState;
                x ^= x << 13; x ^= x >> 17; x ^= x << 5;
                rngState = x;
                rawGen = static_cast<double>(static_cast<int32_t>(x)) * (1.0 / 2147483648.0);
            }
            else if (genMode == 3) // Precision Sine
            {
                rawGen = std::sin(genPhase);
                genPhase += sineInc;
                if (genPhase >= nbundle::dsp::kTwoPi)
                    genPhase -= nbundle::dsp::kTwoPi;
            }
            else if (genMode == 4) // Periodic Exponential Sweep (20 Hz .. 20 kHz)
            {
                const double fInst = 20.0 * std::pow(1000.0, sweepPos);
                rawGen = std::sin(genPhase);
                genPhase += nbundle::dsp::kTwoPi * fInst / sr;
                if (genPhase >= nbundle::dsp::kTwoPi)
                    genPhase -= nbundle::dsp::kTwoPi;
                sweepPos += sweepRate;
                if (sweepPos >= 1.0)
                    sweepPos -= 1.0;
            }

            genSmp = static_cast<float>(rawGen * smoothedGenGain);
            ch0[i] = genSmp;
            if (ch1 != nullptr)
                ch1[i] = genSmp;
        }

        const float outL = ch0[i];
        const float outR = (ch1 != nullptr) ? ch1[i] : outL;
        peakOutL = std::max(peakOutL, std::abs(outL));
        peakOutR = std::max(peakOutR, std::abs(outR));

        // 2) Select Reference & Measurement signals according to active routing mode
        const float monoIn = (ch1 != nullptr) ? (0.5f * (inL + inR)) : inL;
        float refSmp = inL;
        float measSmp = inR;

        if (routeMode == 0) // L = REF, R = MEAS
        {
            refSmp  = inL;
            measSmp = (ch1 != nullptr) ? inR : inL;
        }
        else if (routeMode == 1) // EXT SC = REF, MAIN = MEAS
        {
            const float scMono = hasSc ? ((sc1 != nullptr) ? 0.5f * (sc0[i] + sc1[i]) : sc0[i]) : 0.0f;
            refSmp  = scMono;
            measSmp = monoIn;
        }
        else if (routeMode == 2) // LINK TX (publishes monoIn as clean Reference to Bus A..D)
        {
            const uint32_t slot = hasTimelinePos
                ? (static_cast<uint32_t>(timelineStart + i) & RassLinkHub::kBusBufMask)
                : ((txFreeBase + static_cast<uint32_t>(i)) & RassLinkHub::kBusBufMask);
            linkBus.samples[slot].store(monoIn, std::memory_order_relaxed);
            refSmp  = monoIn;
            measSmp = monoIn;
        }
        else // LINK RX (reads Reference from Bus A..D, uses monoIn as Measurement)
        {
            if (linkActiveHoldBlocks > 0)
            {
                const uint32_t slot = rxUseTimeline
                    ? (static_cast<uint32_t>(timelineStart + i) & RassLinkHub::kBusBufMask)
                    : ((rxFreeBase + static_cast<uint32_t>(i)) & RassLinkHub::kBusBufMask);
                refSmp = linkBus.samples[slot].load(std::memory_order_relaxed);
            }
            else
            {
                refSmp = 0.0f;
            }
            measSmp = monoIn;
        }

        if (genMode != 0 && genToRef)
            refSmp = genSmp;

        const float splSmp = mixSpecOn ? ((ch1 != nullptr) ? 0.5f * (outL + outR) : outL) : measSmp;

        // In MIX SPECTRUM view, feed exact stereo Mid = (L+R)/2 and Side = (L-R)/2 into the 2-ch FFT FIFO
        if (mixSpecOn)
        {
            refSmp  = (ch1 != nullptr) ? (0.5f * (outL + outR)) : outL;
            measSmp = (ch1 != nullptr) ? (0.5f * (outL - outR)) : 0.0f;
        }

        if (powerOn)
        {
            const size_t fIdx = static_cast<size_t>(wPos & kFifoMask);
            fifoRef[fIdx]  = refSmp;
            fifoMeas[fIdx] = measSmp;
            ++wPos;
        }

        // 3) Lightweight IEC 61672 Z / C / A-weighted SPL & LEQ metering on acoustic signal
        const double zVal = static_cast<double>(splSmp);
        const double cVal = cWtLp.process(cWtHp.process(zVal)) * cWtGain;
        const double aVal = aWtExtraHp.process(cVal) * aWtExtraGain;

        const double zSq = zVal * zVal;
        const double cSq = cVal * cVal;
        const double aSq = aVal * aVal;

        envSqZ += fastRmsCoeff * (zSq - envSqZ);
        envSqC += fastRmsCoeff * (cSq - envSqC);
        envSqA += fastRmsCoeff * (aSq - envSqA);

        leqSumA += aSq;
        leqSumC += cSq;
        ++leqCount;
        const double absC = std::abs(cVal);
        if (absC > peakAbsC)
            peakAbsC = absC;

        if (++splHistSampleCounter >= splHistIntervalSamples)
        {
            splHistSampleCounter = 0;
            const float cal = pSplCalDb.load();
            const float splFastANow = std::max(20.0f, powerToDb(envSqA, -95.0f) + cal);
            const int hIdx = atomSplHistWrite.load(std::memory_order_relaxed);
            atomSplHistA[static_cast<size_t>(hIdx)].store(splFastANow, std::memory_order_relaxed);
            atomSplHistC[static_cast<size_t>(hIdx)].store(std::max(20.0f, powerToDb(envSqC, -95.0f) + cal), std::memory_order_relaxed);
            const double leqNowA = (leqCount > 0) ? (leqSumA / static_cast<double>(leqCount)) : 0.0;
            atomSplHistLeq[static_cast<size_t>(hIdx)].store(std::max(20.0f, powerToDb(leqNowA, -95.0f) + cal), std::memory_order_relaxed);
            atomSplHistWrite.store((hIdx + 1) % kSplHistoryPts, std::memory_order_release);

            // 15-minute / 1-minute sliding LAeq compliance logger & SPL alarm tracker (4 Hz stride = 0.25 s)
            if (!splLogPowA.empty())
            {
                splLogPowA[static_cast<size_t>(splLogWrite)] = static_cast<float>(envSqA);
                splLogWrite = (splLogWrite + 1) % kSplLogCapacity;
                if (splLogCount < kSplLogCapacity)
                    ++splLogCount;

                auto computeWindowLeqDb = [&](int maxSteps) noexcept -> float
                {
                    const int n = std::min(splLogCount, maxSteps);
                    if (n <= 0) return -90.0f;
                    double acc = 0.0;
                    for (int k = 0; k < n; ++k)
                    {
                        const int idx = (splLogWrite - 1 - k + kSplLogCapacity) % kSplLogCapacity;
                        acc += static_cast<double>(splLogPowA[static_cast<size_t>(idx)]);
                    }
                    return powerToDb(acc / static_cast<double>(n), -95.0f);
                };
                atomSplLeq1mDb.store(computeWindowLeqDb(240), std::memory_order_relaxed);   // 60 s @ 4 Hz
                atomSplLeq15mDb.store(computeWindowLeqDb(3600), std::memory_order_relaxed); // 900 s @ 4 Hz

                const float alarmThresh = atomSplAlarmThresh.load(std::memory_order_relaxed);
                const bool over = (splFastANow >= alarmThresh);
                if (over)
                    splAlarmSecAcc += 0.25;
                atomSplAlarmActive.store(over, std::memory_order_relaxed);
                atomSplAlarmSec.store(static_cast<float>(splAlarmSecAcc), std::memory_order_relaxed);
            }
        }
    }

    if (routeMode == 2)
    {
        linkBus.timelineValid.store(hasTimelinePos, std::memory_order_relaxed);
        if (hasTimelinePos)
            linkBus.lastTimelineStart.store(timelineStart, std::memory_order_relaxed);
        linkBus.freeRunWritePos.store(txFreeBase + static_cast<uint32_t>(numSamples), std::memory_order_release);
        linkBus.txHeartbeat.fetch_add(1u, std::memory_order_release);
    }

    fifoWritePos.store(wPos, std::memory_order_release);

    atomInLDb.store(static_cast<float>(nbundle::dsp::linToDb(peakInL)), std::memory_order_relaxed);
    atomInRDb.store(static_cast<float>(nbundle::dsp::linToDb(peakInR)), std::memory_order_relaxed);
    atomOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(peakOutL)), std::memory_order_relaxed);
    atomOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(peakOutR)), std::memory_order_relaxed);

    atomDbfsA.store(powerToDb(envSqA, -95.0f), std::memory_order_relaxed);
    atomDbfsC.store(powerToDb(envSqC, -95.0f), std::memory_order_relaxed);
    atomDbfsZ.store(powerToDb(envSqZ, -95.0f), std::memory_order_relaxed);
    const double invLeq = (leqCount > 0) ? (1.0 / static_cast<double>(leqCount)) : 0.0;
    atomLeqDbA.store(powerToDb(leqSumA * invLeq, -95.0f), std::memory_order_relaxed);
    atomLeqDbC.store(powerToDb(leqSumC * invLeq, -95.0f), std::memory_order_relaxed);
    atomPeakDbC.store(static_cast<float>(nbundle::dsp::linToDb(peakAbsC)), std::memory_order_relaxed);
}

//==============================================================================
// Off-Thread Multirate MR-FFT + Live IR Engine
//==============================================================================
float Engine::readFifoCatmullRom(const std::vector<float>& ring, uint32_t mask, double pos) noexcept
{
    const double fl = std::floor(pos);
    const int64_t i0 = static_cast<int64_t>(fl);
    const float t = static_cast<float>(pos - fl);
    if (t < 1.0e-5f)
        return ring[static_cast<size_t>(static_cast<uint32_t>(i0) & mask)];

    const float xm1 = ring[static_cast<size_t>(static_cast<uint32_t>(i0 - 1) & mask)];
    const float x0  = ring[static_cast<size_t>(static_cast<uint32_t>(i0)     & mask)];
    const float xp1 = ring[static_cast<size_t>(static_cast<uint32_t>(i0 + 1) & mask)];
    const float xp2 = ring[static_cast<size_t>(static_cast<uint32_t>(i0 + 2) & mask)];

    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * x0)
                 + (-xm1 + xp1) * t
                 + (2.0f * xm1 - 5.0f * x0 + 4.0f * xp1 - xp2) * t2
                 + (-xm1 + 3.0f * x0 - 3.0f * xp1 + xp2) * t3);
}

void Engine::pushMrPairLocked(int stageIdx, double refSmp, double measSmp,
                              double avgTimeSec, bool cohWeight)
{
    auto& st = stages[static_cast<size_t>(stageIdx)];
    st.ringRef[static_cast<size_t>(st.ringWrite)]  = static_cast<float>(refSmp);
    st.ringMeas[static_cast<size_t>(st.ringWrite)] = static_cast<float>(measSmp);
    st.ringWrite = (st.ringWrite + 1) & (kMrFftSize - 1);
    if (st.filled < kMrFftSize)
        ++st.filled;

    if (++st.hopCounter >= st.hopSize && st.filled >= kMrFftSize)
    {
        st.hopCounter = 0;
        evaluateMrStageFftLocked(st, stageIdx, avgTimeSec, cohWeight);
    }

    // Anti-alias filter and decimate-by-2 to next lower octave stage
    if (stageIdx + 1 < numActiveStages)
    {
        double fRef = refSmp;
        double fMeas = measSmp;
        for (size_t b = 0; b < 3; ++b)
        {
            fRef  = st.aaRef[b].process(fRef);
            fMeas = st.aaMeas[b].process(fMeas);
        }
        st.decimPhase = !st.decimPhase;
        if (!st.decimPhase)
            pushMrPairLocked(stageIdx + 1, fRef, fMeas, avgTimeSec, cohWeight);
    }
}

void Engine::evaluateMrStageFftLocked(MrStage& st, int /*stageIdx*/, double avgTimeSec, bool cohWeight)
{
    if (st.ownedBins.empty())
        return;

    std::fill(fftBufRef.begin(), fftBufRef.end(), 0.0f);
    std::fill(fftBufMeas.begin(), fftBufMeas.end(), 0.0f);

    const int base = st.ringWrite; // oldest sample in 1024-sample circular buffer
    for (int n = 0; n < kMrFftSize; ++n)
    {
        const int idx = (base + n) & (kMrFftSize - 1);
        const float w = mrHann[static_cast<size_t>(n)];
        fftBufRef[static_cast<size_t>(n)]  = st.ringRef[static_cast<size_t>(idx)]  * w;
        fftBufMeas[static_cast<size_t>(n)] = st.ringMeas[static_cast<size_t>(idx)] * w;
    }

    mrFft.performRealOnlyForwardTransform(fftBufRef.data(), true);
    mrFft.performRealOnlyForwardTransform(fftBufMeas.data(), true);

    ++st.frameCount;
    const double hopSec = static_cast<double>(st.hopSize) / st.stageSr;
    const double baseAlpha = std::clamp(1.0 - std::exp(-hopSec / std::max(0.10, avgTimeSec)), 0.005, 0.35);
    const double alpha = std::max(baseAlpha, 1.0 / static_cast<double>(st.frameCount));

    constexpr int maxBin = kMrFftSize / 2;

    for (int binIdx : st.ownedBins)
    {
        const auto& bm = binMap[static_cast<size_t>(binIdx)];
        const double bw = static_cast<double>(bm.uHi - bm.uLo);

        double gxxInst = 0.0;
        double gyyInst = 0.0;
        std::complex<double> gxyInst { 0.0, 0.0 };

        // Piecewise overlap integral over unit-width FFT bins [m - 0.5, m + 0.5]
        const int mStart = std::clamp(static_cast<int>(std::floor(bm.uLo + 0.5f)), 1, maxBin - 1);
        const int mEnd   = std::clamp(static_cast<int>(std::floor(bm.uHi + 0.5f)), mStart, maxBin - 1);

        if (bw >= 0.95)
        {
            for (int m = mStart; m <= mEnd; ++m)
            {
                const double lo = std::max(static_cast<double>(bm.uLo), static_cast<double>(m) - 0.5);
                const double hi = std::min(static_cast<double>(bm.uHi), static_cast<double>(m) + 0.5);
                const double w  = std::max(0.0, hi - lo);
                if (w <= 0.0)
                    continue;

                const double xr = static_cast<double>(fftBufRef[static_cast<size_t>(2 * m)]);
                const double xi = static_cast<double>(fftBufRef[static_cast<size_t>(2 * m + 1)]);
                const double yr = static_cast<double>(fftBufMeas[static_cast<size_t>(2 * m)]);
                const double yi = static_cast<double>(fftBufMeas[static_cast<size_t>(2 * m + 1)]);

                const double scale = w * kMrNormScale;
                gxxInst += (xr * xr + xi * xi) * scale;
                gyyInst += (yr * yr + yi * yi) * scale;
                // Gxy = X* * Y so angle(Gxy) = angle(Y) - angle(X)
                gxyInst += std::complex<double>(xr * yr + xi * yi, xr * yi - xi * yr) * scale;
            }
        }
        else
        {
            // Sub-bin fractional interpolation at very low frequencies (scaled by bw to conserve RTA band energy)
            const double u = std::clamp(static_cast<double>(bm.uCenter), 1.0, static_cast<double>(maxBin - 2));
            const int m0 = static_cast<int>(std::floor(u));
            const double t = u - static_cast<double>(m0);

            auto sampleBin = [&](int m, double& pxx, double& pyy, std::complex<double>& pxy)
            {
                const double xr = static_cast<double>(fftBufRef[static_cast<size_t>(2 * m)]);
                const double xi = static_cast<double>(fftBufRef[static_cast<size_t>(2 * m + 1)]);
                const double yr = static_cast<double>(fftBufMeas[static_cast<size_t>(2 * m)]);
                const double yi = static_cast<double>(fftBufMeas[static_cast<size_t>(2 * m + 1)]);
                pxx = (xr * xr + xi * xi) * kMrNormScale;
                pyy = (yr * yr + yi * yi) * kMrNormScale;
                pxy = std::complex<double>(xr * yr + xi * yi, xr * yi - xi * yr) * kMrNormScale;
            };

            double x0, y0, x1, y1;
            std::complex<double> xy0, xy1;
            sampleBin(m0, x0, y0, xy0);
            sampleBin(m0 + 1, x1, y1, xy1);

            gxxInst = ((1.0 - t) * x0 + t * x1) * bw;
            gyyInst = ((1.0 - t) * y0 + t * y1) * bw;
            gxyInst = ((1.0 - t) * xy0 + t * xy1) * bw;
        }

        const size_t idx = static_cast<size_t>(binIdx);
        avgGxx[idx] += alpha * (gxxInst - avgGxx[idx]);
        avgGyy[idx] += alpha * (gyyInst - avgGyy[idx]);
        avgGxy[idx] += alpha * (gxyInst - avgGxy[idx]);

        const double denomCoh = avgGxx[idx] * avgGyy[idx];
        const double cohNow = (denomCoh > 1.0e-22)
            ? std::clamp(std::norm(avgGxy[idx]) / denomCoh, 0.0, 1.0)
            : 0.0;

        // Polar (magnitude + unit phasor) estimator with optional Coherence Weighting
        const double polarAlpha = (cohWeight && st.frameCount > 2)
            ? (alpha * (0.08 + 0.92 * cohNow))
            : alpha;
        const double instMagSq = (gxxInst > 1.0e-18) ? (gyyInst / gxxInst) : 1.0;
        const double absXy = std::abs(gxyInst);
        const std::complex<double> unitPh = (absXy > 1.0e-18) ? (gxyInst / absXy) : std::complex<double>(1.0, 0.0);

        avgPolarMagSq[idx]  += polarAlpha * (instMagSq - avgPolarMagSq[idx]);
        avgPolarPhasor[idx] += polarAlpha * (unitPh - avgPolarPhasor[idx]);
    }
}

void Engine::runMixSpectrumFftFromFifoLocked(uint32_t latestWritePos, double avgTimeSec)
{
    if (!mixFft || mixBufMid.empty())
        return;

    std::fill(mixBufMid.begin(), mixBufMid.end(), 0.0f);
    std::fill(mixBufSide.begin(), mixBufSide.end(), 0.0f);

    // Zero-pad gracefully if fewer than mixFftSize samples have arrived right after startup/reset
    const int availSamples = static_cast<int>(std::min<uint32_t>(latestWritePos, static_cast<uint32_t>(mixFftSize)));
    if (availSamples < 256)
        return;

    const int padOffset = mixFftSize - availSamples;
    const uint32_t startPos = latestWritePos - static_cast<uint32_t>(availSamples);
    for (int n = 0; n < availSamples; ++n)
    {
        const size_t fIdx = static_cast<size_t>((startPos + static_cast<uint32_t>(n)) & kFifoMask);
        const float w = mixBhWindow[static_cast<size_t>(padOffset + n)];
        mixBufMid[static_cast<size_t>(padOffset + n)]  = fifoRef[fIdx]  * w;
        mixBufSide[static_cast<size_t>(padOffset + n)] = fifoMeas[fIdx] * w;
    }

    mixFft->performRealOnlyForwardTransform(mixBufMid.data(), true);
    mixFft->performRealOnlyForwardTransform(mixBufSide.data(), true);

    ++mixFftFrameCount;
    const double hopSec = static_cast<double>(mixFftSize / 4) / sr;
    const double relAlpha = std::max(
        std::clamp(1.0 - std::exp(-hopSec / std::max(0.08, avgTimeSec)), 0.02, 0.50),
        1.0 / static_cast<double>(mixFftFrameCount));
    const double attAlpha = std::max(relAlpha, 0.45); // Fast mastering transient attack, smooth release

    const int numBins = mixFftSize / 2;
    for (int m = 1; m <= numBins; ++m)
    {
        const double mr = static_cast<double>(mixBufMid[static_cast<size_t>(2 * m)]);
        const double mi = static_cast<double>(mixBufMid[static_cast<size_t>(2 * m + 1)]);
        const double sr0 = static_cast<double>(mixBufSide[static_cast<size_t>(2 * m)]);
        const double si0 = static_cast<double>(mixBufSide[static_cast<size_t>(2 * m + 1)]);

        const double pMid  = (mr * mr + mi * mi) * mixBinNormScale;
        const double pSide = (sr0 * sr0 + si0 * si0) * mixBinNormScale;

        double& avgM = mixBinAvgMid[static_cast<size_t>(m)];
        double& avgS = mixBinAvgSide[static_cast<size_t>(m)];
        avgM += ((pMid  > avgM) ? attAlpha : relAlpha) * (pMid  - avgM);
        avgS += ((pSide > avgS) ? attAlpha : relAlpha) * (pSide - avgS);
    }

    // Map 8192-pt narrowband (~5.4 Hz) spectrum onto all 481 logarithmic 1/48-octave points:
    // - Low frequencies (bw <= 1.25 bins): smooth log-dB Catmull-Rom interpolation across exact FFT bins (smooth round bass!)
    // - Mid/High frequencies (bw > 1.25 bins): unbiased per-bin PSD mean + tonal crest peak preservation (crisp harmonics!)
    const double df = sr / static_cast<double>(mixFftSize);
    const double halfStep = std::pow(2.0, 1.0 / 96.0);

    auto sampleSmoothBinPow = [&](const std::vector<double>& arr, double u) -> double
    {
        const double uc = std::clamp(u, 1.0, static_cast<double>(numBins - 2));
        const int m0 = static_cast<int>(std::floor(uc));
        const double t = uc - static_cast<double>(m0);
        const int mm1 = std::max(1, m0 - 1);
        const double d0 = std::log(std::max(1.0e-18, arr[static_cast<size_t>(mm1)]));
        const double d1 = std::log(std::max(1.0e-18, arr[static_cast<size_t>(m0)]));
        const double d2 = std::log(std::max(1.0e-18, arr[static_cast<size_t>(m0 + 1)]));
        const double d3 = std::log(std::max(1.0e-18, arr[static_cast<size_t>(m0 + 2)]));
        const double t2 = t * t;
        const double t3 = t2 * t;
        const double interpLog = 0.5 * ((2.0 * d1)
                                      + (-d0 + d2) * t
                                      + (2.0 * d0 - 5.0 * d1 + 4.0 * d2 - d3) * t2
                                      + (-d0 + 3.0 * d1 - 3.0 * d2 + d3) * t3);
        return std::exp(interpLog);
    };

    // Blackman-Harris ENBW = 2.00435 bins: summing across a main lobe of >=3 bins equals A^2 * 2.00435,
    // while per-bin peak is A^2. Tonal crest blend preserves exact A^2 for sines and unbiased PSD for broadband mixes.
    for (int i = 0; i < kNumFreqBins; ++i)
    {
        const double fc = binToFreqHz(i);
        if (fc > 0.485 * sr)
        {
            mixGridMid[static_cast<size_t>(i)]  = 0.0;
            mixGridSide[static_cast<size_t>(i)] = 0.0;
            continue;
        }
        const double uC  = fc / df;
        const double uLo = (fc / halfStep) / df;
        const double uHi = (fc * halfStep) / df;
        const double bw  = uHi - uLo;

        if (bw <= 1.25)
        {
            // Also check immediate integer neighbor peak for exact sub-bin sine calibration (compensating BH scalloping)
            const int mNear = std::clamp(static_cast<int>(std::lround(uC)), 2, numBins - 2);
            auto evalLow = [&](const std::vector<double>& arr) -> double
            {
                const double smoothP = sampleSmoothBinPow(arr, uC);
                const double lobeP = (arr[static_cast<size_t>(mNear - 1)]
                                    + arr[static_cast<size_t>(mNear)]
                                    + arr[static_cast<size_t>(mNear + 1)]) / 2.00435;
                // Only engage scalloping-compensation on genuine narrowband tones (crest > 3x neighbors) with smooth cosine weight
                const double flankP = 0.5 * (arr[static_cast<size_t>(std::max(1, mNear - 2))]
                                           + arr[static_cast<size_t>(std::min(numBins, mNear + 2))]) + 1.0e-18;
                const double tonal = std::clamp((lobeP / flankP - 3.0) / 4.0, 0.0, 1.0)
                                   * std::max(0.0, std::cos(nbundle::dsp::kPi * std::min(0.5, std::abs(uC - static_cast<double>(mNear)))));
                return (1.0 - tonal) * smoothP + tonal * std::max(smoothP, lobeP);
            };
            mixGridMid[static_cast<size_t>(i)]  = evalLow(mixBinAvgMid);
            mixGridSide[static_cast<size_t>(i)] = evalLow(mixBinAvgSide);
        }
        else
        {
            const int m1 = std::clamp(static_cast<int>(std::floor(uLo)), 1, numBins);
            const int m2 = std::clamp(static_cast<int>(std::ceil(uHi)), m1, numBins);
            const double invCnt = 1.0 / static_cast<double>(m2 - m1 + 1);

            auto evalBand = [&](const std::vector<double>& arr) -> double
            {
                double sumP = 0.0;
                double maxP = 0.0;
                int maxIdx = m1;
                for (int m = m1; m <= m2; ++m)
                {
                    const double v = arr[static_cast<size_t>(m)];
                    sumP += v;
                    if (v > maxP) { maxP = v; maxIdx = m; }
                }
                const double meanP = sumP * invCnt;
                // Scalloping-free peak power around maxIdx
                double peakP = maxP;
                if (maxIdx >= 2 && maxIdx <= numBins - 2)
                {
                    const double lobeP = (arr[static_cast<size_t>(maxIdx - 1)]
                                        + arr[static_cast<size_t>(maxIdx)]
                                        + arr[static_cast<size_t>(maxIdx + 1)]) / 2.00435;
                    peakP = std::max(peakP, lobeP);
                }
                const double flankP = 0.5 * (arr[static_cast<size_t>(std::max(1, maxIdx - 3))]
                                           + arr[static_cast<size_t>(std::min(numBins, maxIdx + 3))]) + 1.0e-18;
                const double tonal = std::clamp((peakP / flankP - 3.0) / 4.0, 0.0, 1.0);
                return (1.0 - tonal) * meanP + tonal * peakP;
            };

            mixGridMid[static_cast<size_t>(i)]  = evalBand(mixBinAvgMid);
            mixGridSide[static_cast<size_t>(i)] = evalBand(mixBinAvgSide);
        }
    }
}

void Engine::runLiveIrFromFifoLocked(uint32_t latestWritePos)
{
    if (!irFft)
        return;

    std::fill(irBufRef.begin(), irBufRef.end(), 0.0f);
    std::fill(irBufMeas.begin(), irBufMeas.end(), 0.0f);

    const uint32_t startPos = latestWritePos - static_cast<uint32_t>(irWinSize);
    double energyRef = 0.0, energyMeas = 0.0;
    for (int n = 0; n < irWinSize; ++n)
    {
        const size_t fIdx = static_cast<size_t>((startPos + static_cast<uint32_t>(n)) & kFifoMask);
        const float w = irHann[static_cast<size_t>(n)];
        const float r = fifoRef[fIdx] * w;
        const float m = fifoMeas[fIdx] * w;
        irBufRef[static_cast<size_t>(n)]  = r;
        irBufMeas[static_cast<size_t>(n)] = m;
        energyRef  += static_cast<double>(r) * static_cast<double>(r);
        energyMeas += static_cast<double>(m) * static_cast<double>(m);
    }

    if (energyRef < 1.0e-10 || energyMeas < 1.0e-10)
        return;

    irFft->performRealOnlyForwardTransform(irBufRef.data(), true);
    irFft->performRealOnlyForwardTransform(irBufMeas.data(), true);

    ++irFrameCount;
    const double alphaIr = std::max(0.08, 1.0 / static_cast<double>(irFrameCount));
    const int numBins = irFftSize / 2 + 1;
    double maxGxx = 1.0e-18;

    for (int m = 0; m < numBins; ++m)
    {
        const double xr = static_cast<double>(irBufRef[static_cast<size_t>(2 * m)]);
        const double xi = static_cast<double>(irBufRef[static_cast<size_t>(2 * m + 1)]);
        const double yr = static_cast<double>(irBufMeas[static_cast<size_t>(2 * m)]);
        const double yi = static_cast<double>(irBufMeas[static_cast<size_t>(2 * m + 1)]);

        const double gxx = xr * xr + xi * xi;
        const std::complex<double> gxy(xr * yr + xi * yi, xr * yi - xi * yr);

        irAvgGxx[static_cast<size_t>(m)] += alphaIr * (gxx - irAvgGxx[static_cast<size_t>(m)]);
        irAvgGxy[static_cast<size_t>(m)] += alphaIr * (gxy - irAvgGxy[static_cast<size_t>(m)]);
        if (irAvgGxx[static_cast<size_t>(m)] > maxGxx)
            maxGxx = irAvgGxx[static_cast<size_t>(m)];
    }

    // Wiener-regularized deconvolution H(f) = Gxy(f) / (Gxx(f) + lambda * maxGxx)
    const double reg = 1.0e-3 * maxGxx;
    std::fill(irTimeOut.begin(), irTimeOut.end(), 0.0f);
    for (int m = 0; m < numBins; ++m)
    {
        const double denom = irAvgGxx[static_cast<size_t>(m)] + reg;
        const auto h = irAvgGxy[static_cast<size_t>(m)] / denom;
        irTimeOut[static_cast<size_t>(2 * m)]     = static_cast<float>(h.real());
        irTimeOut[static_cast<size_t>(2 * m + 1)] = static_cast<float>(h.imag());
    }

    irFft->performRealOnlyInverseTransform(irTimeOut.data());

    // Search raw propagation lag in [-100 ms .. +500 ms]
    const int maxPosLag = std::min(irWinSize - 4, static_cast<int>(std::ceil(0.500 * sr)));
    const int maxNegLag = std::min(irWinSize - 4, static_cast<int>(std::ceil(0.100 * sr)));

    int bestLag = 0;
    float bestAbs = 0.0f;
    float bestSigned = 0.0f;

    for (int lag = -maxNegLag; lag <= maxPosLag; ++lag)
    {
        const int idx = (lag >= 0) ? lag : (irFftSize + lag);
        const float v = irTimeOut[static_cast<size_t>(idx)];
        const float av = std::abs(v);
        if (av > bestAbs)
        {
            bestAbs = av;
            bestSigned = v;
            bestLag = lag;
        }
    }

    if (bestAbs > 1.0e-4f)
    {
        auto atLag = [&](int l) -> float
        {
            const int idx = (l >= 0) ? (l % irFftSize) : (irFftSize + l);
            return std::abs(irTimeOut[static_cast<size_t>(idx)]);
        };
        const float ym1 = atLag(bestLag - 1);
        const float y0  = bestAbs;
        const float yp1 = atLag(bestLag + 1);
        const float denom = ym1 - 2.0f * y0 + yp1;
        const float delta = (std::abs(denom) > 1.0e-7f)
            ? std::clamp(0.5f * (ym1 - yp1) / denom, -0.5f, 0.5f)
            : 0.0f;

        const double exactSamples = static_cast<double>(bestLag) + static_cast<double>(delta);
        curDetDelayMs = static_cast<float>((exactSamples / sr) * 1000.0);
        curDetDistM   = static_cast<float>(std::abs(exactSamples / sr) * kSpeedOfSoundMps);
        curDetInvert  = (bestSigned < 0.0f);
        curDelayValid = true;

        // Automatic background Delay Tracking when enabled
        if (pDelayTrack.loadBool() && ++delayTrackCounter >= 3)
        {
            delayTrackCounter = 0;
            if (std::abs(curDetDelayMs - pRefDelayMs.load()) > 0.02f)
            {
                atomPendingTrackMs.store(curDetDelayMs, std::memory_order_relaxed);
                atomTrackDirty.store(true, std::memory_order_release);
            }
        }
    }

    // Populate 512-point Live IR & ETC (-10 ms .. +90 ms around peak arrival) + Schroeder backward decay
    const int centerLag = bestLag;
    const double winStartSec = -0.010;
    const double winSpanSec  = 0.100;
    const float normInv = (bestAbs > 1.0e-6f) ? (1.0f / bestAbs) : 1.0f;

    for (int p = 0; p < kIrDisplayPoints; ++p)
    {
        const double relSec = winStartSec + (static_cast<double>(p) / static_cast<double>(kIrDisplayPoints - 1)) * winSpanSec;
        const int lag = centerLag + static_cast<int>(std::lround(relSec * sr));
        int idx = lag % irFftSize;
        if (idx < 0) idx += irFftSize;
        const float v = irTimeOut[static_cast<size_t>(idx)] * normInv;
        curIrWave[static_cast<size_t>(p)] = std::clamp(v, -1.2f, 1.2f);
        curEtcDb[static_cast<size_t>(p)]  = std::max(-60.0f, static_cast<float>(20.0 * std::log10(std::max(1.0e-4f, std::abs(v)))));
    }

    // Schroeder backward integration over [0 .. +220 ms] from direct peak with Chu noise-floor subtraction
    const int decayLen = std::min(irWinSize / 2, static_cast<int>(std::round(0.220 * sr)));
    if (decayLen > 64 && bestAbs > 1.0e-4f)
    {
        const int tailStart = (decayLen * 4) / 5;
        double noiseFloorSq = 0.0;
        for (int k = tailStart; k < decayLen; ++k)
        {
            int idx = (centerLag + k) % irFftSize;
            if (idx < 0) idx += irFftSize;
            const double v = static_cast<double>(irTimeOut[static_cast<size_t>(idx)]);
            noiseFloorSq += v * v;
        }
        noiseFloorSq /= static_cast<double>(std::max(1, decayLen - tailStart));

        std::vector<double> sch(static_cast<size_t>(decayLen), 0.0);
        double acc = 0.0;
        for (int k = decayLen - 1; k >= 0; --k)
        {
            int idx = (centerLag + k) % irFftSize;
            if (idx < 0) idx += irFftSize;
            const double v = static_cast<double>(irTimeOut[static_cast<size_t>(idx)]);
            acc += std::max(0.0, v * v - 1.25 * noiseFloorSq);
            sch[static_cast<size_t>(k)] = acc;
        }

        const double s0 = std::max(1.0e-18, sch[0]);
        for (int p = 0; p < kIrDisplayPoints; ++p)
        {
            const double relSec = winStartSec + (static_cast<double>(p) / static_cast<double>(kIrDisplayPoints - 1)) * winSpanSec;
            if (relSec < 0.0)
            {
                curSchroederDb[static_cast<size_t>(p)] = 0.0f;
            }
            else
            {
                const int k = std::clamp(static_cast<int>(std::lround(relSec * sr)), 0, decayLen - 1);
                curSchroederDb[static_cast<size_t>(p)] = std::max(-60.0f, static_cast<float>(10.0 * std::log10(std::max(1.0e-6, sch[static_cast<size_t>(k)] / s0))));
            }
        }

        // Least-squares linear regression helper over [hiDb .. loDb]
        auto fitDecaySec = [&](double hiDb, double loDb, double& outRtSec) -> bool
        {
            double sumT = 0.0, sumY = 0.0, sumTT = 0.0, sumTY = 0.0;
            int nPts = 0;
            for (int k = 0; k < decayLen; ++k)
            {
                const double yDb = 10.0 * std::log10(std::max(1.0e-8, sch[static_cast<size_t>(k)] / s0));
                if (yDb <= hiDb && yDb >= loDb)
                {
                    const double t = static_cast<double>(k) / sr;
                    sumT += t; sumY += yDb; sumTT += t * t; sumTY += t * yDb;
                    ++nPts;
                }
            }
            if (nPts < 12)
                return false;
            const double dn = static_cast<double>(nPts);
            const double denom = dn * sumTT - sumT * sumT;
            if (std::abs(denom) < 1.0e-12)
                return false;
            const double slope = (dn * sumTY - sumT * sumY) / denom; // dB / sec
            if (slope >= -5.0)
                return false;
            outRtSec = -60.0 / slope;
            return outRtSec >= 0.025 && outRtSec <= 12.0;
        };

        double edt = 0.0, rt60 = 0.0;
        const bool okEdt = fitDecaySec(-0.5, -10.0, edt);
        bool okRt = fitDecaySec(-5.0, -25.0, rt60);
        if (!okRt)
            okRt = fitDecaySec(-5.0, -18.0, rt60);

        curEdtSec    = okEdt ? static_cast<float>(edt) : 0.0f;
        curRt60Sec   = okRt  ? static_cast<float>(rt60) : 0.0f;
        curRt60Valid = okRt;

        // Broadband ISO 3382 Clarity: C50 (speech, 50 ms) & C80 (music, 80 ms)
        const int idx50 = std::clamp(static_cast<int>(std::lround(0.050 * sr)), 1, decayLen - 1);
        const int idx80 = std::clamp(static_cast<int>(std::lround(0.080 * sr)), 1, decayLen - 1);
        const double eLate50 = std::max(1.0e-18, sch[static_cast<size_t>(idx50)]);
        const double eLate80 = std::max(1.0e-18, sch[static_cast<size_t>(idx80)]);
        const double eEarly50 = std::max(1.0e-18, s0 - eLate50);
        const double eEarly80 = std::max(1.0e-18, s0 - eLate80);
        curC50Db = static_cast<float>(std::clamp(10.0 * std::log10(eEarly50 / eLate50), -30.0, 40.0));
        curC80Db = static_cast<float>(std::clamp(10.0 * std::log10(eEarly80 / eLate80), -30.0, 40.0));

        // 7-Band ISO 3382 Octave Acoustics (125 Hz .. 8 kHz): RT60, C50, C80 per octave band
        for (int oct = 0; oct < kNumIsoOctaves; ++oct)
        {
            const double fc = kIsoOctaveCentersHz[static_cast<size_t>(oct)];
            if (fc >= sr * 0.42)
            {
                curRt60Octave[static_cast<size_t>(oct)] = 0.0f;
                curC50Octave[static_cast<size_t>(oct)]  = 0.0f;
                curC80Octave[static_cast<size_t>(oct)]  = 0.0f;
                continue;
            }
            nbundle::dsp::Biquad64 bp1, bp2;
            bp1.setBandpass(sr, fc, 1.41421356);
            bp2.setBandpass(sr, fc, 1.41421356);

            std::vector<double> bandSq(static_cast<size_t>(decayLen), 0.0);
            for (int k = 0; k < decayLen; ++k)
            {
                int idx = (centerLag + k) % irFftSize;
                if (idx < 0) idx += irFftSize;
                const double y = bp2.process(bp1.process(static_cast<double>(irTimeOut[static_cast<size_t>(idx)])));
                bandSq[static_cast<size_t>(k)] = y * y;
            }
            double bNoise = 0.0;
            for (int k = tailStart; k < decayLen; ++k)
                bNoise += bandSq[static_cast<size_t>(k)];
            bNoise /= static_cast<double>(std::max(1, decayLen - tailStart));

            std::vector<double> bSch(static_cast<size_t>(decayLen), 0.0);
            double bAcc = 0.0;
            for (int k = decayLen - 1; k >= 0; --k)
            {
                bAcc += std::max(0.0, bandSq[static_cast<size_t>(k)] - 1.25 * bNoise);
                bSch[static_cast<size_t>(k)] = bAcc;
            }
            const double bs0 = std::max(1.0e-18, bSch[0]);
            const double bLate50 = std::max(1.0e-18, bSch[static_cast<size_t>(idx50)]);
            const double bLate80 = std::max(1.0e-18, bSch[static_cast<size_t>(idx80)]);
            curC50Octave[static_cast<size_t>(oct)] = static_cast<float>(std::clamp(10.0 * std::log10(std::max(1.0e-18, bs0 - bLate50) / bLate50), -30.0, 40.0));
            curC80Octave[static_cast<size_t>(oct)] = static_cast<float>(std::clamp(10.0 * std::log10(std::max(1.0e-18, bs0 - bLate80) / bLate80), -30.0, 40.0));

            double sumT = 0.0, sumY = 0.0, sumTT = 0.0, sumTY = 0.0;
            int nPts = 0;
            for (int k = 0; k < decayLen; ++k)
            {
                const double yDb = 10.0 * std::log10(std::max(1.0e-8, bSch[static_cast<size_t>(k)] / bs0));
                if (yDb <= -5.0 && yDb >= -25.0)
                {
                    const double t = static_cast<double>(k) / sr;
                    sumT += t; sumY += yDb; sumTT += t * t; sumTY += t * yDb;
                    ++nPts;
                }
            }
            double octRt = 0.0;
            if (nPts >= 12)
            {
                const double dn = static_cast<double>(nPts);
                const double den = dn * sumTT - sumT * sumT;
                if (std::abs(den) > 1.0e-12)
                {
                    const double sl = (dn * sumTY - sumT * sumY) / den;
                    if (sl < -5.0)
                        octRt = std::clamp(-60.0 / sl, 0.025, 12.0);
                }
            }
            curRt60Octave[static_cast<size_t>(oct)] = static_cast<float>(octRt);
        }
    }
}

void Engine::rebuildPublishedSnapshotLocked()
{
    if (atomFrozen.load(std::memory_order_relaxed))
    {
        std::lock_guard<std::mutex> sLock(snapshotMutex);
        latestSnapshot.frozen = true;
        return;
    }

    const int smoothOct  = std::clamp(pSmoothOct.loadInt(), 0, 4);
    const int avgMode    = std::clamp(pAvgMode.loadInt(), 0, 1);
    const bool autoNorm  = pAutoNorm.loadBool();
    const float rtaTilt  = pRtaTilt.load();
    const int splWeight  = std::clamp(pSplWeight.loadInt(), 0, 2);
    const float splCal   = pSplCalDb.load();

    // Nominal fractional-octave band widths in 1/48-octave bins: 1/48->1, 1/24->2, 1/12->4, 1/6->8, 1/3->16
    constexpr std::array<double, 5> kBandWidths { 1.0, 2.0, 4.0, 8.0, 16.0 };
    const double nomBw = kBandWidths[static_cast<size_t>(smoothOct)];
    const bool isMixView = (std::clamp(pViewMode.loadInt(), 0, 4) == 4);

    std::array<double, kNumFreqBins> rawTfLinearSq {};
    std::array<std::complex<double>, kNumFreqBins> rawPhasor {};
    std::array<double, kNumFreqBins> rawCoh {};

    for (size_t i = 0; i < static_cast<size_t>(kNumFreqBins); ++i)
    {
        const double gxx = avgGxx[i];
        const double gyy = avgGyy[i];
        const auto   gxy = avgGxy[i];

        const double denomCoh = gxx * gyy;
        rawCoh[i] = (denomCoh > 1.0e-22) ? std::clamp(std::norm(gxy) / denomCoh, 0.0, 1.0) : 0.0;

        if (avgMode == 0) // COMPLEX (VECTOR) H1 = Gxy / Gxx
        {
            if (gxx > 1.0e-20)
            {
                const auto h1 = gxy / gxx;
                rawTfLinearSq[i] = std::norm(h1);
                const double a = std::abs(h1);
                rawPhasor[i] = (a > 1.0e-15) ? (h1 / a) : std::complex<double>(1.0, 0.0);
            }
            else
            {
                rawTfLinearSq[i] = 1.0;
                rawPhasor[i] = { 1.0, 0.0 };
            }
        }
        else // POLAR (MAGNITUDE)
        {
            rawTfLinearSq[i] = std::max(1.0e-12, avgPolarMagSq[i]);
            rawPhasor[i]     = avgPolarPhasor[i];
        }
    }

    AnalysisSnapshot snap;
    snap.sampleRate   = sr;
    snap.inLDb        = atomInLDb.load(std::memory_order_relaxed);
    snap.inRDb        = atomInRDb.load(std::memory_order_relaxed);
    snap.outLDb       = atomOutLDb.load(std::memory_order_relaxed);
    snap.outRDb       = atomOutRDb.load(std::memory_order_relaxed);
    snap.extScActive  = atomExtSc.load(std::memory_order_relaxed);
    snap.linkRxActive = atomLinkRx.load(std::memory_order_relaxed);
    snap.frozen       = false;

    double cohMidSum = 0.0;
    int cohMidCount = 0;

    for (int i = 0; i < kNumFreqBins; ++i)
    {
        const double freq = binToFreqHz(i);
        // Smooth octave kernel for Transfer Function & RTA, plus optional octave smoothing on 8192-pt HD Mix Spectrum
        const double coreHalf  = 0.30 * nomBw;
        const double skirtSpan = std::max(0.8, 0.40 * nomBw);
        const int rad = (smoothOct == 0) ? 0 : std::min(32, static_cast<int>(std::ceil(coreHalf + skirtSpan)));
        const int lo  = std::max(0, i - rad);
        const int hi  = std::min(kNumFreqBins - 1, i + rad);

        double sumW = 0.0;
        double sumTfSq = 0.0;
        double sumCoh  = 0.0;
        std::complex<double> sumPh { 0.0, 0.0 };
        double sumRtaMeas = 0.0;
        double sumRtaRef  = 0.0;
        double sumMixMid  = 0.0;
        double sumMixSide = 0.0;

        for (int j = lo; j <= hi; ++j)
        {
            const double dist = std::abs(static_cast<double>(j - i));
            double w = 1.0;
            if (rad > 0)
            {
                if (dist <= coreHalf)
                    w = 1.0;
                else if (dist < coreHalf + skirtSpan)
                    w = 0.5 * (1.0 + std::cos(nbundle::dsp::kPi * ((dist - coreHalf) / skirtSpan)));
                else
                    w = 0.0;
            }
            if (w <= 0.0)
                continue;

            const size_t sj = static_cast<size_t>(j);
            sumW       += w;
            sumTfSq    += w * rawTfLinearSq[sj];
            sumCoh     += w * rawCoh[sj];
            sumPh      += w * rawPhasor[sj];
            sumRtaMeas += w * avgGyy[sj];
            sumRtaRef  += w * avgGxx[sj];
            sumMixMid  += w * mixGridMid[sj];
            sumMixSide += w * mixGridSide[sj];
        }

        const double invW = (sumW > 1.0e-9) ? (1.0 / sumW) : 1.0;

        const size_t si = static_cast<size_t>(i);
        const float tiltDb = rtaTilt * static_cast<float>(std::log2(freq / 1000.0));
        const float wtDb   = static_cast<float>(iecWeightDbAt(freq, splWeight));

        snap.tfMagDb[si]    = std::clamp(powerToDb(sumTfSq * invW, -60.0f), -60.0f, 60.0f);
        snap.tfPhaseDeg[si] = static_cast<float>(std::atan2(sumPh.imag(), sumPh.real()) * (180.0 / nbundle::dsp::kPi));
        snap.coherence[si]  = static_cast<float>(std::clamp(sumCoh * invW, 0.0, 1.0));

        const float measRta = powerToDb(sumRtaMeas, -100.0f) + tiltDb + wtDb;
        const float refRta  = powerToDb(sumRtaRef,  -100.0f) + tiltDb + wtDb;
        snap.rtaMeasDb[si]  = measRta;
        snap.rtaRefDb[si]   = refRta;

        if (measRta > rtaPeakHoldDb[si])
            rtaPeakHoldDb[si] = measRta;
        else
            rtaPeakHoldDb[si] = std::max(measRta, rtaPeakHoldDb[si] - 0.15f);
        snap.rtaPeakDb[si] = rtaPeakHoldDb[si];

        // High-Definition Stereo Mix Spectrum: NEVER polluted by SPL A-WT/C-WT bass cuts!
        // Preserves sharp narrowband tonal peaks when octave smoothing is active while keeping broadband PSD unbiased.
        auto smoothWithTonalPeak = [&](double centerVal, double weightedMean) -> double
        {
            if (smoothOct == 0 || weightedMean <= 1.0e-18)
                return centerVal;
            const double crest = centerVal / weightedMean;
            const double tonal = std::clamp((crest - 1.8) / 1.8, 0.0, 1.0);
            return (1.0 - tonal) * weightedMean + tonal * centerVal;
        };
        const double meanMixMid  = smoothWithTonalPeak(mixGridMid[si],  sumMixMid  * invW);
        const double meanMixSide = smoothWithTonalPeak(mixGridSide[si], sumMixSide * invW);
        const double totalMixPow = meanMixMid + meanMixSide;
        const float mixTot  = powerToDb(totalMixPow, -100.0f) + tiltDb;
        const float mixMid  = powerToDb(meanMixMid,  -100.0f) + tiltDb;
        const float mixSide = powerToDb(meanMixSide, -100.0f) + tiltDb;

        snap.mixTotalDb[si] = mixTot;
        snap.mixMidDb[si]   = mixMid;
        snap.mixSideDb[si]  = mixSide;
        if (mixTot > mixPeakHoldDb[si])
            mixPeakHoldDb[si] = mixTot;
        else
            mixPeakHoldDb[si] = std::max(mixTot, mixPeakHoldDb[si] - 0.10f);
        snap.mixPeakDb[si] = mixPeakHoldDb[si];
        snap.mixStereoCorr[si] = (totalMixPow > 1.0e-16)
            ? static_cast<float>(std::clamp((meanMixMid - meanMixSide) / totalMixPow, -1.0, 1.0))
            : 0.0f;

        if (freq >= 100.0 && freq <= 8000.0)
        {
            cohMidSum += snap.coherence[si];
            ++cohMidCount;
        }
    }

    // Apply loaded measurement microphone calibration compensation (subtract mic response error)
    const bool calActive = atomMicCalActive.load(std::memory_order_acquire);
    if (calActive)
    {
        std::array<float, kNumFreqBins> calMag {};
        std::array<float, kNumFreqBins> calPh {};
        {
            std::lock_guard<std::mutex> cLock(micCalMutex);
            calMag = micCalMagDb;
            calPh  = micCalPhaseDeg;
        }
        for (size_t si = 0; si < static_cast<size_t>(kNumFreqBins); ++si)
        {
            snap.tfMagDb[si]    = std::clamp(snap.tfMagDb[si] - calMag[si], -60.0f, 60.0f);
            snap.rtaMeasDb[si]  = snap.rtaMeasDb[si] - calMag[si];
            float ph = snap.tfPhaseDeg[si] - calPh[si];
            while (ph > 180.0f)  ph -= 360.0f;
            while (ph < -180.0f) ph += 360.0f;
            snap.tfPhaseDeg[si] = ph;
        }
    }

    if (autoNorm)
    {
        // Center broadband TF gain around 250 Hz .. 4 kHz at 0 dB
        double normSum = 0.0, normW = 0.0;
        for (int i = 180; i <= 368; ++i)
        {
            const double w = std::max(0.05, static_cast<double>(snap.coherence[static_cast<size_t>(i)]));
            normSum += static_cast<double>(snap.tfMagDb[static_cast<size_t>(i)]) * w;
            normW   += w;
        }
        const float offsetDb = (normW > 1.0e-6) ? static_cast<float>(normSum / normW) : 0.0f;
        for (auto& m : snap.tfMagDb)
            m = std::clamp(m - offsetDb, -60.0f, 60.0f);
    }

    snap.avgCoherence      = (cohMidCount > 0) ? static_cast<float>(cohMidSum / static_cast<double>(cohMidCount)) : 0.0f;
    snap.irWave            = curIrWave;
    snap.etcDb             = curEtcDb;
    snap.schroederDb       = curSchroederDb;
    snap.edtSec            = curEdtSec;
    snap.rt60Sec           = curRt60Sec;
    snap.rt60Valid         = curRt60Valid;
    snap.c50Db             = curC50Db;
    snap.c80Db             = curC80Db;
    snap.rt60Octave        = curRt60Octave;
    snap.c50Octave         = curC50Octave;
    snap.c80Octave         = curC80Octave;
    snap.micCalActive      = calActive;
    snap.detectedDelayMs   = curDetDelayMs;
    snap.detectedDistanceM = curDetDistM;
    snap.detectedInvert    = curDetInvert;
    snap.delayValid        = curDelayValid;

    snap.dbfsFastA = atomDbfsA.load(std::memory_order_relaxed);
    snap.dbfsFastC = atomDbfsC.load(std::memory_order_relaxed);
    snap.dbfsFastZ = atomDbfsZ.load(std::memory_order_relaxed);
    snap.splFastA  = std::max(20.0f, snap.dbfsFastA + splCal);
    snap.splFastC  = std::max(20.0f, snap.dbfsFastC + splCal);
    snap.splFastZ  = std::max(20.0f, snap.dbfsFastZ + splCal);
    snap.splLeqA   = std::max(20.0f, atomLeqDbA.load(std::memory_order_relaxed) + splCal);
    snap.splLeqC   = std::max(20.0f, atomLeqDbC.load(std::memory_order_relaxed) + splCal);
    snap.splLeqA1m = std::max(20.0f, atomSplLeq1mDb.load(std::memory_order_relaxed) + splCal);
    snap.splLeqA15m = std::max(20.0f, atomSplLeq15mDb.load(std::memory_order_relaxed) + splCal);
    snap.splPeakC  = std::max(20.0f, atomPeakDbC.load(std::memory_order_relaxed) + splCal);
    snap.splAlarmThresholdDb = atomSplAlarmThresh.load(std::memory_order_relaxed);
    snap.splAlarmExposureSec = atomSplAlarmSec.load(std::memory_order_relaxed);
    snap.splAlarmActive      = atomSplAlarmActive.load(std::memory_order_relaxed);

    const int hWrite = atomSplHistWrite.load(std::memory_order_acquire);
    for (int i = 0; i < kSplHistoryPts; ++i)
    {
        const int src = (hWrite + i) % kSplHistoryPts;
        snap.splHistA[static_cast<size_t>(i)]   = atomSplHistA[static_cast<size_t>(src)].load(std::memory_order_relaxed);
        snap.splHistC[static_cast<size_t>(i)]   = atomSplHistC[static_cast<size_t>(src)].load(std::memory_order_relaxed);
        snap.splHistLeq[static_cast<size_t>(i)] = atomSplHistLeq[static_cast<size_t>(src)].load(std::memory_order_relaxed);
    }

    std::lock_guard<std::mutex> sLock(snapshotMutex);
    if (++spectroDecimCounter >= 2)
    {
        spectroDecimCounter = 0;
        const int rowOffset = spectroWriteRow * kSpectroCols;
        for (int c = 0; c < kSpectroCols; ++c)
        {
            const int bIdx = std::clamp((c * (kNumFreqBins - 1)) / (kSpectroCols - 1), 0, kNumFreqBins - 1);
            const float db = snap.rtaMeasDb[static_cast<size_t>(bIdx)];
            const float norm = std::clamp((db + 84.0f) / 84.0f, 0.0f, 1.0f);
            spectroGrid[static_cast<size_t>(rowOffset + c)] = static_cast<uint8_t>( std::lround(norm * 255.0f) );
        }
        spectroWriteRow = (spectroWriteRow + 1) % kSpectroHistory;
    }
    latestSnapshot = snap;
}

void Engine::runWorkerIterationLocked()
{
    if (atomClearReq.exchange(false, std::memory_order_acq_rel))
    {
        for (auto& st : stages)
            st.frameCount = 0;
        avgGxx.fill(0.0);
        avgGyy.fill(0.0);
        avgGxy.fill({ 0.0, 0.0 });
        avgPolarMagSq.fill(0.0);
        avgPolarPhasor.fill({ 0.0, 0.0 });
        rtaPeakHoldDb.fill(-100.0f);
        mixPeakHoldDb.fill(-100.0f);
        std::fill(mixBinAvgMid.begin(), mixBinAvgMid.end(), 0.0);
        std::fill(mixBinAvgSide.begin(), mixBinAvgSide.end(), 0.0);
        mixGridMid.fill(0.0);
        mixGridSide.fill(0.0);
        mixFftFrameCount = 0;
        lastMixFftWritePos = 0;
        std::fill(irAvgGxx.begin(), irAvgGxx.end(), 0.0);
        std::fill(irAvgGxy.begin(), irAvgGxy.end(), std::complex<double>(0.0, 0.0));
        irFrameCount = 0;
    }

    const uint32_t w = fifoWritePos.load(std::memory_order_acquire);
    uint32_t avail = static_cast<uint32_t>(w - mrReadPos);

    const bool mixSpecOn = (std::clamp(pViewMode.loadInt(), 0, 4) == 4);
    const double totalDelaySmp = mixSpecOn ? 0.0 : std::clamp(
        static_cast<double>(pRefDelayMs.load()) * (sr * 0.001) + static_cast<double>(pFineSamples.load()),
        -0.100 * sr, 0.500 * sr);
    const bool invMeas = mixSpecOn ? false : pInvertMeas.loadBool();

    // Reset spectral accumulators cleanly if user changed Ref Delay, Polarity, or switched Mix/TF view
    if (std::abs(totalDelaySmp - appliedDelayState) > 0.25
        || invMeas != appliedInvertState
        || mixSpecOn != appliedMixModeState)
    {
        appliedDelayState   = totalDelaySmp;
        appliedInvertState  = invMeas;
        appliedMixModeState = mixSpecOn;
        for (auto& st : stages)
            st.reset();
        avgGxx.fill(0.0);
        avgGyy.fill(0.0);
        avgGxy.fill({ 0.0, 0.0 });
        avgPolarMagSq.fill(0.0);
        avgPolarPhasor.fill({ 0.0, 0.0 });
        rtaPeakHoldDb.fill(-100.0f);
        mixPeakHoldDb.fill(-100.0f);
        std::fill(mixBinAvgMid.begin(), mixBinAvgMid.end(), 0.0);
        std::fill(mixBinAvgSide.begin(), mixBinAvgSide.end(), 0.0);
        mixGridMid.fill(0.0);
        mixGridSide.fill(0.0);
        mixFftFrameCount = 0;
        lastMixFftWritePos = 0;
    }

    const uint32_t delayMargin = std::min<uint32_t>(kFifoSize / 2u, static_cast<uint32_t>(std::ceil(0.510 * sr)) + 64u);
    const uint32_t maxKeep = kFifoSize - delayMargin;
    if (avail > maxKeep)
    {
        mrReadPos = w - maxKeep;
        avail = maxKeep;
    }

    const double avgTimeSec = static_cast<double>(pAvgTimeSec.load());
    const bool   cohWeight  = pCohWeight.loadBool();
    const float  polSign    = invMeas ? -1.0f : 1.0f;

    // Causal dual-shift: delay Ref when totalDelaySmp >= 0, or delay Meas when totalDelaySmp < 0
    const double refShift  = (totalDelaySmp >= 0.0) ? totalDelaySmp : 0.0;
    const double measShift = (totalDelaySmp <  0.0) ? (-totalDelaySmp) : 0.0;

    if (mixSpecOn)
    {
        // In MIX SPECTRUM view, skip the 7-stage dual-channel decimation cascade and run only the
        // dedicated 8192-pt Blackman-Harris Mastering FFT across 75%-overlap hops (~0.05% CPU!)
        mrReadPos = w;
        const uint32_t mixStep = static_cast<uint32_t>(std::max(1024, mixFftSize / 4));
        if (w >= 512u)
        {
            uint32_t mixUnread = static_cast<uint32_t>(w - lastMixFftWritePos);
            const uint32_t maxMixSpan = mixStep * 20u;
            if (mixUnread > maxMixSpan)
            {
                lastMixFftWritePos = w - maxMixSpan;
                mixUnread = maxMixSpan;
            }
            while (mixUnread >= mixStep)
            {
                lastMixFftWritePos += mixStep;
                mixUnread -= mixStep;
                runMixSpectrumFftFromFifoLocked(lastMixFftWritePos, avgTimeSec);
            }
        }
    }
    else
    {
        for (uint32_t n = 0; n < avail; ++n)
        {
            const double curPos = static_cast<double>(mrReadPos + n);
            const float r = readFifoCatmullRom(fifoRef,  kFifoMask, curPos - refShift);
            const float m = readFifoCatmullRom(fifoMeas, kFifoMask, curPos - measShift) * polSign;
            pushMrPairLocked(0, static_cast<double>(r), static_cast<double>(m), avgTimeSec, cohWeight);
        }
        mrReadPos = w;

        // Step Welch-averaged Live IR & Delay Finder across new FIFO blocks (~4096-sample hops, capped to latest 16 hops)
        const uint32_t irStep = static_cast<uint32_t>(std::max(2048, irWinSize / 4));
        if (w >= static_cast<uint32_t>(irWinSize))
        {
            uint32_t irUnread = static_cast<uint32_t>(w - lastIrWritePos);
            const uint32_t maxIrSpan = irStep * 16u;
            if (irUnread > maxIrSpan)
            {
                lastIrWritePos = w - maxIrSpan;
                irUnread = maxIrSpan;
            }
            while (irUnread >= irStep)
            {
                lastIrWritePos += irStep;
                irUnread -= irStep;
                if (lastIrWritePos >= static_cast<uint32_t>(irWinSize))
                    runLiveIrFromFifoLocked(lastIrWritePos);
            }
        }
    }

    rebuildPublishedSnapshotLocked();
}

void Engine::runAnalysisNow()
{
    std::lock_guard<std::mutex> lock(analysisMutex);
    const uint32_t w = fifoWritePos.load(std::memory_order_acquire);
    const uint32_t irStep = static_cast<uint32_t>(std::max(2048, irWinSize / 4));
    if (w >= static_cast<uint32_t>(irWinSize) && static_cast<uint32_t>(w - lastIrWritePos) < irStep)
        lastIrWritePos = w - irStep;
    const uint32_t mixStep = static_cast<uint32_t>(std::max(1024, mixFftSize / 4));
    if (w >= mixStep && static_cast<uint32_t>(w - lastMixFftWritePos) < mixStep)
        lastMixFftWritePos = w - mixStep;
    runWorkerIterationLocked();
}

bool Engine::consumeTrackedDelayUpdate(float& outDelayMs) noexcept
{
    if (atomTrackDirty.exchange(false, std::memory_order_acq_rel))
    {
        outDelayMs = atomPendingTrackMs.load(std::memory_order_relaxed);
        return true;
    }
    return false;
}

AnalysisSnapshot Engine::getSnapshot() const noexcept
{
    std::lock_guard<std::mutex> lock(snapshotMutex);
    return latestSnapshot;
}

void Engine::getSpectrograph(std::array<uint8_t, kSpectroHistory * kSpectroCols>& outGrid,
                             int& outWriteRow) const noexcept
{
    std::lock_guard<std::mutex> lock(snapshotMutex);
    outGrid = spectroGrid;
    outWriteRow = spectroWriteRow;
}

bool Engine::loadMicCalibrationFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;
    return setMicCalibrationText(file.getFileNameWithoutExtension(), file.loadFileAsString());
}

bool Engine::setMicCalibrationText(const juce::String& name, const juce::String& text)
{
    struct CalPt { double freq; double magDb; double phaseDeg; };
    std::vector<CalPt> pts;
    pts.reserve(256);

    juce::StringArray lines;
    lines.addLines(text);
    for (const auto& rawLine : lines)
    {
        auto line = rawLine.trim();
        if (line.isEmpty())
            continue;
        const auto c0 = line[0];
        if (c0 == '*' || c0 == '#' || c0 == ';' || c0 == '"' || c0 == '/')
            continue;

        juce::StringArray toks;
        toks.addTokens(line, " \t,;", "");
        toks.removeEmptyStrings();
        if (toks.size() < 2)
            continue;

        const double f = toks[0].getDoubleValue();
        const double m = toks[1].getDoubleValue();
        const double p = (toks.size() >= 3) ? toks[2].getDoubleValue() : 0.0;
        // Guard against text headers that convert to 0.0
        if (f < 1.0 || f > 100000.0 || !std::isfinite(f) || !std::isfinite(m) || !std::isfinite(p))
            continue;
        if (!toks[0].containsAnyOf("0123456789") || !toks[1].containsAnyOf("0123456789"))
            continue;

        pts.push_back({ f, std::clamp(m, -30.0, 30.0), std::clamp(p, -180.0, 180.0) });
    }

    if (pts.size() < 2)
        return false;

    std::sort(pts.begin(), pts.end(), [](const CalPt& a, const CalPt& b) { return a.freq < b.freq; });

    std::array<float, kNumFreqBins> newMag {};
    std::array<float, kNumFreqBins> newPh {};

    for (int i = 0; i < kNumFreqBins; ++i)
    {
        const double f = binToFreqHz(i);
        if (f <= pts.front().freq)
        {
            newMag[static_cast<size_t>(i)] = static_cast<float>(pts.front().magDb);
            newPh[static_cast<size_t>(i)]  = static_cast<float>(pts.front().phaseDeg);
            continue;
        }
        if (f >= pts.back().freq)
        {
            newMag[static_cast<size_t>(i)] = static_cast<float>(pts.back().magDb);
            newPh[static_cast<size_t>(i)]  = static_cast<float>(pts.back().phaseDeg);
            continue;
        }

        auto it = std::lower_bound(pts.begin(), pts.end(), f,
                                   [](const CalPt& pt, double val) { return pt.freq < val; });
        const auto& hi = *it;
        const auto& lo = *(it - 1);
        const double logLo = std::log2(std::max(1.0, lo.freq));
        const double logHi = std::log2(std::max(1.0, hi.freq));
        const double t = (logHi > logLo + 1.0e-9)
            ? std::clamp((std::log2(f) - logLo) / (logHi - logLo), 0.0, 1.0)
            : 0.0;

        newMag[static_cast<size_t>(i)] = static_cast<float>(lo.magDb + t * (hi.magDb - lo.magDb));
        // Shortest-arc phase interpolation across +/-180 deg wrap
        double dPh = hi.phaseDeg - lo.phaseDeg;
        while (dPh > 180.0)  dPh -= 360.0;
        while (dPh < -180.0) dPh += 360.0;
        double ph = lo.phaseDeg + t * dPh;
        while (ph > 180.0)  ph -= 360.0;
        while (ph < -180.0) ph += 360.0;
        newPh[static_cast<size_t>(i)] = static_cast<float>(ph);
    }

    {
        std::lock_guard<std::mutex> cLock(micCalMutex);
        micCalName     = name.isNotEmpty() ? name : "Mic Cal";
        micCalMagDb    = newMag;
        micCalPhaseDeg = newPh;
    }
    atomMicCalActive.store(true, std::memory_order_release);
    return true;
}

void Engine::clearMicCalibration()
{
    atomMicCalActive.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> cLock(micCalMutex);
    micCalName.clear();
    micCalMagDb.fill(0.0f);
    micCalPhaseDeg.fill(0.0f);
}

juce::String Engine::getMicCalibrationName() const
{
    std::lock_guard<std::mutex> cLock(micCalMutex);
    return micCalName;
}

std::unique_ptr<juce::XmlElement> Engine::saveMicCalibrationToXml() const
{
    if (!atomMicCalActive.load(std::memory_order_acquire))
        return nullptr;

    std::lock_guard<std::mutex> cLock(micCalMutex);
    auto el = std::make_unique<juce::XmlElement>("MIC_CAL");
    el->setAttribute("name", micCalName);

    juce::MemoryBlock mbMag(micCalMagDb.data(), sizeof(float) * micCalMagDb.size());
    juce::MemoryBlock mbPh(micCalPhaseDeg.data(), sizeof(float) * micCalPhaseDeg.size());
    el->setAttribute("magB64", mbMag.toBase64Encoding());
    el->setAttribute("phaseB64", mbPh.toBase64Encoding());
    return el;
}

bool Engine::loadMicCalibrationFromXml(const juce::XmlElement& xml)
{
    if (!xml.hasTagName("MIC_CAL"))
        return false;

    juce::MemoryBlock mbMag, mbPh;
    if (!mbMag.fromBase64Encoding(xml.getStringAttribute("magB64"))
        || !mbPh.fromBase64Encoding(xml.getStringAttribute("phaseB64")))
        return false;

    const size_t expectedBytes = sizeof(float) * static_cast<size_t>(kNumFreqBins);
    if (mbMag.getSize() != expectedBytes || mbPh.getSize() != expectedBytes)
        return false;

    {
        std::lock_guard<std::mutex> cLock(micCalMutex);
        micCalName = xml.getStringAttribute("name", "Mic Cal");
        std::memcpy(micCalMagDb.data(), mbMag.getData(), expectedBytes);
        std::memcpy(micCalPhaseDeg.data(), mbPh.getData(), expectedBytes);
    }
    atomMicCalActive.store(true, std::memory_order_release);
    return true;
}

bool Engine::computeSpatialAverage(const std::vector<const TraceSnapshot*>& inputs,
                                   bool complexVectorMode,
                                   TraceSnapshot& outAvg) noexcept
{
    if (inputs.empty())
        return false;

    outAvg = {};
    outAvg.active = true;
    outAvg.visible = true;
    outAvg.label = complexVectorMode ? "AVG-VEC" : "AVG-PWR";

    const double invN = 1.0 / static_cast<double>(inputs.size());
    for (int i = 0; i < kNumFreqBins; ++i)
    {
        const size_t si = static_cast<size_t>(i);
        double pwrMagSum = 0.0;
        double rtaPwrSum = 0.0;
        double cohSum = 0.0;
        std::complex<double> vecSum { 0.0, 0.0 };
        std::complex<double> unitPhSum { 0.0, 0.0 };

        for (const auto* tr : inputs)
        {
            const double lin = nbundle::dsp::dbToLin(static_cast<double>(tr->magDb[si]));
            const double rad = static_cast<double>(tr->phaseDeg[si]) * (nbundle::dsp::kPi / 180.0);
            const std::complex<double> u(std::cos(rad), std::sin(rad));
            pwrMagSum += lin * lin;
            vecSum    += lin * u;
            unitPhSum += u;
            const double rtaLin = nbundle::dsp::dbToLin(static_cast<double>(tr->rtaDb[si]));
            rtaPwrSum += rtaLin * rtaLin;
            cohSum    += static_cast<double>(tr->coherence[si]);
        }

        if (complexVectorMode)
        {
            const auto vMean = vecSum * invN;
            outAvg.magDb[si]    = std::clamp(static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-6, std::abs(vMean)))), -60.0f, 60.0f);
            outAvg.phaseDeg[si] = static_cast<float>(std::atan2(vMean.imag(), vMean.real()) * (180.0 / nbundle::dsp::kPi));
        }
        else
        {
            const double rmsMag = std::sqrt(std::max(1.0e-12, pwrMagSum * invN));
            outAvg.magDb[si]    = std::clamp(static_cast<float>(nbundle::dsp::linToDb(rmsMag)), -60.0f, 60.0f);
            outAvg.phaseDeg[si] = static_cast<float>(std::atan2(unitPhSum.imag(), unitPhSum.real()) * (180.0 / nbundle::dsp::kPi));
        }
        outAvg.coherence[si] = static_cast<float>(std::clamp(cohSum * invN, 0.0, 1.0));
        outAvg.rtaDb[si]     = static_cast<float>(10.0 * std::log10(std::max(1.0e-12, rtaPwrSum * invN)));
    }
    return true;
}

void Engine::buildTargetCurve(TargetCurve curve, std::array<float, kNumFreqBins>& outDb) noexcept
{
    outDb.fill(0.0f);
    if (curve == TargetCurve::None || curve == TargetCurve::Flat)
        return;

    for (int i = 0; i < kNumFreqBins; ++i)
    {
        const double f = binToFreqHz(i);
        const size_t si = static_cast<size_t>(i);
        if (curve == TargetCurve::LivePaTilt)
        {
            // Classic live PA house curve: +6 dB sub lift (30..100 Hz) tapering smoothly to -4 dB @ 16 kHz
            const double octFrom1k = std::log2(f / 1000.0);
            outDb[si] = static_cast<float>(std::clamp(-0.95 * octFrom1k, -5.0, 6.0));
        }
        else if (curve == TargetCurve::Harman)
        {
            // Harman in-room preference target: warm +4.5 dB low shelf below 150 Hz, gentle -0.8 dB/oct above 1 kHz
            double db = 0.0;
            if (f < 200.0)
                db = 4.5 * std::clamp(std::log2(200.0 / f) / std::log2(200.0 / 35.0), 0.0, 1.0);
            else if (f > 1000.0)
                db = -0.75 * std::log2(f / 1000.0);
            outDb[si] = static_cast<float>(std::clamp(db, -4.5, 5.0));
        }
    }
}

juce::String Engine::exportSplLogCsv() const
{
    const auto snap = getSnapshot();
    juce::String csv;
    csv.preallocateBytes(4096);
    csv << "# nRASS SPL Compliance Log (4 Hz / 0.25 s stride)\n";
    csv << "# LAeq_1m=" << juce::String(snap.splLeqA1m, 2)
        << " dBA, LAeq_15m=" << juce::String(snap.splLeqA15m, 2)
        << " dBA, AlarmThresh=" << juce::String(snap.splAlarmThresholdDb, 1)
        << " dBA, AlarmExposureSec=" << juce::String(snap.splAlarmExposureSec, 2) << "\n";
    csv << "Time_Sec,SPL_Fast_dBA,SPL_Fast_dBC,SPL_LAeq_dBA\n";
    for (int i = 0; i < kSplHistoryPts; ++i)
    {
        const size_t si = static_cast<size_t>(i);
        csv << juce::String(static_cast<double>(i) * 0.25, 2) << ","
            << juce::String(snap.splHistA[si], 2) << ","
            << juce::String(snap.splHistC[si], 2) << ","
            << juce::String(snap.splHistLeq[si], 2) << "\n";
    }
    return csv;
}
} // namespace NRass

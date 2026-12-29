#include "NTapeProcessor.h"
#include <algorithm>
#include <cmath>

namespace NTape
{
using namespace nbundle::dsp;

//==============================================================================
// VintageSpaceFdn (4-Line Hadamard Orthonormal FDN + Input Diffuser)
//==============================================================================
void NTapeProcessor::VintageSpaceFdn::prepare(double sampleRate)
{
    sr = std::max(8000.0, sampleRate);
    const double scale = sr / 48000.0;

    // Mutually-prime vintage spring/plate lengths (~23.1, 31.7, 41.3, 53.9 ms at 48 kHz)
    constexpr std::array<int, kLines> baseLens { 1109, 1523, 1987, 2591 };
    for (int i = 0; i < kLines; ++i)
    {
        lengths[static_cast<size_t>(i)] = std::max(64, static_cast<int>(std::round(baseLens[static_cast<size_t>(i)] * scale)));
        lines[static_cast<size_t>(i)].assign(static_cast<size_t>(lengths[static_cast<size_t>(i)]), 0.0);
        ptrs[static_cast<size_t>(i)] = 0;
    }

    constexpr std::array<int, 2> baseAp { 317, 353 };
    for (int ch = 0; ch < 2; ++ch)
    {
        apLen[static_cast<size_t>(ch)] = std::max(32, static_cast<int>(std::round(baseAp[static_cast<size_t>(ch)] * scale)));
        apBuf[static_cast<size_t>(ch)].assign(static_cast<size_t>(apLen[static_cast<size_t>(ch)]), 0.0);
        apPtr[static_cast<size_t>(ch)] = 0;
    }

    dampCoeff = 1.0 - std::exp(-kTwoPi * 4600.0 / sr);
    hpCoeff   = std::exp(-kTwoPi * 165.0 / sr);
    reset();
}

void NTapeProcessor::VintageSpaceFdn::reset() noexcept
{
    for (int i = 0; i < kLines; ++i)
    {
        std::fill(lines[static_cast<size_t>(i)].begin(), lines[static_cast<size_t>(i)].end(), 0.0);
        ptrs[static_cast<size_t>(i)] = 0;
        lpStates[static_cast<size_t>(i)] = 0.0;
        hpStates[static_cast<size_t>(i)] = 0.0;
        prevIn[static_cast<size_t>(i)] = 0.0;
    }
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill(apBuf[static_cast<size_t>(ch)].begin(), apBuf[static_cast<size_t>(ch)].end(), 0.0);
        apPtr[static_cast<size_t>(ch)] = 0;
    }
}

void NTapeProcessor::VintageSpaceFdn::updateDecay(double decaySec) noexcept
{
    const double safeDecay = std::clamp(decaySec, 0.1, 3.0);
    for (int i = 0; i < kLines; ++i)
    {
        const size_t ui = static_cast<size_t>(i);
        const double delaySec = static_cast<double>(lengths[ui]) / sr;
        fbGains[ui] = std::min(0.982, std::pow(10.0, -3.0 * delaySec / safeDecay));
    }
}

void NTapeProcessor::VintageSpaceFdn::process(double inL, double inR, double& outL, double& outR) noexcept
{
    // Input allpass diffusion for lush vintage spring/plate density
    double diff[2] { inL, inR };
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& buf = apBuf[static_cast<size_t>(ch)];
        int& p = apPtr[static_cast<size_t>(ch)];
        const double delayed = buf[static_cast<size_t>(p)];
        const double g = 0.52;
        const double v = diff[ch] - g * delayed;
        buf[static_cast<size_t>(p)] = v;
        diff[ch] = delayed + g * v;
        if (++p >= apLen[static_cast<size_t>(ch)])
            p = 0;
    }

    // Read 4 delay lines + apply HF damping & LF cleanup
    double y[kLines];
    for (int i = 0; i < kLines; ++i)
    {
        const size_t ui = static_cast<size_t>(i);
        const double raw = lines[ui][static_cast<size_t>(ptrs[ui])];

        // 1-pole LP damping
        lpStates[ui] += dampCoeff * (raw - lpStates[ui]);
        // 1-pole HP cleanup (~165 Hz)
        const double hp = lpStates[ui] - prevIn[ui] + hpCoeff * hpStates[ui];
        prevIn[ui] = lpStates[ui];
        hpStates[ui] = hp;

        y[i] = hp * fbGains[ui];
    }

    // Orthonormal 4x4 Hadamard feedback matrix (0.5 * H4)
    const double h0 = 0.5 * ( y[0] + y[1] + y[2] + y[3]);
    const double h1 = 0.5 * ( y[0] - y[1] + y[2] - y[3]);
    const double h2 = 0.5 * ( y[0] + y[1] - y[2] - y[3]);
    const double h3 = 0.5 * ( y[0] - y[1] - y[2] + y[3]);

    const double inMono = 0.5 * (diff[0] + diff[1]);
    const double inSide = 0.5 * (diff[0] - diff[1]);

    const double w[kLines] {
        h0 + 0.55 * (inMono + inSide),
        h1 + 0.55 * (inMono - inSide),
        h2 - 0.45 * (inMono - inSide),
        h3 + 0.45 * (inMono + inSide)
    };

    for (int i = 0; i < kLines; ++i)
    {
        const size_t ui = static_cast<size_t>(i);
        lines[ui][static_cast<size_t>(ptrs[ui])] = w[i];
        if (++ptrs[ui] >= lengths[ui])
            ptrs[ui] = 0;
    }

    // Decorrelated stereo taps
    outL = 0.55 * (y[0] + y[2]) + 0.20 * (y[1] - y[3]);
    outR = 0.55 * (y[1] + y[3]) + 0.20 * (y[2] - y[0]);
}

//==============================================================================
// NTapeProcessor
//==============================================================================
NTapeProcessor::NTapeProcessor()
{
    for (int i = 0; i < kScopeSize; ++i)
    {
        scopeWave[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        scopeWobble[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
    }
}

void NTapeProcessor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    pPower.bind(apvts,        params::kPower,       1.0f);
    pMagnitude.bind(apvts,    params::kMagnitude, 100.0f);
    pInputDb.bind(apvts,      params::kInputDb,     0.0f);
    pOutputDb.bind(apvts,     params::kOutputDb,    0.0f);
    pMix.bind(apvts,          params::kMix,       100.0f);
    pAutoGain.bind(apvts,     params::kAutoGain,    1.0f);

    pNoiseOn.bind(apvts,      params::kNoiseOn,     1.0f);
    pNoiseType.bind(apvts,    params::kNoiseType,   0.0f);
    pNoiseLevel.bind(apvts,   params::kNoiseLevel, 30.0f);
    pNoiseFollow.bind(apvts,  params::kNoiseFollow,65.0f);
    pNoiseTone.bind(apvts,    params::kNoiseTone,   0.0f);

    pWobbleOn.bind(apvts,     params::kWobbleOn,    1.0f);
    pWowDepth.bind(apvts,     params::kWowDepth,   32.0f);
    pWowRate.bind(apvts,      params::kWowRate,     0.65f);
    pFlutterDepth.bind(apvts, params::kFlutterDepth,20.0f);
    pFlutterRate.bind(apvts,  params::kFlutterRate, 9.5f);
    pWobbleStereo.bind(apvts, params::kWobbleStereo,35.0f);

    pSatOn.bind(apvts,        params::kSatOn,       1.0f);
    pSatModel.bind(apvts,     params::kSatModel,    0.0f);
    pSatDrive.bind(apvts,     params::kSatDrive,   36.0f);
    pSatBias.bind(apvts,      params::kSatBias,    12.0f);
    pSatFocus.bind(apvts,     params::kSatFocus,   45.0f);

    pDigitalOn.bind(apvts,    params::kDigitalOn,   0.0f);
    pBitDepth.bind(apvts,     params::kBitDepth,   12.0f);
    pSrReduce.bind(apvts,     params::kSrReduce, 22000.0f);
    pCrushSmooth.bind(apvts,  params::kCrushSmooth,25.0f);

    pMagOn.bind(apvts,        params::kMagOn,       1.0f);
    pWear.bind(apvts,         params::kWear,       24.0f);
    pDropouts.bind(apvts,     params::kDropouts,   18.0f);
    pStereoWear.bind(apvts,   params::kStereoWear, 45.0f);

    pSpaceOn.bind(apvts,      params::kSpaceOn,     1.0f);
    pSpaceDecay.bind(apvts,   params::kSpaceDecay,  0.75f);
    pSpaceMix.bind(apvts,     params::kSpaceMix,   18.0f);
    pToneHpf.bind(apvts,      params::kToneHpf,    35.0f);
    pToneLpf.bind(apvts,      params::kToneLpf, 14500.0f);
    pWidth.bind(apvts,        params::kWidth,     100.0f);
}

void NTapeProcessor::prepare(double sampleRate, int maxBlockSize)
{
    sr = std::max(8000.0, sampleRate);
    preparedMaxBlock = std::max(32, maxBlockSize);

    // 2x linear-phase equiripple halfband oversampler for ultra-clean ADAA tape saturation
    oversampling = std::make_unique<juce::dsp::Oversampling<float>>(
        2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, false);
    oversampling->initProcessing(static_cast<size_t>(preparedMaxBlock));

    const float rawLat = oversampling->getLatencyInSamples();
    const int intLat = std::max(0, static_cast<int>(std::floor(rawLat + 0.001f)));
    const float frac = rawLat - static_cast<float>(intLat);
    needsHalfSampleDryAlign = (frac > 0.25f && frac < 0.75f);
    reportedLatencySamples = std::max(0, static_cast<int>(std::lround(rawLat)));

    wetScratch.setSize(2, preparedMaxBlock, false, true, true);
    wobbleTraceScratch.assign(static_cast<size_t>(preparedMaxBlock), 0.0f);
    dryDelayLen = std::max(1, intLat + 1);
    dryDelayBuf.setSize(2, dryDelayLen, false, true, true);
    dryDelayWrite = 0;

    const int maxWobbleSamples = static_cast<int>(std::ceil(sr * 0.040)) + 64;
    const int maxBrakeSamples  = static_cast<int>(std::ceil(sr * 2.15)) + 64;
    for (int ch = 0; ch < 2; ++ch)
    {
        wobbleDelay[static_cast<size_t>(ch)].prepare(maxWobbleSamples);
        brakeDelay[static_cast<size_t>(ch)].prepare(maxBrakeSamples);
        satDcBlock[static_cast<size_t>(ch)].prepare(sr * 2.0, 5.0);
    }

    noiseEnvAtt = 1.0 - std::exp(-1.0 / (sr * 0.004));  // 4 ms attack
    noiseEnvRel = 1.0 - std::exp(-1.0 / (sr * 0.085));  // 85 ms release

    spaceFdn.prepare(sr);
    reset();
}

void NTapeProcessor::reset() noexcept
{
    if (oversampling)
        oversampling->reset();
    wetScratch.clear();
    dryDelayBuf.clear();
    dryDelayWrite = 0;

    noiseRng[0].seed(0x51a7f3c91d42b8e1ULL);
    noiseRng[1].seed(0xa83c92e57b104f63ULL);
    wobbleRng[0].seed(0x1f2e3d4c5b6a7988ULL);
    wobbleRng[1].seed(0x88796a5b4c3d2e1fULL);
    magRng[0].seed(0x3141592653589793ULL);
    magRng[1].seed(0x2718281828459045ULL);
    ditherRng.seed(0xcafebabe12345678ULL);

    humPhase = 0.0;
    radioFadeEnv = 0.75;
    noiseFollowEnv = 0.0;
    wowPhase1 = 0.0;
    wowPhase2 = 0.31;
    flutterPhase1 = 0.0;
    flutterPhase2 = 0.73;
    smoothWobbleBase = 0.0;
    brakeSpeed = 1.0;
    brakeReadOffset = 0.0;
    smoothAzimuthMs = 0.0;

    for (int ch = 0; ch < 2; ++ch)
    {
        const size_t c = static_cast<size_t>(ch);
        dryHalfSampleDelay[c].reset();
        noisePink[c].reset();
        noiseLowShelf[c].reset();
        noiseHighShelf[c].reset();
        noiseBandFilter[c].reset();
        crackleEnv[c] = 0.0;
        crackleVal[c] = 0.0;

        wobbleDelay[c].reset();
        brakeDelay[c].reset();
        wowDriftLp1[c] = 0.0;
        wowDriftLp2[c] = 0.0;
        flutterDriftLp[c] = 0.0;

        satHeadBump[c].reset();
        satPreShelf[c].reset();
        satPostLp[c].reset();
        satAdaa1[c].reset();
        satAdaa2[c].reset();
        satDcBlock[c].reset();

        srHoldPhase[c] = 0.0;
        srHeldSample[c] = 0.0;
        crushSmoothLp[c].reset();

        wearDrift1[c] = 0.0;
        wearDrift2[c] = 0.0;
        dropoutTarget[c] = 0.0;
        dropoutEnv[c] = 0.0;
        dropoutHoldSamples[c] = 0;
        magWearFilter[c].reset();

        toneHpfFilter[c].reset();
        toneLpfFilter[c].reset();
    }

    spaceFdn.reset();

    smoothMag = static_cast<double>(pMagnitude.load()) * 0.01;
    smoothMix = static_cast<double>(pMix.load()) * 0.01;
    smoothPower = pPower.loadBool() ? 1.0 : 0.0;
    smoothInGain = dbToLin(static_cast<double>(pInputDb.load()));
    smoothOutGain = dbToLin(static_cast<double>(pOutputDb.load()));
    smoothAutoGain = 1.0;
    rmsInAcc = 0.0;
    rmsWetAcc = 0.0;
    scopeDecimCounter = 0;
    wobbleDecimCounter = 0;
}

void NTapeProcessor::process(juce::AudioBuffer<float>& buffer)
{
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() <= 0)
        return;

    // Safely chunk oversized DAW buffers to preparedMaxBlock
    int offset = 0;
    while (offset < numSamples)
    {
        const int chunk = std::min(preparedMaxBlock, numSamples - offset);
        processChunk(buffer, offset, chunk);
        offset += chunk;
    }
}

void NTapeProcessor::processChunk(juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
{
    const int numCh = buffer.getNumChannels();
    const bool isStereoOut = (numCh >= 2);
    float* outPtrL = buffer.getWritePointer(0) + startSample;
    float* outPtrR = isStereoOut ? (buffer.getWritePointer(1) + startSample) : nullptr;

    // Read atomic parameters once per chunk
    const bool   powerOn      = pPower.loadBool();
    const double targetMag    = std::clamp(static_cast<double>(pMagnitude.load()) * 0.01, 0.0, 1.0);
    const double targetInGain = dbToLin(static_cast<double>(pInputDb.load()));
    const double targetOutGain= dbToLin(static_cast<double>(pOutputDb.load()));
    const double targetMix    = std::clamp(static_cast<double>(pMix.load()) * 0.01, 0.0, 1.0);
    const bool   autoGainOn   = pAutoGain.loadBool();

    const bool   noiseOn      = pNoiseOn.loadBool();
    const int    noiseType    = std::clamp(pNoiseType.loadInt(), 0, params::kNoiseTypeCount - 1);
    const double noiseLevel   = std::clamp(static_cast<double>(pNoiseLevel.load()) * 0.01, 0.0, 1.0);
    const double noiseFollow  = std::clamp(static_cast<double>(pNoiseFollow.load()) * 0.01, 0.0, 1.0);
    const double noiseTone    = std::clamp(static_cast<double>(pNoiseTone.load()) * 0.01, -1.0, 1.0);

    const bool   wobbleOn     = pWobbleOn.loadBool();
    const double wowDepth     = std::clamp(static_cast<double>(pWowDepth.load()) * 0.01, 0.0, 1.0);
    const double wowRate      = std::clamp(static_cast<double>(pWowRate.load()), 0.1, 4.0);
    const double flutterDepth = std::clamp(static_cast<double>(pFlutterDepth.load()) * 0.01, 0.0, 1.0);
    const double flutterRate  = std::clamp(static_cast<double>(pFlutterRate.load()), 4.0, 24.0);
    const double wobbleStereo = std::clamp(static_cast<double>(pWobbleStereo.load()) * 0.01, 0.0, 1.0);

    const bool   satOn        = pSatOn.loadBool();
    const int    satModel     = std::clamp(pSatModel.loadInt(), 0, params::kSatModelCount - 1);
    const double satDrive     = std::clamp(static_cast<double>(pSatDrive.load()) * 0.01, 0.0, 1.0);
    const double satBias      = std::clamp(static_cast<double>(pSatBias.load()) * 0.01, -1.0, 1.0);
    const double satFocus     = std::clamp(static_cast<double>(pSatFocus.load()) * 0.01, 0.0, 1.0);

    const bool   digitalOn    = pDigitalOn.loadBool();
    const double bitDepth     = std::clamp(static_cast<double>(pBitDepth.load()), 4.0, 24.0);
    const double srReduce     = std::clamp(static_cast<double>(pSrReduce.load()), 1000.0, 48000.0);
    const double crushSmooth  = std::clamp(static_cast<double>(pCrushSmooth.load()) * 0.01, 0.0, 1.0);

    const bool   magOn        = pMagOn.loadBool();
    const double wearAmt      = std::clamp(static_cast<double>(pWear.load()) * 0.01, 0.0, 1.0);
    const double dropoutsAmt  = std::clamp(static_cast<double>(pDropouts.load()) * 0.01, 0.0, 1.0);
    const double stereoWear   = std::clamp(static_cast<double>(pStereoWear.load()) * 0.01, 0.0, 1.0);

    const bool   spaceOn      = pSpaceOn.loadBool();
    const double spaceDecay   = std::clamp(static_cast<double>(pSpaceDecay.load()), 0.1, 3.0);
    const double spaceMix     = std::clamp(static_cast<double>(pSpaceMix.load()) * 0.01, 0.0, 1.0);
    const double toneHpf      = std::clamp(static_cast<double>(pToneHpf.load()), 20.0, 2000.0);
    const double toneLpf      = std::clamp(static_cast<double>(pToneLpf.load()), 1000.0, 20000.0);
    const double widthParam   = std::clamp(static_cast<double>(pWidth.load()) * 0.01, 0.0, 2.0);

    const double paramSlew = 1.0 - std::exp(-1.0 / (sr * 0.015)); // 15 ms click-free smoothing

    // Update noise tone filters once per chunk
    {
        const double lowDb  = -noiseTone * 8.0;
        const double highDb =  noiseTone * 9.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            const size_t c = static_cast<size_t>(ch);
            noiseLowShelf[c].setShelf(sr, 280.0, 0.707, lowDb, false);
            noiseHighShelf[c].setShelf(sr, 3800.0, 0.707, highDb, true);
            if (noiseType == 4) // Radio Static bandpass
                noiseBandFilter[c].setBandpass(sr, 2100.0, 0.75);
            else if (noiseType == 1) // Cassette hiss upper shelf focus
                noiseBandFilter[c].setHighpass(sr, 650.0, 0.65);
            else if (noiseType == 2) // 15IPS tape warm floor
                noiseBandFilter[c].setLowpass(sr, 11500.0, 0.707);
            else
                noiseBandFilter[c].setUnity();
        }
    }

    // Effective magnitude-scaled saturation parameters (evaluated at 2x SR)
    const double effMagApprox = targetMag;
    const double effSatDrive  = satOn ? (satDrive * effMagApprox) : 0.0;
    const double effSatBias   = satOn ? (satBias * effMagApprox) : 0.0;
    const double effSatFocus  = satOn ? (satFocus * effMagApprox) : 0.0;

    // Configure 2x oversampled saturation filters
    double headBumpHz = 75.0;
    double headBumpDb = 0.0;
    double preShelfDb = 0.0;
    double postLpHz   = sr * 0.92;
    {
        const double sr2 = sr * 2.0;
        switch (satModel)
        {
            case 0: // REEL 15IPS
                headBumpHz = 72.0;
                headBumpDb = effSatDrive * (1.2 + 2.2 * effSatFocus);
                preShelfDb = effSatDrive * (2.5 * effSatFocus);
                postLpHz   = std::clamp(22000.0 - effSatDrive * 5500.0, 7500.0, sr * 0.48);
                break;
            case 1: // CASSETTE
                headBumpHz = 94.0;
                headBumpDb = effSatDrive * (1.4 + 2.4 * effSatFocus);
                preShelfDb = effSatDrive * (3.5 * effSatFocus);
                postLpHz   = std::clamp(16500.0 - effSatDrive * 6500.0, 5200.0, sr * 0.48);
                break;
            case 2: // TUBE PRE
                headBumpHz = 108.0;
                headBumpDb = effSatDrive * (1.0 + 1.8 * effSatFocus);
                preShelfDb = effSatDrive * (1.8 * effSatFocus);
                postLpHz   = std::clamp(21000.0 - effSatDrive * 3800.0, 8000.0, sr * 0.48);
                break;
            case 3: // CRUNCH
                headBumpHz = 135.0;
                headBumpDb = effSatDrive * (0.8 + 1.6 * effSatFocus);
                preShelfDb = effSatDrive * (4.2 * effSatFocus);
                postLpHz   = std::clamp(15000.0 - effSatDrive * 5000.0, 5000.0, sr * 0.48);
                break;
            case 4: // OVERDRIVE
            default:
                headBumpHz = 120.0;
                headBumpDb = effSatDrive * (1.2 + 2.0 * effSatFocus);
                preShelfDb = effSatDrive * (5.0 * effSatFocus);
                postLpHz   = std::clamp(14000.0 - effSatDrive * 5800.0, 4200.0, sr * 0.48);
                break;
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            const size_t c = static_cast<size_t>(ch);
            satHeadBump[c].setPeak(sr2, headBumpHz, 1.05, headBumpDb);
            satPreShelf[c].setShelf(sr2, 2600.0, 0.707, preShelfDb, true);
            satPostLp[c].setLowpass(sr2, postLpHz, 0.68);
        }
    }

    cachedToneHpf.store(static_cast<float>(toneHpf), std::memory_order_relaxed);
    cachedToneLpf.store(static_cast<float>(toneLpf), std::memory_order_relaxed);
    cachedMagnitude.store(static_cast<float>(targetMag), std::memory_order_relaxed);
    cachedHeadBumpDb.store(static_cast<float>(headBumpDb), std::memory_order_relaxed);
    cachedHeadBumpHz.store(static_cast<float>(headBumpHz), std::memory_order_relaxed);

    // Digital crush anti-alias post smoothing filter
    const double effTargetSr = sr + (std::min(sr, srReduce) - sr) * effMagApprox;
    const double smoothLpCutoff = std::clamp(
        effTargetSr * (0.48 - 0.28 * crushSmooth),
        600.0, sr * 0.46);
    for (int ch = 0; ch < 2; ++ch)
        crushSmoothLp[static_cast<size_t>(ch)].setLowpass(sr, smoothLpCutoff, 0.72);

    // Tone HPF/LPF filters (sweep open toward 10 Hz / Nyquist as magnitude approaches 0)
    const double effHpfHz = std::exp(std::log(10.0) + (std::log(toneHpf) - std::log(10.0)) * effMagApprox);
    const double maxLpfHz = std::min(21000.0, sr * 0.47);
    const double effLpfHz = std::exp(std::log(maxLpfHz) + (std::log(std::min(toneLpf, maxLpfHz)) - std::log(maxLpfHz)) * effMagApprox);
    const bool hpfActive = (effMagApprox > 0.005) && (toneHpf > 20.5);
    const bool lpfActive = (effMagApprox > 0.005) && (toneLpf < 19950.0);
    for (int ch = 0; ch < 2; ++ch)
    {
        const size_t c = static_cast<size_t>(ch);
        toneHpfFilter[c].setHighpass(sr, effHpfHz, 0.70710678);
        toneLpfFilter[c].setLowpass(sr, effLpfHz, 0.70710678);
    }

    // Track peak input meters and populate wetScratch + PDC-aligned dryDelayBuf
    float peakInL = 0.0f;
    float peakInR = 0.0f;
    float* wetL = wetScratch.getWritePointer(0);
    float* wetR = wetScratch.getWritePointer(1);
    float* dryDelL = dryDelayBuf.getWritePointer(0);
    float* dryDelR = dryDelayBuf.getWritePointer(1);

    // Wobble filter coefficients & quadrature phasor increments (exact sin/cos with zero per-sample trig)
    const double wowDriftCoeff = 1.0 - std::exp(-kTwoPi * (0.42 * wowRate) / sr);
    const double flutDriftCoeff = 1.0 - std::exp(-kTwoPi * (0.65 * flutterRate) / sr);
    const double baseDelaySlew = 1.0 - std::exp(-1.0 / (sr * 0.030));
    const double crackleDecay = std::exp(-1.0 / (sr * 0.00055));
    const double radioFadeCoeff = 1.0 - std::exp(-1.0 / (sr * 0.04));

    const double dwWow1 = kTwoPi * wowRate / sr;
    const double dwWow2 = kTwoPi * (wowRate * 1.6180339887) / sr;
    const double dwFlt1 = kTwoPi * flutterRate / sr;
    const double dwFlt2 = kTwoPi * (flutterRate * 1.4142135623) / sr;
    const double dwHum  = kTwoPi * 60.0 / sr;

    double cW1 = std::cos(wowPhase1), sW1 = std::sin(wowPhase1);
    double cW2 = std::cos(wowPhase2), sW2 = std::sin(wowPhase2);
    double cF1 = std::cos(flutterPhase1), sF1 = std::sin(flutterPhase1);
    double cF2 = std::cos(flutterPhase2), sF2 = std::sin(flutterPhase2);
    double cH  = std::cos(humPhase),  sH  = std::sin(humPhase);

    const double dcW1 = std::cos(dwWow1), dsW1 = std::sin(dwWow1);
    const double dcW2 = std::cos(dwWow2), dsW2 = std::sin(dwWow2);
    const double dcF1 = std::cos(dwFlt1), dsF1 = std::sin(dwFlt1);
    const double dcF2 = std::cos(dwFlt2), dsF2 = std::sin(dwFlt2);
    const double dcH  = std::cos(dwHum),  dsH  = std::sin(dwHum);

    const double stereoPhaseOff = wobbleStereo * 1.85;
    const double cSt1 = std::cos(stereoPhaseOff),        sSt1 = std::sin(stereoPhaseOff);
    const double cSt2 = std::cos(-stereoPhaseOff * 0.7), sSt2 = std::sin(-stereoPhaseOff * 0.7);
    const double cSt3 = std::cos(stereoPhaseOff * 1.2),  sSt3 = std::sin(stereoPhaseOff * 1.2);
    const double cSt4 = std::cos(stereoPhaseOff * 0.6),  sSt4 = std::sin(stereoPhaseOff * 0.6);

    float blockMaxCrackle = 0.0f;
    float blockLastWobble = 0.0f;
    float blockLastCents = 0.0f;

    const bool   brakeOn      = tapeBrakeActive.load(std::memory_order_relaxed);
    const double brakeSec     = std::clamp(static_cast<double>(brakeTimeMs.load(std::memory_order_relaxed)) * 0.001, 0.05, 2.0);
    const double brakeStep    = 1.0 / (brakeSec * sr);
    const double maxBrakeDel  = static_cast<double>(brakeDelay[0].mask - 16);
    const double targetAzMs   = std::clamp(static_cast<double>(azimuthSkewMs.load(std::memory_order_relaxed)), -0.5, 0.5);

    // -------------------------------------------------------------------------
    // STAGE 1 & 2 (Pre-OS): Input Gain + Noise/Vinyl + Wobble (Wow & Flutter)
    // -------------------------------------------------------------------------
    for (int i = 0; i < numSamples; ++i)
    {
        const double rawL = static_cast<double>(outPtrL[i]);
        const double rawR = isStereoOut ? static_cast<double>(outPtrR[i]) : rawL;

        peakInL = std::max(peakInL, static_cast<float>(std::abs(rawL)));
        peakInR = std::max(peakInR, static_cast<float>(std::abs(rawR)));

        smoothInGain += paramSlew * (targetInGain - smoothInGain);
        smoothMag    += paramSlew * (targetMag - smoothMag);

        double xL = rawL * smoothInGain;
        double xR = rawR * smoothInGain;

        // Envelope follower for Noise FOLLOW (tracks input before noise is added)
        const double absIn = std::max(std::abs(xL), std::abs(xR));
        const double envCoeff = (absIn > noiseFollowEnv) ? noiseEnvAtt : noiseEnvRel;
        noiseFollowEnv += envCoeff * (absIn - noiseFollowEnv);

        // 1. NOISE & VINYL
        const double effNoiseAmt = noiseOn ? (noiseLevel * smoothMag) : 0.0;
        if (effNoiseAmt > 1.0e-5)
        {
            const double envNorm = std::clamp((noiseFollowEnv - 0.0012) / 0.045, 0.0, 1.0);
            const double envShaped = std::sqrt(envNorm);
            const double followGain = (1.0 - noiseFollow) + noiseFollow * envShaped;

            double humWave = 0.0;
            double hum3rd = 0.0;
            if (noiseType == 2 || noiseType == 3)
            {
                const double ncH = cH * dcH - sH * dsH;
                const double nsH = sH * dcH + cH * dsH;
                cH = ncH; sH = nsH;
                const double sin2 = 2.0 * sH * cH;
                const double sin3 = sH * (3.0 - 4.0 * sH * sH);
                hum3rd = sin3;
                humWave = 0.55 * sH + 0.30 * sin2 + 0.15 * sin3;
            }

            if (noiseType == 4)
            {
                const double targetFade = 0.55 + 0.45 * noiseRng[0].nextUni01();
                radioFadeEnv += radioFadeCoeff * (targetFade - radioFadeEnv);
            }

            const double noiseLevelScale = (effNoiseAmt * effNoiseAmt * 0.75 + effNoiseAmt * 0.35) * followGain;
            double nCh[2] { 0.0, 0.0 };
            for (int ch = 0; ch < 2; ++ch)
            {
                const size_t c = static_cast<size_t>(ch);
                const double w = noiseRng[c].nextBipolar();
                const double pk = noisePink[c].process(w);
                double n = 0.0;

                switch (noiseType)
                {
                    case 0: // VINYL CRACKLE (surface floor + stochastic dust pops)
                    {
                        const double popProb = (14.0 + 36.0 * effNoiseAmt) / sr;
                        if (noiseRng[c].nextUni01() < popProb)
                        {
                            const double u = noiseRng[c].nextUni01();
                            const double amp = 0.30 + 0.70 * u * u;
                            crackleEnv[c] = std::max(crackleEnv[c], amp);
                            crackleVal[c] = (noiseRng[c].nextUni01() < 0.5 ? 1.0 : -1.0) * amp;
                            blockMaxCrackle = std::max(blockMaxCrackle, static_cast<float>(amp));
                        }
                        crackleEnv[c] *= crackleDecay;
                        const double pop = crackleVal[c] * crackleEnv[c] * (0.45 + 0.55 * w);
                        n = 0.032 * pk + 0.010 * w + 0.16 * pop;
                        break;
                    }
                    case 1: // CASSETTE HISS
                    {
                        const double hiss = noiseBandFilter[c].process(w);
                        n = 0.042 * pk + 0.055 * hiss;
                        break;
                    }
                    case 2: // TAPE 15IPS
                    {
                        const double warm = noiseBandFilter[c].process(0.65 * pk + 0.35 * w);
                        n = 0.036 * warm + 0.004 * hum3rd;
                        break;
                    }
                    case 3: // VHS HUM
                    {
                        const double tickProb = 6.0 / sr;
                        if (noiseRng[c].nextUni01() < tickProb)
                        {
                            crackleEnv[c] = 0.35;
                            crackleVal[c] = noiseRng[c].nextBipolar() * 0.4;
                            blockMaxCrackle = std::max(blockMaxCrackle, 0.35f);
                        }
                        crackleEnv[c] *= crackleDecay;
                        n = 0.035 * pk + 0.025 * w + 0.028 * humWave + 0.06 * crackleVal[c] * crackleEnv[c];
                        break;
                    }
                    case 4: // RADIO STATIC
                    default:
                    {
                        const double bp = noiseBandFilter[c].process(w);
                        const double spkProb = 28.0 / sr;
                        if (noiseRng[c].nextUni01() < spkProb)
                        {
                            crackleEnv[c] = 0.55;
                            crackleVal[c] = noiseRng[c].nextBipolar();
                            blockMaxCrackle = std::max(blockMaxCrackle, 0.5f);
                        }
                        crackleEnv[c] *= crackleDecay;
                        n = (0.090 * bp + 0.08 * crackleVal[c] * crackleEnv[c]) * radioFadeEnv;
                        break;
                    }
                }

                n = noiseHighShelf[c].process(noiseLowShelf[c].process(n));
                nCh[ch] = n * noiseLevelScale;
            }

            xL += nCh[0];
            xR += nCh[1];
        }

        // 2. WOBBLE — ORGANIC WOW & FLUTTER (4-pt Cubic Hermite Delay)
        const double effWow  = wobbleOn ? (wowDepth * smoothMag) : 0.0;
        const double effFlut = wobbleOn ? (flutterDepth * smoothMag) : 0.0;
        const bool wobbleActive = (effWow > 1.0e-4) || (effFlut > 1.0e-4);

        const double wowAmpSamples  = effWow  * 0.0065 * sr; // up to +/-6.5 ms wow excursion
        const double flutAmpSamples = effFlut * 0.0011 * sr; // up to +/-1.1 ms flutter excursion
        const double targetBaseDelay = wobbleActive ? (wowAmpSamples + flutAmpSamples + 3.0) : 0.0;
        smoothWobbleBase += baseDelaySlew * (targetBaseDelay - smoothWobbleBase);

        wobbleDelay[0].push(xL);
        wobbleDelay[1].push(xR);

        if (smoothWobbleBase > 0.05)
        {
            // Advance coupled quadrature oscillators
            {
                const double nC = cW1 * dcW1 - sW1 * dsW1; sW1 = sW1 * dcW1 + cW1 * dsW1; cW1 = nC;
            }
            {
                const double nC = cW2 * dcW2 - sW2 * dsW2; sW2 = sW2 * dcW2 + cW2 * dsW2; cW2 = nC;
            }
            {
                const double nC = cF1 * dcF1 - sF1 * dsF1; sF1 = sF1 * dcF1 + cF1 * dsF1; cF1 = nC;
            }
            {
                const double nC = cF2 * dcF2 - sF2 * dsF2; sF2 = sF2 * dcF2 + cF2 * dsF2; cF2 = nC;
            }

            for (int ch = 0; ch < 2; ++ch)
            {
                const size_t c = static_cast<size_t>(ch);
                const double w1 = wobbleRng[c].nextBipolar();
                wowDriftLp1[c] += wowDriftCoeff * (w1 - wowDriftLp1[c]);
                wowDriftLp2[c] += wowDriftCoeff * (wowDriftLp1[c] - wowDriftLp2[c]);
                flutterDriftLp[c] += flutDriftCoeff * (wobbleRng[c].nextBipolar() - flutterDriftLp[c]);
            }

            const double sW1R = sW1 * cSt1 + cW1 * sSt1;
            const double sW2R = sW2 * cSt2 + cW2 * sSt2;
            const double sF1R = sF1 * cSt3 + cF1 * sSt3;
            const double sF2R = sF2 * cSt4 + cF2 * sSt4;

            const double wowOscL  = 0.56 * sW1 + 0.24 * sW2
                                  + 0.20 * std::clamp(wowDriftLp2[0] * 3.8, -1.0, 1.0);
            const double wowOscR  = 0.56 * sW1R + 0.24 * sW2R
                                  + 0.20 * std::clamp(((1.0 - wobbleStereo) * wowDriftLp2[0] + wobbleStereo * wowDriftLp2[1]) * 3.8, -1.0, 1.0);

            const double flutOscL = 0.62 * sF1 + 0.23 * sF2
                                  + 0.15 * std::clamp(flutterDriftLp[0] * 2.5, -1.0, 1.0);
            const double flutOscR = 0.62 * sF1R + 0.23 * sF2R
                                  + 0.15 * std::clamp(((1.0 - wobbleStereo) * flutterDriftLp[0] + wobbleStereo * flutterDriftLp[1]) * 2.5, -1.0, 1.0);

            const double modL = wowOscL * wowAmpSamples + flutOscL * flutAmpSamples;
            const double modR = wowOscR * wowAmpSamples + flutOscR * flutAmpSamples;

            const double dL = std::max(0.0, smoothWobbleBase + modL);
            const double dR = std::max(0.0, smoothWobbleBase + modR);
            xL = wobbleDelay[0].readHermite(dL);
            xR = wobbleDelay[1].readHermite(dR);

            wobbleTraceScratch[static_cast<size_t>(i)] = static_cast<float>(
                std::clamp((wowOscL * effWow + flutOscL * effFlut * 0.65), -1.0, 1.0));

            if (i == numSamples - 1)
            {
                const double dModDt = wowAmpSamples / sr * (kTwoPi * wowRate * 0.56 * cW1)
                                    + flutAmpSamples / sr * (kTwoPi * flutterRate * 0.62 * cF1);
                blockLastCents = static_cast<float>(std::clamp(-dModDt * 1731.23, -150.0, 150.0));
                blockLastWobble = wobbleTraceScratch[static_cast<size_t>(i)];
            }
        }
        else
        {
            wobbleTraceScratch[static_cast<size_t>(i)] = 0.0f;
            blockLastCents = 0.0f;
            blockLastWobble = 0.0f;
        }

        wobbleDelay[0].advance();
        wobbleDelay[1].advance();

        // 2b. Authentic Tape Stop / Brake & Azimuth Stereo Head Phase Skew
        brakeDelay[0].push(xL);
        brakeDelay[1].push(xR);

        if (brakeOn || brakeSpeed < 0.9999 || brakeReadOffset > 0.05 || std::abs(targetAzMs) > 1.0e-5 || std::abs(smoothAzimuthMs) > 1.0e-5)
        {
            smoothAzimuthMs += paramSlew * (targetAzMs - smoothAzimuthMs);

            if (brakeOn)
            {
                brakeSpeed = std::max(0.0, brakeSpeed - brakeStep);
                brakeReadOffset = std::min(maxBrakeDel, brakeReadOffset + (1.0 - brakeSpeed));
            }
            else
            {
                brakeSpeed = std::min(1.0, brakeSpeed + brakeStep * 1.15);
                brakeReadOffset = std::max(0.0, brakeReadOffset - (brakeSpeed * 1.25 + 0.05));
            }

            const double azSmp = smoothAzimuthMs * 0.001 * sr;
            const double dL = std::clamp(brakeReadOffset + std::max(0.0, azSmp),  0.0, maxBrakeDel);
            const double dR = std::clamp(brakeReadOffset + std::max(0.0, -azSmp), 0.0, maxBrakeDel);

            xL = brakeDelay[0].readHermite(dL);
            xR = brakeDelay[1].readHermite(dR);

            if (brakeSpeed < 0.08)
            {
                const double motorGain = std::clamp(brakeSpeed / 0.08, 0.0, 1.0);
                xL *= motorGain;
                xR *= motorGain;
            }
        }

        brakeDelay[0].advance();
        brakeDelay[1].advance();

        wetL[i] = static_cast<float>(xL);
        wetR[i] = static_cast<float>(xR);
    }

    // Store normalized phases cleanly at chunk end (eliminates any floating-point drift)
    wowPhase1     = std::fmod(wowPhase1     + dwWow1 * numSamples, kTwoPi);
    wowPhase2     = std::fmod(wowPhase2     + dwWow2 * numSamples, kTwoPi);
    flutterPhase1 = std::fmod(flutterPhase1 + dwFlt1 * numSamples, kTwoPi);
    flutterPhase2 = std::fmod(flutterPhase2 + dwFlt2 * numSamples, kTwoPi);
    if (noiseType == 2 || noiseType == 3)
        humPhase  = std::fmod(humPhase      + dwHum  * numSamples, kTwoPi);

    // -------------------------------------------------------------------------
    // STAGE 3: DISTORT — 2x OVERSAMPLED ADAA MAGNETIC TAPE SATURATION
    // -------------------------------------------------------------------------
    {
        juce::dsp::AudioBlock<float> wetBlock(wetScratch.getArrayOfWritePointers(), 2, static_cast<size_t>(numSamples));
        auto osBlock = oversampling->processSamplesUp(wetBlock);
        const int osSamples = static_cast<int>(osBlock.getNumSamples());

        if (effSatDrive > 1.0e-4)
        {
            double preGain = 1.0;
            double asymBase = 0.0;
            double secondStageBlend = 0.0;
            switch (satModel)
            {
                case 0: preGain = 1.0 + effSatDrive * 4.5;  asymBase = 0.06; secondStageBlend = 0.0;  break; // REEL 15IPS
                case 1: preGain = 1.1 + effSatDrive * 6.5;  asymBase = 0.14; secondStageBlend = 0.15; break; // CASSETTE
                case 2: preGain = 1.1 + effSatDrive * 5.8;  asymBase = 0.32; secondStageBlend = 0.0;  break; // TUBE PRE
                case 3: preGain = 1.4 + effSatDrive * 10.5; asymBase = 0.18; secondStageBlend = 0.45; break; // CRUNCH
                case 4:
                default:preGain = 1.8 + effSatDrive * 15.0; asymBase = 0.22; secondStageBlend = 0.65; break; // OVERDRIVE
            }

            const double totalBias = std::clamp(asymBase * effSatDrive + effSatBias * 0.72, -0.85, 0.85);
            const double normOut = 1.0 / std::max(0.55, std::tanh(preGain * 0.65) / 0.65);
            const double satWetBlend = std::clamp(effSatDrive * 4.0, 0.0, 1.0);

            for (int ch = 0; ch < 2; ++ch)
            {
                const size_t c = static_cast<size_t>(ch);
                float* osData = osBlock.getChannelPointer(c);
                for (int i = 0; i < osSamples; ++i)
                {
                    const double dryS = static_cast<double>(osData[i]);
                    double s = satHeadBump[c].process(dryS);
                    s = satPreShelf[c].process(s);

                    const double driven = s * preGain;
                    double y = satAdaa1[c].process(driven, totalBias);
                    if (secondStageBlend > 0.01)
                    {
                        const double y2 = satAdaa2[c].process(y * (1.0 + 1.8 * effSatDrive), -totalBias * 0.35);
                        y = y * (1.0 - secondStageBlend) + y2 * secondStageBlend;
                    }
                    y = satDcBlock[c].process(y * normOut);
                    y = satPostLp[c].process(y);

                    osData[i] = static_cast<float>(dryS + satWetBlend * (y - dryS));
                }
            }
        }
        else
        {
            // Keep ADAA xPrev warm with current signal to prevent re-engage pop
            for (int ch = 0; ch < 2; ++ch)
            {
                const size_t c = static_cast<size_t>(ch);
                const float* osData = osBlock.getChannelPointer(c);
                if (osSamples > 0)
                {
                    satAdaa1[c].xPrev = static_cast<double>(osData[osSamples - 1]);
                    satAdaa2[c].xPrev = static_cast<double>(osData[osSamples - 1]);
                }
            }
        }

        oversampling->processSamplesDown(wetBlock);
    }

    // -------------------------------------------------------------------------
    // STAGES 4, 5, 6 & MASTER MIX: Digital Crush -> Magnetic Wear/Dropouts ->
    // Space FDN -> Tone HPF/LPF -> M/S Width -> Auto-Gain -> PDC Dry/Wet Mix
    // -------------------------------------------------------------------------
    const double wearDriftCoeff = 1.0 - std::exp(-kTwoPi * 1.15 / sr);
    const double dropAttCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.011)); // 11 ms smooth dip attack
    const double dropRelCoeff   = 1.0 - std::exp(-1.0 / (sr * 0.052)); // 52 ms smooth recovery
    const double rmsCoeff       = 1.0 - std::exp(-1.0 / (sr * 0.140)); // 140 ms RMS window
    const double agSlew         = 1.0 - std::exp(-1.0 / (sr * 0.120)); // 120 ms smooth auto-gain

    float peakOutL = 0.0f;
    float peakOutR = 0.0f;
    float maxDropL = 0.0f;
    float maxDropR = 0.0f;
    double satGrSum = 0.0;

    const double srStep = std::clamp(effTargetSr / sr, 0.005, 1.0);
    const double effBitDepth = 24.0 + (bitDepth - 24.0) * effMagApprox;
    const double quantLevels = std::pow(2.0, std::clamp(effBitDepth, 4.0, 24.0) - 1.0);
    const double invQuantLevels = 1.0 / quantLevels;
    const bool   doQuant = digitalOn && (effMagApprox > 0.005) && (effBitDepth < 23.5);
    const bool   doSrDecim = digitalOn && (effMagApprox > 0.005) && (effTargetSr < sr * 0.985);
    const double effWear = magOn ? (wearAmt * effMagApprox) : 0.0;
    const double effDrop = magOn ? (dropoutsAmt * effMagApprox) : 0.0;
    const double effSpaceMix = spaceOn ? (spaceMix * effMagApprox) : 0.0;
    const double effWidth = 1.0 + (widthParam - 1.0) * effMagApprox;

    if (effSpaceMix > 1.0e-4)
        spaceFdn.updateDecay(spaceDecay);

    for (int i = 0; i < numSamples; ++i)
    {
        // Push raw input into PDC-aligned dry delay buffer & read exact delayed dry sample
        const float rawInL = outPtrL[i];
        const float rawInR = isStereoOut ? outPtrR[i] : rawInL;

        dryDelL[dryDelayWrite] = rawInL;
        dryDelR[dryDelayWrite] = rawInR;

        const int readPos = (dryDelayWrite - (dryDelayLen - 1) + dryDelayLen) % dryDelayLen;
        double dryL = static_cast<double>(dryDelL[readPos]);
        double dryR = static_cast<double>(dryDelR[readPos]);
        if (++dryDelayWrite >= dryDelayLen)
            dryDelayWrite = 0;

        if (needsHalfSampleDryAlign)
        {
            dryL = dryHalfSampleDelay[0].process(dryL);
            dryR = dryHalfSampleDelay[1].process(dryR);
        }

        double xL = static_cast<double>(wetL[i]);
        double xR = static_cast<double>(wetR[i]);

        // 4. DIGITAL — BIT & SAMPLE-RATE CRUSH
        if (digitalOn && effMagApprox > 0.005)
        {
            double chVal[2] { xL, xR };
            for (int ch = 0; ch < 2; ++ch)
            {
                const size_t c = static_cast<size_t>(ch);
                double s = chVal[ch];

                if (doSrDecim)
                {
                    srHoldPhase[c] += srStep;
                    if (srHoldPhase[c] >= 1.0)
                    {
                        srHoldPhase[c] -= std::floor(srHoldPhase[c]);
                        srHeldSample[c] = s;
                    }
                    s = srHeldSample[c];
                }
                else
                {
                    srHeldSample[c] = s;
                }

                if (doQuant)
                {
                    // TPDF dither fades in gently for higher bit depths, clean grit at 4..8 bit
                    const double ditherScale = std::clamp((effBitDepth - 7.0) / 8.0, 0.0, 1.0) * 0.5;
                    const double tpdf = (ditherRng.nextUni01() - ditherRng.nextUni01()) * ditherScale;
                    s = std::round(s * quantLevels + tpdf) * invQuantLevels;
                }

                if (crushSmooth > 0.01)
                {
                    const double sm = crushSmoothLp[c].process(s);
                    s = s + crushSmooth * (sm - s);
                }

                chVal[ch] = s;
            }
            xL = chVal[0];
            xR = chVal[1];
        }

        // 5. MAGNETIC — WEAR & STOCHASTIC DROPOUTS
        if (effWear > 1.0e-4 || effDrop > 1.0e-4)
        {
            // Trigger stochastic dropouts (Poisson process)
            if (effDrop > 0.01)
            {
                const double rateHz = 0.25 + 4.8 * effDrop * effDrop;
                const double prob = rateHz / sr;

                for (int ch = 0; ch < 2; ++ch)
                {
                    const size_t c = static_cast<size_t>(ch);
                    if (dropoutHoldSamples[c] > 0)
                    {
                        --dropoutHoldSamples[c];
                        if (dropoutHoldSamples[c] == 0)
                            dropoutTarget[c] = 0.0;
                    }
                    else if (magRng[c].nextUni01() < prob)
                    {
                        const double depth = std::clamp(
                            (0.24 + 0.64 * effDrop) * (0.45 + 0.55 * magRng[c].nextUni01()),
                            0.12, 0.88);
                        const int hold = static_cast<int>(sr * (0.012 + 0.042 * magRng[c].nextUni01()));
                        dropoutTarget[c] = depth;
                        dropoutHoldSamples[c] = hold;

                        // Couple into opposite channel inversely to stereoWear
                        const size_t other = 1 - c;
                        const double link = 1.0 - stereoWear;
                        if (link > 0.15 && dropoutHoldSamples[other] == 0)
                        {
                            dropoutTarget[other] = depth * (0.55 + 0.45 * link);
                            dropoutHoldSamples[other] = hold;
                        }
                    }
                }
            }
            else
            {
                dropoutTarget[0] = 0.0;
                dropoutTarget[1] = 0.0;
                dropoutHoldSamples[0] = 0;
                dropoutHoldSamples[1] = 0;
            }

            double chVal[2] { xL, xR };
            for (int ch = 0; ch < 2; ++ch)
            {
                const size_t c = static_cast<size_t>(ch);

                // Smooth asymmetric dropout envelope (never clicks)
                const double dc = (dropoutTarget[c] > dropoutEnv[c]) ? dropAttCoeff : dropRelCoeff;
                dropoutEnv[c] += dc * (dropoutTarget[c] - dropoutEnv[c]);

                // Continuous slow oxide wear wander
                wearDrift1[c] += wearDriftCoeff * (magRng[c].nextBipolar() - wearDrift1[c]);
                wearDrift2[c] += wearDriftCoeff * (wearDrift1[c] - wearDrift2[c]);

                const double wearMod = (ch == 0)
                    ? wearDrift2[0]
                    : ((1.0 - stereoWear) * wearDrift2[0] + stereoWear * wearDrift2[1]);

                const double wearWander = std::clamp(0.5 + wearMod * 2.4, 0.0, 1.0);
                const double combinedHfLoss = std::clamp(effWear * (0.35 + 0.65 * wearWander) + dropoutEnv[c] * 0.85, 0.0, 1.0);

                // Dynamic oxide HF rolloff filter (updated every 32 samples for ultra-low CPU)
                if ((i & 31) == 0)
                {
                    const double cutHz = std::clamp(18000.0 * std::exp(-2.207 * combinedHfLoss), 1600.0, sr * 0.46);
                    magWearFilter[c].setLowpass(sr, cutHz, 0.65);
                }

                const double filtered = magWearFilter[c].process(chVal[ch]);
                const double hfBlend = std::clamp(combinedHfLoss * 1.4, 0.0, 1.0);
                const double wearGain = (1.0 - effWear * 0.10 * wearWander) * (1.0 - dropoutEnv[c]);

                chVal[ch] = (chVal[ch] + hfBlend * (filtered - chVal[ch])) * wearGain;
            }

            xL = chVal[0];
            xR = chVal[1];
            maxDropL = std::max(maxDropL, static_cast<float>(dropoutEnv[0]));
            maxDropR = std::max(maxDropR, static_cast<float>(dropoutEnv[1]));
        }
        else
        {
            dropoutEnv[0] *= 0.995;
            dropoutEnv[1] *= 0.995;
        }

        // 6. SPACE (Compact Vintage 4-Line Hadamard FDN)
        if (effSpaceMix > 1.0e-4)
        {
            double spL = 0.0, spR = 0.0;
            spaceFdn.process(xL, xR, spL, spR);
            const double spGain = effSpaceMix * 0.85;
            xL = xL * (1.0 - effSpaceMix * 0.35) + spL * spGain;
            xR = xR * (1.0 - effSpaceMix * 0.35) + spR * spGain;
        }

        // TONE HPF / LPF (Vintage Band-Limiting)
        if (hpfActive)
        {
            xL = toneHpfFilter[0].process(xL);
            xR = toneHpfFilter[1].process(xR);
        }
        if (lpfActive)
        {
            xL = toneLpfFilter[0].process(xL);
            xR = toneLpfFilter[1].process(xR);
        }

        // M/S Stereo Width
        if (std::abs(effWidth - 1.0) > 1.0e-4)
        {
            const double mid  = 0.5 * (xL + xR);
            const double side = 0.5 * (xL - xR) * effWidth;
            xL = mid + side;
            xR = mid - side;
        }

        // Smooth RMS Auto-Gain compensation (freezes during silence so noise is never boosted)
        const double dryEnergy = 0.5 * (dryL * dryL + dryR * dryR) * (smoothInGain * smoothInGain);
        const double wetEnergy = 0.5 * (xL * xL + xR * xR);
        rmsInAcc  += rmsCoeff * (dryEnergy - rmsInAcc);
        rmsWetAcc += rmsCoeff * (wetEnergy - rmsWetAcc);

        double targetAg = 1.0;
        if (autoGainOn && rmsInAcc > 1.0e-5 && rmsWetAcc > 1.0e-6)
        {
            const double ratio = std::sqrt(rmsInAcc / rmsWetAcc);
            targetAg = std::clamp(ratio, 0.25, 4.0); // +/-12 dB max
        }
        smoothAutoGain += agSlew * (targetAg - smoothAutoGain);

        xL *= smoothAutoGain;
        xR *= smoothAutoGain;

        // Track compression/wear GR activity meter (updated every 16 samples to save log10/sqrt overhead)
        if ((i & 15) == 0 && dryEnergy > 1.0e-5)
        {
            const double grInstant = std::max(0.0, -linToDb(std::max(0.05, 1.0 - 0.5 * (dropoutEnv[0] + dropoutEnv[1]))))
                                   + effSatDrive * 4.5 * std::min(1.0, std::sqrt(dryEnergy) * 2.5);
            satGrSum += grInstant * 16.0;
        }

        // Master smoothers & exact PDC bypass / Magnitude 0% unity handoff
        smoothPower   += paramSlew * ((powerOn ? 1.0 : 0.0) - smoothPower);
        smoothMix     += paramSlew * (targetMix - smoothMix);
        smoothOutGain += paramSlew * (targetOutGain - smoothOutGain);

        // Engage wet path smoothly from Magnitude 0..2% so Magnitude == 0% is exact unity passthrough!
        const double magEngage = std::clamp(smoothMag * 50.0, 0.0, 1.0);
        const double wetBlend  = smoothMix * magEngage;

        const double dryScaledL = dryL * smoothInGain;
        const double dryScaledR = dryR * smoothInGain;
        const double activeL = (dryScaledL + wetBlend * (xL - dryScaledL)) * smoothOutGain;
        const double activeR = (dryScaledR + wetBlend * (xR - dryScaledR)) * smoothOutGain;

        // True unity bypass when Power == OFF (exact PDC alignment)
        const double finalL = dryL + smoothPower * (activeL - dryL);
        const double finalR = dryR + smoothPower * (activeR - dryR);

        outPtrL[i] = static_cast<float>(finalL);
        if (isStereoOut)
            outPtrR[i] = static_cast<float>(finalR);

        peakOutL = std::max(peakOutL, static_cast<float>(std::abs(finalL)));
        peakOutR = std::max(peakOutR, static_cast<float>(std::abs(finalR)));

        // Downsampled lock-free scope write (~1500 Hz -> ~85 ms waveform trace)
        if (++scopeDecimCounter >= 32)
        {
            scopeDecimCounter = 0;
            const int wp = scopeWritePos.load(std::memory_order_relaxed);
            const float monoOut = static_cast<float>(0.5 * (finalL + finalR));
            scopeWave[static_cast<size_t>(wp)].store(monoOut, std::memory_order_relaxed);
            scopeWritePos.store((wp + 1) & (kScopeSize - 1), std::memory_order_release);
        }

        // Slower wobble ribbon write (~94 Hz -> ~1.36 s pitch excursion history)
        if (++wobbleDecimCounter >= 512)
        {
            wobbleDecimCounter = 0;
            const int mp = wobbleWritePos.load(std::memory_order_relaxed);
            scopeWobble[static_cast<size_t>(mp)].store(wobbleTraceScratch[static_cast<size_t>(i)], std::memory_order_relaxed);
            wobbleWritePos.store((mp + 1) & (kScopeSize - 1), std::memory_order_release);
        }
    }

    // Publish lock-free telemetry atomics
    auto smoothMeter = [](std::atomic<float>& slot, float peakLin) noexcept
    {
        const float db = static_cast<float>(std::clamp(linToDb(static_cast<double>(peakLin)), -60.0, 6.0));
        const float prev = slot.load(std::memory_order_relaxed);
        const float next = (db > prev) ? db : (prev * 0.80f + db * 0.20f);
        slot.store(next, std::memory_order_relaxed);
    };

    smoothMeter(telInDbL, peakInL);
    smoothMeter(telInDbR, peakInR);
    smoothMeter(telOutDbL, peakOutL);
    smoothMeter(telOutDbR, peakOutR);

    const float meanGr = static_cast<float>(satGrSum / std::max(1, numSamples));
    telGrActivityDb.store(std::clamp(meanGr, 0.0f, 24.0f), std::memory_order_relaxed);
    telWobbleExc.store(blockLastWobble, std::memory_order_relaxed);
    telWowCents.store(blockLastCents, std::memory_order_relaxed);
    telDropL.store(maxDropL, std::memory_order_relaxed);
    telDropR.store(maxDropR, std::memory_order_relaxed);

    const float prevCrack = telCrackle.load(std::memory_order_relaxed);
    telCrackle.store(std::max(blockMaxCrackle, prevCrack * 0.78f), std::memory_order_relaxed);
    telNoiseEnv.store(static_cast<float>(std::clamp(noiseFollowEnv * 4.0, 0.0, 1.0)), std::memory_order_relaxed);
    telAutoGainDb.store(static_cast<float>(linToDb(smoothAutoGain)), std::memory_order_relaxed);
    telPowered.store(powerOn, std::memory_order_relaxed);
}

TapeTelemetry NTapeProcessor::getTelemetry() const noexcept
{
    TapeTelemetry t;
    t.inDbL           = telInDbL.load(std::memory_order_relaxed);
    t.inDbR           = telInDbR.load(std::memory_order_relaxed);
    t.outDbL          = telOutDbL.load(std::memory_order_relaxed);
    t.outDbR          = telOutDbR.load(std::memory_order_relaxed);
    t.grActivityDb    = telGrActivityDb.load(std::memory_order_relaxed);
    t.wobbleExcursion = telWobbleExc.load(std::memory_order_relaxed);
    t.wowCents        = telWowCents.load(std::memory_order_relaxed);
    t.dropoutDepthL   = telDropL.load(std::memory_order_relaxed);
    t.dropoutDepthR   = telDropR.load(std::memory_order_relaxed);
    t.crackleFlash    = telCrackle.load(std::memory_order_relaxed);
    t.noiseFollowEnv  = telNoiseEnv.load(std::memory_order_relaxed);
    t.autoGainDb      = telAutoGainDb.load(std::memory_order_relaxed);
    t.powered         = telPowered.load(std::memory_order_relaxed);
    t.latencySamples  = reportedLatencySamples;
    return t;
}

ScopeSnapshot NTapeProcessor::getScopeSnapshot() const noexcept
{
    ScopeSnapshot s;
    s.writePos  = scopeWritePos.load(std::memory_order_acquire);
    s.wobblePos = wobbleWritePos.load(std::memory_order_acquire);
    for (int i = 0; i < kScopeSize; ++i)
    {
        s.wave[static_cast<size_t>(i)]         = scopeWave[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        s.wobbleRibbon[static_cast<size_t>(i)] = scopeWobble[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    }
    return s;
}

double NTapeProcessor::computeToneResponseDb(double freqHz, double sampleRateOverride) const noexcept
{
    const double fs = (sampleRateOverride > 1000.0) ? sampleRateOverride : sr;
    const double mag = static_cast<double>(cachedMagnitude.load(std::memory_order_relaxed));
    if (mag <= 0.005)
        return 0.0;

    const double hpf = static_cast<double>(cachedToneHpf.load(std::memory_order_relaxed));
    const double lpf = static_cast<double>(cachedToneLpf.load(std::memory_order_relaxed));
    const double bumpDb = static_cast<double>(cachedHeadBumpDb.load(std::memory_order_relaxed));
    const double bumpHz = static_cast<double>(cachedHeadBumpHz.load(std::memory_order_relaxed));

    double totalMag = 1.0;

    if (hpf > 20.5)
    {
        const double effHpf = std::exp(std::log(10.0) + (std::log(hpf) - std::log(10.0)) * mag);
        Biquad64 b;
        b.setHighpass(fs, effHpf, 0.70710678);
        totalMag *= b.magnitudeAt(freqHz, fs);
    }
    if (lpf < 19950.0)
    {
        const double maxLpf = std::min(21000.0, fs * 0.47);
        const double effLpf = std::exp(std::log(maxLpf) + (std::log(std::min(lpf, maxLpf)) - std::log(maxLpf)) * mag);
        Biquad64 b;
        b.setLowpass(fs, effLpf, 0.70710678);
        totalMag *= b.magnitudeAt(freqHz, fs);
    }
    if (std::abs(bumpDb) > 0.05)
    {
        Biquad64 b;
        b.setPeak(fs, bumpHz, 1.05, bumpDb);
        totalMag *= b.magnitudeAt(freqHz, fs);
    }

    return std::clamp(linToDb(totalMag), -36.0, 12.0);
}
} // namespace NTape

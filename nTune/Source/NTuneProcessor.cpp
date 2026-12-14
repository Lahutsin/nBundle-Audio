#include "NTuneProcessor.h"
#include <algorithm>
#include <cmath>

namespace NTune
{
namespace
{
constexpr std::array<uint16_t, NTune::params::kScaleCount> kScaleMasks {{
    0b111111111111, // 0: Chromatic (all 12)
    0b101010110101, // 1: Major     (0, 2, 4, 5, 7, 9, 11)
    0b010110101101, // 2: Minor     (0, 2, 3, 5, 7, 8, 10)
    0b011010101101, // 3: Dorian    (0, 2, 3, 5, 7, 9, 10)
    0b001010010101, // 4: Pentatonic(0, 2, 4, 7, 9)
    0b111111111111, // 5: Custom    (uses scaleMask parameter)
    0b111111111111  // 6: Bypass/Monitor
}};

constexpr std::array<const char*, 12> kNoteNames {{
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
}};

// Krumhansl-Kessler tonal hierarchy profiles for Major and Minor key detection
constexpr std::array<double, 12> kMajorProfile {{
    6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88
}};
constexpr std::array<double, 12> kMinorProfile {{
    6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17
}};
} // namespace

double Processor::midiToHz(double midi, double refA4) noexcept
{
    const double safeRef = std::clamp(refA4, 415.0, 466.0);
    return safeRef * std::pow(2.0, (midi - 69.0) / 12.0);
}

double Processor::hzToMidi(double hz, double refA4) noexcept
{
    const double safeRef = std::clamp(refA4, 415.0, 466.0);
    return 69.0 + 12.0 * std::log2(std::max(20.0, hz) / safeRef);
}

juce::String Processor::midiToNoteName(int midiNote) noexcept
{
    const int clamped = std::clamp(midiNote, 0, 127);
    const int pc = clamped % 12;
    const int oct = (clamped / 12) - 1;
    return juce::String(kNoteNames[static_cast<size_t>(pc)]) + juce::String(oct);
}

uint16_t Processor::getActiveNoteMask(int key, int scale, int customMask) noexcept
{
    if (scale == params::kScaleCustom)
        return static_cast<uint16_t>(customMask) & 0x0FFFu;
    if (scale == params::kScaleBypass)
        return 0x0FFFu;

    const int safeKey = ((key % 12) + 12) % 12;
    const int safeScale = std::clamp(scale, 0, params::kScaleCount - 1);
    const uint16_t relMask = kScaleMasks[static_cast<size_t>(safeScale)];

    uint16_t absMask = 0;
    for (int pc = 0; pc < 12; ++pc)
    {
        const int deg = (pc - safeKey + 12) % 12;
        if ((relMask & (1u << deg)) != 0)
            absMask |= static_cast<uint16_t>(1u << pc);
    }
    return absMask;
}

double Processor::quantizeMidiNote(double midiFloat, int key, int scale, int customMask) noexcept
{
    if (scale == params::kScaleBypass)
        return midiFloat;

    const uint16_t mask = getActiveNoteMask(key, scale, customMask);
    if (mask == 0)
        return midiFloat;

    const int center = static_cast<int>(std::lround(midiFloat));
    double bestDist = 1.0e9;
    int bestNote = center;

    for (int m = center - 6; m <= center + 6; ++m)
    {
        const int pc = ((m % 12) + 12) % 12;
        if ((mask & (1u << pc)) != 0)
        {
            const double d = std::abs(static_cast<double>(m) - midiFloat);
            if (d < bestDist)
            {
                bestDist = d;
                bestNote = m;
            }
        }
    }
    return static_cast<double>(bestNote);
}

void Processor::clearKeyHistogram() noexcept
{
    pitchClassHist.fill(0.0);
    for (int i = 0; i < 12; ++i)
        pitchClassHistAtomic[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
}

bool Processor::detectKeyAndScale(int& outKey, int& outScale) const noexcept
{
    std::array<double, 12> h {};
    double total = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        h[static_cast<size_t>(i)] = static_cast<double>(pitchClassHistAtomic[static_cast<size_t>(i)].load(std::memory_order_relaxed));
        total += h[static_cast<size_t>(i)];
    }
    if (total < 1.5)
        return false;

    const double hMean = total / 12.0;

    auto corrWithProfile = [&](int root, const std::array<double, 12>& prof) -> double
    {
        double pMean = 0.0;
        for (double v : prof) pMean += v;
        pMean /= 12.0;

        double num = 0.0, dh2 = 0.0, dp2 = 0.0;
        for (int d = 0; d < 12; ++d)
        {
            const double hv = h[static_cast<size_t>((root + d) % 12)] - hMean;
            const double pv = prof[static_cast<size_t>(d)] - pMean;
            num += hv * pv;
            dh2 += hv * hv;
            dp2 += pv * pv;
        }
        const double denom = std::sqrt(dh2 * dp2);
        return (denom > 1.0e-12) ? (num / denom) : -1.0;
    };

    double bestCorr = -2.0;
    int bestKey = 0;
    int bestScale = 1; // Major

    for (int r = 0; r < 12; ++r)
    {
        const double cMaj = corrWithProfile(r, kMajorProfile);
        if (cMaj > bestCorr)
        {
            bestCorr = cMaj;
            bestKey = r;
            bestScale = 1; // Major
        }
        const double cMin = corrWithProfile(r, kMinorProfile);
        if (cMin > bestCorr)
        {
            bestCorr = cMin;
            bestKey = r;
            bestScale = 2; // Minor
        }
    }

    outKey = bestKey;
    outScale = bestScale;
    return true;
}

void Processor::updateLatencyMode(bool wantLiveMode) noexcept
{
    const double srScale = std::clamp(sr / 48000.0, 0.5, 4.0);
    const int newIn = wantLiveMode
        ? std::clamp(static_cast<int>(std::round(384.0 * srScale)), 256, 1536)
        : std::clamp(static_cast<int>(std::round(2048.0 * srScale)), 1024, 6144);
    const int newOut = wantLiveMode
        ? std::clamp(static_cast<int>(std::round(320.0 * srScale)), 192, 1280)
        : std::clamp(static_cast<int>(std::round(1024.0 * srScale)), 512, 3072);

    if (inLookback != newIn || outLookback != newOut || liveModeActive != wantLiveMode)
    {
        inLookback = newIn;
        outLookback = newOut;
        totalLatencySamples = inLookback + outLookback;
        liveModeActive = wantLiveMode;

        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill(outRing[static_cast<size_t>(ch)].begin(), outRing[static_cast<size_t>(ch)].end(), 0.0f);
            std::fill(resRing[static_cast<size_t>(ch)].begin(), resRing[static_cast<size_t>(ch)].end(), 0.0f);
        }
        std::fill(winRing.begin(), winRing.end(), 0.0f);
        synthCountdown = 0.0;
        lastEpochSample = std::max(0.0, totalSamples - static_cast<double>(inLookback));
    }
}

void Processor::updateVoiceRange(int rangeIdx) noexcept
{
    const int clamped = std::clamp(rangeIdx, 0, params::kVoiceRangeCount - 1);
    if (clamped == activeVoiceRange)
        return;
    activeVoiceRange = clamped;

    double minHz = 55.0;
    double maxHz = 1200.0;
    switch (clamped)
    {
        case 1: minHz = 190.0; maxHz = 1200.0; break; // Soprano
        case 2: minHz = 110.0; maxHz = 700.0;  break; // Alto/Tenor
        case 3: minHz = 55.0;  maxHz = 380.0;  break; // Low Male
        default: minHz = 55.0; maxHz = 1200.0; break; // All
    }

    activeYinMinTau = std::clamp(static_cast<int>(std::floor(yinSr / maxHz)), yinMinTau, std::max(yinMinTau, yinMaxTau - 4));
    activeYinMaxTau = std::clamp(static_cast<int>(std::ceil(yinSr / minHz)), activeYinMinTau + 4, yinMaxTau);
    rangeMinHz = minHz * 0.92;
    rangeMaxHz = maxHz * 1.05;
}

double Processor::refineGciOffset(double candidateCenter, double pIn, double maxShift) noexcept
{
    const int searchRad = std::max(1, static_cast<int>(std::floor(std::min(0.45 * pIn, maxShift))));
    const int baseIdx = static_cast<int>(std::lround(candidateCenter));
    const float invRad = 1.0f / static_cast<float>(searchRad);

    int bestD = 0;
    float bestScore = -1.0e9f;
    float bestRaw = 0.0f;

    for (int d = -searchRad; d <= searchRad; ++d)
    {
        const int idx = (baseIdx + d) & kRingMask;
        const float mono = 0.5f * (psolaRing[0][static_cast<size_t>(idx)] + psolaRing[1][static_cast<size_t>(idx)]);
        const float v = mono * gciPolarity;
        const float normD = static_cast<float>(d) * invRad;
        const float proxWeight = 1.0f - 0.12f * normD * normD;
        const float score = v * proxWeight;
        if (score > bestScore)
        {
            bestScore = score;
            bestRaw = v;
            bestD = d;
        }
    }

    if (bestRaw <= 1.0e-5f)
        return 0.0;

    // Parabolic sub-sample refinement around the winning GCI peak
    double frac = 0.0;
    if (bestD > -searchRad && bestD < searchRad)
    {
        const int i0 = (baseIdx + bestD - 1) & kRingMask;
        const int i1 = (baseIdx + bestD) & kRingMask;
        const int i2 = (baseIdx + bestD + 1) & kRingMask;
        const double y0 = 0.5 * (psolaRing[0][static_cast<size_t>(i0)] + psolaRing[1][static_cast<size_t>(i0)]) * gciPolarity;
        const double y1 = 0.5 * (psolaRing[0][static_cast<size_t>(i1)] + psolaRing[1][static_cast<size_t>(i1)]) * gciPolarity;
        const double y2 = 0.5 * (psolaRing[0][static_cast<size_t>(i2)] + psolaRing[1][static_cast<size_t>(i2)]) * gciPolarity;
        const double denom = 2.0 * (2.0 * y1 - y0 - y2);
        if (denom > 1.0e-9)
            frac = std::clamp((y2 - y0) / denom, -0.5, 0.5);
    }

    const double offset = (static_cast<double>(baseIdx) - candidateCenter) + static_cast<double>(bestD) + frac;
    return std::clamp(offset, -maxShift, maxShift);
}

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    yinSr = sr * 0.5;

    yinMinTau = std::max(2, static_cast<int>(std::floor(yinSr / 1250.0)));
    yinMaxTau = std::min(kYinRingSize / 2 - 16, std::max(yinMinTau + 8, static_cast<int>(std::ceil(yinSr / 50.0))));
    yinWindowSize = std::clamp(static_cast<int>(std::round(yinSr * 0.016)), 128, 768);
    yinHopSize = std::clamp(static_cast<int>(std::round(yinSr * 0.008)), 64, 384);

    yinInputBuf.assign(kYinRingSize, 0.0f);
    yinWorkBuf.assign(static_cast<size_t>(yinWindowSize + yinMaxTau + 4), 0.0f);
    yinDiffBuf.assign(static_cast<size_t>(yinMaxTau + 2), 0.0f);
    yinCmndfBuf.assign(static_cast<size_t>(yinMaxTau + 2), 1.0f);

    // 2nd-order Butterworth HPF + anti-aliasing LPF before 2x decimation into YIN
    yinPreHpf.setHighpass(sr, 55.0, 0.70710678);
    yinPreLpf.setLowpass(sr, std::min(2200.0, sr * 0.18), 0.70710678);

    // Band-limited vocal vibrato extractor (4-8 Hz passband, center 5.8 Hz)
    vibratoBp.setBandpass(sr, 5.8, 1.15);

    // LR4 3.8 kHz crossover for STUDIO Harmonic + Residual (HPR) breath preservation
    const double hprFc = std::min(3800.0, sr * 0.35);
    for (int ch = 0; ch < 2; ++ch)
    {
        inRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        psolaRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        resRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        outRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        dcBlockers[static_cast<size_t>(ch)].prepare(sr, 5.0);
        hprLp1[static_cast<size_t>(ch)].setLowpass(sr, hprFc, 0.70710678);
        hprLp2[static_cast<size_t>(ch)].setLowpass(sr, hprFc, 0.70710678);
        hprHp1[static_cast<size_t>(ch)].setHighpass(sr, hprFc, 0.70710678);
        hprHp2[static_cast<size_t>(ch)].setHighpass(sr, hprFc, 0.70710678);
    }
    winRing.assign(kRingSize, 0.0f);

    activeVoiceRange = -1;
    updateVoiceRange(0);

    inLookback = 0;
    outLookback = 0;
    updateLatencyMode(liveModeActive);

    historyHopSamples = std::max(128, static_cast<int>(std::round(sr * 0.012)));

    frameLpAlpha = 1.0f - std::exp(-2.0f * static_cast<float>(nbundle::dsp::kPi) * 2000.0f / static_cast<float>(sr));
    unvoicedAtkAlpha = 1.0 - std::exp(-1.0 / (sr * 0.005));
    unvoicedRelAlpha = 1.0 - std::exp(-1.0 / (sr * 0.015));
    ratioSmoothAlpha = 1.0 - std::exp(-1.0 / (sr * 0.0012));
    hprSmoothAlpha = 1.0 - std::exp(-1.0 / (sr * 0.010));

    reset();
}

void Processor::reset()
{
    std::fill(yinInputBuf.begin(), yinInputBuf.end(), 0.0f);
    std::fill(yinWorkBuf.begin(), yinWorkBuf.end(), 0.0f);
    std::fill(yinDiffBuf.begin(), yinDiffBuf.end(), 0.0f);
    std::fill(yinCmndfBuf.begin(), yinCmndfBuf.end(), 1.0f);
    yinPreHpf.reset();
    yinPreLpf.reset();
    vibratoBp.reset();
    yinWritePos = 0;
    yinHopCounter = 0;
    yinDecimPhase = 0;

    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill(inRing[static_cast<size_t>(ch)].begin(), inRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(psolaRing[static_cast<size_t>(ch)].begin(), psolaRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(resRing[static_cast<size_t>(ch)].begin(), resRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(outRing[static_cast<size_t>(ch)].begin(), outRing[static_cast<size_t>(ch)].end(), 0.0f);
        dcBlockers[static_cast<size_t>(ch)].reset();
        hprLp1[static_cast<size_t>(ch)].reset();
        hprLp2[static_cast<size_t>(ch)].reset();
        hprHp1[static_cast<size_t>(ch)].reset();
        hprHp2[static_cast<size_t>(ch)].reset();
    }
    std::fill(winRing.begin(), winRing.end(), 0.0f);
    hprGain = 0.0;
    hprTargetGain = 0.0;
    hprLfEnergySum = 0.0;
    hprHfEnergySum = 0.0;
    ringWritePos = 0;
    synthCountdown = 0.0;
    totalSamples = 0.0;
    lastEpochSample = 0.0;
    gciPolarity = 1.0f;

    detectedHz = 0.0;
    detectedMidi = 69.0;
    slowMidi = 69.0;
    targetMidi = 69.0;
    correctedMidi = 69.0;
    lastQuantizedMidi = 69.0;
    slewedQuantizedMidi = 69.0;
    slewInitialized = false;
    noteSustainSec = 0.0;
    pitchConfidence = 0.0;
    isVoiced = false;
    isUnvoiced = false;
    unvoicedShiftGain = 1.0;
    currentPitchRatio = 1.0;

    heldMidiCount = 0;
    activeMidiNote = -1;
    midiPitchBendSemis = 0.0;
    smoothedMidiPitchBend = 0.0;
    midiModWheelNorm = 0.0;
    smoothedMidiModWheel = 0.0;
    midiVibPhase = 0.0;
    clearKeyHistogram();

    framePrevMono = 0.0f;
    frameLpState = 0.0f;
    frameEnergySum = 0.0;
    frameLfEnergySum = 0.0;
    frameHfEnergySum = 0.0;
    frameZeroCrossings = 0;
    frameSampleCount = 0;
    meterUnvoiced.store(false, std::memory_order_relaxed);
    meterMidiActive.store(false, std::memory_order_relaxed);
    meterMidiNote.store(-1, std::memory_order_relaxed);
    meterLiveMode.store(liveModeActive, std::memory_order_relaxed);
    meterLatencySamples.store(totalLatencySamples, std::memory_order_relaxed);

    envInL = envInR = envOutL = envOutR = 0.0f;
    historyHopCounter = 0;
    for (int i = 0; i < kHistorySize; ++i)
    {
        pitchHistory[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        targetHistory[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
    }
    historyWritePos.store(0, std::memory_order_release);
}

void Processor::runYinDetection()
{
    const int minTau = std::clamp(activeYinMinTau, yinMinTau, std::max(yinMinTau, yinMaxTau - 2));
    const int maxTau = std::clamp(activeYinMaxTau, minTau + 2, yinMaxTau);
    const int totalNeed = yinWindowSize + maxTau;
    const int startIdx = (yinWritePos - totalNeed) & kYinRingMask;

    // Copy into contiguous work buffer for SIMD-friendly inner loop
    float energy = 0.0f;
    for (int j = 0; j < totalNeed; ++j)
    {
        const float s = yinInputBuf[static_cast<size_t>((startIdx + j) & kYinRingMask)];
        yinWorkBuf[static_cast<size_t>(j)] = s;
        if (j < yinWindowSize)
            energy += s * s;
    }

    const float rms = std::sqrt(energy / static_cast<float>(yinWindowSize));
    if (rms < 0.0018f) // ~ -55 dBFS noise floor gate
    {
        isVoiced = false;
        pitchConfidence = 0.0;
        return;
    }

    const float* x = yinWorkBuf.data();
    yinDiffBuf[0] = 0.0f;
    yinCmndfBuf[0] = 1.0f;
    double runningSum = 0.0;

    for (int tau = 1; tau <= maxTau; ++tau)
    {
        float sum = 0.0f;
        const float* xShifted = x + tau;
        for (int j = 0; j < yinWindowSize; ++j)
        {
            const float d = x[j] - xShifted[j];
            sum += d * d;
        }
        yinDiffBuf[static_cast<size_t>(tau)] = sum;
        runningSum += static_cast<double>(sum);
        if (runningSum > 1.0e-12)
            yinCmndfBuf[static_cast<size_t>(tau)] = static_cast<float>(static_cast<double>(sum) * static_cast<double>(tau) / runningSum);
        else
            yinCmndfBuf[static_cast<size_t>(tau)] = 1.0f;
    }

    constexpr float kThreshold = 0.15f;
    int bestTau = -1;
    for (int tau = minTau; tau <= maxTau; ++tau)
    {
        if (yinCmndfBuf[static_cast<size_t>(tau)] < kThreshold)
        {
            while (tau + 1 <= maxTau &&
                   yinCmndfBuf[static_cast<size_t>(tau + 1)] < yinCmndfBuf[static_cast<size_t>(tau)])
            {
                ++tau;
            }
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        float minVal = 10.0f;
        int minIdx = -1;
        for (int tau = minTau; tau <= maxTau; ++tau)
        {
            const float v = yinCmndfBuf[static_cast<size_t>(tau)];
            if (v < minVal)
            {
                minVal = v;
                minIdx = tau;
            }
        }
        if (minIdx >= minTau && minVal < 0.35f)
            bestTau = minIdx;
    }

    if (bestTau < minTau || bestTau > maxTau)
    {
        isVoiced = false;
        pitchConfidence = 0.0;
        return;
    }

    double betterTau = static_cast<double>(bestTau);
    if (bestTau > 1 && bestTau < maxTau)
    {
        const double s0 = yinCmndfBuf[static_cast<size_t>(bestTau - 1)];
        const double s1 = yinCmndfBuf[static_cast<size_t>(bestTau)];
        const double s2 = yinCmndfBuf[static_cast<size_t>(bestTau + 1)];
        const double denom = 2.0 * (2.0 * s1 - s2 - s0);
        if (std::abs(denom) > 1.0e-12)
            betterTau += std::clamp((s2 - s0) / denom, -0.5, 0.5);
    }

    const double freq = yinSr / std::max(1.0, betterTau);
    if (freq < rangeMinHz || freq > rangeMaxHz)
    {
        isVoiced = false;
        pitchConfidence = 0.0;
        return;
    }

    const double conf = std::clamp(1.0 - static_cast<double>(yinCmndfBuf[static_cast<size_t>(bestTau)]), 0.0, 1.0);
    if (!isVoiced)
    {
        detectedHz = freq;
        detectedMidi = hzToMidi(freq, refPitchHz);
        slowMidi = detectedMidi;
        correctedMidi = detectedMidi;
        lastQuantizedMidi = std::round(detectedMidi);
        slewedQuantizedMidi = detectedMidi;
        slewInitialized = false;
        noteSustainSec = 0.0;
        vibratoBp.reset();
        lastEpochSample = std::max(0.0, totalSamples - static_cast<double>(inLookback));

        // Lock GCI polarity on voiced onset from one pitch period of input
        const int scanLen = std::clamp(static_cast<int>(std::round(sr / std::max(55.0, freq))), 16, std::max(16, inLookback / 2));
        float maxPos = 0.0f;
        float maxNeg = 0.0f;
        for (int k = 0; k < scanLen; ++k)
        {
            const int idx = (ringWritePos - inLookback + k) & kRingMask;
            const float m = 0.5f * (inRing[0][static_cast<size_t>(idx)] + inRing[1][static_cast<size_t>(idx)]);
            if (m > maxPos) maxPos = m;
            if (-m > maxNeg) maxNeg = -m;
        }
        gciPolarity = (maxNeg > maxPos * 1.15f) ? -1.0f : 1.0f;
    }
    else
    {
        const double newMidi = hzToMidi(freq, refPitchHz);
        if (std::abs(newMidi - detectedMidi) > 10.0 && conf < 0.85)
            return;
        detectedHz = freq;
        detectedMidi = newMidi;
    }

    isVoiced = true;
    pitchConfidence = conf;

    // Accumulate weighted pitch-class histogram for 1-click Auto Key Detect
    if (conf > 0.65 && !isUnvoiced)
    {
        const int pc = ((static_cast<int>(std::lround(detectedMidi)) % 12) + 12) % 12;
        for (int b = 0; b < 12; ++b)
        {
            pitchClassHist[static_cast<size_t>(b)] *= 0.997;
            if (b == pc)
                pitchClassHist[static_cast<size_t>(b)] += conf;
            pitchClassHistAtomic[static_cast<size_t>(b)].store(
                static_cast<float>(pitchClassHist[static_cast<size_t>(b)]), std::memory_order_relaxed);
        }
    }
}

float Processor::readCubic(int ch, double pos) const noexcept
{
    const double fl = std::floor(pos);
    const int i1 = static_cast<int>(fl) & kRingMask;
    const float t = static_cast<float>(pos - fl);

    const int i0 = (i1 - 1) & kRingMask;
    const int i2 = (i1 + 1) & kRingMask;
    const int i3 = (i1 + 2) & kRingMask;

    const auto& buf = psolaRing[static_cast<size_t>(ch)];
    const float y0 = buf[static_cast<size_t>(i0)];
    const float y1 = buf[static_cast<size_t>(i1)];
    const float y2 = buf[static_cast<size_t>(i2)];
    const float y3 = buf[static_cast<size_t>(i3)];

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void Processor::process(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, juce::AudioProcessorValueTreeState& apvts)
{
    const int numCh = std::min(2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    // Parse incoming MIDI events (monophonic last-note priority)
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            // Remove any existing occurrence so it moves to top of stack
            int writeIdx = 0;
            for (int k = 0; k < heldMidiCount; ++k)
            {
                if (heldMidiNotes[static_cast<size_t>(k)] != note)
                    heldMidiNotes[static_cast<size_t>(writeIdx++)] = heldMidiNotes[static_cast<size_t>(k)];
            }
            if (writeIdx >= kMaxHeldNotes)
            {
                for (int k = 1; k < kMaxHeldNotes; ++k)
                    heldMidiNotes[static_cast<size_t>(k - 1)] = heldMidiNotes[static_cast<size_t>(k)];
                writeIdx = kMaxHeldNotes - 1;
            }
            heldMidiNotes[static_cast<size_t>(writeIdx++)] = note;
            heldMidiCount = writeIdx;
            activeMidiNote = note;
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            int writeIdx = 0;
            for (int k = 0; k < heldMidiCount; ++k)
            {
                if (heldMidiNotes[static_cast<size_t>(k)] != note)
                    heldMidiNotes[static_cast<size_t>(writeIdx++)] = heldMidiNotes[static_cast<size_t>(k)];
            }
            heldMidiCount = writeIdx;
            activeMidiNote = (heldMidiCount > 0) ? heldMidiNotes[static_cast<size_t>(heldMidiCount - 1)] : -1;
        }
        else if (msg.isPitchWheel())
        {
            const double norm = (static_cast<double>(msg.getPitchWheelValue()) - 8192.0) / 8192.0;
            midiPitchBendSemis = std::clamp(norm * 2.0, -2.0, 2.0);
        }
        else if (msg.isController() && msg.getControllerNumber() == 1)
        {
            midiModWheelNorm = std::clamp(static_cast<double>(msg.getControllerValue()) / 127.0, 0.0, 1.0);
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            heldMidiCount = 0;
            activeMidiNote = -1;
        }
    }

    const bool powerOn        = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const int key             = nbundle::dsp::loadInt(apvts, params::kKey, 0);
    const int scale           = nbundle::dsp::loadInt(apvts, params::kScale, 1);
    const int customMask      = nbundle::dsp::loadInt(apvts, params::kScaleMask, 4095);
    const bool unvoicedBypass = nbundle::dsp::loadBool(apvts, params::kUnvoicedBypass, true);
    const bool liveMode       = nbundle::dsp::loadBool(apvts, params::kLiveMode, false);
    const int voiceRange      = nbundle::dsp::loadInt(apvts, params::kVoiceRange, 0);
    const bool midiTargetOn   = nbundle::dsp::loadBool(apvts, params::kMidiTarget, false);
    const float refPitchVal   = nbundle::dsp::loadFloat(apvts, params::kRefPitch, 440.0f);
    const float retuneMs      = nbundle::dsp::loadFloat(apvts, params::kRetuneSpeed, 25.0f);
    const float humanizePct   = nbundle::dsp::loadFloat(apvts, params::kHumanize, 20.0f);
    const float vibratoPct    = nbundle::dsp::loadFloat(apvts, params::kVibrato, 50.0f);
    const float amountPct     = nbundle::dsp::loadFloat(apvts, params::kAmount, 100.0f);
    const float toleranceCt   = nbundle::dsp::loadFloat(apvts, params::kTolerance, 0.0f);
    const float noteTransMs   = nbundle::dsp::loadFloat(apvts, params::kNoteTransition, 10.0f);
    const float formantSt     = nbundle::dsp::loadFloat(apvts, params::kFormant, 0.0f);
    const float detuneCt      = nbundle::dsp::loadFloat(apvts, params::kDetune, 0.0f);
    const float mixPct        = nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f);
    const float outDb         = nbundle::dsp::loadFloat(apvts, params::kOutput, 0.0f);

    refPitchHz = std::clamp(static_cast<double>(refPitchVal), 415.0, 466.0);
    updateLatencyMode(liveMode);
    updateVoiceRange(voiceRange);

    const bool useMidiTarget = midiTargetOn && (activeMidiNote >= 0);

    const double targetPower = powerOn ? 1.0 : 0.0;
    const double targetMix = std::clamp(static_cast<double>(mixPct) * 0.01, 0.0, 1.0);
    const double targetOutGain = nbundle::dsp::dbToLin(static_cast<double>(outDb));
    const double smoothAlpha = 1.0 - std::exp(-1.0 / (sr * 0.015));
    const double slowMidiAlpha = 1.0 - std::exp(-1.0 / (sr * 0.090));
    const double invSr = 1.0 / sr;
    const double humNorm = std::clamp(static_cast<double>(humanizePct) * 0.01, 0.0, 1.0);
    const double vibNorm = std::clamp(static_cast<double>(vibratoPct) * 0.01, 0.0, 1.0);
    const double amountNorm = std::clamp(static_cast<double>(amountPct) * 0.01, 0.0, 1.0);
    const double tolSemis = std::clamp(static_cast<double>(toleranceCt), 0.0, 50.0) * 0.01;
    const double noteTransAlpha = (noteTransMs <= 0.5f)
        ? 1.0
        : (1.0 - std::exp(-1.0 / (sr * (static_cast<double>(noteTransMs) * 0.001))));
    const double midiVibInc = 2.0 * nbundle::dsp::kPi * 5.5 * invSr;

    const float envAtk = 1.0f - static_cast<float>(std::exp(-1.0 / (sr * 0.010)));
    const float envRel = 1.0f - static_cast<float>(std::exp(-1.0 / (sr * 0.140)));

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = ch0[i];
        const float inR = (ch1 != nullptr) ? ch1[i] : inL;

        // Input metering
        const float absInL = std::abs(inL);
        const float absInR = std::abs(inR);
        envInL += (absInL > envInL ? envAtk : envRel) * (absInL - envInL);
        envInR += (absInR > envInR ? envAtk : envRel) * (absInR - envInR);

        // Full-rate ZCR / HF-LF consonant tracking + anti-aliased 2x decimated feed to YIN
        const float mono = 0.5f * (inL + inR);
        if ((mono >= 0.0f) != (framePrevMono >= 0.0f))
            ++frameZeroCrossings;
        framePrevMono = mono;

        frameLpState += frameLpAlpha * (mono - frameLpState);
        const float hfSample = mono - frameLpState;
        frameEnergySum += static_cast<double>(mono) * static_cast<double>(mono);
        frameLfEnergySum += static_cast<double>(frameLpState) * static_cast<double>(frameLpState);
        frameHfEnergySum += static_cast<double>(hfSample) * static_cast<double>(hfSample);
        ++frameSampleCount;

        // 2nd-order Butterworth HPF + anti-aliasing LPF before 2x decimation
        const float yinPreFiltered = static_cast<float>(yinPreLpf.process(yinPreHpf.process(static_cast<double>(mono))));
        if (yinDecimPhase == 0)
        {
            yinDecimPhase = 1;
        }
        else
        {
            yinInputBuf[static_cast<size_t>(yinWritePos)] = yinPreFiltered;
            yinWritePos = (yinWritePos + 1) & kYinRingMask;
            yinDecimPhase = 0;
            if (++yinHopCounter >= yinHopSize)
            {
                yinHopCounter = 0;
                runYinDetection();

                if (frameSampleCount > 0)
                {
                    const double invN = 1.0 / static_cast<double>(frameSampleCount);
                    const double rms = std::sqrt(frameEnergySum * invN);
                    const double zcr = static_cast<double>(frameZeroCrossings) * invN;
                    const double hfLfRatio = frameHfEnergySum / (frameLfEnergySum + 1.0e-12);

                    if (rms >= 0.0018)
                    {
                        const bool highZcr = (zcr > 0.20);
                        const bool hfDominant = ((!isVoiced || pitchConfidence < 0.55) && hfLfRatio > 0.65)
                                             || (zcr > 0.16 && hfLfRatio > 0.85);
                        isUnvoiced = highZcr || hfDominant;
                    }
                    else
                    {
                        isUnvoiced = false;
                    }

                    if (!liveModeActive && isVoiced && !isUnvoiced)
                    {
                        const double hprHfRatio = hprHfEnergySum / (hprLfEnergySum + 1.0e-12);
                        const double aspirationFactor = std::clamp(hprHfRatio * 6.0 + (1.0 - pitchConfidence) * 2.0, 0.0, 1.0);
                        const double shiftFactor = std::clamp((std::abs(correctedMidi - detectedMidi) - 2.0) / 4.0, 0.0, 1.0);
                        hprTargetGain = std::clamp(0.45 + 0.55 * std::max(aspirationFactor, shiftFactor), 0.45, 1.0);
                    }
                    else
                    {
                        hprTargetGain = 0.0;
                    }

                    frameEnergySum = 0.0;
                    frameLfEnergySum = 0.0;
                    frameHfEnergySum = 0.0;
                    hprLfEnergySum = 0.0;
                    hprHfEnergySum = 0.0;
                    frameZeroCrossings = 0;
                    frameSampleCount = 0;
                }
            }
        }

        // Write raw input into dry ring buffer, and split Harmonic + Residual (HPR) in STUDIO mode
        inRing[0][static_cast<size_t>(ringWritePos)] = inL;
        inRing[1][static_cast<size_t>(ringWritePos)] = inR;

        if (!liveModeActive)
        {
            const double lpL = hprLp2[0].process(hprLp1[0].process(static_cast<double>(inL)));
            const double hpL = hprHp2[0].process(hprHp1[0].process(static_cast<double>(inL)));
            const double lpR = (numCh > 1) ? hprLp2[1].process(hprLp1[1].process(static_cast<double>(inR))) : lpL;
            const double hpR = (numCh > 1) ? hprHp2[1].process(hprHp1[1].process(static_cast<double>(inR))) : hpL;

            const double lpM = 0.5 * (lpL + lpR);
            const double hpM = 0.5 * (hpL + hpR);
            hprLfEnergySum += lpM * lpM;
            hprHfEnergySum += hpM * hpM;

            hprGain += hprSmoothAlpha * (hprTargetGain - hprGain);
            const double passHp = 1.0 - hprGain;
            psolaRing[0][static_cast<size_t>(ringWritePos)] = static_cast<float>(lpL + passHp * hpL);
            psolaRing[1][static_cast<size_t>(ringWritePos)] = static_cast<float>(lpR + passHp * hpR);
            resRing[0][static_cast<size_t>(ringWritePos)]   = static_cast<float>(hprGain * hpL);
            resRing[1][static_cast<size_t>(ringWritePos)]   = static_cast<float>(hprGain * hpR);
        }
        else
        {
            hprGain = 0.0;
            hprTargetGain = 0.0;
            psolaRing[0][static_cast<size_t>(ringWritePos)] = inL;
            psolaRing[1][static_cast<size_t>(ringWritePos)] = inR;
            resRing[0][static_cast<size_t>(ringWritePos)]   = 0.0f;
            resRing[1][static_cast<size_t>(ringWritePos)]   = 0.0f;
        }

        // Smooth parameters & MIDI expression
        powerGain += smoothAlpha * (targetPower - powerGain);
        smoothedMix += smoothAlpha * (targetMix - smoothedMix);
        smoothedOutGain += smoothAlpha * (targetOutGain - smoothedOutGain);
        smoothedFormantSt += smoothAlpha * (static_cast<double>(formantSt) - smoothedFormantSt);
        smoothedMidiPitchBend += smoothAlpha * (midiPitchBendSemis - smoothedMidiPitchBend);
        smoothedMidiModWheel += smoothAlpha * (midiModWheelNorm - smoothedMidiModWheel);

        midiVibPhase += midiVibInc;
        if (midiVibPhase >= 2.0 * nbundle::dsp::kPi)
            midiVibPhase -= 2.0 * nbundle::dsp::kPi;
        const double midiModVibSemis = useMidiTarget
            ? (smoothedMidiModWheel * 0.50 * std::sin(midiVibPhase))
            : 0.0;

        const double targetShiftGain = (unvoicedBypass && isUnvoiced) ? 0.0 : 1.0;
        const double uvAlpha = (targetShiftGain < unvoicedShiftGain) ? unvoicedAtkAlpha : unvoicedRelAlpha;
        unvoicedShiftGain += uvAlpha * (targetShiftGain - unvoicedShiftGain);

        // Compute pitch correction ratio (Note Transition, Soft-Knee Tolerance, Correction Amount, Humanize & Vibrato)
        if (isVoiced && !isUnvoiced && scale != params::kScaleBypass)
        {
            slowMidi += slowMidiAlpha * (detectedMidi - slowMidi);

            const double baseQuantized = useMidiTarget
                ? static_cast<double>(activeMidiNote)
                : quantizeMidiNote(detectedMidi, key, scale, customMask);

            if (!slewInitialized)
            {
                slewedQuantizedMidi = baseQuantized;
                lastQuantizedMidi = baseQuantized;
                slewInitialized = true;
            }
            else
            {
                slewedQuantizedMidi += noteTransAlpha * (baseQuantized - slewedQuantizedMidi);
            }

            // Track sustain duration on the current target note
            if (std::abs(baseQuantized - lastQuantizedMidi) >= 0.5)
            {
                lastQuantizedMidi = baseQuantized;
                noteSustainSec = 0.0;
                vibratoBp.reset();
            }
            else
            {
                noteSustainSec = std::min(10.0, noteSustainSec + invSr);
            }

            const double midiBendOffset = useMidiTarget ? smoothedMidiPitchBend : 0.0;
            const double noteTarget = slewedQuantizedMidi + midiBendOffset;

            // Sustain-aware Humanize: fast attack on note onset, progressively relaxes retune speed on sustained notes
            const double humSustain = std::clamp((noteSustainSec - 0.05) / 0.35, 0.0, 1.0);
            const double effRetuneMs = static_cast<double>(retuneMs) + humNorm * humSustain * 140.0;
            const double effRetuneAlpha = (effRetuneMs <= 0.5)
                ? 1.0
                : (1.0 - std::exp(-1.0 / (sr * (effRetuneMs * 0.001))));

            const double humanizeOffset = humNorm * humSustain * 0.25
                                        * std::clamp(detectedMidi - noteTarget, -0.5, 0.5);

            // Band-limited 4-8 Hz Vibrato preservation gated by sustain (ignores fast note transitions)
            const double pitchDev = std::clamp(detectedMidi - noteTarget, -2.0, 2.0);
            const double vibBand = vibratoBp.process(pitchDev);
            const double vibSustain = std::clamp((noteSustainSec - 0.10) / 0.18, 0.0, 1.0);
            const double vibratoOffset = vibNorm * vibSustain * std::clamp(vibBand, -1.5, 1.5);

            // Soft-knee Tolerance / Deadzone around noteTarget (C1 continuous)
            const double rawErr = noteTarget - detectedMidi;
            const double absErr = std::abs(rawErr);
            double pullMag = absErr;
            if (tolSemis > 1.0e-5)
            {
                const double k0 = tolSemis * 0.75;
                const double k1 = tolSemis * 1.25;
                const double kw = k1 - k0;
                if (absErr <= k0)
                {
                    pullMag = 0.0;
                }
                else if (absErr < k1)
                {
                    const double d = absErr - k0;
                    pullMag = (d * d) / (2.0 * kw);
                }
                else
                {
                    pullMag = absErr - tolSemis;
                }
            }
            const double tolTargetMidi = detectedMidi + ((rawErr >= 0.0) ? pullMag : -pullMag);
            const double pullMidi = (tolTargetMidi + humanizeOffset + vibratoOffset) - detectedMidi;
            const double expressOffset = static_cast<double>(detuneCt) * 0.01 + midiModVibSemis;

            targetMidi = noteTarget + expressOffset;
            const double desiredMidi = detectedMidi + amountNorm * pullMidi + expressOffset;

            correctedMidi += effRetuneAlpha * (desiredMidi - correctedMidi);
            const double semiShift = std::clamp(correctedMidi - detectedMidi, -12.0, 12.0);
            const double targetRatio = std::pow(2.0, semiShift / 12.0);
            currentPitchRatio += ratioSmoothAlpha * (targetRatio - currentPitchRatio);
        }
        else if (isVoiced && !isUnvoiced && scale == params::kScaleBypass)
        {
            noteSustainSec = 0.0;
            slewInitialized = false;
            vibratoBp.reset();
            targetMidi = detectedMidi + static_cast<double>(detuneCt) * 0.01;
            correctedMidi = targetMidi;
            const double targetRatio = std::pow(2.0, static_cast<double>(detuneCt) * 0.01 / 12.0);
            currentPitchRatio += smoothAlpha * (targetRatio - currentPitchRatio);
        }
        else
        {
            noteSustainSec = 0.0;
            slewInitialized = false;
            vibratoBp.reset();
            currentPitchRatio += smoothAlpha * (1.0 - currentPitchRatio);
        }

        // Peak/GCI-locked TD-PSOLA synthesis clock
        synthCountdown -= 1.0;
        while (synthCountdown <= 0.0)
        {
            const double pIn = isVoiced
                ? std::clamp(sr / std::max(rangeMinHz, detectedHz), sr / 1250.0, sr / 50.0)
                : (sr / 150.0);
            const double pOut = std::clamp(pIn / std::clamp(currentPitchRatio, 0.5, 2.0), 16.0, static_cast<double>(outLookback - 16));
            const double formantRatio = std::pow(2.0, std::clamp(smoothedFormantSt, -12.0, 12.0) / 12.0);

            const double nominalSample = totalSamples - static_cast<double>(inLookback);
            double analysisCenter = static_cast<double>(ringWritePos - inLookback);
            double epochShift = 0.0;

            if (isVoiced)
            {
                // Step nominal epoch by integer input periods, then snap to local waveform peak / GCI within +/-0.45 period
                const double diff = nominalSample - lastEpochSample;
                const double periods = std::round(diff / pIn);
                const double candidateEpoch = lastEpochSample + periods * pIn;
                const double candidateCenter = static_cast<double>(ringWritePos - inLookback) + (candidateEpoch - nominalSample);
                const double maxEpochShift = std::min(0.95 * pIn, static_cast<double>(inLookback) * 0.45);
                const double gciDelta = refineGciOffset(candidateCenter, pIn, std::min(0.45 * pIn, maxEpochShift));

                epochShift = std::clamp((candidateEpoch + gciDelta) - nominalSample, -maxEpochShift, maxEpochShift);
                lastEpochSample = nominalSample + epochShift;
                analysisCenter = static_cast<double>(ringWritePos - inLookback) + epochShift;
            }
            else
            {
                lastEpochSample = nominalSample;
            }

            // Guarantee causal input reads even at +12 st formant shift in Live Mode
            const double maxHalfInput = std::max(32.0, (static_cast<double>(inLookback) - std::abs(epochShift) - 8.0) / std::max(1.0, formantRatio));
            const double halfW = std::clamp(std::max(pIn, pOut), 32.0, std::min(static_cast<double>(outLookback - 16), maxHalfInput));
            const int halfWi = static_cast<int>(std::floor(halfW));

            const int outCenter = ringWritePos;

            // Fast cosine recurrence for Hann window: w(k) = 0.5 * (1 + cos(k * dTheta))
            const double dTheta = nbundle::dsp::kPi / halfW;
            const double cosD = std::cos(dTheta);
            const double twoCosD = 2.0 * cosD;
            double cPrev2 = std::cos(static_cast<double>(-halfWi - 2) * dTheta);
            double cPrev1 = std::cos(static_cast<double>(-halfWi - 1) * dTheta);

            for (int k = -halfWi; k <= halfWi; ++k)
            {
                const double cCurr = twoCosD * cPrev1 - cPrev2;
                cPrev2 = cPrev1;
                cPrev1 = cCurr;

                const float w = 0.5f * (1.0f + static_cast<float>(cCurr));
                const double readPos = analysisCenter + static_cast<double>(k) * formantRatio;
                const int outIdx = (outCenter + k) & kRingMask;

                winRing[static_cast<size_t>(outIdx)] += w;
                for (int ch = 0; ch < numCh; ++ch)
                    outRing[static_cast<size_t>(ch)][static_cast<size_t>(outIdx)] += w * readCubic(ch, readPos);
            }

            synthCountdown += pOut;
        }

        // Read normalized wet output & time-aligned dry signal
        const int readOutIdx = (ringWritePos - outLookback) & kRingMask;
        const int readDryIdx = (ringWritePos - totalLatencySamples) & kRingMask;
        const float wNorm = 1.0f / std::max(1.0e-4f, winRing[static_cast<size_t>(readOutIdx)]);
        winRing[static_cast<size_t>(readOutIdx)] = 0.0f;

        float wetL = outRing[0][static_cast<size_t>(readOutIdx)] * wNorm;
        outRing[0][static_cast<size_t>(readOutIdx)] = 0.0f;
        const float dryL = inRing[0][static_cast<size_t>(readDryIdx)];

        float wetR = wetL;
        float dryR = dryL;
        if (numCh > 1)
        {
            wetR = outRing[1][static_cast<size_t>(readOutIdx)] * wNorm;
            outRing[1][static_cast<size_t>(readOutIdx)] = 0.0f;
            dryR = inRing[1][static_cast<size_t>(readDryIdx)];
        }

        wetL = static_cast<float>(dcBlockers[0].process(static_cast<double>(wetL)))
             + resRing[0][static_cast<size_t>(readDryIdx)];
        if (numCh > 1)
            wetR = static_cast<float>(dcBlockers[1].process(static_cast<double>(wetR)))
                 + resRing[1][static_cast<size_t>(readDryIdx)];
        else
            wetR = wetL;

        const float mixF = static_cast<float>(smoothedMix);
        const float outGainF = static_cast<float>(smoothedOutGain);
        const float pwrF = static_cast<float>(powerGain);
        const float shiftGainF = static_cast<float>(unvoicedShiftGain);

        const float effWetL = dryL + shiftGainF * (wetL - dryL);
        const float effWetR = dryR + shiftGainF * (wetR - dryR);

        const float procL = (dryL * (1.0f - mixF) + effWetL * mixF) * outGainF;
        const float procR = (dryR * (1.0f - mixF) + effWetR * mixF) * outGainF;

        const float outL = dryL * (1.0f - pwrF) + procL * pwrF;
        const float outR = dryR * (1.0f - pwrF) + procR * pwrF;

        ch0[i] = outL;
        if (ch1 != nullptr)
            ch1[i] = outR;

        const float absOutL = std::abs(outL);
        const float absOutR = std::abs(outR);
        envOutL += (absOutL > envOutL ? envAtk : envRel) * (absOutL - envOutL);
        envOutR += (absOutR > envOutR ? envAtk : envRel) * (absOutR - envOutR);

        ringWritePos = (ringWritePos + 1) & kRingMask;
        totalSamples += 1.0;

        if (++historyHopCounter >= historyHopSamples)
        {
            historyHopCounter = 0;
            const uint32_t wp = historyWritePos.load(std::memory_order_relaxed);
            pitchHistory[wp].store(isVoiced ? static_cast<float>(detectedMidi) : 0.0f, std::memory_order_relaxed);
            targetHistory[wp].store(isVoiced ? static_cast<float>(correctedMidi) : 0.0f, std::memory_order_relaxed);
            historyWritePos.store((wp + 1u) % static_cast<uint32_t>(kHistorySize), std::memory_order_release);
        }
    }

    meterInLDb.store(static_cast<float>(nbundle::dsp::linToDb(envInL)), std::memory_order_relaxed);
    meterInRDb.store(static_cast<float>(nbundle::dsp::linToDb(envInR)), std::memory_order_relaxed);
    meterOutLDb.store(static_cast<float>(nbundle::dsp::linToDb(envOutL)), std::memory_order_relaxed);
    meterOutRDb.store(static_cast<float>(nbundle::dsp::linToDb(envOutR)), std::memory_order_relaxed);
    meterVoiced.store(isVoiced, std::memory_order_relaxed);
    meterUnvoiced.store(isUnvoiced, std::memory_order_relaxed);
    meterConfidence.store(static_cast<float>(pitchConfidence), std::memory_order_relaxed);
    meterMidiActive.store(useMidiTarget, std::memory_order_relaxed);
    meterMidiNote.store(activeMidiNote, std::memory_order_relaxed);
    meterLiveMode.store(liveModeActive, std::memory_order_relaxed);
    meterLatencySamples.store(totalLatencySamples, std::memory_order_relaxed);

    if (isVoiced)
    {
        const double qMidi = useMidiTarget
            ? (static_cast<double>(activeMidiNote) + smoothedMidiPitchBend)
            : quantizeMidiNote(detectedMidi, key, scale, customMask);
        meterDetectedHz.store(static_cast<float>(detectedHz), std::memory_order_relaxed);
        meterTargetHz.store(static_cast<float>(midiToHz(correctedMidi, refPitchHz)), std::memory_order_relaxed);
        meterDetectedMidi.store(static_cast<float>(detectedMidi), std::memory_order_relaxed);
        meterTargetMidi.store(static_cast<float>(targetMidi), std::memory_order_relaxed);
        meterCentsError.store(static_cast<float>((detectedMidi - qMidi) * 100.0), std::memory_order_relaxed);
        meterCorrCents.store(static_cast<float>((correctedMidi - detectedMidi) * 100.0), std::memory_order_relaxed);
    }
    else
    {
        meterDetectedHz.store(0.0f, std::memory_order_relaxed);
        meterTargetHz.store(0.0f, std::memory_order_relaxed);
        meterCentsError.store(0.0f, std::memory_order_relaxed);
        meterCorrCents.store(0.0f, std::memory_order_relaxed);
    }
}
} // namespace NTune

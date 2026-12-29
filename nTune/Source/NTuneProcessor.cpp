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

void Processor::applyJustIntonationForKey(int rootKey) noexcept
{
    // Pure 5-limit Just Intonation deviations from 12-TET in cents
    constexpr std::array<float, 12> kJiOffsets {{
        0.0f, 11.73f, 3.91f, 15.64f, -13.69f, -1.96f, -9.78f, 1.96f, 13.69f, -15.64f, -3.91f, -11.73f
    }};
    const int root = ((rootKey % 12) + 12) % 12;
    for (int deg = 0; deg < 12; ++deg)
        pitchClassFineCents[static_cast<size_t>((root + deg) % 12)].store(kJiOffsets[static_cast<size_t>(deg)], std::memory_order_relaxed);
}

void Processor::clearPitchClassFineCents() noexcept
{
    for (auto& c : pitchClassFineCents)
        c.store(0.0f, std::memory_order_relaxed);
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

void Processor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    cachedParams.power.bind(apvts, params::kPower, 1.0f);
    cachedParams.key.bind(apvts, params::kKey, 0.0f);
    cachedParams.scale.bind(apvts, params::kScale, 1.0f);
    cachedParams.scaleMask.bind(apvts, params::kScaleMask, 4095.0f);
    cachedParams.unvoicedBypass.bind(apvts, params::kUnvoicedBypass, 1.0f);
    cachedParams.liveMode.bind(apvts, params::kLiveMode, 0.0f);
    cachedParams.voiceRange.bind(apvts, params::kVoiceRange, 0.0f);
    cachedParams.midiTarget.bind(apvts, params::kMidiTarget, 0.0f);
    cachedParams.refPitch.bind(apvts, params::kRefPitch, 440.0f);
    cachedParams.retuneSpeed.bind(apvts, params::kRetuneSpeed, 25.0f);
    cachedParams.humanize.bind(apvts, params::kHumanize, 20.0f);
    cachedParams.vibrato.bind(apvts, params::kVibrato, 50.0f);
    cachedParams.amount.bind(apvts, params::kAmount, 100.0f);
    cachedParams.tolerance.bind(apvts, params::kTolerance, 0.0f);
    cachedParams.noteTransition.bind(apvts, params::kNoteTransition, 10.0f);
    cachedParams.formant.bind(apvts, params::kFormant, 0.0f);
    cachedParams.detune.bind(apvts, params::kDetune, 0.0f);
    cachedParams.mix.bind(apvts, params::kMix, 100.0f);
    cachedParams.output.bind(apvts, params::kOutput, 0.0f);
    cachedParams.graphMode.bind(apvts, params::kGraphMode, 0.0f);
    cachedParams.graphCapture.bind(apvts, params::kGraphCapture, 0.0f);
    cachedParams.justIntonation.bind(apvts, params::kJustIntonation, 0.0f);
    cachedParams.harmonyMode.bind(apvts, params::kHarmonyMode, 0.0f);
    cachedParams.harmonyMix.bind(apvts, params::kHarmonyMix, 0.0f);
    cachedParams.harmonySpread.bind(apvts, params::kHarmonySpread, 75.0f);
    cachedParams.harmonyVoice1.bind(apvts, params::kHarmonyVoice1, 4.0f);
    cachedParams.harmonyVoice2.bind(apvts, params::kHarmonyVoice2, 7.0f);
    paramsBound = true;
}

void Processor::publishGraphBlobsLocked() noexcept
{
    const int curSlot = activeGraphSlot.load(std::memory_order_relaxed);
    const int nextSlot = 1 - curSlot;
    auto& dst = graphSlots[static_cast<size_t>(nextSlot)];
    const int n = std::min(kMaxGraphBlobs, static_cast<int>(editableGraphBlobs.size()));
    dst.count = n;
    for (int i = 0; i < n; ++i)
        dst.blobs[static_cast<size_t>(i)] = editableGraphBlobs[static_cast<size_t>(i)];
    activeGraphSlot.store(nextSlot, std::memory_order_release);
}

int Processor::findGraphBlobAtTime(const GraphBlobSnapshot& snap, double timeSec) const noexcept
{
    int lo = 0;
    int hi = snap.count - 1;
    while (lo <= hi)
    {
        const int mid = (lo + hi) / 2;
        const auto& b = snap.blobs[static_cast<size_t>(mid)];
        if (timeSec < b.startSec)
            hi = mid - 1;
        else if (timeSec > b.endSec)
            lo = mid + 1;
        else
            return mid;
    }
    return -1;
}

int Processor::segmentCapturedPitchToBlobs(float minNoteSec, float splitSemiThreshold)
{
    const int nPts = std::min(kMaxCapturePoints, captureWriteCount.load(std::memory_order_acquire));
    std::vector<GraphPitchPoint> pts;
    pts.reserve(static_cast<size_t>(nPts));
    for (int i = 0; i < nPts && i < static_cast<int>(capturePoints.size()); ++i)
        pts.push_back(capturePoints[static_cast<size_t>(i)]);

    std::sort(pts.begin(), pts.end(), [](const GraphPitchPoint& a, const GraphPitchPoint& b)
    {
        return a.timeSec < b.timeSec;
    });

    const double minDur = std::max(0.02, static_cast<double>(minNoteSec));
    const double splitSt = std::max(0.25, static_cast<double>(splitSemiThreshold));
    constexpr double kMaxGapSec = 0.045;

    std::vector<GraphNoteBlob> blobs;
    bool inBlob = false;
    double blobStart = 0.0;
    double blobEnd = 0.0;
    double midiWeightedSum = 0.0;
    double weightSum = 0.0;
    int jumpConfirm = 0;

    auto flushBlob = [&]()
    {
        if (!inBlob)
            return;
        const double dur = blobEnd - blobStart;
        if (dur >= minDur && weightSum > 1.0e-6)
        {
            GraphNoteBlob b;
            b.startSec = blobStart;
            b.endSec = blobEnd;
            b.detectedMidi = static_cast<float>(midiWeightedSum / weightSum);
            b.targetMidi = std::round(b.detectedMidi);
            b.pitchDriftScale = 0.0f;
            b.vibratoScale = 1.0f;
            b.formantShiftSt = 0.0f;
            b.gainDb = 0.0f;
            b.muted = false;
            blobs.push_back(b);
        }
        inBlob = false;
        midiWeightedSum = 0.0;
        weightSum = 0.0;
        jumpConfirm = 0;
    };

    for (size_t i = 0; i < pts.size(); ++i)
    {
        const auto& pt = pts[i];
        const bool voicedPt = (pt.midi > 12.0f && pt.confidence >= 0.55f);
        if (!voicedPt)
        {
            if (inBlob && (pt.timeSec - blobEnd) > kMaxGapSec)
                flushBlob();
            continue;
        }

        if (!inBlob)
        {
            inBlob = true;
            blobStart = pt.timeSec;
            blobEnd = pt.timeSec;
            const double w = static_cast<double>(pt.confidence);
            midiWeightedSum = static_cast<double>(pt.midi) * w;
            weightSum = w;
            jumpConfirm = 0;
            continue;
        }

        const double curMean = midiWeightedSum / std::max(1.0e-6, weightSum);
        const bool gapSplit = (pt.timeSec - blobEnd) > kMaxGapSec;
        const bool pitchJump = std::abs(static_cast<double>(pt.midi) - curMean) >= splitSt;

        if (gapSplit)
        {
            flushBlob();
            inBlob = true;
            blobStart = pt.timeSec;
            blobEnd = pt.timeSec;
            const double w = static_cast<double>(pt.confidence);
            midiWeightedSum = static_cast<double>(pt.midi) * w;
            weightSum = w;
        }
        else if (pitchJump)
        {
            // Look ahead 1 point to confirm a genuine note change rather than a 1-frame pitch glitch
            bool confirmed = false;
            if (i + 1 < pts.size() && pts[i + 1].midi > 12.0f
                && std::abs(static_cast<double>(pts[i + 1].midi) - static_cast<double>(pt.midi)) < splitSt)
            {
                confirmed = true;
            }
            if (confirmed || ++jumpConfirm >= 2)
            {
                flushBlob();
                inBlob = true;
                blobStart = pt.timeSec;
                blobEnd = pt.timeSec;
                const double w = static_cast<double>(pt.confidence);
                midiWeightedSum = static_cast<double>(pt.midi) * w;
                weightSum = w;
            }
        }
        else
        {
            jumpConfirm = 0;
            blobEnd = pt.timeSec;
            const double w = static_cast<double>(pt.confidence);
            midiWeightedSum += static_cast<double>(pt.midi) * w;
            weightSum += w;
        }
    }
    flushBlob();

    setGraphBlobs(blobs);
    return static_cast<int>(blobs.size());
}

std::vector<GraphNoteBlob> Processor::getGraphBlobs() const
{
    const juce::SpinLock::ScopedLockType sl(graphEditLock);
    return editableGraphBlobs;
}

void Processor::setGraphBlobs(const std::vector<GraphNoteBlob>& blobs)
{
    const juce::SpinLock::ScopedLockType sl(graphEditLock);
    editableGraphBlobs = blobs;
    std::sort(editableGraphBlobs.begin(), editableGraphBlobs.end(), [](const GraphNoteBlob& a, const GraphNoteBlob& b)
    {
        return a.startSec < b.startSec;
    });
    if (static_cast<int>(editableGraphBlobs.size()) > kMaxGraphBlobs)
        editableGraphBlobs.resize(static_cast<size_t>(kMaxGraphBlobs));
    publishGraphBlobsLocked();
}

void Processor::clearGraphBlobs()
{
    const juce::SpinLock::ScopedLockType sl(graphEditLock);
    editableGraphBlobs.clear();
    publishGraphBlobsLocked();
}

bool Processor::editGraphBlob(int index,
                              float newTargetMidi,
                              float pitchDriftScale,
                              float vibratoScale,
                              float formantShiftSt,
                              float gainDb,
                              bool muted)
{
    const juce::SpinLock::ScopedLockType sl(graphEditLock);
    if (index < 0 || index >= static_cast<int>(editableGraphBlobs.size()))
        return false;
    auto& b = editableGraphBlobs[static_cast<size_t>(index)];
    b.targetMidi      = std::clamp(newTargetMidi, 24.0f, 108.0f);
    b.pitchDriftScale = std::clamp(pitchDriftScale, 0.0f, 1.0f);
    b.vibratoScale    = std::clamp(vibratoScale, 0.0f, 2.0f);
    b.formantShiftSt  = std::clamp(formantShiftSt, -12.0f, 12.0f);
    b.gainDb          = std::clamp(gainDb, -24.0f, 12.0f);
    b.muted           = muted;
    publishGraphBlobsLocked();
    return true;
}

bool Processor::splitGraphBlob(int index, double splitTimeSec)
{
    const juce::SpinLock::ScopedLockType sl(graphEditLock);
    if (index < 0 || index >= static_cast<int>(editableGraphBlobs.size()))
        return false;
    if (static_cast<int>(editableGraphBlobs.size()) >= kMaxGraphBlobs)
        return false;
    const auto orig = editableGraphBlobs[static_cast<size_t>(index)];
    if (splitTimeSec <= orig.startSec + 0.015 || splitTimeSec >= orig.endSec - 0.015)
        return false;

    GraphNoteBlob right = orig;
    editableGraphBlobs[static_cast<size_t>(index)].endSec = splitTimeSec;
    right.startSec = splitTimeSec;
    editableGraphBlobs.insert(editableGraphBlobs.begin() + index + 1, right);
    publishGraphBlobsLocked();
    return true;
}

bool Processor::joinGraphBlobs(int indexA, int indexB)
{
    const juce::SpinLock::ScopedLockType sl(graphEditLock);
    const int n = static_cast<int>(editableGraphBlobs.size());
    if (indexA < 0 || indexB < 0 || indexA >= n || indexB >= n || indexA == indexB)
        return false;
    const int lo = std::min(indexA, indexB);
    const int hi = std::max(indexA, indexB);
    if (hi != lo + 1)
        return false;

    auto& a = editableGraphBlobs[static_cast<size_t>(lo)];
    const auto& b = editableGraphBlobs[static_cast<size_t>(hi)];
    const double durA = std::max(1.0e-3, a.endSec - a.startSec);
    const double durB = std::max(1.0e-3, b.endSec - b.startSec);
    a.endSec = std::max(a.endSec, b.endSec);
    a.detectedMidi = static_cast<float>((a.detectedMidi * durA + b.detectedMidi * durB) / (durA + durB));
    editableGraphBlobs.erase(editableGraphBlobs.begin() + hi);
    publishGraphBlobsLocked();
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
        const int oldOut = outLookback;
        const int oldTot = totalLatencySamples;
        const bool doCrossfade = latencyModeInitialized && totalSamples > 64.0 && modeFadeLen > 0
                              && !modeFadeBuf[0].empty() && !inRing[0].empty();

        if (doCrossfade)
        {
            const int fadeN = std::min(modeFadeLen, static_cast<int>(modeFadeBuf[0].size()));
            for (int k = 0; k < fadeN; ++k)
            {
                const int oldOutIdx = (ringWritePos - oldOut + k) & kRingMask;
                const int oldDryIdx = (ringWritePos - oldTot + k) & kRingMask;
                const float wVal = (k < oldOut) ? winRing[static_cast<size_t>(oldOutIdx)] : 0.0f;
                const bool useOldWet = (wVal > 0.1f);
                const float invW = useOldWet ? (1.0f / std::max(0.25f, wVal)) : 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto c = static_cast<size_t>(ch);
                    modeFadeBuf[c][static_cast<size_t>(k)] = useOldWet
                        ? (outRing[c][static_cast<size_t>(oldOutIdx)] * invW + resRing[c][static_cast<size_t>(oldDryIdx)])
                        : inRing[c][static_cast<size_t>(oldDryIdx)];
                }
            }
            modeFadeActiveLen = fadeN;
            modeFadePos = 0;
        }

        inLookback = newIn;
        outLookback = newOut;
        totalLatencySamples = inLookback + outLookback;
        liveModeActive = wantLiveMode;
        latencyModeInitialized = true;

        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill(outRing[static_cast<size_t>(ch)].begin(), outRing[static_cast<size_t>(ch)].end(), 0.0f);
            std::fill(resRing[static_cast<size_t>(ch)].begin(), resRing[static_cast<size_t>(ch)].end(), 0.0f);
        }
        std::fill(winRing.begin(), winRing.end(), 0.0f);

        // Pre-seed the pending output lookback window from time-aligned ring history so there is ZERO silence dropout
        if (doCrossfade)
        {
            for (int k = 0; k < outLookback; ++k)
            {
                const int dstIdx = (ringWritePos - outLookback + k) & kRingMask;
                const int srcIdx = (ringWritePos - totalLatencySamples + k) & kRingMask;
                winRing[static_cast<size_t>(dstIdx)] = 1.0f;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto c = static_cast<size_t>(ch);
                    outRing[c][static_cast<size_t>(dstIdx)] = liveModeActive
                        ? inRing[c][static_cast<size_t>(srcIdx)]
                        : dryApRing[c][static_cast<size_t>(srcIdx)];
                }
            }
        }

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
    yinFrameRate = yinSr / static_cast<double>(std::max(1, yinHopSize));
    yinHopSec = 1.0 / std::max(20.0, yinFrameRate);

    yinInputBuf.assign(kYinRingSize, 0.0f);
    yinWorkBuf.assign(static_cast<size_t>(yinWindowSize + yinMaxTau + 4), 0.0f);
    yinDiffBuf.assign(static_cast<size_t>(yinMaxTau + 2), 0.0f);
    yinCmndfBuf.assign(static_cast<size_t>(yinMaxTau + 2), 1.0f);

    // 2nd-order Butterworth HPF + anti-aliasing LPF before 2x decimation into YIN
    yinPreHpf.setHighpass(sr, 55.0, 0.70710678);
    yinPreLpf.setLowpass(sr, std::min(2200.0, sr * 0.18), 0.70710678);

    // Band-limited vocal vibrato extractor (4-8 Hz passband, center 5.8 Hz) designed at YIN frame rate (~125 Hz)
    // so pole radii remain numerically rock-solid across 44.1-192 kHz audio sample rates.
    {
        const double w0 = nbundle::dsp::kTwoPi * 5.8 / std::max(30.0, yinFrameRate);
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * 1.15);
        const double inv = 1.0 / (1.0 + alpha);
        vibratoBp.b0 = alpha * inv;
        vibratoBp.b1 = 0.0;
        vibratoBp.b2 = -alpha * inv;
        vibratoBp.a1 = -2.0 * cw * inv;
        vibratoBp.a2 = (1.0 - alpha) * inv;
        vibratoBp.reset();
    }
    vibSmoothAlpha = 1.0 - std::exp(-1.0 / (sr * 0.008));

    // LR4 5.0 kHz crossover for STUDIO Harmonic + Residual (HPR) breath preservation
    // (above singing formant harmonics so tonal voice shifts cleanly without beating, capturing breath aspiration >=5 kHz)
    const double hprFc = std::min(5000.0, sr * 0.35);
    modeFadeLen = std::clamp(static_cast<int>(std::round(sr * 0.010)), 64, 2048);
    for (int ch = 0; ch < 2; ++ch)
    {
        inRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        dryApRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        psolaRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        resRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        outRing[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        modeFadeBuf[static_cast<size_t>(ch)].assign(static_cast<size_t>(modeFadeLen), 0.0f);
        dcBlockers[static_cast<size_t>(ch)].prepare(sr, 5.0);
        hprLp1[static_cast<size_t>(ch)].setLowpass(sr, hprFc, 0.70710678);
        hprLp2[static_cast<size_t>(ch)].setLowpass(sr, hprFc, 0.70710678);
        hprHp1[static_cast<size_t>(ch)].setHighpass(sr, hprFc, 0.70710678);
        hprHp2[static_cast<size_t>(ch)].setHighpass(sr, hprFc, 0.70710678);
    }
    winRing.assign(kRingSize, 0.0f);
    hpHistRing.assign(kHpHistSize, 0.0f);
    for (int hv = 0; hv < kMaxHarmonyVoices; ++hv)
    {
        harmOutRing[static_cast<size_t>(hv)].assign(kRingSize, 0.0f);
        harmWinRing[static_cast<size_t>(hv)].assign(kRingSize, 0.0f);
        harmCountdown[static_cast<size_t>(hv)] = 0.0;
        harmRatio[static_cast<size_t>(hv)] = 1.0;
    }
    if (static_cast<int>(capturePoints.size()) < kMaxCapturePoints)
        capturePoints.assign(kMaxCapturePoints, GraphPitchPoint {});

    activeVoiceRange = -1;
    updateVoiceRange(0);

    inLookback = 0;
    outLookback = 0;
    latencyModeInitialized = false;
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
        std::fill(dryApRing[static_cast<size_t>(ch)].begin(), dryApRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(psolaRing[static_cast<size_t>(ch)].begin(), psolaRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(resRing[static_cast<size_t>(ch)].begin(), resRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(outRing[static_cast<size_t>(ch)].begin(), outRing[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(modeFadeBuf[static_cast<size_t>(ch)].begin(), modeFadeBuf[static_cast<size_t>(ch)].end(), 0.0f);
        dcBlockers[static_cast<size_t>(ch)].reset();
        hprLp1[static_cast<size_t>(ch)].reset();
        hprLp2[static_cast<size_t>(ch)].reset();
        hprHp1[static_cast<size_t>(ch)].reset();
        hprHp2[static_cast<size_t>(ch)].reset();
    }
    std::fill(winRing.begin(), winRing.end(), 0.0f);
    std::fill(hpHistRing.begin(), hpHistRing.end(), 0.0f);
    for (int hv = 0; hv < kMaxHarmonyVoices; ++hv)
    {
        std::fill(harmOutRing[static_cast<size_t>(hv)].begin(), harmOutRing[static_cast<size_t>(hv)].end(), 0.0f);
        std::fill(harmWinRing[static_cast<size_t>(hv)].begin(), harmWinRing[static_cast<size_t>(hv)].end(), 0.0f);
        harmCountdown[static_cast<size_t>(hv)] = 0.0;
        harmRatio[static_cast<size_t>(hv)] = 1.0;
    }
    smoothedHarmMix = 0.0;
    smoothedBlobGain = 1.0;
    hpHistWritePos = 0;
    hprGain = 0.0;
    hprTargetGain = 0.0;
    hprLfEnergySum = 0.0;
    hprHfEnergySum = 0.0;
    hprHfAutoSum = 0.0;
    ringWritePos = 0;
    modeFadeActiveLen = 0;
    modeFadePos = 0;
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
    lastNoteTarget = 69.0;
    slewInitialized = false;
    noteSustainSec = 0.0;
    vibBandTarget = 0.0;
    smoothedVibBand = 0.0;
    pitchConfidence = 0.0;
    isVoiced = false;
    voicingHangoverSec = 0.0;
    prevYinTau = 0.0;
    pendingJumpMidi = 69.0;
    octaveJumpConfirmCount = 0;
    isUnvoiced = false;
    unvoicedShiftGain = 1.0;
    currentPitchRatio = 1.0;
    cachedTargetRatio = 1.0;
    cachedRetuneAlpha = 1.0;
    lastEffRetuneMs = -1.0;
    cachedFormantRatio = 1.0;
    cachedFormantSt = 0.0;
    controlCounter = 0;

    heldMidiCount = 0;
    activeMidiNote = -1;
    midiPitchBendSemis = 0.0;
    smoothedMidiPitchBend = 0.0;
    midiModWheelNorm = 0.0;
    smoothedMidiModWheel = 0.0;
    midiVibCos = 1.0;
    midiVibSin = 0.0;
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
    meterGraphModeActive.store(false, std::memory_order_relaxed);
    meterActiveGraphBlob.store(-1, std::memory_order_relaxed);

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
    auto handleUnvoicedFrame = [&](bool hardSilence)
    {
        if (!hardSilence && isVoiced && voicingHangoverSec > 0.0)
        {
            voicingHangoverSec = std::max(0.0, voicingHangoverSec - yinHopSec);
            pitchConfidence *= 0.85;
            return;
        }
        isVoiced = false;
        voicingHangoverSec = 0.0;
        pitchConfidence = 0.0;
        octaveJumpConfirmCount = 0;
    };

    if (rms < 0.0018f) // ~ -55 dBFS noise floor gate
    {
        handleUnvoicedFrame(rms < 0.0004f);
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
        handleUnvoicedFrame(false);
        return;
    }

    // Octave-jump candidate guard: if already voiced and bestTau jumped near 2x or 0.5x prevYinTau
    // while a valid local CMNDF minimum (< 0.25) exists near prevYinTau, stay on the fundamental.
    if (isVoiced && prevYinTau >= static_cast<double>(minTau) && prevYinTau <= static_cast<double>(maxTau))
    {
        const double ratio = static_cast<double>(bestTau) / prevYinTau;
        const bool looksLikeOctaveFlip = (ratio > 1.75 && ratio < 2.25) || (ratio > 0.44 && ratio < 0.57);
        if (looksLikeOctaveFlip)
        {
            const int lo = std::max(minTau, static_cast<int>(std::floor(prevYinTau * 0.86)));
            const int hi = std::min(maxTau, static_cast<int>(std::ceil(prevYinTau * 1.14)));
            int localBest = -1;
            float localMin = 0.26f;
            for (int t = lo; t <= hi; ++t)
            {
                const float v = yinCmndfBuf[static_cast<size_t>(t)];
                if (v < localMin)
                {
                    localMin = v;
                    localBest = t;
                }
            }
            if (localBest >= minTau)
                bestTau = localBest;
        }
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
        handleUnvoicedFrame(false);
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
        lastNoteTarget = detectedMidi;
        slewInitialized = false;
        noteSustainSec = 0.0;
        vibratoBp.reset();
        vibBandTarget = 0.0;
        smoothedVibBand = 0.0;
        octaveJumpConfirmCount = 0;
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
        const double jumpSt = std::abs(newMidi - detectedMidi);
        if (jumpSt >= 9.0)
        {
            // Require 2 consecutive consistent frames before accepting a large / octave jump
            if (octaveJumpConfirmCount > 0 && std::abs(newMidi - pendingJumpMidi) < 1.5)
                ++octaveJumpConfirmCount;
            else
            {
                pendingJumpMidi = newMidi;
                octaveJumpConfirmCount = 1;
            }
            if (octaveJumpConfirmCount < 2)
                return;
        }
        octaveJumpConfirmCount = 0;
        detectedHz = freq;
        detectedMidi = newMidi;
    }

    isVoiced = true;
    voicingHangoverSec = 0.030; // 30 ms hangover bridges breathy dips without mid-syllable flips
    prevYinTau = betterTau;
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

void Processor::process(juce::AudioBuffer<float>& buffer,
                        const juce::MidiBuffer& midi,
                        juce::AudioProcessorValueTreeState& apvts,
                        double playheadTimeSec)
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

    if (!paramsBound)
        bindParameters(apvts);

    const bool powerOn        = cachedParams.power.loadBool();
    const int key             = cachedParams.key.loadInt();
    const int scale           = cachedParams.scale.loadInt();
    const int customMask      = cachedParams.scaleMask.loadInt();
    const bool unvoicedBypass = cachedParams.unvoicedBypass.loadBool();
    const bool liveMode       = cachedParams.liveMode.loadBool();
    const int voiceRange      = cachedParams.voiceRange.loadInt();
    const bool midiTargetOn   = cachedParams.midiTarget.loadBool();
    const float refPitchVal   = cachedParams.refPitch.load();
    const float retuneMs      = cachedParams.retuneSpeed.load();
    const float humanizePct   = cachedParams.humanize.load();
    const float vibratoPct    = cachedParams.vibrato.load();
    const float amountPct     = cachedParams.amount.load();
    const float toleranceCt   = cachedParams.tolerance.load();
    const float noteTransMs   = cachedParams.noteTransition.load();
    const float formantSt     = cachedParams.formant.load();
    const float detuneCt      = cachedParams.detune.load();
    const float mixPct        = cachedParams.mix.load();
    const float outDb         = cachedParams.output.load();

    // Sync newly exposed APVTS Harmony & Just Intonation controls only on value change
    // so direct programmatic calls (setHarmonyMode / applyJustIntonationForKey) are preserved.
    const bool apvtsGraphMode    = cachedParams.graphMode.loadBool();
    const bool apvtsGraphCapture = cachedParams.graphCapture.loadBool();
    if (apvtsGraphCapture && !lastApvtsGraphCapture)
        clearGraphCapture();
    lastApvtsGraphCapture = apvtsGraphCapture;

    const int gmOv = graphModeOverride.load(std::memory_order_relaxed);
    const int gcOv = graphCaptureOverride.load(std::memory_order_relaxed);
    const bool graphModeActive    = (gmOv >= 0) ? (gmOv != 0) : apvtsGraphMode;
    const bool graphCaptureActive = (gcOv >= 0) ? (gcOv != 0) : apvtsGraphCapture;

    const bool apvtsJi = cachedParams.justIntonation.loadBool();
    if (apvtsJi != lastApvtsJi || (apvtsJi && key != lastApvtsJiKey))
    {
        lastApvtsJi = apvtsJi;
        lastApvtsJiKey = key;
        if (apvtsJi)
            applyJustIntonationForKey(key);
        else
            clearPitchClassFineCents();
    }

    const int apvtsHMode    = cachedParams.harmonyMode.loadInt();
    const float apvtsHMix   = cachedParams.harmonyMix.load();
    const float apvtsHSpr   = cachedParams.harmonySpread.load();
    const float apvtsHV1    = cachedParams.harmonyVoice1.load();
    const float apvtsHV2    = cachedParams.harmonyVoice2.load();
    if (apvtsHMode != lastApvtsHarmMode)
    {
        lastApvtsHarmMode = apvtsHMode;
        harmMode.store(std::clamp(apvtsHMode, 0, 2), std::memory_order_relaxed);
        if (apvtsHMode == 1)
        {
            harmIntervalSt[0].store(apvtsHV1, std::memory_order_relaxed);
            harmVoiceGain[0].store(0.75f, std::memory_order_relaxed);
            harmIntervalSt[1].store(apvtsHV2, std::memory_order_relaxed);
            harmVoiceGain[1].store(0.75f, std::memory_order_relaxed);
        }
    }
    if (std::abs(apvtsHMix - lastApvtsHarmMix) > 0.05f)
    {
        lastApvtsHarmMix = apvtsHMix;
        harmMix.store(std::clamp(apvtsHMix * 0.01f, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    if (std::abs(apvtsHSpr - lastApvtsHarmSpread) > 0.05f)
    {
        lastApvtsHarmSpread = apvtsHSpr;
        harmSpread.store(std::clamp(apvtsHSpr * 0.01f, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    if (std::abs(apvtsHV1 - lastApvtsHarmV1) > 0.05f)
    {
        lastApvtsHarmV1 = apvtsHV1;
        harmIntervalSt[0].store(apvtsHV1, std::memory_order_relaxed);
        harmVoiceGain[0].store(0.75f, std::memory_order_relaxed);
    }
    if (std::abs(apvtsHV2 - lastApvtsHarmV2) > 0.05f)
    {
        lastApvtsHarmV2 = apvtsHV2;
        harmIntervalSt[1].store(apvtsHV2, std::memory_order_relaxed);
        harmVoiceGain[1].store(0.75f, std::memory_order_relaxed);
    }

    const auto& activeGraphSnap = graphSlots[static_cast<size_t>(activeGraphSlot.load(std::memory_order_acquire))];
    const double blockStartSec = (playheadTimeSec >= 0.0) ? playheadTimeSec : (totalSamples / sr);
    int lastActiveBlobIdx = -1;

    refPitchHz = std::clamp(static_cast<double>(refPitchVal), 415.0, 466.0);
    updateLatencyMode(liveMode);
    updateVoiceRange(voiceRange);

    const bool useMidiTarget = midiTargetOn && (activeMidiNote >= 0);

    const double targetPower = powerOn ? 1.0 : 0.0;
    const double targetMix = std::clamp(static_cast<double>(mixPct) * 0.01, 0.0, 1.0);
    const double targetOutGain = nbundle::dsp::dbToLin(static_cast<double>(outDb));
    const double detuneRatio = std::pow(2.0, static_cast<double>(detuneCt) * 0.01 / 12.0);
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
    const double midiVibInc = nbundle::dsp::kTwoPi * 5.5 * invSr;
    const double midiVibRotCos = std::cos(midiVibInc);
    const double midiVibRotSin = std::sin(midiVibInc);

    const float envAtk = 1.0f - static_cast<float>(std::exp(-1.0 / (sr * 0.010)));
    const float envRel = 1.0f - static_cast<float>(std::exp(-1.0 / (sr * 0.140)));

    // Force immediate control-rate refresh at start of block
    controlCounter = 0;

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

                // Lock-free pitch contour capture for Graph Mode auto-segmentation
                if (graphCaptureActive && !capturePoints.empty())
                {
                    const int wp = captureWriteCount.load(std::memory_order_relaxed);
                    if (wp < kMaxCapturePoints)
                    {
                        auto& pt = capturePoints[static_cast<size_t>(wp)];
                        pt.timeSec = blockStartSec + static_cast<double>(i) * invSr;
                        pt.midi = (isVoiced && !isUnvoiced) ? static_cast<float>(detectedMidi) : 0.0f;
                        pt.confidence = (isVoiced && !isUnvoiced) ? static_cast<float>(pitchConfidence) : 0.0f;
                        captureWriteCount.store(wp + 1, std::memory_order_release);
                    }
                }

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
                        // Route only aperiodic / unvoiced breath energy above 5 kHz into unshifted residual:
                        // periodic vocal harmonics have high pitch-period correlation (hfHarm -> 1), keeping hprTargetGain ~ 0
                        // so bright vocal harmonics shift cleanly without pitch-doubling; breath noise has hfHarm ~ 0 -> passes cleanly.
                        const double hprHfRatio = hprHfEnergySum / (hprLfEnergySum + 1.0e-12);
                        const double hfHarm = std::clamp(hprHfAutoSum / (hprHfEnergySum + 1.0e-12), 0.0, 1.0);
                        const double hfUnvoicedProb = std::clamp(1.0 - hfHarm * 1.45, 0.0, 1.0);
                        const double hfPresence = std::clamp((hprHfRatio - 0.0015) / 0.015, 0.0, 1.0);
                        hprTargetGain = std::clamp(hfUnvoicedProb * hfPresence, 0.0, 1.0);
                    }
                    else
                    {
                        hprTargetGain = 0.0;
                    }

                    // Frame-rate (~125 Hz) band-limited 5.8 Hz vibrato extraction (numerically stable at all sample rates)
                    if (isVoiced && !isUnvoiced && scale != params::kScaleBypass)
                    {
                        const double pitchDev = std::clamp(detectedMidi - lastNoteTarget, -2.0, 2.0);
                        vibBandTarget = std::clamp(vibratoBp.process(pitchDev), -1.5, 1.5);
                    }
                    else
                    {
                        vibBandTarget = 0.0;
                    }

                    frameEnergySum = 0.0;
                    frameLfEnergySum = 0.0;
                    frameHfEnergySum = 0.0;
                    hprLfEnergySum = 0.0;
                    hprHfEnergySum = 0.0;
                    hprHfAutoSum = 0.0;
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
            const int pitchLag = (isVoiced && detectedHz > 40.0)
                ? std::clamp(static_cast<int>(std::lround(sr / detectedHz)), 8, kHpHistSize - 2)
                : 128;
            const double hpPrev = static_cast<double>(hpHistRing[static_cast<size_t>((hpHistWritePos - pitchLag) & kHpHistMask)]);
            hpHistRing[static_cast<size_t>(hpHistWritePos)] = static_cast<float>(hpM);
            hpHistWritePos = (hpHistWritePos + 1) & kHpHistMask;

            hprLfEnergySum += lpM * lpM;
            hprHfEnergySum += hpM * hpM;
            hprHfAutoSum   += hpM * hpPrev;

            hprGain += hprSmoothAlpha * (hprTargetGain - hprGain);
            const double passHp = 1.0 - hprGain;
            dryApRing[0][static_cast<size_t>(ringWritePos)] = static_cast<float>(lpL + hpL);
            dryApRing[1][static_cast<size_t>(ringWritePos)] = static_cast<float>(lpR + hpR);
            psolaRing[0][static_cast<size_t>(ringWritePos)] = static_cast<float>(lpL + passHp * hpL);
            psolaRing[1][static_cast<size_t>(ringWritePos)] = static_cast<float>(lpR + passHp * hpR);
            resRing[0][static_cast<size_t>(ringWritePos)]   = static_cast<float>(hprGain * hpL);
            resRing[1][static_cast<size_t>(ringWritePos)]   = static_cast<float>(hprGain * hpR);
        }
        else
        {
            hprGain = 0.0;
            hprTargetGain = 0.0;
            dryApRing[0][static_cast<size_t>(ringWritePos)] = inL;
            dryApRing[1][static_cast<size_t>(ringWritePos)] = inR;
            psolaRing[0][static_cast<size_t>(ringWritePos)] = inL;
            psolaRing[1][static_cast<size_t>(ringWritePos)] = inR;
            resRing[0][static_cast<size_t>(ringWritePos)]   = 0.0f;
            resRing[1][static_cast<size_t>(ringWritePos)]   = 0.0f;
        }

        // Graph Mode timeline lookup (zero-alloc, wait-free double-buffered snapshot)
        const double sampleTimeSec = blockStartSec + static_cast<double>(i) * invSr;
        int curBlobIdx = -1;
        double targetBlobGain = 1.0;
        double blobFormantOffsetSt = 0.0;
        if (graphModeActive && activeGraphSnap.count > 0)
        {
            curBlobIdx = findGraphBlobAtTime(activeGraphSnap, sampleTimeSec);
            if (curBlobIdx >= 0)
            {
                const auto& b = activeGraphSnap.blobs[static_cast<size_t>(curBlobIdx)];
                targetBlobGain = b.muted ? 0.0 : nbundle::dsp::dbToLin(static_cast<double>(b.gainDb));
                blobFormantOffsetSt = static_cast<double>(b.formantShiftSt);
                lastActiveBlobIdx = curBlobIdx;
            }
        }
        smoothedBlobGain += smoothAlpha * (targetBlobGain - smoothedBlobGain);

        // Smooth parameters & MIDI expression
        powerGain += smoothAlpha * (targetPower - powerGain);
        smoothedMix += smoothAlpha * (targetMix - smoothedMix);
        smoothedOutGain += smoothAlpha * (targetOutGain - smoothedOutGain);
        smoothedFormantSt += smoothAlpha * (static_cast<double>(formantSt) + blobFormantOffsetSt - smoothedFormantSt);
        smoothedMidiPitchBend += smoothAlpha * (midiPitchBendSemis - smoothedMidiPitchBend);
        smoothedMidiModWheel += smoothAlpha * (midiModWheelNorm - smoothedMidiModWheel);
        smoothedVibBand += vibSmoothAlpha * (vibBandTarget - smoothedVibBand);

        // Quadrature oscillator for MIDI CC1 vibrato (zero per-sample sin/cos)
        {
            const double nextCos = midiVibCos * midiVibRotCos - midiVibSin * midiVibRotSin;
            const double nextSin = midiVibSin * midiVibRotCos + midiVibCos * midiVibRotSin;
            midiVibCos = nextCos;
            midiVibSin = nextSin;
        }
        const double midiModVibSemis = useMidiTarget
            ? (smoothedMidiModWheel * 0.50 * midiVibSin)
            : 0.0;

        const double targetShiftGain = (unvoicedBypass && isUnvoiced) ? 0.0 : 1.0;
        const double uvAlpha = (targetShiftGain < unvoicedShiftGain) ? unvoicedAtkAlpha : unvoicedRelAlpha;
        unvoicedShiftGain += uvAlpha * (targetShiftGain - unvoicedShiftGain);

        const bool controlTick = (controlCounter == 0);
        if (++controlCounter >= 16)
            controlCounter = 0;

        // Compute pitch correction ratio (Graph Mode Blob OR Auto Scale / MIDI Target)
        if (graphModeActive && isVoiced && !isUnvoiced && scale != params::kScaleBypass)
        {
            if (curBlobIdx >= 0)
            {
                const auto& b = activeGraphSnap.blobs[static_cast<size_t>(curBlobIdx)];
                const double baseBlobMidi = static_cast<double>(b.targetMidi)
                    + static_cast<double>(b.pitchDriftScale) * (detectedMidi - static_cast<double>(b.detectedMidi));
                const double blobVib = static_cast<double>(b.vibratoScale) * smoothedVibBand;
                const double expressOffset = static_cast<double>(detuneCt) * 0.01;
                lastNoteTarget = static_cast<double>(b.targetMidi);
                targetMidi = baseBlobMidi + expressOffset;
                const double desiredMidi = baseBlobMidi + blobVib + expressOffset;
                const double gRetuneAlpha = (retuneMs <= 0.5f)
                    ? 1.0
                    : (1.0 - std::exp(-1.0 / (sr * (static_cast<double>(retuneMs) * 0.001))));
                correctedMidi += gRetuneAlpha * (desiredMidi - correctedMidi);
                if (controlTick)
                {
                    const double semiShift = std::clamp(correctedMidi - detectedMidi, -12.0, 12.0);
                    cachedTargetRatio = std::pow(2.0, semiShift / 12.0);
                }
                currentPitchRatio += ratioSmoothAlpha * (cachedTargetRatio - currentPitchRatio);
            }
            else
            {
                // Outside any Graph Mode blob: pass original pitch transparently
                targetMidi = detectedMidi;
                correctedMidi = detectedMidi;
                cachedTargetRatio = 1.0;
                currentPitchRatio += smoothAlpha * (1.0 - currentPitchRatio);
            }
        }
        else if (isVoiced && !isUnvoiced && scale != params::kScaleBypass)
        {
            slowMidi += slowMidiAlpha * (detectedMidi - slowMidi);

            double baseQuantized = useMidiTarget
                ? static_cast<double>(activeMidiNote)
                : quantizeMidiNote(detectedMidi, key, scale, customMask);
            const int qPc = ((static_cast<int>(std::lround(baseQuantized)) % 12) + 12) % 12;
            baseQuantized += static_cast<double>(pitchClassFineCents[static_cast<size_t>(qPc)].load(std::memory_order_relaxed)) * 0.01;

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
                vibBandTarget = 0.0;
                smoothedVibBand = 0.0;
            }
            else
            {
                noteSustainSec = std::min(10.0, noteSustainSec + invSr);
            }

            const double midiBendOffset = useMidiTarget ? smoothedMidiPitchBend : 0.0;
            const double noteTarget = slewedQuantizedMidi + midiBendOffset;
            lastNoteTarget = noteTarget;

            // Sustain-aware Humanize: control-rate exponential coefficient update (zero per-sample exp)
            const double humSustain = std::clamp((noteSustainSec - 0.05) / 0.35, 0.0, 1.0);
            const double effRetuneMs = static_cast<double>(retuneMs) + humNorm * humSustain * 140.0;
            if (controlTick || std::abs(effRetuneMs - lastEffRetuneMs) > 0.25)
            {
                lastEffRetuneMs = effRetuneMs;
                cachedRetuneAlpha = (effRetuneMs <= 0.5)
                    ? 1.0
                    : (1.0 - std::exp(-1.0 / (sr * (effRetuneMs * 0.001))));
            }

            const double humanizeOffset = humNorm * humSustain * 0.25
                                        * std::clamp(detectedMidi - noteTarget, -0.5, 0.5);

            // Frame-rate band-limited 4-8 Hz Vibrato preservation gated by sustain
            const double vibSustain = std::clamp((noteSustainSec - 0.10) / 0.18, 0.0, 1.0);
            const double vibratoOffset = vibNorm * vibSustain * smoothedVibBand;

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

            correctedMidi += cachedRetuneAlpha * (desiredMidi - correctedMidi);
            if (controlTick)
            {
                const double semiShift = std::clamp(correctedMidi - detectedMidi, -12.0, 12.0);
                cachedTargetRatio = std::pow(2.0, semiShift / 12.0);
            }
            currentPitchRatio += ratioSmoothAlpha * (cachedTargetRatio - currentPitchRatio);
        }
        else if (isVoiced && !isUnvoiced && scale == params::kScaleBypass)
        {
            noteSustainSec = 0.0;
            slewInitialized = false;
            vibratoBp.reset();
            vibBandTarget = 0.0;
            smoothedVibBand = 0.0;
            targetMidi = detectedMidi + static_cast<double>(detuneCt) * 0.01;
            correctedMidi = targetMidi;
            cachedTargetRatio = detuneRatio;
            currentPitchRatio += smoothAlpha * (detuneRatio - currentPitchRatio);
        }
        else
        {
            noteSustainSec = 0.0;
            slewInitialized = false;
            vibratoBp.reset();
            vibBandTarget = 0.0;
            smoothedVibBand = 0.0;
            cachedTargetRatio = 1.0;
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
            if (std::abs(smoothedFormantSt - cachedFormantSt) > 1.0e-4)
            {
                cachedFormantSt = smoothedFormantSt;
                cachedFormantRatio = std::pow(2.0, std::clamp(cachedFormantSt, -12.0, 12.0) / 12.0);
            }
            const double formantRatio = cachedFormantRatio;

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

            // Lock analysis grain half-width to pIn (never max(pIn, pOut)) so downward shifts never swallow
            // two consecutive glottal pulses into one grain, and guarantee causal input reads at +12 st formant.
            const double maxHalfInput = std::max(32.0, (static_cast<double>(inLookback) - std::abs(epochShift) - 8.0) / std::max(1.0, formantRatio));
            const double halfW = std::clamp(pIn, 32.0, std::min(static_cast<double>(outLookback - 16), maxHalfInput));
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

        // Optional 4-Voice Polyphonic Harmony TD-PSOLA Synthesis (skipped completely when harmMode == 0)
        const int activeHarmMode = harmMode.load(std::memory_order_relaxed);
        const double targetHarmMix = (activeHarmMode > 0 && isVoiced && !isUnvoiced)
            ? static_cast<double>(harmMix.load(std::memory_order_relaxed))
            : 0.0;
        smoothedHarmMix += smoothAlpha * (targetHarmMix - smoothedHarmMix);

        float harmMixL = 0.0f, harmMixR = 0.0f;
        if (activeHarmMode > 0 || smoothedHarmMix > 1.0e-4)
        {
            const float spread = harmSpread.load(std::memory_order_relaxed);
            const int readHarmIdx = (ringWritePos - outLookback) & kRingMask;
            const double pInBase = isVoiced
                ? std::clamp(sr / std::max(rangeMinHz, detectedHz), sr / 1250.0, sr / 50.0)
                : (sr / 150.0);
            const double maxHalfIn = std::max(32.0, (static_cast<double>(inLookback) - 8.0) / std::max(1.0, cachedFormantRatio));
            const double halfW = std::clamp(pInBase, 32.0, std::min(static_cast<double>(outLookback - 16), maxHalfIn));
            const int halfWi = static_cast<int>(std::floor(halfW));
            const double analysisCenter = static_cast<double>(ringWritePos - inLookback)
                + (lastEpochSample - (totalSamples - static_cast<double>(inLookback)));
            constexpr std::array<float, kMaxHarmonyVoices> panDirs { -1.0f, 1.0f, -0.55f, 0.55f };

            for (int hv = 0; hv < kMaxHarmonyVoices; ++hv)
            {
                const auto hs = static_cast<size_t>(hv);
                float vGain = 0.0f;
                double vTargetRatio = 1.0;

                if (activeHarmMode == 1) // Fixed Intervals
                {
                    vGain = harmVoiceGain[hs].load(std::memory_order_relaxed);
                    const float st = harmIntervalSt[hs].load(std::memory_order_relaxed);
                    if (vGain > 1.0e-4f && std::abs(st) > 1.0e-3f)
                    {
                        const double hMidi = correctedMidi + static_cast<double>(st);
                        vTargetRatio = std::pow(2.0, std::clamp(hMidi - detectedMidi, -12.0, 12.0) / 12.0);
                    }
                    else
                    {
                        vGain = 0.0f;
                    }
                }
                else if (activeHarmMode == 2 && hv < heldMidiCount) // Polyphonic MIDI Chord
                {
                    vGain = 0.70f;
                    const double hMidi = static_cast<double>(heldMidiNotes[hs]) + smoothedMidiPitchBend;
                    vTargetRatio = std::pow(2.0, std::clamp(hMidi - detectedMidi, -12.0, 12.0) / 12.0);
                }

                if (vGain > 1.0e-4f)
                {
                    harmRatio[hs] += ratioSmoothAlpha * (vTargetRatio - harmRatio[hs]);
                    harmCountdown[hs] -= 1.0;
                    while (harmCountdown[hs] <= 0.0)
                    {
                        const double pOutH = std::clamp(pInBase / std::clamp(harmRatio[hs], 0.5, 2.0),
                                                        16.0, static_cast<double>(outLookback - 16));
                        const double dTheta = nbundle::dsp::kPi / halfW;
                        const double twoCosD = 2.0 * std::cos(dTheta);
                        double cPrev2 = std::cos(static_cast<double>(-halfWi - 2) * dTheta);
                        double cPrev1 = std::cos(static_cast<double>(-halfWi - 1) * dTheta);
                        for (int k = -halfWi; k <= halfWi; ++k)
                        {
                            const double cCurr = twoCosD * cPrev1 - cPrev2;
                            cPrev2 = cPrev1;
                            cPrev1 = cCurr;
                            const float w = 0.5f * (1.0f + static_cast<float>(cCurr));
                            const double readPos = analysisCenter + static_cast<double>(k) * cachedFormantRatio;
                            const int outIdx = (ringWritePos + k) & kRingMask;
                            harmWinRing[hs][static_cast<size_t>(outIdx)] += w;
                            harmOutRing[hs][static_cast<size_t>(outIdx)] += w * readCubic(0, readPos);
                        }
                        harmCountdown[hs] += pOutH;
                    }
                }

                const float wNormH = 1.0f / std::max(0.25f, harmWinRing[hs][static_cast<size_t>(readHarmIdx)]);
                const float hSample = harmOutRing[hs][static_cast<size_t>(readHarmIdx)] * wNormH;
                harmWinRing[hs][static_cast<size_t>(readHarmIdx)] = 0.0f;
                harmOutRing[hs][static_cast<size_t>(readHarmIdx)] = 0.0f;

                if (vGain > 1.0e-4f)
                {
                    const float panAngle = (0.5f + 0.5f * panDirs[hs] * spread) * static_cast<float>(nbundle::dsp::kPi * 0.5);
                    harmMixL += hSample * vGain * std::cos(panAngle);
                    harmMixR += hSample * vGain * std::sin(panAngle);
                }
            }
        }

        // Read normalized wet output & phase-matched dry signal
        const int readOutIdx = (ringWritePos - outLookback) & kRingMask;
        const int readDryIdx = (ringWritePos - totalLatencySamples) & kRingMask;
        const float wNorm = 1.0f / std::max(0.25f, winRing[static_cast<size_t>(readOutIdx)]);
        winRing[static_cast<size_t>(readOutIdx)] = 0.0f;

        float wetL = outRing[0][static_cast<size_t>(readOutIdx)] * wNorm;
        outRing[0][static_cast<size_t>(readOutIdx)] = 0.0f;
        const float dryRawL = inRing[0][static_cast<size_t>(readDryIdx)];
        const float dryL = liveModeActive ? dryRawL : dryApRing[0][static_cast<size_t>(readDryIdx)];

        float wetR = wetL;
        float dryRawR = dryRawL;
        float dryR = dryL;
        if (numCh > 1)
        {
            wetR = outRing[1][static_cast<size_t>(readOutIdx)] * wNorm;
            outRing[1][static_cast<size_t>(readOutIdx)] = 0.0f;
            dryRawR = inRing[1][static_cast<size_t>(readDryIdx)];
            dryR = liveModeActive ? dryRawR : dryApRing[1][static_cast<size_t>(readDryIdx)];
        }

        wetL = static_cast<float>(dcBlockers[0].process(static_cast<double>(wetL)))
             + resRing[0][static_cast<size_t>(readDryIdx)];
        if (numCh > 1)
            wetR = static_cast<float>(dcBlockers[1].process(static_cast<double>(wetR)))
                 + resRing[1][static_cast<size_t>(readDryIdx)];
        else
            wetR = wetL;

        // Smooth ~10 ms crossfade on STUDIO <-> LIVE mode switch (eliminates hard dropout)
        if (modeFadePos < modeFadeActiveLen)
        {
            const float t = static_cast<float>(modeFadePos) / static_cast<float>(std::max(1, modeFadeActiveLen));
            const float fadeIn = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kPi) * t);
            const float oldL = modeFadeBuf[0][static_cast<size_t>(modeFadePos)];
            const float oldR = modeFadeBuf[1][static_cast<size_t>(modeFadePos)];
            wetL = oldL + fadeIn * (wetL - oldL);
            wetR = oldR + fadeIn * (wetR - oldR);
            ++modeFadePos;
        }

        const float mixF = static_cast<float>(smoothedMix);
        const float outGainF = static_cast<float>(smoothedOutGain);
        const float pwrF = static_cast<float>(powerGain);
        const float shiftGainF = static_cast<float>(unvoicedShiftGain);

        const float blobGainF = static_cast<float>(smoothedBlobGain);
        const float effWetL = (dryL + shiftGainF * (wetL - dryL) + static_cast<float>(smoothedHarmMix) * harmMixL) * blobGainF;
        const float effWetR = (dryR + shiftGainF * (wetR - dryR) + static_cast<float>(smoothedHarmMix) * harmMixR) * blobGainF;

        const float procL = (dryL * (1.0f - mixF) + effWetL * mixF) * outGainF;
        const float procR = (dryR * (1.0f - mixF) + effWetR * mixF) * outGainF;

        const float bypassL = (pwrF < 1.0e-4f) ? dryRawL : dryL;
        const float bypassR = (pwrF < 1.0e-4f) ? dryRawR : dryR;
        const float outL = bypassL * (1.0f - pwrF) + procL * pwrF;
        const float outR = bypassR * (1.0f - pwrF) + procR * pwrF;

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
    meterGraphModeActive.store(graphModeActive, std::memory_order_relaxed);
    meterActiveGraphBlob.store(lastActiveBlobIdx, std::memory_order_relaxed);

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

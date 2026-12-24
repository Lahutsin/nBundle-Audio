#include "MixBusHub.h"
#include "NBundleDsp.h"
#include <algorithm>
#include <cmath>

namespace NMix
{
MixBusHub::MixBusHub()
{
    for (auto& s : masterSpec)
        s.store(-90.0f, std::memory_order_relaxed);
}

MixBusHub::~MixBusHub()
{
    refPool.removeAllJobs(true, 3000);
}

std::shared_ptr<MixTrackSlot> MixBusHub::registerInstance(const juce::String& defaultName, bool isMaster)
{
    auto slot = std::make_shared<MixTrackSlot>();
    std::lock_guard<std::shared_mutex> lock(registryMutex);
    slot->id = nextTrackId++;
    slot->isMaster.store(isMaster, std::memory_order_release);
    slot->trackName = defaultName.isNotEmpty() ? defaultName : ("Track " + juce::String(slot->id));
    const auto guessed = classifyRoleFromName(slot->trackName);
    slot->automaticRole.store(static_cast<int>(guessed));
    slot->resolvedRole.store(static_cast<int>(guessed), std::memory_order_release);
    slot->priority.store(trackRolePriority(guessed), std::memory_order_release);
    slots.push_back(slot);
    return slot;
}

void MixBusHub::unregisterInstance(const std::shared_ptr<MixTrackSlot>& slot)
{
    if (!slot)
        return;
    slot->active.store(false, std::memory_order_release);
    std::lock_guard<std::shared_mutex> lock(registryMutex);
    slots.erase(std::remove(slots.begin(), slots.end(), slot), slots.end());
}

std::vector<std::shared_ptr<MixTrackSlot>> MixBusHub::getTrackSlotsSnapshot() const
{
    std::shared_lock<std::shared_mutex> lock(registryMutex);
    std::vector<std::shared_ptr<MixTrackSlot>> out;
    out.reserve(slots.size());
    for (const auto& s : slots)
        if (s && s->active.load(std::memory_order_acquire) && !s->isMaster.load(std::memory_order_acquire))
            out.push_back(s);
    return out;
}

void MixBusHub::sendTrackCommand(int trackId, const TrackControlState& newState)
{
    std::shared_ptr<MixTrackSlot> target;
    {
        std::shared_lock<std::shared_mutex> lock(registryMutex);
        for (const auto& s : slots)
            if (s && s->id == trackId) { target = s; break; }
    }
    if (!target)
        return;

    {
        std::lock_guard<std::mutex> lock(target->stateMutex);
        target->currentState = newState;
    }

    target->pan.store(newState.pan, std::memory_order_relaxed);
    target->depth.store(newState.depth, std::memory_order_relaxed);
    target->gainDb.store(newState.gainDb, std::memory_order_relaxed);
    target->widthPct.store(newState.widthPct, std::memory_order_relaxed);
    target->solo.store(newState.solo, std::memory_order_relaxed);
    target->mute.store(newState.mute, std::memory_order_relaxed);
    target->power.store(newState.power, std::memory_order_relaxed);

    const int role = newState.trackRole == 0 ? target->automaticRole.load() : newState.trackRole;
    target->resolvedRole.store(role);
    target->priority.store(trackRolePriority(static_cast<TrackRole>(role)));
    std::lock_guard<std::mutex> lock(target->controlMutex);
    if (target->applyControls)
        target->applyControls(newState);
    target->controlRevision.fetch_add(1, std::memory_order_release);
}

bool MixBusHub::getTrackControlState(int trackId, TrackControlState& outState) const
{
    std::shared_ptr<MixTrackSlot> target;
    {
        std::shared_lock<std::shared_mutex> lock(registryMutex);
        for (const auto& s : slots)
            if (s && s->id == trackId) { target = s; break; }
    }
    if (!target)
        return false;
    {
        std::lock_guard<std::mutex> lock(target->controlMutex);
        if (target->readControls)
        {
            outState = target->readControls();
            return true;
        }
    }
    std::lock_guard<std::mutex> lock(target->stateMutex);
    outState = target->currentState;
    return true;
}

void MixBusHub::setTrackName(int trackId, const juce::String& name)
{
    std::shared_ptr<MixTrackSlot> target;
    {
        std::shared_lock<std::shared_mutex> lock(registryMutex);
        for (const auto& s : slots)
            if (s && s->id == trackId) { target = s; break; }
    }
    if (!target)
        return;
    std::lock_guard<std::mutex> lock(target->stateMutex);
    if (target->trackName == name) return;
    target->trackName = name;
    target->automaticRole.store(static_cast<int>(classifyRoleFromName(name)));
    if (target->currentState.trackRole == static_cast<int>(TrackRole::Auto))
    {
        const auto guessed = classifyRoleFromName(name);
        target->resolvedRole.store(static_cast<int>(guessed), std::memory_order_release);
        target->priority.store(trackRolePriority(guessed), std::memory_order_release);
    }
}

bool MixBusHub::hasAnyTrackSolo() const noexcept
{
    std::shared_lock<std::shared_mutex> lock(registryMutex, std::try_to_lock);
    if (!lock.owns_lock()) return lastSolo.load(std::memory_order_relaxed);
    const bool any = std::any_of(slots.begin(), slots.end(), [](const auto& s) {
        return s && s->active.load(std::memory_order_relaxed)
            && !s->isMaster.load(std::memory_order_relaxed)
            && s->power.load(std::memory_order_relaxed)
            && s->solo.load(std::memory_order_relaxed);
    });
    lastSolo.store(any, std::memory_order_relaxed);
    return any;
}

void MixBusHub::computeRealTimeMasking(MixTrackSlot& selfSlot, float unmaskAmount01,
                                       std::array<float, 8>& outBandCutDb) const noexcept
{
    outBandCutDb.fill(0.0f);
    if (unmaskAmount01 <= 0.001f)
    {
        selfSlot.maxMaskingDb.store(0.0f, std::memory_order_relaxed);
        for (int b = 0; b < kSpecBands; ++b)
            selfSlot.maskingDb[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        return;
    }

    // Try-lock only (strictly RT-safe: never blocks the audio thread!)
    std::shared_lock<std::shared_mutex> lock(registryMutex, std::try_to_lock);
    if (!lock.owns_lock())
        return;

    const int myPrio = selfSlot.priority.load(std::memory_order_relaxed);
    const int myId   = selfSlot.id;

    std::array<float, kSpecBands> higherSpecDb {};
    higherSpecDb.fill(-90.0f);
    bool foundHigher = false;

    for (const auto& other : slots)
    {
        if (!other || other->id == myId) continue;
        if (!other->active.load(std::memory_order_relaxed)) continue;
        if (other->isMaster.load(std::memory_order_relaxed)) continue;
        if (other->mute.load(std::memory_order_relaxed)) continue;
        if (!other->power.load(std::memory_order_relaxed)) continue;
        if (lastSolo.load(std::memory_order_relaxed) && !other->solo.load(std::memory_order_relaxed)) continue;

        const int otherPrio = other->priority.load(std::memory_order_relaxed);
        // Higher-priority tracks carve space out of lower-priority tracks
        if (otherPrio <= myPrio) continue;
        if (other->outDb.load(std::memory_order_relaxed) < -52.0f) continue;

        // Opposite hard-panned sources have little spatial overlap.
        const float distance = std::abs(selfSlot.pan.load() - other->pan.load());
        const float spatialRelief = 18.0f * std::clamp((distance - 65.0f) / 135.0f, 0.0f, 1.0f);
        foundHigher = true;
        for (int b = 0; b < kSpecBands; ++b)
        {
            const float v = other->specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed) - spatialRelief;
            if (v > higherSpecDb[static_cast<size_t>(b)])
                higherSpecDb[static_cast<size_t>(b)] = v;
        }
    }

    if (!foundHigher)
    {
        selfSlot.maxMaskingDb.store(0.0f, std::memory_order_relaxed);
        for (int b = 0; b < kSpecBands; ++b)
            selfSlot.maskingDb[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        return;
    }

    // 8 surgical half-octave spectral unmasking zones:
    // [0]=65Hz(2..5), [1]=130Hz(6..8), [2]=260Hz(9..11), [3]=500Hz(12..14),
    // [4]=950Hz(15..16), [5]=1750Hz(17..19), [6]=3600Hz(20..22), [7]=7500Hz(23..26)
    constexpr int bandBounds[8][2] = {
        { 2, 5 }, { 6, 8 }, { 9, 11 }, { 12, 14 },
        { 15, 16 }, { 17, 19 }, { 20, 22 }, { 23, 26 }
    };
    float maxConflict = 0.0f;

    for (int b = 0; b < kSpecBands; ++b)
    {
        const float mine = selfSlot.specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        const float high = higherSpecDb[static_cast<size_t>(b)];
        const float overlapDb = std::min(mine, high);
        const float excess = std::max(0.0f, overlapDb - (-42.0f));
        const float cut = std::min(5.5f, excess * 0.24f * unmaskAmount01);
        selfSlot.maskingDb[static_cast<size_t>(b)].store(cut, std::memory_order_relaxed);
        if (cut > maxConflict) maxConflict = cut;
    }

    for (int z = 0; z < 8; ++z)
    {
        float peakZ = 0.0f;
        for (int b = bandBounds[z][0]; b <= bandBounds[z][1]; ++b)
            peakZ = std::max(peakZ, selfSlot.maskingDb[static_cast<size_t>(b)].load(std::memory_order_relaxed));
        outBandCutDb[static_cast<size_t>(z)] = -peakZ;
    }

    selfSlot.maxMaskingDb.store(maxConflict, std::memory_order_relaxed);
}

void MixBusHub::resetAllFullTrackScans()
{
    syncBurstBestRms.store(0.0f, std::memory_order_relaxed);
    syncBurstTargetSmp.store(0, std::memory_order_release);
    auto tracks = getTrackSlotsSnapshot();
    for (auto& s : tracks)
        s->resetFullTrackStats();
    setStatus("FULL-TRACK SCAN RESET - PLAY SONG TO ANALYZE EVERY TRACK");
}

void MixBusHub::computeGccPhat(const float* ref, const float* tgt, int len, double sr,
                               float& outDelayMs, bool& outInvert, float& outCorr)
{
    outDelayMs = 0.0f;
    outInvert = false;
    outCorr = 0.0f;

    constexpr int kOrder = 14; // 16384-pt FFT
    constexpr int kFft = 1 << kOrder;
    if (len < 2048) return;

    const int n = std::min(len, kFft / 2);
    juce::dsp::FFT fft(kOrder);
    std::vector<float> bufA(static_cast<size_t>(kFft * 2), 0.0f);
    std::vector<float> bufB(static_cast<size_t>(kFft * 2), 0.0f);

    double eA = 0.0, eB = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(n - 1));
        bufA[static_cast<size_t>(i)] = ref[i] * w;
        bufB[static_cast<size_t>(i)] = tgt[i] * w;
        eA += static_cast<double>(bufA[static_cast<size_t>(i)]) * bufA[static_cast<size_t>(i)];
        eB += static_cast<double>(bufB[static_cast<size_t>(i)]) * bufB[static_cast<size_t>(i)];
    }
    if (eA < 1.0e-8 || eB < 1.0e-8) return;

    fft.performRealOnlyForwardTransform(bufA.data(), true);
    fft.performRealOnlyForwardTransform(bufB.data(), true);

    std::vector<float> cross(static_cast<size_t>(kFft * 2), 0.0f);
    constexpr int half = kFft / 2;
    for (int bin = 1; bin < half; ++bin)
    {
        const double hz = (static_cast<double>(bin) * sr) / static_cast<double>(kFft);
        if (hz < 35.0 || hz > 4500.0) continue;

        const float ar = bufA[static_cast<size_t>(bin * 2)];
        const float ai = bufA[static_cast<size_t>(bin * 2 + 1)];
        const float br = bufB[static_cast<size_t>(bin * 2)];
        const float bi = bufB[static_cast<size_t>(bin * 2 + 1)];

        // X_ref * conj(X_tgt) -> positive lag means tgt arrives later than ref -> delay tgt by -lag (or advance)
        const float cr = ar * br + ai * bi;
        const float ci = ai * br - ar * bi;
        const float mag = std::sqrt(cr * cr + ci * ci);
        const float weight = 1.0f / (std::pow(mag, 0.72f) + 1.0e-6f);
        cross[static_cast<size_t>(bin * 2)]     = cr * weight;
        cross[static_cast<size_t>(bin * 2 + 1)] = ci * weight;
        const int mirror = kFft - bin;
        cross[static_cast<size_t>(mirror * 2)]     =  cr * weight;
        cross[static_cast<size_t>(mirror * 2 + 1)] = -ci * weight;
    }

    fft.performRealOnlyInverseTransform(cross.data());

    const int maxLag = std::min(kFft / 4, static_cast<int>(std::round(0.015 * sr)));
    int bestLag = 0;
    float bestVal = 0.0f;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        const int idx = (lag >= 0) ? lag : (kFft + lag);
        const float v = cross[static_cast<size_t>(idx)];
        if (std::abs(v) > std::abs(bestVal))
        {
            bestVal = v;
            bestLag = lag;
        }
    }

    // Repeating bass notes often have several equally valid lags. Leave
    // timing untouched if a second distinct peak is almost as strong.
    for (int lag = -maxLag; lag <= maxLag; ++lag)
        if (std::abs(lag - bestLag) > 0.0005 * sr &&
            std::abs(cross[(lag + kFft) % kFft]) > std::abs(bestVal) * 0.94f)
            return;

    // Parabolic sub-sample refinement
    const int iM = (bestLag - 1 + kFft) % kFft;
    const int i0 = (bestLag     + kFft) % kFft;
    const int iP = (bestLag + 1 + kFft) % kFft;
    const float yM = std::abs(cross[static_cast<size_t>(iM)]);
    const float y0 = std::abs(cross[static_cast<size_t>(i0)]);
    const float yP = std::abs(cross[static_cast<size_t>(iP)]);
    const float denom = yM - 2.0f * y0 + yP;
    float frac = 0.0f;
    if (std::abs(denom) > 1.0e-9f)
        frac = std::clamp(0.5f * (yM - yP) / denom, -0.5f, 0.5f);

    // Compute normalized Pearson correlation at bestLag to verify confidence
    double dot = 0.0, nA = 0.0, nB = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const int j = i - bestLag;
        if (j < 0 || j >= n) continue;
        dot += static_cast<double>(ref[i]) * static_cast<double>(tgt[j]);
        nA  += static_cast<double>(ref[i]) * static_cast<double>(ref[i]);
        nB  += static_cast<double>(tgt[j]) * static_cast<double>(tgt[j]);
    }
    const double corr = (nA > 1.0e-9 && nB > 1.0e-9) ? (dot / std::sqrt(nA * nB)) : 0.0;
    outCorr = static_cast<float>(std::abs(corr));
    outInvert = (corr < -0.15);
    // If bestLag > 0, tgt was earlier/later; delay tgt by +bestLag samples to match ref
    outDelayMs = static_cast<float>((static_cast<double>(bestLag) + static_cast<double>(frac)) * 1000.0 / sr);
}

void MixBusHub::runAutoAlignAllTracks()
{
    auto tracks = getTrackSlotsSnapshot();
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [](const auto& s) {
        return s->mute.load() || !s->power.load() || s->totalCapturedSamples.load() < MixTrackSlot::kCaptureSize;
    }), tracks.end());
    if (tracks.size() < 2)
    {
        setStatus("AUTO ALIGN: NEED 2+ TRACKS");
        return;
    }

    setStatus("AUTO ALIGNED " + juce::String(alignTracks(tracks, false)) + " TRACKS");
}

int MixBusHub::alignTracks(const std::vector<std::shared_ptr<MixTrackSlot>>& tracks, bool automatic)
{
    if (tracks.size() < 2) return 0;
    // Pick anchor track (Kick > Drums > Bass > highest-energy track)
    std::shared_ptr<MixTrackSlot> anchor = tracks[0];
    int bestAnchorScore = -1;
    for (auto& s : tracks)
    {
        const auto role = static_cast<TrackRole>(s->resolvedRole.load(std::memory_order_relaxed));
        int score = 0;
        if (role == TrackRole::Kick) score = 100;
        else if (role == TrackRole::Drums) score = 80;
        else if (role == TrackRole::Snare) score = 70;
        else if (role == TrackRole::Bass) score = 60;
        else score = static_cast<int>(std::max(0.0f, s->rmsDb.load(std::memory_order_relaxed) + 60.0f));
        if (score > bestAnchorScore) { bestAnchorScore = score; anchor = s; }
    }

    auto readBestCapture = [](const MixTrackSlot& slot, std::vector<float>& out, bool useSyncBurst) -> uint64_t
    {
        out.resize(MixTrackSlot::kCaptureSize);
        if (useSyncBurst && slot.hasBestBurst.load(std::memory_order_acquire))
        {
            std::lock_guard<std::mutex> lock(slot.burstMutex);
            std::copy(slot.bestBurst.begin(), slot.bestBurst.end(), out.begin());
            return static_cast<uint64_t>(slot.burstEndSample);
        }
        const auto count = slot.totalCapturedSamples.load();
        if (count < MixTrackSlot::kCaptureSize) return 0;
        const int wp = slot.captureWritePos.load(std::memory_order_acquire);
        for (int i = 0; i < MixTrackSlot::kCaptureSize; ++i)
            out[i] = slot.captureRing[(wp - MixTrackSlot::kCaptureSize + i) & (MixTrackSlot::ringSize - 1)].load(std::memory_order_relaxed);
        return wp == slot.captureWritePos.load(std::memory_order_acquire) ? count : 0;
    };

    // Use live synchronized captureRing if anchor is currently active; otherwise use hub-synchronized Chorus burst!
    const bool liveActive = (anchor->rmsDb.load(std::memory_order_relaxed) > -45.0f);
    const bool useBurst = !liveActive && anchor->hasBestBurst.load(std::memory_order_acquire);

    std::vector<float> refBuf, tgtBuf;
    const auto syncId = readBestCapture(*anchor, refBuf, useBurst);
    if (syncId == 0) return 0;
    const double sr = std::max(8000.0, anchor->sampleRate.load(std::memory_order_relaxed));

    int alignedCount = 0;
    for (auto& s : tracks)
    {
        if (s->id == anchor->id) continue;
        if (s->sampleRate.load() != sr || (useBurst && !s->hasBestBurst.load())) continue;
        if (readBestCapture(*s, tgtBuf, useBurst) != syncId) continue;
        float delayMs = 0.0f, corr = 0.0f;
        bool inv = false;
        computeGccPhat(refBuf.data(), tgtBuf.data(), static_cast<int>(refBuf.size()), sr, delayMs, inv, corr);
        // Shared notes alone are poor evidence of mic delay. Require agreement
        // in the transients as well as the original waveform for AUTO MIX.
        if (corr >= (automatic ? 0.75f : 0.45f))
        {
            if (automatic)
            {
                const int lag = static_cast<int>(std::round(delayMs * sr / 1000.0));
                double ab = 0, aa = 0, bb = 0, energyA = 0, energyB = 0;
                for (int i = 1; i < static_cast<int>(refBuf.size()); ++i)
                {
                    const int j = i - lag;
                    if (j < 1 || j >= static_cast<int>(tgtBuf.size())) continue;
                    const double a = refBuf[i] - refBuf[i - 1], b = tgtBuf[j] - tgtBuf[j - 1];
                    energyA += refBuf[i] * refBuf[i];
                    energyB += tgtBuf[j] * tgtBuf[j];
                    ab += a * b;
                    aa += a * a;
                    bb += b * b;
                }
                // Low-frequency sine waves have too little independent timing information.
                if (aa <= 0.002 * energyA || bb <= 0.002 * energyB ||
                    (inv ? -ab : ab) < 0.55 * std::sqrt(aa * bb)) continue;
            }
            TrackControlState st {};
            if (!getTrackControlState(s->id, st)) continue;
            st.alignOn = true;
            st.alignDelayMs = std::clamp(delayMs, -15.0f, 15.0f);
            st.alignInvert = inv;
            sendTrackCommand(s->id, st);
            ++alignedCount;
        }
    }

    return alignedCount;
}

namespace
{
template <typename Reader>
bool analyseReference(int64_t numSamples, double sampleRate, const juce::String& label,
                      ReferenceProfile& outProf, Reader read)
{
    if (numSamples < 2048 || !std::isfinite(sampleRate) || sampleRate <= 0) return false;
    const double sr = std::max(8000.0, sampleRate);
    StereoAnalyser analyser;
    analyser.prepare(sr);
    StereoFrame frame;
    BandPower bandAcc {};
    int activeFrames = 0;
    double sumM = 0, sumS = 0, kwPowerSum = 0;
    uint64_t kwCount = 0;
    nbundle::dsp::KWeightFilter kwL, kwR;
    kwL.prepare(sr);
    kwR.prepare(sr);
    constexpr int chunk = 32768;
    juce::AudioBuffer<float> buffer(2, chunk);
    for (int64_t i = 0; i < numSamples + 4 * analyser.hopSize(); ++i)
    {
        float l = 0, r = 0;
        if (i < numSamples)
        {
            const int offset = static_cast<int>(i % chunk);
            if (offset == 0 && !read(buffer, i, static_cast<int>(std::min<int64_t>(chunk, numSamples - i))))
                return false;
            l = buffer.getSample(0, offset);
            r = buffer.getSample(1, offset);
            if (!std::isfinite(l) || !std::isfinite(r)) return false;
            sumM += 0.25 * (l + r) * (l + r);
            sumS += 0.25 * (l - r) * (l - r);
            const double kl = kwL.process(l), kr = kwR.process(r);
            const double p = kl * kl + kr * kr;
            if (p > 1.0e-7) { kwPowerSum += p; ++kwCount; }
        }
        if (!analyser.push(l, r, frame)) continue;
        double sum = 0;
        for (double p : frame.spectrum) sum += p;
        if (sum <= 3.16227766e-6) continue;
        for (int b = 0; b < kSpecBands; ++b) bandAcc[b] += frame.spectrum[b];
        ++activeFrames;
    }
    if (activeFrames <= 0)
        return false;

    ReferenceProfile prof {};
    prof.loaded = true;
    prof.trackCount = 1;
    prof.name = label;
    double maxBandDb = -90.0;
    for (int b = 0; b < kSpecBands; ++b)
    {
        const double d = 10.0 * std::log10(std::max(1.0e-12, bandAcc[static_cast<size_t>(b)] / static_cast<double>(activeFrames)));
        prof.centerDb[static_cast<size_t>(b)] = static_cast<float>(d);
        if (b >= 1 && b <= 28 && d > maxBandDb) maxBandDb = d;
    }

    // Normalize relative to 1 kHz region (bands 13..19) rejecting FFT sidelobes
    const double validFloor = std::max(-70.0, maxBandDb - 36.0);
    double anchor1k = 0.0; int aCnt = 0;
    for (int b = 13; b <= 19; ++b)
        if (prof.centerDb[static_cast<size_t>(b)] > validFloor) { anchor1k += prof.centerDb[static_cast<size_t>(b)]; ++aCnt; }
    if (aCnt == 0)
        for (int b = 2; b <= 27; ++b)
            if (prof.centerDb[static_cast<size_t>(b)] > validFloor) { anchor1k += prof.centerDb[static_cast<size_t>(b)]; ++aCnt; }
    const float anc = (aCnt > 0) ? static_cast<float>(anchor1k / static_cast<double>(aCnt)) : 0.0f;
    for (int b = 0; b < kSpecBands; ++b)
    {
        prof.centerDb[static_cast<size_t>(b)] = std::clamp(prof.centerDb[static_cast<size_t>(b)] - anc, -24.0f, 18.0f);
        prof.bandSpreadDb[static_cast<size_t>(b)] = 2.8f;
    }

    const double meanKw = (kwCount > 0) ? (kwPowerSum / static_cast<double>(kwCount)) : 1.0e-10;
    prof.integratedLufs = static_cast<float>(-0.691 + 10.0 * std::log10(std::max(1.0e-10, meanKw)));
    prof.stereoWidth = static_cast<float>(std::sqrt(sumS / std::max(1.0e-9, sumM)));
    outProf = std::move(prof);
    return true;
}

bool analyzeSingleRefBuffer(const juce::AudioBuffer<float>& buffer, double sampleRate,
                            const juce::String& label, ReferenceProfile& outProf)
{
    if (buffer.getNumChannels() < 1) return false;
    return analyseReference(buffer.getNumSamples(), sampleRate, label, outProf,
        [&](juce::AudioBuffer<float>& dest, int64_t start, int count) {
            for (int c = 0; c < 2; ++c)
                dest.copyFrom(c, 0, buffer, std::min(c, buffer.getNumChannels() - 1), static_cast<int>(start), count);
            return true;
        });
}

ReferenceProfile combineReferenceProfiles(const std::vector<ReferenceProfile>& list, const juce::String& label)
{
    ReferenceProfile out {};
    if (list.empty()) return out;
    if (list.size() == 1) return list[0];

    out.loaded = true;
    out.trackCount = static_cast<int>(list.size());
    out.name = label.isNotEmpty() ? label : (juce::String(list.size()) + " Ref Tracks");

    double lufsAcc = 0.0, widthAcc = 0.0;
    for (const auto& p : list)
    {
        lufsAcc += p.integratedLufs;
        widthAcc += p.stereoWidth;
    }
    const double invN = 1.0 / static_cast<double>(list.size());
    out.integratedLufs = static_cast<float>(lufsAcc * invN);
    out.stereoWidth    = static_cast<float>(widthAcc * invN);

    for (int b = 0; b < kSpecBands; ++b)
    {
        double mean = 0.0;
        for (const auto& p : list) mean += p.centerDb[static_cast<size_t>(b)];
        mean *= invN;
        double var = 0.0;
        for (const auto& p : list)
        {
            const double d = p.centerDb[static_cast<size_t>(b)] - mean;
            var += d * d;
        }
        const double sd = std::sqrt(var * invN);
        out.centerDb[static_cast<size_t>(b)] = static_cast<float>(mean);
        // Real inter-reference corridor half-width (minimum +/-1.8 dB, max +/-4.5 dB)
        out.bandSpreadDb[static_cast<size_t>(b)] = static_cast<float>(std::clamp(std::max(2.0, sd * 1.45), 1.8, 4.5));
    }
    return out;
}
} // namespace

bool MixBusHub::loadReferenceBufferSync(const juce::AudioBuffer<float>& buffer, double sampleRate, const juce::String& label)
{
    ReferenceProfile prof {};
    if (!analyzeSingleRefBuffer(buffer, sampleRate, label, prof))
        return false;

    {
        std::lock_guard<std::mutex> lock(refMutex);
        ++referenceRevision;
        refProfile = prof;
    }
    setStatus("REF CURVE LOADED: " + label.toUpperCase() + " (" + juce::String(prof.integratedLufs, 1) + " LUFS)");
    return true;
}

bool MixBusHub::loadReferenceBuffersSync(const std::vector<const juce::AudioBuffer<float>*>& buffers,
                                         const std::vector<double>& sampleRates,
                                         const juce::String& label)
{
    std::vector<ReferenceProfile> analyzed;
    analyzed.reserve(buffers.size());
    for (size_t i = 0; i < buffers.size(); ++i)
    {
        if (buffers[i] == nullptr) continue;
        const double sr = (i < sampleRates.size()) ? sampleRates[i] : 48000.0;
        ReferenceProfile p {};
        if (analyzeSingleRefBuffer(*buffers[i], sr, label + " #" + juce::String(static_cast<int>(i + 1)), p))
            analyzed.push_back(std::move(p));
    }
    if (analyzed.empty())
        return false;

    const auto combined = combineReferenceProfiles(analyzed, label);
    {
        std::lock_guard<std::mutex> lock(refMutex);
        ++referenceRevision;
        refProfile = combined;
    }
    setStatus("REF CURVE AVERAGED (" + juce::String(combined.trackCount) + " TRKS, " + juce::String(combined.integratedLufs, 1) + " LUFS)");
    return true;
}

void MixBusHub::loadReferenceFileAsync(const juce::File& file)
{
    juce::Array<juce::File> arr;
    if (file.existsAsFile()) arr.add(file);
    loadReferenceFilesAsync(arr);
}

void MixBusHub::loadReferenceFilesAsync(const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
        return;

    const juce::String progressTitle = (files.size() == 1)
        ? files[0].getFileNameWithoutExtension().toUpperCase()
        : (juce::String(files.size()) + " REFERENCE TRACKS");
    setStatus("ANALYZING REF: " + progressTitle + "...");

    uint64_t revision;
    {
        std::lock_guard<std::mutex> lock(refMutex);
        revision = ++referenceRevision;
    }
    struct LoadJob final : public juce::ThreadPoolJob
    {
        MixBusHub& hub;
        juce::Array<juce::File> refFiles;
        uint64_t request;
        LoadJob(MixBusHub& h, juce::Array<juce::File> f, uint64_t id) : juce::ThreadPoolJob("nMixRefLoad"), hub(h), refFiles(std::move(f)), request(id) {}
        JobStatus runJob() override
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::vector<ReferenceProfile> analyzed;
            for (const auto& f : refFiles)
            {
                if (shouldExit()) return jobHasFinished;
                if (!f.existsAsFile()) continue;
                std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(f));
                if (!reader) continue;
                ReferenceProfile p {};
                const bool ok = analyseReference(reader->lengthInSamples, reader->sampleRate, f.getFileNameWithoutExtension(), p,
                    [&](juce::AudioBuffer<float>& dest, int64_t start, int count) {
                        return !shouldExit() && hub.referenceRevision.load() == request
                            && reader->read(&dest, 0, count, start, true, true);
                    });
                if (shouldExit() || hub.referenceRevision.load() != request) return jobHasFinished;
                if (ok)
                {
                    p.filePath = f.getFullPathName();
                    analyzed.push_back(std::move(p));
                }
            }
            if (analyzed.empty())
            {
                std::lock_guard<std::mutex> lock(hub.refMutex);
                if (hub.referenceRevision == request) hub.setStatus("REFERENCE LOAD FAILED");
                return jobHasFinished;
            }
            const juce::String label = (analyzed.size() == 1)
                ? analyzed[0].name
                : (juce::String(static_cast<int>(analyzed.size())) + " Refs (" + analyzed[0].name + "+)");
            const auto combined = combineReferenceProfiles(analyzed, label);
            {
                std::lock_guard<std::mutex> lock(hub.refMutex);
                if (hub.referenceRevision != request || shouldExit()) return jobHasFinished;
                hub.refProfile = combined;
            }
            hub.setStatus("REF LOADED: " + combined.name.toUpperCase() + " (" + juce::String(combined.integratedLufs, 1) + " LUFS)");
            return jobHasFinished;
        }
    };

    refPool.addJob(new LoadJob(*this, files, revision), true);
}

void MixBusHub::restoreReference(const ReferenceProfile& profile)
{
    std::lock_guard<std::mutex> lock(refMutex);
    ++referenceRevision;
    refProfile = profile;
}

void MixBusHub::clearReference()
{
    {
        std::lock_guard<std::mutex> lock(refMutex);
        ++referenceRevision;
        refProfile = ReferenceProfile {};
    }
    setStatus("TARGET: " + juce::String(genreName(getGlobalGenre())).toUpperCase());
}

bool MixBusHub::tryReadTarget(std::array<float, kSpecBands>& target,
                              std::array<float, kSpecBands>& spread) const noexcept
{
    std::unique_lock<std::mutex> lock(refMutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    if (refProfile.loaded)
    {
        target = refProfile.centerDb;
        spread = refProfile.bandSpreadDb;
    }
    else
    {
        const auto curve = getGenreTonalCurve(getGlobalGenre());
        target = curve.centerDb;
        spread.fill(curve.corridorHalfDb);
    }
    return true;
}

ReferenceProfile MixBusHub::getReferenceProfile() const
{
    std::lock_guard<std::mutex> lock(refMutex);
    return refProfile;
}

void MixBusHub::publishMasterMeters(const std::array<float, kSpecBands>& masterSpecDb,
                                    float lufsI, float lufsS, float truePeak, float corr) noexcept
{
    for (int b = 0; b < kSpecBands; ++b)
        masterSpec[static_cast<size_t>(b)].store(masterSpecDb[static_cast<size_t>(b)], std::memory_order_relaxed);
    masterLufsI.store(lufsI, std::memory_order_relaxed);
    masterLufsS.store(lufsS, std::memory_order_relaxed);
    masterTruePeak.store(truePeak, std::memory_order_relaxed);
    masterCorr.store(corr, std::memory_order_relaxed);
}

MasterSummary MixBusHub::getMasterSummary() const
{
    MasterSummary s {};
    auto tracks = getTrackSlotsSnapshot();
    s.numTracks = static_cast<int>(tracks.size());
    s.globalBypass = isGlobalBypass();
    s.phaseLinearGlobal = isGlobalPhaseLinear();
    s.genre = getGlobalGenre();

    const auto ref = getReferenceProfile();
    if (ref.loaded)
    {
        s.usingReference = true;
        s.refTrackCount = std::max(1, ref.trackCount);
        s.targetName = "REF: " + ref.name;
        s.targetCenterDb = ref.centerDb;
        s.targetCorridorPerBand = ref.bandSpreadDb;
        float avgSpread = 0.0f;
        for (float v : ref.bandSpreadDb) avgSpread += v;
        s.targetCorridorDb = std::clamp(avgSpread / static_cast<float>(kSpecBands), 1.8f, 4.5f);
        s.targetLufs = ref.integratedLufs;
    }
    else
    {
        const auto gc = getGenreTonalCurve(s.genre);
        s.usingReference = false;
        s.refTrackCount = 0;
        s.targetName = gc.name;
        s.targetCenterDb = gc.centerDb;
        s.targetCorridorDb = gc.corridorHalfDb;
        s.targetCorridorPerBand.fill(gc.corridorHalfDb);
        s.targetLufs = gc.targetLufs;
    }

    {
        std::lock_guard<std::mutex> lock(statusMutex);
        s.statusMessage = statusMessage;
    }

    // Use Master spectrum if active, else sum tracks
    float maxMaster = -90.0f;
    for (int b = 0; b < kSpecBands; ++b)
    {
        const float v = masterSpec[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        s.sumSpecDb[static_cast<size_t>(b)] = v;
        if (v > maxMaster) maxMaster = v;
    }

    if (maxMaster < -82.0f && !tracks.empty())
    {
        for (int b = 0; b < kSpecBands; ++b)
        {
            double pwr = 0.0;
            for (const auto& t : tracks)
            {
                const float td = t->specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
                if (!t->mute.load() && td > -85.0f) pwr += std::pow(10.0, static_cast<double>(td) * 0.1);
            }
            s.sumSpecDb[static_cast<size_t>(b)] = (pwr > 1.0e-9) ? static_cast<float>(10.0 * std::log10(pwr)) : -90.0f;
        }
    }

    // Aggregate total conflicts & solo state
    s.totalConflictDb.fill(0.0f);
    for (const auto& t : tracks)
    {
        if (t->solo.load(std::memory_order_relaxed)) s.hasAnySolo = true;
        for (int b = 0; b < kSpecBands; ++b)
            s.totalConflictDb[static_cast<size_t>(b)] = std::max(
                s.totalConflictDb[static_cast<size_t>(b)],
                t->maskingDb[static_cast<size_t>(b)].load(std::memory_order_relaxed));
    }

    // 4-zone tonal balance deviation relative to 1 kHz anchor
    float anchor = 0.0f; int aCnt = 0;
    for (int b = 14; b <= 18; ++b)
        if (s.sumSpecDb[static_cast<size_t>(b)] > -80.0f) { anchor += s.sumSpecDb[static_cast<size_t>(b)]; ++aCnt; }
    if (aCnt == 0)
        for (int b = 2; b <= 27; ++b)
            if (s.sumSpecDb[b] > -70.0f) { anchor += s.sumSpecDb[b]; ++aCnt; }
    if (aCnt > 0) anchor /= static_cast<float>(aCnt);

    constexpr int zRanges[4][2] = { { 1, 7 }, { 8, 14 }, { 15, 22 }, { 23, 28 } };
    for (int z = 0; z < 4; ++z)
    {
        float acc = 0.0f; int cnt = 0;
        for (int b = zRanges[z][0]; b <= zRanges[z][1]; ++b)
        {
            if (s.sumSpecDb[static_cast<size_t>(b)] > -80.0f)
            {
                acc += (s.sumSpecDb[static_cast<size_t>(b)] - anchor) - s.targetCenterDb[static_cast<size_t>(b)];
                ++cnt;
            }
        }
        s.zoneDeltaDb[static_cast<size_t>(z)] = (cnt > 0) ? (acc / static_cast<float>(cnt)) : 0.0f;
    }

    s.masterLufsI = masterLufsI.load(std::memory_order_relaxed);
    s.masterLufsS = masterLufsS.load(std::memory_order_relaxed);
    s.masterTruePeak = masterTruePeak.load(std::memory_order_relaxed);
    s.masterCorr = masterCorr.load(std::memory_order_relaxed);
    return s;
}

void MixBusHub::setStatus(const juce::String& msg)
{
    std::lock_guard<std::mutex> lock(statusMutex);
    statusMessage = msg;
}
} // namespace NMix

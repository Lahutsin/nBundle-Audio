#include "NMixProcessor.h"
#include <algorithm>
#include <cmath>

namespace NMix
{
namespace
{
inline float clampDb(float lin) noexcept
{
    return static_cast<float>(std::max(-60.0, nbundle::dsp::linToDb(static_cast<double>(lin))));
}
} // namespace

void NMixProcessor::ParamCache::bind(juce::AudioProcessorValueTreeState& state) noexcept
{
    using namespace params;
    power.bind(state, kPower, 1.0f);
    instanceRole.bind(state, kInstanceRole, 0.0f);
    trackRole.bind(state, kTrackRole, 0.0f);
    genre.bind(state, kGenre, 0.0f);
    phaseLinearMode.bind(state, kPhaseLinearMode, 1.0f);
    preRingGuard.bind(state, kPreRingGuard, 60.0f);

    pan.bind(state, kPan, 0.0f);
    depth.bind(state, kDepth, 20.0f);
    gainDb.bind(state, kGainDb, 0.0f);
    widthPct.bind(state, kWidthPct, 100.0f);
    solo.bind(state, kSolo, 0.0f);
    mute.bind(state, kMute, 0.0f);

    alignOn.bind(state, kAlignOn, 1.0f);
    alignDelayMs.bind(state, kAlignDelayMs, 0.0f);
    alignInvert.bind(state, kAlignInvert, 0.0f);
    alignPhaseDeg.bind(state, kAlignPhaseDeg, 0.0f);
    alignPhaseFreq.bind(state, kAlignPhaseFreq, 220.0f);

    eqOn.bind(state, kEqOn, 1.0f);
    hpfHz.bind(state, kHpfHz, 24.0f);
    lpfHz.bind(state, kLpfHz, 20000.0f);
    eqLowFreq.bind(state, kEqLowFreq, 90.0f);
    eqLowGain.bind(state, kEqLowGain, 0.0f);
    eqLmfFreq.bind(state, kEqLmfFreq, 380.0f);
    eqLmfGain.bind(state, kEqLmfGain, 0.0f);
    eqLmfQ.bind(state, kEqLmfQ, 1.1f);
    eqHmfFreq.bind(state, kEqHmfFreq, 2800.0f);
    eqHmfGain.bind(state, kEqHmfGain, 0.0f);
    eqHmfQ.bind(state, kEqHmfQ, 1.1f);
    eqHighFreq.bind(state, kEqHighFreq, 8500.0f);
    eqHighGain.bind(state, kEqHighGain, 0.0f);
    unmaskAmount.bind(state, kUnmaskAmount, 45.0f);
    sculptAmount.bind(state, kSculptAmount, 0.0f);

    compOn.bind(state, kCompOn, 1.0f);
    compStyle.bind(state, kCompStyle, 0.0f);
    compThresh.bind(state, kCompThresh, -16.0f);
    compRatio.bind(state, kCompRatio, 3.0f);
    compAttack.bind(state, kCompAttack, 12.0f);
    compRelease.bind(state, kCompRelease, 120.0f);
    transientPunch.bind(state, kTransientPunch, 0.0f);
    densityAmount.bind(state, kDensityAmount, 0.0f);
    clipperAmount.bind(state, kClipperAmount, 0.0f);

    satOn.bind(state, kSatOn, 0.0f);
    satModel.bind(state, kSatModel, 0.0f);
    satDrive.bind(state, kSatDrive, 22.0f);
    satTone.bind(state, kSatTone, 0.0f);

    widthOn.bind(state, kWidthOn, 1.0f);
    monoMakerHz.bind(state, kMonoMakerHz, 100.0f);

    spaceOn.bind(state, kSpaceOn, 1.0f);
    reverbSend.bind(state, kReverbSend, 12.0f);
    reverbDecay.bind(state, kReverbDecay, 1.4f);
    delaySend.bind(state, kDelaySend, 0.0f);
    delayDiv.bind(state, kDelayDiv, 5.0f);

    masterTonalAmt.bind(state, kMasterTonalAmt, 45.0f);
    masterGlue.bind(state, kMasterGlue, 30.0f);
    masterColor.bind(state, kMasterColor, 20.0f);
    masterWidth.bind(state, kMasterWidth, 100.0f);
    masterDrive.bind(state, kMasterDrive, 2.0f);
    masterCeiling.bind(state, kMasterCeiling, -1.0f);
}

NMixProcessor::NMixProcessor()
{
    smoothSpecDb.fill(-90.0f);
    for (auto& a : atomSpecDb) a.store(-90.0f, std::memory_order_relaxed);
    for (auto& g : atomMasterMatchDb) g.store(0.0f, std::memory_order_relaxed);
}

void NMixProcessor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    pc.bind(apvts);
}

void NMixProcessor::prepare(double sampleRate, int maxBlockSize)
{
    sr = std::max(8000.0, sampleRate);
    preparedMaxBlock = std::max(64, maxBlockSize);

    // Align delay ring: up to 40 ms + margin (power of 2)
    int alignSz = 2048;
    while (alignSz < static_cast<int>(sr * 0.045) + 16) alignSz <<= 1;
    for (auto& b : alignDelayBuf) b.assign(static_cast<size_t>(alignSz), 0.0f);

    // Pre-delay ring (up to 60 ms)
    int preSz = 4096;
    while (preSz < static_cast<int>(sr * 0.065) + 16) preSz <<= 1;
    for (auto& b : revPreDelayBuf) b.assign(static_cast<size_t>(preSz), 0.0f);

    // 4-stage Schroeder All-Pass input diffusers (staggered L/R primes -> dense velvet algorithmic diffusion!)
    constexpr double kDiffMsL[4] = { 3.11, 5.73, 9.29, 14.09 };
    constexpr double kDiffMsR[4] = { 3.47, 6.13, 9.83, 14.81 };
    for (size_t i = 0; i < 4; ++i)
    {
        diffBufL[i].assign(static_cast<size_t>(std::max(16, static_cast<int>(std::round(kDiffMsL[i] * 0.001 * sr)))), 0.0f);
        diffBufR[i].assign(static_cast<size_t>(std::max(16, static_cast<int>(std::round(kDiffMsR[i] * 0.001 * sr)))), 0.0f);
    }

    // 4-line coprime prime Hadamard FDN Reverb (scaled to SR: ~31, 39, 47, 59 ms + modulation headroom)
    constexpr double kFdnMs[4] = { 31.37, 39.17, 47.23, 59.03 };
    for (size_t i = 0; i < 4; ++i)
    {
        const int len = std::max(128, static_cast<int>(std::round(kFdnMs[i] * 0.001 * sr)));
        fdnBuf[i].assign(static_cast<size_t>(len), 0.0f);
    }

    // Master 2.0 ms smooth Lookahead Limiter ring
    limLookLen = std::clamp(static_cast<int>(std::round(sr * 0.002)), 32, 256);
    for (auto& b : limLookBuf) b.assign(static_cast<size_t>(limLookLen), 0.0f);
    limTpBuf.assign(static_cast<size_t>(limLookLen), 0.0f);

    // Stereo tempo delay (up to 2.2 seconds)
    int dlySz = 65536;
    while (dlySz < static_cast<int>(sr * 2.2) + 16) dlySz <<= 1;
    for (auto& b : stereoDelayBuf) b.assign(static_cast<size_t>(dlySz), 0.0f);

    // Bypass alignment delay ring (covers phaseEngine 512 + align bias 15ms + TP 5 smp + lookahead 2ms)
    int bypSz = 4096;
    while (bypSz < static_cast<int>(sr * 0.030) + AnalyticalPhaseEngine::kLatencySamples + limLookLen + 64) bypSz <<= 1;
    for (auto& b : bypassDelayBuf) b.assign(static_cast<size_t>(bypSz), 0.0f);

    for (auto& dc : satDc) dc.prepare(sr, 5.0);
    for (auto& dc : masterSatDc) dc.prepare(sr, 5.0);
    for (auto& kw : kwFilter) kw.prepare(sr);
    inputAnalyser.prepare(sr);
    outputAnalyser.prepare(sr, true);
    phaseEngine.prepare(sr);
    reset();
}

void NMixProcessor::reset() noexcept
{
    for (auto& b : alignDelayBuf) std::fill(b.begin(), b.end(), 0.0f);
    alignDelayPos = 0;
    for (auto& f : alignAp) f.reset();
    for (auto& f : hpfA) f.reset();
    for (auto& f : hpfB) f.reset();
    for (auto& f : lpf) f.reset();
    for (auto& f : eqLow) f.reset();
    for (auto& f : eqLmf) f.reset();
    for (auto& f : eqHmf) f.reset();
    for (auto& f : eqHigh) f.reset();
    for (auto& arr : sculptFilters) for (auto& f : arr) f.reset();
    smoothSculptDb.fill(0.0);
    trackPreSpecDb.fill(-90.0f);
    for (auto& arr : unmaskFilters) for (auto& f : arr) f.reset();
    smoothUnmaskDb.fill(0.0f);

    trFastEnv = 0.0; trSlowEnv = 0.0;
    for (auto& f : compScHpf) f.reset();
    compRmsSq = 0.0; compEnvFastDb = -60.0; compEnvSlowDb = -60.0; compAutoMakeupSm = 1.0;
    densityEnvSq = 0.0; densityGainSm = 1.0;
    for (auto& f : clipLpA) f.reset();
    for (auto& f : clipLpB) f.reset();
    for (auto& f : clipHpA) f.reset();
    for (auto& f : clipHpB) f.reset();
    for (auto& s : clipLowShaper) s.reset();
    for (auto& s : clipHiShaper) s.reset();
    for (auto& d : clipDryDelay) d.reset();

    for (auto& f : exciterSplit) f.reset();
    for (auto& s : satShaperLow) s.reset();
    for (auto& s : satShaper) s.reset();
    for (auto& s : satShaperHigh) s.reset();
    for (auto& d : satDryDelay) d.reset();
    for (auto& f : satToneFilter) f.reset();
    for (auto& dc : satDc) dc.reset();
    for (auto& f : mmLpA) f.reset();
    for (auto& f : mmLpB) f.reset();
    for (auto& f : mmHpA) f.reset();
    for (auto& f : mmHpB) f.reset();
    for (auto& f : depthAirShelf) f.reset();
    for (auto& b : revPreDelayBuf) std::fill(b.begin(), b.end(), 0.0f);
    revPrePos = 0;
    for (auto& b : diffBufL) std::fill(b.begin(), b.end(), 0.0f);
    for (auto& b : diffBufR) std::fill(b.begin(), b.end(), 0.0f);
    diffPos.fill(0);
    for (auto& b : fdnBuf) std::fill(b.begin(), b.end(), 0.0f);
    fdnPos.fill(0); fdnDampState.fill(0.0f);
    revLfoPhaseA = 0.0; revLfoPhaseB = 1.57;
    for (auto& f : revWetHpf) f.reset();
    for (auto& f : revWetLpf) f.reset();
    for (auto& f : dlyFbHpf) f.reset();
    for (auto& f : dlyFbLpf) f.reset();
    spaceDuckEnv = 0.0;
    for (auto& b : stereoDelayBuf) std::fill(b.begin(), b.end(), 0.0f);
    stereoDelayPos = 0;
    for (auto& b : bypassDelayBuf) std::fill(b.begin(), b.end(), 0.0f);
    bypassDelayPos = 0;

    for (auto& ch : masterMatchEq) for (auto& f : ch) f.reset();
    smoothMasterMatchDb.fill(0.0);
    masterPreEqSpecDb.fill(-90.0f);
    for (auto& f : masterGlueScHpf) f.reset();
    masterGlueRmsSq = 0.0; masterGlueFastDb = -60.0; masterGlueSlowDb = -60.0;
    for (auto& s : masterSat) s.reset();
    for (auto& dc : masterSatDc) dc.reset();
    for (auto& f : masterAirShelf) f.reset();
    for (auto& f : masterMonoLpA) f.reset();
    for (auto& f : masterMonoLpB) f.reset();
    for (auto& f : masterMonoHpA) f.reset();
    for (auto& f : masterMonoHpB) f.reset();
    for (auto& tp : masterTpFir) tp.reset();
    for (auto& b : limLookBuf) std::fill(b.begin(), b.end(), 0.0f);
    std::fill(limTpBuf.begin(), limTpBuf.end(), 0.0f);
    limLookPos = 0;
    masterLimFastGain = 1.0; masterLimSlowGain = 1.0; masterLimGain = 1.0;

    for (auto& kw : kwFilter) kw.reset();
    lufsShortAcc = 0.0; lufsShortCount = 0;
    lufsIntAcc = 0.0; lufsIntCount = 0;
    corrAccLR = 0.0; corrAccLL = 0.0; corrAccRR = 0.0;

    phaseEngine.reset();
    inputAnalyser.reset();
    outputAnalyser.reset();
    smoothSpecDb.fill(-90.0f);
    scanGeneration = 0;
    trackCeilingGain = 1.0;
    firstBlock = true;
}

void NMixProcessor::updateLatency(bool globalPhase) noexcept
{
    const bool master = pc.instanceRole.loadInt() == static_cast<int>(InstanceRole::Master);
    const int fir = globalPhase && pc.phaseLinearMode.loadBool() ? AnalyticalPhaseEngine::kLatencySamples : 0;
    const int advance = pc.alignOn.loadBool() && pc.alignDelayMs.load() < -0.001f
        ? static_cast<int>(std::round(0.015 * sr)) : 0;
    currentLatencySamples.store(fir + (master ? limLookLen + nbundle::dsp::TruePeak4xFir::kAlignedDelaySamples : advance),
                                std::memory_order_release);
}

void NMixProcessor::resetMasterLoudness() noexcept
{
    resetLoudnessReq.store(true, std::memory_order_release);
}

TrackControlState NMixProcessor::readTrackStateFromParams() const noexcept
{
    TrackControlState s {};
    s.trackRole      = pc.trackRole.loadInt();
    s.pan            = pc.pan.load();
    s.depth          = pc.depth.load();
    s.gainDb         = pc.gainDb.load();
    s.widthPct       = pc.widthPct.load();
    s.solo           = pc.solo.loadBool();
    s.mute           = pc.mute.loadBool();
    s.power          = pc.power.loadBool();

    s.alignOn        = pc.alignOn.loadBool();
    s.alignDelayMs   = pc.alignDelayMs.load();
    s.alignInvert    = pc.alignInvert.loadBool();
    s.alignPhaseDeg  = pc.alignPhaseDeg.load();
    s.alignPhaseFreq = pc.alignPhaseFreq.load();

    s.eqOn           = pc.eqOn.loadBool();
    s.hpfHz          = pc.hpfHz.load();
    s.lpfHz          = pc.lpfHz.load();
    s.eqLowFreq      = pc.eqLowFreq.load();
    s.eqLowGain      = pc.eqLowGain.load();
    s.eqLmfFreq      = pc.eqLmfFreq.load();
    s.eqLmfGain      = pc.eqLmfGain.load();
    s.eqLmfQ         = pc.eqLmfQ.load();
    s.eqHmfFreq      = pc.eqHmfFreq.load();
    s.eqHmfGain      = pc.eqHmfGain.load();
    s.eqHmfQ         = pc.eqHmfQ.load();
    s.eqHighFreq     = pc.eqHighFreq.load();
    s.eqHighGain     = pc.eqHighGain.load();
    s.unmaskAmount   = pc.unmaskAmount.load();
    s.sculptAmount   = pc.sculptAmount.load();

    s.compOn         = pc.compOn.loadBool();
    s.compStyle      = pc.compStyle.loadInt();
    s.compThresh     = pc.compThresh.load();
    s.compRatio      = pc.compRatio.load();
    s.compAttack     = pc.compAttack.load();
    s.compRelease    = pc.compRelease.load();
    s.transientPunch = pc.transientPunch.load();
    s.densityAmount  = pc.densityAmount.load();
    s.clipperAmount  = pc.clipperAmount.load();

    s.satOn          = pc.satOn.loadBool();
    s.satModel       = pc.satModel.loadInt();
    s.satDrive       = pc.satDrive.load();
    s.satTone        = pc.satTone.load();

    s.widthOn        = pc.widthOn.loadBool();
    s.monoMakerHz    = pc.monoMakerHz.load();

    s.spaceOn        = pc.spaceOn.loadBool();
    s.reverbSend     = pc.reverbSend.load();
    s.reverbDecay    = pc.reverbDecay.load();
    s.delaySend      = pc.delaySend.load();
    s.delayDiv       = pc.delayDiv.loadInt();
    return s;
}

void NMixProcessor::updateSlotMirrors(MixTrackSlot& slot) noexcept
{
    slot.pan.store(pc.pan.load(), std::memory_order_relaxed);
    slot.depth.store(pc.depth.load(), std::memory_order_relaxed);
    slot.gainDb.store(pc.gainDb.load(), std::memory_order_relaxed);
    slot.widthPct.store(pc.widthPct.load(), std::memory_order_relaxed);
    slot.solo.store(pc.solo.loadBool(), std::memory_order_relaxed);
    slot.mute.store(pc.mute.loadBool(), std::memory_order_relaxed);
    slot.power.store(pc.power.loadBool(), std::memory_order_relaxed);
    slot.isMaster.store(pc.instanceRole.loadInt() == static_cast<int>(InstanceRole::Master), std::memory_order_release);
    slot.sampleRate.store(sr, std::memory_order_relaxed);

    const int requested = pc.trackRole.loadInt();
    const int role = requested == 0 ? slot.automaticRole.load(std::memory_order_relaxed) : requested;
    slot.resolvedRole.store(role, std::memory_order_relaxed);
    slot.priority.store(trackRolePriority(static_cast<TrackRole>(role)), std::memory_order_relaxed);
}

float NMixProcessor::readHermite(const std::vector<float>& ring, int writePos, double delaySamples) noexcept
{
    const int mask = static_cast<int>(ring.size()) - 1;
    const double clamped = std::clamp(delaySamples, 1.0, static_cast<double>(ring.size() - 4));
    const double readPos = static_cast<double>(writePos) - clamped;
    const int idx1 = static_cast<int>(std::floor(readPos));
    const float f = static_cast<float>(readPos - static_cast<double>(idx1));

    const float y0 = ring[static_cast<size_t>((idx1 - 1) & mask)];
    const float y1 = ring[static_cast<size_t>( idx1      & mask)];
    const float y2 = ring[static_cast<size_t>((idx1 + 1) & mask)];
    const float y3 = ring[static_cast<size_t>((idx1 + 2) & mask)];

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + c0;
}

void NMixProcessor::analyseInput(float l, float r, MixTrackSlot* track) noexcept
{
    StereoFrame f;
    ++timelineSample;
    if (!inputAnalyser.push(l, r, f)) return;

    if (track)
    {
        std::unique_lock<std::mutex> lock(track->scanMutex, std::try_to_lock);
        if (lock.owns_lock() && track->scanGeneration.load(std::memory_order_acquire) == scanGeneration)
        {
            track->scan.add(f, timelineSample, sr);
            track->activeSamples.store(track->scan.activeSamples, std::memory_order_relaxed);
            track->fullTrueMaxPeak.store(track->scan.peak, std::memory_order_relaxed);
        }
    }
    if (f.power < (track ? 6.3e-6 : 1.6e-5)) return;
    auto& pre = track ? trackPreSpecDb : masterPreEqSpecDb;
    const float blend = 1.0f - std::exp(-f.samples / (sr * (track ? 0.070 : 0.50)));
    for (int b = 0; b < kSpecBands; ++b)
    {
        const float db = std::max(-90.0f, powerDb(f.spectrum[b]));
        pre[b] += (pre[b] < -85 ? 1.0f : blend) * (db - pre[b]);
    }
}

void NMixProcessor::updateSpectrum(float l, float r, MixTrackSlot* track) noexcept
{
    StereoFrame f;
    if (!outputAnalyser.push(l, r, f)) return;
    for (int b = 0; b < kSpecBands; ++b)
    {
        const float db = std::max(-90.0f, powerDb(f.spectrum[b]));
        auto& level = smoothSpecDb[b];
        const float alpha = db > level ? 0.62f : 0.26f;
        level += alpha * (db - level);
        atomSpecDb[b].store(level, std::memory_order_relaxed);
        if (track) track->specDb[b].store(level, std::memory_order_relaxed);
    }
    if (track)
    {
        track->rmsDb.store(std::max(-60.0f, powerDb(f.power)), std::memory_order_relaxed);
        track->peakDb.store(clampDb(f.peak), std::memory_order_relaxed);
    }
}

void NMixProcessor::process(juce::AudioBuffer<float>& buffer,
                            juce::AudioPlayHead* playHead,
                            MixBusHub& hub,
                            MixTrackSlot& slot,
                            bool isOffline)
{
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const bool isMaster = pc.instanceRole.loadInt() == static_cast<int>(InstanceRole::Master);
    updateSlotMirrors(slot);
    const auto generation = slot.scanGeneration.load(std::memory_order_acquire);
    if (generation != scanGeneration || isMaster != wasMaster)
    {
        scanGeneration = generation;
        wasMaster = isMaster;
        inputAnalyser.reset();
        trackPreSpecDb.fill(-90);
        masterPreEqSpecDb.fill(-90);
        timelineSample = 0;
    }
    double bpm = 120.0;
    if (playHead != nullptr)
        if (const auto pos = playHead->getPosition())
        {
            if (const auto b = pos->getBpm(); b.hasValue() && *b > 20.0)
                bpm = *b;
            if (const auto t = pos->getTimeInSamples(); t.hasValue() && pos->getIsPlaying())
            {
                if (timelineSample != *t) inputAnalyser.reset();
                timelineSample = *t;
            }
        }

    // Handle mono buffer safely with zero-alloc temp stereo copy on stack for small chunks
    constexpr int kChunk = 256;
    std::array<float, kChunk> monoCopy {};

    int offset = 0;
    while (offset < numSamples)
    {
        const int n = std::min(kChunk, numSamples - offset);
        float* L = buffer.getWritePointer(0) + offset;
        float* R = (numCh >= 2) ? (buffer.getWritePointer(1) + offset) : monoCopy.data();
        if (numCh == 1)
            std::copy_n(L, n, monoCopy.data());

        // Keep invalid input samples out of persistent filters and the song scan.
        for (int i = 0; i < n; ++i)
        {
            if (!std::isfinite(L[i])) L[i] = 0.0f;
            if (!std::isfinite(R[i])) R[i] = 0.0f;
        }
        processChunk(L, R, n, bpm, hub, slot, isOffline);
        offset += n;
    }
}

void NMixProcessor::processChunk(float* left, float* right, int numSamples,
                                 double bpm, MixBusHub& hub, MixTrackSlot& slot, bool isOffline)
{
    const bool isMaster = (pc.instanceRole.loadInt() == static_cast<int>(InstanceRole::Master));
    if (isMaster)
        processMasterChunk(left, right, numSamples, hub, slot, isOffline);
    else
        processTrackChunk(left, right, numSamples, bpm, hub, slot, isOffline);
}

void NMixProcessor::processTrackChunk(float* left, float* right, int numSamples,
                                      double bpm, MixBusHub& hub, MixTrackSlot& slot, bool isOffline)
{
    // Input meters + capture ring for GCC-PHAT Auto-Align
    float inPkL = 0.0f, inPkR = 0.0f;
    double inSqAcc = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        inPkL = std::max(inPkL, std::abs(left[i]));
        inPkR = std::max(inPkR, std::abs(right[i]));
        const float m = 0.5f * (left[i] + right[i]);
        inSqAcc += static_cast<double>(m) * static_cast<double>(m);
        slot.pushCaptureSample(m);
        analyseInput(left[i], right[i], &slot);
    }
    atomInDbL.store(clampDb(inPkL), std::memory_order_relaxed);
    atomInDbR.store(clampDb(inPkR), std::memory_order_relaxed);

    // Hub-synchronized whole-song peak burst snapshot: ALL tracks capture [targetSmp-16384, targetSmp) sample-exact!
    const float blockRms = static_cast<float>(std::sqrt(inSqAcc / std::max(1, numSamples)));
    const uint64_t myCaptured = slot.totalCapturedSamples.fetch_add(numSamples, std::memory_order_relaxed) + numSamples;
    const uint64_t targetSmp = hub.checkSyncBurstTrigger(blockRms, myCaptured);
    if (targetSmp > 0
        && slot.capturedBurstGen.load(std::memory_order_relaxed) != targetSmp
        && myCaptured >= targetSmp
        && myCaptured >= static_cast<uint64_t>(MixTrackSlot::kCaptureSize))
    {
        const uint64_t overshoot = myCaptured - targetSmp;
        if (overshoot < static_cast<uint64_t>(MixTrackSlot::kCaptureSize / 4))
        {
            std::unique_lock<std::mutex> lock(slot.burstMutex, std::try_to_lock);
            if (lock.owns_lock() && scanGeneration == slot.scanGeneration.load())
            {
                const int wp = slot.captureWritePos.load(std::memory_order_acquire);
                const int start = wp - static_cast<int>(overshoot) - MixTrackSlot::kCaptureSize;
                for (int i = 0; i < MixTrackSlot::kCaptureSize; ++i)
                    slot.bestBurst[static_cast<size_t>(i)] =
                        slot.captureRing[static_cast<size_t>((start + i) & (MixTrackSlot::ringSize - 1))].load(std::memory_order_relaxed);
                slot.burstEndSample = timelineSample - static_cast<int64_t>(overshoot);
                slot.capturedBurstGen.store(targetSmp, std::memory_order_release);
                slot.hasBestBurst.store(true, std::memory_order_release);
            }
        }
    }

    const bool phaseLinOn = hub.isGlobalPhaseLinear() && pc.phaseLinearMode.loadBool();
    const bool alignOn = pc.alignOn.loadBool();
    const float alignMs = pc.alignDelayMs.load();
    const int alignBiasSmp = (alignOn && alignMs < -0.001f) ? static_cast<int>(std::round(0.015 * sr)) : 0;
    const int totalLat = (phaseLinOn ? AnalyticalPhaseEngine::kLatencySamples : 0) + alignBiasSmp;
    currentLatencySamples.store(totalLat, std::memory_order_release);

    // Save latency-matched bypass reference before processing
    const int bypMask = static_cast<int>(bypassDelayBuf[0].size()) - 1;
    std::array<float, 256> dryL {}, dryR {};
    for (int i = 0; i < numSamples; ++i)
    {
        bypassDelayBuf[0][static_cast<size_t>(bypassDelayPos)] = left[i];
        bypassDelayBuf[1][static_cast<size_t>(bypassDelayPos)] = right[i];
        const int rIdx = (bypassDelayPos - totalLat) & bypMask;
        dryL[static_cast<size_t>(i)] = bypassDelayBuf[0][static_cast<size_t>(rIdx)];
        dryR[static_cast<size_t>(i)] = bypassDelayBuf[1][static_cast<size_t>(rIdx)];
        bypassDelayPos = (bypassDelayPos + 1) & bypMask;
    }

    // Read track parameters
    const bool globalByp = hub.isGlobalBypass();
    const bool localPower = pc.power.loadBool() && !globalByp;
    const bool anySolo = hub.hasAnyTrackSolo();
    const bool muted = pc.mute.loadBool() || (anySolo && !pc.solo.loadBool());

    const float panNorm = std::clamp(pc.pan.load() * 0.01f, -1.0f, 1.0f);
    const float panAngle = (panNorm + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
    const float tgtPanL = std::cos(panAngle) * 1.41421356f;
    const float tgtPanR = std::sin(panAngle) * 1.41421356f;
    const float tgtDepth = std::clamp(pc.depth.load() * 0.01f, 0.0f, 1.0f);
    const float tgtGainLin = static_cast<float>(nbundle::dsp::dbToLin(pc.gainDb.load() - tgtDepth * 1.8f));
    const float tgtWidth = std::clamp(pc.widthPct.load() * 0.01f, 0.0f, 2.0f);
    const float tgtPol = (alignOn && pc.alignInvert.loadBool()) ? -1.0f : 1.0f;
    const float tgtAlignDelay = alignOn
        ? std::max(0.0f, static_cast<float>(alignBiasSmp) + static_cast<float>(alignMs * 0.001 * sr))
        : 0.0f;

    if (firstBlock)
    {
        smPower = localPower ? 1.0f : 0.0f;
        smPanL = tgtPanL; smPanR = tgtPanR;
        smGainLin = tgtGainLin; smMuteGain = muted ? 0.0f : 1.0f;
        smPolarity = tgtPol; smAlignDelaySmp = tgtAlignDelay;
        smWidth = tgtWidth; smDepth = tgtDepth;
        firstBlock = false;
    }

    // Update filter coefficients (TPT SVF = click-free!)
    const bool eqOn = pc.eqOn.loadBool();
    const double hpfFreq = pc.hpfHz.load();
    const double lpfFreq = pc.lpfHz.load();
    const double lowFreq = pc.eqLowFreq.load(),  lowGain = pc.eqLowGain.load();
    const double lmfFreq = pc.eqLmfFreq.load(),  lmfGain = pc.eqLmfGain.load(), lmfQ = pc.eqLmfQ.load();
    const double hmfFreq = pc.eqHmfFreq.load(),  hmfGain = pc.eqHmfGain.load(), hmfQ = pc.eqHmfQ.load();
    const double highFreq = pc.eqHighFreq.load(), highGain = pc.eqHighGain.load();
    const double phaseDeg = pc.alignPhaseDeg.load();
    const double phaseFreq = pc.alignPhaseFreq.load();

    // Configure continuous 2nd-order Align All-Pass
    const bool apActive = alignOn && std::abs(phaseDeg) > 0.5 && std::abs(phaseDeg - 360.0) > 0.5;
    if (apActive)
    {
        const double theta = std::clamp(phaseDeg, 0.0, 360.0) * (nbundle::dsp::kPi / 180.0);
        const double q = std::clamp(0.45 + 0.65 * std::sin(theta * 0.5), 0.35, 1.4);
        const double halfAng = std::clamp(theta * 0.5, 0.002, nbundle::dsp::kPi - 0.002);
        const double warp = std::tan(halfAng * 0.5);
        const double fEff = std::clamp(phaseFreq / std::max(0.05, warp), 20.0, sr * 0.48);
        for (int c = 0; c < 2; ++c) alignAp[static_cast<size_t>(c)].setAllpass(sr, fEff, q);
    }

    for (int c = 0; c < 2; ++c)
    {
        auto sc = static_cast<size_t>(c);
        if (eqOn && hpfFreq > 21.0)
        {
            hpfA[sc].setHighpass(sr, hpfFreq, 0.54119610);
            hpfB[sc].setHighpass(sr, hpfFreq, 1.30656296);
        }
        else { hpfA[sc].setUnity(); hpfB[sc].setUnity(); }

        if (eqOn && lpfFreq < 19800.0) lpf[sc].setLowpass(sr, lpfFreq, 0.70710678);
        else                           lpf[sc].setUnity();

        eqLow[sc].setShelf(sr, lowFreq, 0.70710678, eqOn ? lowGain : 0.0, false);
        eqLmf[sc].setPeak(sr, lmfFreq, lmfQ, eqOn ? lmfGain : 0.0);
        eqHmf[sc].setPeak(sr, hmfFreq, hmfQ, eqOn ? hmfGain : 0.0);
        eqHigh[sc].setShelf(sr, highFreq, 0.70710678, eqOn ? highGain : 0.0, true);
    }

    // Feed PRE-EQ Feedforward Track Spectrum Ring for 8-Band Dynamic Spectral Sculpting!
    const float sculptAmt = eqOn ? (pc.sculptAmount.load() * 0.01f) : 0.0f;
    const auto resolvedRole = static_cast<TrackRole>(std::clamp(slot.resolvedRole.load(std::memory_order_relaxed), 0, kNumTrackRoles - 1));
    // Update 8-Band Dynamic Spectral Sculptor filters (tames mud/harshness, lifts missing studio clarity!)
    const auto roleTarget = getRoleSculptorTarget(resolvedRole);
    float maxPreT = -90.0f;
    for (int b = 1; b <= 28; ++b)
        if (trackPreSpecDb[static_cast<size_t>(b)] > maxPreT) maxPreT = trackPreSpecDb[static_cast<size_t>(b)];
    const float preFloorT = std::max(-70.0f, maxPreT - 34.0f);
    float trackAnc = 0.0f; int trackAncCnt = 0;
    for (int b = 13; b <= 19; ++b)
        if (trackPreSpecDb[static_cast<size_t>(b)] > preFloorT) { trackAnc += trackPreSpecDb[static_cast<size_t>(b)]; ++trackAncCnt; }
    if (trackAncCnt == 0)
        for (int b = 2; b <= 27; ++b)
            if (trackPreSpecDb[static_cast<size_t>(b)] > preFloorT) { trackAnc += trackPreSpecDb[static_cast<size_t>(b)]; ++trackAncCnt; }
    if (trackAncCnt > 0) trackAnc /= static_cast<float>(trackAncCnt);

    const double scGlide = 1.0 - std::exp(-static_cast<double>(numSamples) / (sr * 0.14)); // 140 ms musical dynamic spectral glide!
    double maxSculptAbs = 0.0;
    for (size_t sb = 0; sb < 8; ++sb)
    {
        double desired = 0.0;
        if (sculptAmt > 0.005f && trackAncCnt > 0)
        {
            double eSum = 0.0; int cnt = 0;
            for (int b = kSculptSpecBins[sb][0]; b <= kSculptSpecBins[sb][1]; ++b)
            {
                if (trackPreSpecDb[static_cast<size_t>(b)] > preFloorT)
                {
                    eSum += static_cast<double>(roleTarget[sb]) - static_cast<double>(trackPreSpecDb[static_cast<size_t>(b)] - trackAnc);
                    ++cnt;
                }
            }
            if (cnt > 0)
            {
                double err = eSum / static_cast<double>(cnt);
                // Soft +/-1.2 dB dead-zone so already-clean bands remain 100% transparent
                if (std::abs(err) <= 1.2) err = 0.0;
                else                      err = (err > 0.0) ? (err - 1.2) : (err + 1.2);
                // Asymmetric musical scaling: tames mud/harshness cleanly (up to -4.5 dB), gently lifts missing body/air (+3.2 dB)
                desired = std::clamp(err * static_cast<double>(sculptAmt) * (err < 0.0 ? 0.55 : 0.42), -4.5, 3.2);
            }
        }
        smoothSculptDb[sb] += scGlide * (desired - smoothSculptDb[sb]);
        maxSculptAbs = std::max(maxSculptAbs, std::abs(smoothSculptDb[sb]));
        for (int c = 0; c < 2; ++c)
        {
            if (sb == 0)      sculptFilters[static_cast<size_t>(c)][sb].setShelf(sr, kSculptBandFreqs[sb], 0.707, smoothSculptDb[sb], false);
            else if (sb == 7) sculptFilters[static_cast<size_t>(c)][sb].setShelf(sr, kSculptBandFreqs[sb], 0.707, smoothSculptDb[sb], true);
            else              sculptFilters[static_cast<size_t>(c)][sb].setPeak(sr, kSculptBandFreqs[sb], 1.35, smoothSculptDb[sb]);
        }
    }

    // Real-time 8-Band Surgical Inter-Track Anti-Masking (Q=1.95 half-octave pockets!)
    std::array<float, 8> unmaskCutDb {};
    hub.computeRealTimeMasking(slot, eqOn ? (pc.unmaskAmount.load() * 0.01f) : 0.0f, unmaskCutDb);
    constexpr double kUnmaskFreqs[8] = { 65.0, 130.0, 260.0, 500.0, 950.0, 1750.0, 3600.0, 7500.0 };
    constexpr double kUnmaskQs[8]    = { 1.60, 1.75,  1.85,  1.95,  1.95,  1.95,   1.85,   1.65 };
    const float umAtt = 1.0f - std::exp(-static_cast<float>(numSamples) / static_cast<float>(sr * 0.020));
    const float umRel = 1.0f - std::exp(-static_cast<float>(numSamples) / static_cast<float>(sr * 0.125));
    float maxMask = 0.0f;
    for (int z = 0; z < 8; ++z)
    {
        const float tgt = unmaskCutDb[static_cast<size_t>(z)];
        const float coeff = (tgt < smoothUnmaskDb[static_cast<size_t>(z)]) ? umAtt : umRel;
        smoothUnmaskDb[static_cast<size_t>(z)] += coeff * (tgt - smoothUnmaskDb[static_cast<size_t>(z)]);
        maxMask = std::max(maxMask, -smoothUnmaskDb[static_cast<size_t>(z)]);
        for (int c = 0; c < 2; ++c)
            unmaskFilters[static_cast<size_t>(c)][static_cast<size_t>(z)].setPeak(sr, kUnmaskFreqs[z], kUnmaskQs[z], smoothUnmaskDb[static_cast<size_t>(z)]);
    }
    atomMaskingDb.store(maxMask, std::memory_order_relaxed);

    // Update Analytical Phase Linearizer spec whenever ANY IIR parameter changes!
    if (phaseLinOn)
    {
        FilterCascadeSpec spec {};
        spec.sampleRate = sr;
        spec.preRingGuard = pc.preRingGuard.load() * 0.01;
        spec.alignApOn = apActive;
        spec.alignPhaseDeg = phaseDeg;
        spec.alignPhaseFreq = phaseFreq;
        spec.eqOn = eqOn;
        spec.hpfHz = hpfFreq;
        spec.lpfHz = lpfFreq;
        spec.lowFreq = lowFreq; spec.lowGainDb = lowGain;
        spec.lmfFreq = lmfFreq; spec.lmfGainDb = lmfGain; spec.lmfQ = lmfQ;
        spec.hmfFreq = hmfFreq; spec.hmfGainDb = hmfGain; spec.hmfQ = hmfQ;
        spec.highFreq = highFreq; spec.highGainDb = highGain;

        if (isOffline) phaseEngine.updateSynchronous(spec);
        else           phaseEngine.requestUpdate(spec);
    }

    // Comp, Sat, Width, Space parameters (with sidechain HPF + RMS/Peak hybrid + program-dependent dual release!)
    const bool compOn = pc.compOn.loadBool();
    const auto compStyle = static_cast<CompStyle>(std::clamp(pc.compStyle.loadInt(), 0, 2));
    const double compThresh = pc.compThresh.load();
    const double compRatio  = std::max(1.0, static_cast<double>(pc.compRatio.load()));
    const double compAttMs  = (compStyle == CompStyle::Opto) ? std::max(12.0, static_cast<double>(pc.compAttack.load())) : pc.compAttack.load();
    const double compRelMs  = (compStyle == CompStyle::Opto) ? std::max(160.0, static_cast<double>(pc.compRelease.load()) * 1.4) : pc.compRelease.load();
    const double compAttC   = 1.0 - std::exp(-1.0 / (sr * compAttMs * 0.001));
    const double compRelFastC = 1.0 - std::exp(-1.0 / (sr * std::max(28.0, compRelMs * 0.40) * 0.001));
    const double compRelSlowC = 1.0 - std::exp(-1.0 / (sr * (compRelMs * 1.65) * 0.001));
    const double compRmsC   = 1.0 - std::exp(-1.0 / (sr * 0.014)); // 14 ms musical RMS window
    const double compRmsMix = (compStyle == CompStyle::Opto) ? 0.78 : ((compStyle == CompStyle::Tight) ? 0.28 : 0.50);
    const double compKnee   = (compStyle == CompStyle::Opto) ? 10.0 : ((compStyle == CompStyle::Tight) ? 3.5 : 6.0);
    const double compMuSmC  = 1.0 - std::exp(-1.0 / (sr * 0.22));
    const double trPunchEff = (pc.transientPunch.load() * 0.01) - static_cast<double>(tgtDepth) * 0.16;
    const double trFastC    = 1.0 - std::exp(-1.0 / (sr * 0.0028));
    const double trSlowC    = 1.0 - std::exp(-1.0 / (sr * 0.036));

    // Sidechain HPF keeps low-end sub-rumble from pumping vocals, guitars, keys & overheads!
    const double compScHz = (resolvedRole == TrackRole::Kick || resolvedRole == TrackRole::Bass) ? 35.0 : 105.0;
    const double densityAmt = compOn ? (pc.densityAmount.load() * 0.01) : 0.0;
    const double clipperAmt = compOn ? (pc.clipperAmount.load() * 0.01) : 0.0;
    const double densAttC   = 1.0 - std::exp(-1.0 / (sr * 0.020));
    const double densRelC   = 1.0 - std::exp(-1.0 / (sr * 0.150));
    const double densSmC    = 1.0 - std::exp(-1.0 / (sr * 0.035));
    for (int c = 0; c < 2; ++c)
    {
        auto sc = static_cast<size_t>(c);
        compScHpf[sc].setHighpass(sr, compScHz, 0.70710678);
        // 2-Band (250 Hz LR4) Multiband Clipper crossover
        clipLpA[sc].setLowpass(sr, 250.0, 0.70710678);
        clipLpB[sc].setLowpass(sr, 250.0, 0.70710678);
        clipHpA[sc].setHighpass(sr, 250.0, 0.70710678);
        clipHpB[sc].setHighpass(sr, 250.0, 0.70710678);
        // 3-Band (220 Hz / 3.5 kHz LR4) Harmonic Exciter crossovers
        exciterSplit[sc].setCrossovers(sr, 220.0, 3500.0);
    }

    const bool satOn = pc.satOn.loadBool();
    const auto satModel = static_cast<SatModel>(std::clamp(pc.satModel.loadInt(), 0, 2));
    const double satDrive = pc.satDrive.load() * 0.01;
    const double satToneDb = pc.satTone.load() * 0.04; // +/- 4 dB smooth analog tilt
    for (int c = 0; c < 2; ++c)
        satToneFilter[static_cast<size_t>(c)].setShelf(sr, 2400.0, 0.707, satToneDb, true);

    const bool widthOn = pc.widthOn.loadBool();
    const double mmHz = pc.monoMakerHz.load();
    for (int c = 0; c < 2; ++c)
    {
        auto sc = static_cast<size_t>(c);
        mmLpA[sc].setLowpass(sr, mmHz, 0.70710678);
        mmLpB[sc].setLowpass(sr, mmHz, 0.70710678);
        mmHpA[sc].setHighpass(sr, mmHz, 0.70710678);
        mmHpB[sc].setHighpass(sr, mmHz, 0.70710678);
    }

    // Psychoacoustic High-Shelf Air Absorption (open, silky depth instead of muffled 12 dB/oct LPF!)
    // At depth=0%: 0 dB flat; at depth=100%: -8.8 dB gentle high-shelf above 4.2 kHz
    const double airShelfGainDb = -8.8 * static_cast<double>(tgtDepth);
    for (int c = 0; c < 2; ++c)
    {
        auto sc = static_cast<size_t>(c);
        depthAirShelf[sc].setShelf(sr, 4200.0, 0.65, airShelfGainDb, true);
        // Band-Limited Reverb Wet Filtering (240 Hz HPF + 6.8 kHz LPF on wet return = zero mud, zero sibilance!)
        revWetHpf[sc].setHighpass(sr, 240.0, 0.70710678);
        revWetLpf[sc].setLowpass(sr, 6800.0, 0.70710678);
        // Tape-Filtered Delay Feedback (280 Hz HPF + 3.8 kHz LPF = warm analog echoes!)
        dlyFbHpf[sc].setHighpass(sr, 280.0, 0.70710678);
        dlyFbLpf[sc].setLowpass(sr, 3800.0, 0.70710678);
    }

    const bool spaceOn = pc.spaceOn.loadBool();
    const float effRevSend = spaceOn ? std::clamp(pc.reverbSend.load() * 0.01f + tgtDepth * 0.38f, 0.0f, 0.82f) : 0.0f;
    const float effDlySend = spaceOn ? std::clamp(pc.delaySend.load() * 0.01f, 0.0f, 0.65f) : 0.0f;
    const double revDecaySec = std::clamp(static_cast<double>(pc.reverbDecay.load()), 0.3, 3.8);
    const double preDelaySmp = std::clamp((0.036 * (1.0 - 0.86 * tgtDepth)) * sr, 1.0, static_cast<double>(revPreDelayBuf[0].size() - 4));
    const double dlyTimeSmpL = std::clamp(nbundle::dsp::syncDivisionToMs(pc.delayDiv.loadInt(), bpm) * 0.001 * sr, 16.0, static_cast<double>(stereoDelayBuf[0].size() - 4));
    const double dlyTimeSmpR = std::clamp(dlyTimeSmpL * 0.75, 16.0, static_cast<double>(stereoDelayBuf[1].size() - 4));
    const double duckAttC = 1.0 - std::exp(-1.0 / (sr * 0.012));
    const double duckRelC = 1.0 - std::exp(-1.0 / (sr * 0.160));
    const double lfoIncA  = nbundle::dsp::kTwoPi * 0.37 / sr;
    const double lfoIncB  = nbundle::dsp::kTwoPi * 0.53 / sr;
    const double lfoDepthSmp = std::clamp(0.00035 * sr, 1.0, 24.0); // +/-0.35 ms silky velvet modulation

    std::array<float, 4> fdnGains {};
    for (size_t k = 0; k < 4; ++k)
    {
        const double lineSec = static_cast<double>(fdnBuf[k].size()) / sr;
        fdnGains[k] = static_cast<float>(std::clamp(std::pow(10.0, -3.0 * lineSec / revDecaySec), 0.1, 0.960));
    }

    const float smCoeff = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.012));
    const int alignMask = static_cast<int>(alignDelayBuf[0].size()) - 1;
    const int preMask   = static_cast<int>(revPreDelayBuf[0].size()) - 1;
    const int dlyMask   = static_cast<int>(stereoDelayBuf[0].size()) - 1;
    double peakGrDb = 0.0;

    // Step 1: Align + EQ + Anti-Masking (the linear IIR portion whose phase is linearized by nPhase!)
    for (int i = 0; i < numSamples; ++i)
    {
        smAlignDelaySmp += smCoeff * (tgtAlignDelay - smAlignDelaySmp);
        smPolarity      += smCoeff * (tgtPol - smPolarity);

        double s[2] = { left[i], right[i] };

        // Align fractional delay + polarity + allpass
        for (int c = 0; c < 2; ++c)
        {
            auto sc = static_cast<size_t>(c);
            alignDelayBuf[sc][static_cast<size_t>(alignDelayPos)] = static_cast<float>(s[c]);
            if (smAlignDelaySmp >= 1.0f)
                s[c] = readHermite(alignDelayBuf[sc], alignDelayPos, smAlignDelaySmp);
            else if (smAlignDelaySmp > 1.0e-5f)
                s[c] += smAlignDelaySmp * (alignDelayBuf[sc][static_cast<size_t>((alignDelayPos - 1) & alignMask)] - s[c]);
            s[c] *= static_cast<double>(smPolarity);
            if (apActive)
                s[c] = alignAp[sc].process(s[c]);
        }
        alignDelayPos = (alignDelayPos + 1) & alignMask;

        // EQ + 8-Band Dynamic Sculptor + 8-Band Surgical Anti-Masking
        for (int c = 0; c < 2; ++c)
        {
            auto sc = static_cast<size_t>(c);
            if (eqOn)
            {
                s[c] = hpfB[sc].process(hpfA[sc].process(s[c]));
                s[c] = lpf[sc].process(s[c]);
                if (maxSculptAbs > 0.04)
                {
                    for (size_t sb = 0; sb < 8; ++sb)
                        s[c] = sculptFilters[sc][sb].process(s[c]);
                }
                s[c] = eqLow[sc].process(s[c]);
                s[c] = eqLmf[sc].process(s[c]);
                s[c] = eqHmf[sc].process(s[c]);
                s[c] = eqHigh[sc].process(s[c]);
                if (maxMask > 0.02f)
                {
                    for (size_t z = 0; z < 8; ++z)
                        s[c] = unmaskFilters[sc][z].process(s[c]);
                }
            }
        }

        left[i]  = static_cast<float>(s[0]);
        right[i] = static_cast<float>(s[1]);
    }

    // Step 2: Analytical nPhase FIR Linearization (when PHASE-LINEAR mode is active!)
    if (phaseLinOn)
        phaseEngine.processStereo(left, right, numSamples, true);

    // Publish phase metrics to MixBusHub
    const auto& pTel = phaseEngine.activeTelemetry();
    slot.phaseBeforeDeg.store(pTel.rmsBeforeDeg, std::memory_order_relaxed);
    slot.phaseAfterDeg.store(phaseLinOn ? pTel.rmsAfterDeg : pTel.rmsBeforeDeg, std::memory_order_relaxed);

    // Step 3: Comp/Transient + Sat + Width/BassMono + Acoustic Depth/Space + Pan/Gain/Bypass
    float outPkL = 0.0f, outPkR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        smPower    += smCoeff * ((localPower ? 1.0f : 0.0f) - smPower);
        smPanL     += smCoeff * (tgtPanL - smPanL);
        smPanR     += smCoeff * (tgtPanR - smPanR);
        smGainLin  += smCoeff * (tgtGainLin - smGainLin);
        smMuteGain += smCoeff * ((muted ? 0.0f : 1.0f) - smMuteGain);
        smWidth    += smCoeff * (tgtWidth - smWidth);
        smDepth    += smCoeff * (tgtDepth - smDepth);

        double sL = left[i];
        double sR = right[i];

        // Module 3: Studio Comp (SC HPF + RMS/Peak hybrid + Dual-Stage Auto-Release + Smooth Auto-Makeup) + Transient Shaper
        if (compOn)
        {
            const double rawDet = std::max(std::abs(sL), std::abs(sR));
            trFastEnv += trFastC * (rawDet - trFastEnv);
            trSlowEnv += trSlowC * (rawDet - trSlowEnv);
            if (std::abs(trPunchEff) > 0.01)
            {
                const double diff = std::clamp((trFastEnv - trSlowEnv) / std::max(1.0e-4, trSlowEnv + 0.025), -1.0, 2.0);
                const double trGain = nbundle::dsp::dbToLin(std::clamp(diff * trPunchEff * 7.5, -7.5, 7.5));
                sL *= trGain; sR *= trGain;
            }

            if (compRatio > 1.02)
            {
                const double scL = compScHpf[0].process(sL);
                const double scR = compScHpf[1].process(sR);
                const double scPeak = std::max(std::abs(scL), std::abs(scR));
                const double scPwr = 0.5 * (scL * scL + scR * scR);
                compRmsSq += compRmsC * (scPwr - compRmsSq);
                const double scRms = std::sqrt(std::max(1.0e-12, compRmsSq));
                const double detLin = compRmsMix * scRms + (1.0 - compRmsMix) * scPeak;
                const double detDb = nbundle::dsp::linToDb(detLin);

                compEnvFastDb += ((detDb > compEnvFastDb) ? compAttC : compRelFastC) * (detDb - compEnvFastDb);
                compEnvSlowDb += ((detDb > compEnvSlowDb) ? compAttC : compRelSlowC) * (detDb - compEnvSlowDb);
                const double envDb = std::max(compEnvFastDb, compEnvSlowDb);

                double grDb = 0.0;
                const double over = envDb - compThresh;
                if (over > -0.5 * compKnee)
                {
                    if (over < 0.5 * compKnee)
                    {
                        const double x = over + 0.5 * compKnee;
                        grDb = (1.0 - 1.0 / compRatio) * (x * x) / (2.0 * compKnee);
                    }
                    else
                    {
                        grDb = (1.0 - 1.0 / compRatio) * over;
                    }
                }
                peakGrDb = std::max(peakGrDb, grDb);
                // Smooth Auto-Makeup restores ~45% of steady GR so compression adds glue & punch without volume collapse!
                const double targetMu = nbundle::dsp::dbToLin(std::clamp(grDb * 0.45, 0.0, 4.5));
                compAutoMakeupSm += compMuSmC * (targetMu - compAutoMakeupSm);
                const double cGain = nbundle::dsp::dbToLin(-grDb) * compAutoMakeupSm;
                sL *= cGain; sR *= cGain;
            }

            // Gated Density Upward Compression (lifts quiet detail & vocal presence without touching peaks!)
            if (densityAmt > 0.005)
            {
                const double pwr = 0.5 * (sL * sL + sR * sR);
                densityEnvSq += ((pwr > densityEnvSq) ? densAttC : densRelC) * (pwr - densityEnvSq);
                const double envDb = nbundle::dsp::linToDb(std::sqrt(std::max(1.0e-12, densityEnvSq)));
                double upDb = 0.0;
                // Noise-floor gate below -52 dBFS (smoothly tapered -52..-46 dBFS) so silence/room hiss is NEVER lifted!
                if (envDb > -52.0 && envDb < -12.0)
                {
                    const double gate = std::clamp((envDb - (-52.0)) / 6.0, 0.0, 1.0);
                    const double under = -12.0 - envDb; // 0..40 dB below anchor
                    upDb = std::clamp(under * 0.20 * densityAmt, 0.0, 5.5 * densityAmt) * gate;
                }
                const double targetDensG = nbundle::dsp::dbToLin(upDb);
                densityGainSm += densSmC * (targetDensG - densityGainSm);
                sL *= densityGainSm;
                sR *= densityGainSm;
            }
        }

        // Module 4: 3-Band LR4 Harmonic Exciter (Low < 220Hz Tube, Mid 220-3.5k Model, High > 3.5k Air Sheen!)
        if (satOn && satDrive > 0.005)
        {
            const double drvMid = 1.0 + satDrive * (satModel == SatModel::Tube ? 2.6 : (satModel == SatModel::Tape ? 2.0 : 1.5));
            const double drvLow = 1.0 + satDrive * 1.45; // Clean sub-harmonic reinforcement without low-end mud!
            const double drvHi  = 1.0 + satDrive * 1.25; // Silky air shimmer with zero harsh fizz!
            const double biasMid = (satModel == SatModel::Tube) ? (0.08 * satDrive) : ((satModel == SatModel::Tape) ? (0.025 * satDrive) : 0.0);
            const double normMid = 1.0 / std::max(0.30, drvMid * (1.0 - 0.10 * satDrive));
            const double normLow = 1.0 / std::max(0.40, drvLow * (1.0 - 0.07 * satDrive));
            const double normHi  = 1.0 / std::max(0.45, drvHi  * (1.0 - 0.06 * satDrive));

            // The LR sum rotates phase. Both parallel paths must see the same
            // rotation, including the second crossover on the low branch.
            double loL, midL, hiL, loR, midR, hiR;
            exciterSplit[0].process(sL, loL, midL, hiL);
            exciterSplit[1].process(sR, loR, midR, hiR);
            const double dL = satDryDelay[0].process(loL + midL + hiL);
            const double dR = satDryDelay[1].process(loR + midR + hiR);

            const double wL = satDc[0].process(
                satShaperLow[0].process(loL * drvLow, 0.04 * satDrive) * normLow
                + satShaper[0].process(midL * drvMid, biasMid) * normMid
                + satShaperHigh[0].process(hiL * drvHi, 0.02 * satDrive) * normHi);
            const double wR = satDc[1].process(
                satShaperLow[1].process(loR * drvLow, 0.04 * satDrive) * normLow
                + satShaper[1].process(midR * drvMid, biasMid) * normMid
                + satShaperHigh[1].process(hiR * drvHi, 0.02 * satDrive) * normHi);

            const double mix = std::clamp(satDrive * 0.80, 0.0, 0.80);
            sL = dL * (1.0 - mix) + wL * mix;
            sR = dR * (1.0 - mix) + wR * mix;
            if (std::abs(satToneDb) > 0.05)
            {
                sL = satToneFilter[0].process(sL);
                sR = satToneFilter[1].process(sR);
            }
        }

        // 2-Band LR4 Multiband ADAA Soft Clipper (250 Hz split -> shaves drum/vocal peaks cleanly without bass IMD!)
        if (clipperAmt > 0.005)
        {
            // Clip ceiling lowers gently with clipperAmt (from -1 dBFS down to -7 dBFS) with loudness-matched drive
            const double cDriveHi  = 1.0 + clipperAmt * 2.4;
            const double cDriveLow = 1.0 + clipperAmt * 1.25;
            const double cCeilHi   = nbundle::dsp::dbToLin(-0.8 - clipperAmt * 4.5);
            const double cCeilLow  = nbundle::dsp::dbToLin(-0.8 - clipperAmt * 3.0);

            const double cLoL = clipLpB[0].process(clipLpA[0].process(sL));
            const double cLoR = clipLpB[1].process(clipLpA[1].process(sR));
            const double cHiL = clipHpB[0].process(clipHpA[0].process(sL));
            const double cHiR = clipHpB[1].process(clipHpA[1].process(sR));

            const double cDryL = clipDryDelay[0].process(cLoL + cHiL);
            const double cDryR = clipDryDelay[1].process(cLoR + cHiR);
            // Normalize the small-signal gain of each driven band.
            const double clpL = clipLowShaper[0].process((cLoL * cDriveLow) / cCeilLow, 0.0) * cCeilLow / cDriveLow
                              + clipHiShaper[0].process((cHiL * cDriveHi) / cCeilHi, 0.0) * cCeilHi / cDriveHi;
            const double clpR = clipLowShaper[1].process((cLoR * cDriveLow) / cCeilLow, 0.0) * cCeilLow / cDriveLow
                              + clipHiShaper[1].process((cHiR * cDriveHi) / cCeilHi, 0.0) * cCeilHi / cDriveHi;

            // Smooth loudness-calibrated blend (recovers ~50% headroom shaved into perceived punch!)
            const double cMix = std::clamp(clipperAmt * 0.90, 0.0, 0.90);
            sL = cDryL * (1.0 - cMix) + clpL * cMix;
            sR = cDryR * (1.0 - cMix) + clpR * cMix;
        }

        // Module 5: Stereo Width + Bass Mono Maker
        if (widthOn)
        {
            const double lowL = mmLpB[0].process(mmLpA[0].process(sL));
            const double lowR = mmLpB[1].process(mmLpA[1].process(sR));
            const double hiL  = mmHpB[0].process(mmHpA[0].process(sL));
            const double hiR  = mmHpB[1].process(mmHpA[1].process(sR));
            const double lowMono = 0.5 * (lowL + lowR);
            const double midHi   = 0.5 * (hiL + hiR);
            const double sideHi  = 0.5 * (hiL - hiR) * static_cast<double>(smWidth);
            sL = lowMono + midHi + sideHi;
            sR = lowMono + midHi - sideHi;
        }

        // Module 6: Psychoacoustic High-Shelf Air + Velvet Modulated FDN Space + Tape Delay + Auto-Ducking
        const double sendInL = sL;
        const double sendInR = sR;
        if (smDepth > 0.01f)
        {
            sL = depthAirShelf[0].process(sL);
            sR = depthAirShelf[1].process(sR);
        }

        if (spaceOn && (effRevSend > 0.002f || effDlySend > 0.002f))
        {
            // Dry signal envelope for smooth pro Auto-Ducking of reverb & delay tails (-4.5 dB while playing!)
            const double dryLvl = std::max(std::abs(sendInL), std::abs(sendInR));
            spaceDuckEnv += ((dryLvl > spaceDuckEnv) ? duckAttC : duckRelC) * (dryLvl - spaceDuckEnv);
            const double wetDuckGain = 1.0 / (1.0 + spaceDuckEnv * 1.45);

            // Pre-delay feed (fed pre-air-absorption so deep room tails stay organically audible & warm)
            revPreDelayBuf[0][static_cast<size_t>(revPrePos)] = static_cast<float>(sendInL);
            revPreDelayBuf[1][static_cast<size_t>(revPrePos)] = static_cast<float>(sendInR);
            float diffL = readHermite(revPreDelayBuf[0], revPrePos, preDelaySmp);
            float diffR = readHermite(revPreDelayBuf[1], revPrePos, preDelaySmp);
            revPrePos = (revPrePos + 1) & preMask;

            // 4-stage Schroeder All-Pass Input Diffuser (transforms metallic grain into dense velvet!)
            constexpr float kDiffG = 0.56f;
            for (size_t d = 0; d < 4; ++d)
            {
                const int szL = static_cast<int>(diffBufL[d].size());
                const int szR = static_cast<int>(diffBufR[d].size());
                const int pL = diffPos[d] % szL;
                const int pR = diffPos[d] % szR;
                const float zL = diffBufL[d][static_cast<size_t>(pL)];
                const float zR = diffBufR[d][static_cast<size_t>(pR)];
                const float vL = diffL + kDiffG * zL;
                const float vR = diffR + kDiffG * zR;
                diffBufL[d][static_cast<size_t>(pL)] = vL;
                diffBufR[d][static_cast<size_t>(pR)] = vR;
                diffL = zL - kDiffG * vL;
                diffR = zR - kDiffG * vR;
                diffPos[d] = (diffPos[d] + 1) & 0x7fffffff;
            }

            // Gentle dual-LFO modulation on FDN lines 0 & 2 -> zero metallic resonances!
            revLfoPhaseA += lfoIncA; if (revLfoPhaseA >= nbundle::dsp::kTwoPi) revLfoPhaseA -= nbundle::dsp::kTwoPi;
            revLfoPhaseB += lfoIncB; if (revLfoPhaseB >= nbundle::dsp::kTwoPi) revLfoPhaseB -= nbundle::dsp::kTwoPi;

            auto readFdnMod = [&](size_t line, double modOffset) -> float
            {
                const int sz = static_cast<int>(fdnBuf[line].size());
                double pos = static_cast<double>(fdnPos[line]) - modOffset;
                while (pos < 0.0) pos += static_cast<double>(sz);
                while (pos >= static_cast<double>(sz)) pos -= static_cast<double>(sz);
                const int i0 = static_cast<int>(pos);
                const int i1 = (i0 + 1) % sz;
                const float frac = static_cast<float>(pos - static_cast<double>(i0));
                return fdnBuf[line][static_cast<size_t>(i0)] * (1.0f - frac)
                     + fdnBuf[line][static_cast<size_t>(i1)] * frac;
            };

            float taps[4];
            taps[0] = readFdnMod(0, lfoDepthSmp * (1.0 + std::sin(revLfoPhaseA)));
            taps[1] = fdnBuf[1][static_cast<size_t>(fdnPos[1])];
            taps[2] = readFdnMod(2, lfoDepthSmp * (1.0 + std::sin(revLfoPhaseB)));
            taps[3] = fdnBuf[3][static_cast<size_t>(fdnPos[3])];

            const float h0 = 0.5f * (taps[0] + taps[1] + taps[2] + taps[3]);
            const float h1 = 0.5f * (taps[0] - taps[1] + taps[2] - taps[3]);
            const float h2 = 0.5f * (taps[0] + taps[1] - taps[2] - taps[3]);
            const float h3 = 0.5f * (taps[0] - taps[1] - taps[2] + taps[3]);
            const float mixed[4] = { h0, h1, h2, h3 };
            const float feed[4]  = { diffL * 0.45f, diffR * 0.45f, diffL * 0.32f, -diffR * 0.32f };

            for (size_t k = 0; k < 4; ++k)
            {
                fdnDampState[k] = 0.56f * mixed[k] + 0.44f * fdnDampState[k];
                fdnBuf[k][static_cast<size_t>(fdnPos[k])] = std::clamp(fdnDampState[k] * fdnGains[k] + feed[k], -4.0f, 4.0f);
                if (++fdnPos[k] >= static_cast<int>(fdnBuf[k].size())) fdnPos[k] = 0;
            }
            // Band-Limited Wet Reverb Filtering (240 Hz HPF + 6.8 kHz LPF -> clean, lush, zero mud!)
            const double revOutL = revWetLpf[0].process(revWetHpf[0].process(0.5 * (taps[0] + taps[2])));
            const double revOutR = revWetLpf[1].process(revWetHpf[1].process(0.5 * (taps[1] + taps[3])));

            // Warm Tape-Filtered Tempo-Synced Ping-Pong Delay (280 Hz HPF + 3.8 kHz LPF inside feedback)
            const double dl = dlyFbLpf[0].process(dlyFbHpf[0].process(readHermite(stereoDelayBuf[0], stereoDelayPos, dlyTimeSmpL)));
            const double dr = dlyFbLpf[1].process(dlyFbHpf[1].process(readHermite(stereoDelayBuf[1], stereoDelayPos, dlyTimeSmpR)));
            stereoDelayBuf[0][static_cast<size_t>(stereoDelayPos)] = static_cast<float>(std::tanh((sendInL * 0.65 + dr * 0.34) * 0.85));
            stereoDelayBuf[1][static_cast<size_t>(stereoDelayPos)] = static_cast<float>(std::tanh((sendInR * 0.65 + dl * 0.34) * 0.85));
            stereoDelayPos = (stereoDelayPos + 1) & dlyMask;

            sL += (revOutL * static_cast<double>(effRevSend) * 0.42 + dl * static_cast<double>(effDlySend) * 0.34) * wetDuckGain;
            sR += (revOutR * static_cast<double>(effRevSend) * 0.42 + dr * static_cast<double>(effDlySend) * 0.34) * wetDuckGain;
        }

        // Stage Pan + Fader + Mute/Solo
        sL *= static_cast<double>(smPanL * smGainLin * smMuteGain);
        sR *= static_cast<double>(smPanR * smGainLin * smMuteGain);

        // Transparent Per-Track Zero-Clip Ceiling Guard (-0.30 dBFS = 0.96605 linear)
        // Guarantees NO instrument ever clips above 0.0 dBFS while preserving transients smoothly!
        constexpr double kTrackCeilLin = 0.9660508789898133; // -0.30 dBFS
        constexpr double kSoftKneeStart = 0.8912509381337456; // -1.00 dBFS
        const double trkRel = 1.0 - std::exp(-1.0 / (sr * 0.055));
        const double absMax = std::max(std::abs(sL), std::abs(sR));
        if (absMax * trackCeilingGain > kTrackCeilLin)
        {
            const double req = kTrackCeilLin / std::max(1.0e-7, absMax);
            if (req < trackCeilingGain)
                trackCeilingGain = req;
        }
        else if (trackCeilingGain < 1.0)
        {
            trackCeilingGain += trkRel * (1.0 - trackCeilingGain);
            if (trackCeilingGain > 0.99995) trackCeilingGain = 1.0;
        }
        sL *= trackCeilingGain;
        sR *= trackCeilingGain;

        // Micro soft-knee saturation in the final 0.7 dB headroom window (-1.0..-0.3 dBFS)
        auto softCap = [](double x) noexcept -> double
        {
            const double ax = std::abs(x);
            if (ax <= kSoftKneeStart) return x;
            const double span = kTrackCeilLin - kSoftKneeStart;
            const double over = (ax - kSoftKneeStart) / span;
            const double shaped = kSoftKneeStart + span * std::tanh(over);
            return (x < 0.0) ? -shaped : shaped;
        };
        sL = softCap(sL);
        sR = softCap(sR);

        if (trackCeilingGain < 0.999)
            peakGrDb = std::max(peakGrDb, -nbundle::dsp::linToDb(trackCeilingGain));

        // Latency-aligned Power / Global RAW A-B blend
        const float outL = dryL[static_cast<size_t>(i)] * (1.0f - smPower) + static_cast<float>(sL) * smPower;
        const float outR = dryR[static_cast<size_t>(i)] * (1.0f - smPower) + static_cast<float>(sR) * smPower;
        left[i]  = outL;
        right[i] = outR;

        outPkL = std::max(outPkL, std::abs(outL));
        outPkR = std::max(outPkR, std::abs(outR));

        updateSpectrum(outL, outR, &slot);
    }

    atomOutDbL.store(clampDb(outPkL), std::memory_order_relaxed);
    atomOutDbR.store(clampDb(outPkR), std::memory_order_relaxed);
    atomGrDb.store(static_cast<float>(peakGrDb), std::memory_order_relaxed);
    slot.outDb.store(clampDb(std::max(outPkL, outPkR)), std::memory_order_relaxed);
    slot.grDb.store(static_cast<float>(peakGrDb), std::memory_order_relaxed);
}

void NMixProcessor::processMasterChunk(float* left, float* right, int numSamples,
                                       MixBusHub& hub, MixTrackSlot& slot, bool isOffline)
{
    if (resetLoudnessReq.exchange(false, std::memory_order_acq_rel))
    {
        lufsShortAcc = 0.0; lufsShortCount = 0;
        lufsIntAcc = 0.0; lufsIntCount = 0;
        corrAccLR = 0.0; corrAccLL = 0.0; corrAccRR = 0.0;
    }

    float inPkL = 0.0f, inPkR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        inPkL = std::max(inPkL, std::abs(left[i]));
        inPkR = std::max(inPkR, std::abs(right[i]));
    }
    atomInDbL.store(clampDb(inPkL), std::memory_order_relaxed);
    atomInDbR.store(clampDb(inPkR), std::memory_order_relaxed);

    const bool phaseLinOn = hub.isGlobalPhaseLinear() && pc.phaseLinearMode.loadBool();
    const int tpLat = nbundle::dsp::TruePeak4xFir::kAlignedDelaySamples; // 5 smp exact!
    const int totalLat = (phaseLinOn ? AnalyticalPhaseEngine::kLatencySamples : 0) + tpLat + limLookLen;
    currentLatencySamples.store(totalLat, std::memory_order_release);

    const int bypMask = static_cast<int>(bypassDelayBuf[0].size()) - 1;
    std::array<float, 256> dryL {}, dryR {};
    for (int i = 0; i < numSamples; ++i)
    {
        bypassDelayBuf[0][static_cast<size_t>(bypassDelayPos)] = left[i];
        bypassDelayBuf[1][static_cast<size_t>(bypassDelayPos)] = right[i];
        const int rIdx = (bypassDelayPos - totalLat) & bypMask;
        dryL[static_cast<size_t>(i)] = bypassDelayBuf[0][static_cast<size_t>(rIdx)];
        dryR[static_cast<size_t>(i)] = bypassDelayBuf[1][static_cast<size_t>(rIdx)];
        bypassDelayPos = (bypassDelayPos + 1) & bypMask;

        analyseInput(left[i], right[i], nullptr);
    }

    const bool localPower = pc.power.loadBool() && !hub.isGlobalBypass();
    if (firstBlock)
    {
        smPower = localPower ? 1.0f : 0.0f;
        firstBlock = false;
    }

    // Feed-forward EQ respects each target band's tolerance.
    constexpr std::array<double, 8> kMatchFreqs { 45.0, 95.0, 210.0, 480.0, 1100.0, 2600.0, 6200.0, 12500.0 };
    constexpr int kMatchBins[8][2] = { { 1, 3 }, { 4, 6 }, { 7, 10 }, { 11, 14 }, { 15, 18 }, { 19, 22 }, { 23, 25 }, { 26, 29 } };

    const float tonalAmt = pc.masterTonalAmt.load() * 0.01f;
    hub.tryReadTarget(masterTarget, masterSpread);

    // Anchor PRE-EQ spectrum around 1 kHz with sidelobe rejection
    float maxPre = -90.0f;
    for (int b = 1; b <= 28; ++b)
        if (masterPreEqSpecDb[static_cast<size_t>(b)] > maxPre) maxPre = masterPreEqSpecDb[static_cast<size_t>(b)];
    const float preFloor = std::max(-70.0f, maxPre - 36.0f);

    float liveAnchor = 0.0f; int aCnt = 0;
    for (int b = 13; b <= 19; ++b)
        if (masterPreEqSpecDb[static_cast<size_t>(b)] > preFloor) { liveAnchor += masterPreEqSpecDb[static_cast<size_t>(b)]; ++aCnt; }
    if (aCnt > 0) liveAnchor /= static_cast<float>(aCnt);

    const double adaptCoeff = 1.0 - std::exp(-static_cast<double>(numSamples) / (sr * 2.4)); // Silky 2.4 s mastering glide!
    for (size_t m = 0; m < 8; ++m)
    {
        double errSum = 0.0; int cnt = 0;
        for (int b = kMatchBins[m][0]; b <= kMatchBins[m][1]; ++b)
        {
            if (masterPreEqSpecDb[static_cast<size_t>(b)] > preFloor && aCnt > 0)
            {
                const double relLive = static_cast<double>(masterPreEqSpecDb[static_cast<size_t>(b)] - liveAnchor);
                const double delta = masterTarget[b] - relLive;
                errSum += std::copysign(std::max(0.0, std::abs(delta) - masterSpread[b]), delta);
                ++cnt;
            }
        }
        double rawErr = (cnt > 0) ? (errSum / cnt) : 0.0;
        const double desired = (cnt > 0 && tonalAmt > 0.005f)
            ? std::clamp(rawErr * static_cast<double>(tonalAmt) * 0.42, -3.5, 3.5)
            : 0.0;
        smoothMasterMatchDb[m] += adaptCoeff * (desired - smoothMasterMatchDb[m]);
        atomMasterMatchDb[m].store(static_cast<float>(smoothMasterMatchDb[m]), std::memory_order_relaxed);

        for (int c = 0; c < 2; ++c)
        {
            if (m == 0)      masterMatchEq[static_cast<size_t>(c)][m].setShelf(sr, kMatchFreqs[m], 0.70710678, smoothMasterMatchDb[m], false);
            else if (m == 7) masterMatchEq[static_cast<size_t>(c)][m].setShelf(sr, kMatchFreqs[m], 0.70710678, smoothMasterMatchDb[m], true);
            else             masterMatchEq[static_cast<size_t>(c)][m].setPeak(sr, kMatchFreqs[m], 0.95, smoothMasterMatchDb[m]);
        }
    }

    if (phaseLinOn)
    {
        FilterCascadeSpec spec {};
        spec.sampleRate = sr;
        spec.preRingGuard = pc.preRingGuard.load() * 0.01;
        spec.masterMatchOn = (tonalAmt > 0.01f);
        spec.masterBandFreqs = kMatchFreqs;
        spec.masterBandGains = smoothMasterMatchDb;
        if (isOffline) phaseEngine.updateSynchronous(spec);
        else           phaseEngine.requestUpdate(spec);
    }

    // Apply 8-band Master Tonal Match EQ
    if (tonalAmt > 0.005f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            double l = left[i], r = right[i];
            for (size_t m = 0; m < 8; ++m)
            {
                l = masterMatchEq[0][m].process(l);
                r = masterMatchEq[1][m].process(r);
            }
            left[i] = static_cast<float>(l);
            right[i] = static_cast<float>(r);
        }
    }

    if (phaseLinOn)
        phaseEngine.processStereo(left, right, numSamples, true);

    const auto& pTel = phaseEngine.activeTelemetry();
    slot.phaseBeforeDeg.store(pTel.rmsBeforeDeg, std::memory_order_relaxed);
    slot.phaseAfterDeg.store(phaseLinOn ? pTel.rmsAfterDeg : pTel.rmsBeforeDeg, std::memory_order_relaxed);

    // Master Bus Glue (110 Hz SC HPF + RMS/Peak hybrid + 6 dB soft knee + Auto-Release)
    // + Phase-Coherent Tape Sheen + Stereo Width + 2.0 ms Lookahead BS.1770-4 True Peak Limiter!
    const double glueAmt  = pc.masterGlue.load() * 0.01;
    const double colorAmt = pc.masterColor.load() * 0.01;
    const double mWidth   = pc.masterWidth.load() * 0.01;
    const double limDrive = nbundle::dsp::dbToLin(pc.masterDrive.load());
    const double limCeil  = nbundle::dsp::dbToLin(pc.masterCeiling.load());
    const double glueAtt  = 1.0 - std::exp(-1.0 / (sr * 0.022));
    const double glueRelF = 1.0 - std::exp(-1.0 / (sr * 0.060));
    const double glueRelS = 1.0 - std::exp(-1.0 / (sr * 0.220));
    const double glueRmsC = 1.0 - std::exp(-1.0 / (sr * 0.016));
    const double limAttC  = 1.0 - std::exp(-1.0 / (sr * 0.00065)); // Smooth 0.65 ms lookahead attack ramp!
    const double limRelF  = 1.0 - std::exp(-1.0 / (sr * 0.024));   // Fast 24 ms transient recovery
    const double limRelS  = 1.0 - std::exp(-1.0 / (sr * 0.160));   // Smooth 160 ms program release

    for (int c = 0; c < 2; ++c)
    {
        auto sc = static_cast<size_t>(c);
        masterGlueScHpf[sc].setHighpass(sr, 110.0, 0.70710678); // 110 Hz Bus Compressor SC HPF!
        masterAirShelf[sc].setShelf(sr, 11000.0, 0.707, colorAmt * 1.4, true);
        masterMonoLpA[sc].setLowpass(sr, 95.0, 0.70710678);
        masterMonoLpB[sc].setLowpass(sr, 95.0, 0.70710678);
        masterMonoHpA[sc].setHighpass(sr, 95.0, 0.70710678);
        masterMonoHpB[sc].setHighpass(sr, 95.0, 0.70710678);
    }

    const float smCoeff = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.012));
    double peakGr = 0.0;
    float outPkL = 0.0f, outPkR = 0.0f;
    double blockMaxTp = 1.0e-7;

    for (int i = 0; i < numSamples; ++i)
    {
        smPower += smCoeff * ((localPower ? 1.0f : 0.0f) - smPower);
        double l = left[i], r = right[i];

        // Master Bus Glue (110 Hz SC HPF -> kick never pumps the mix!)
        if (glueAmt > 0.005)
        {
            const double scL = masterGlueScHpf[0].process(l);
            const double scR = masterGlueScHpf[1].process(r);
            const double scPk = std::max(std::abs(scL), std::abs(scR));
            masterGlueRmsSq += glueRmsC * (0.5 * (scL * scL + scR * scR) - masterGlueRmsSq);
            const double detDb = nbundle::dsp::linToDb(0.60 * std::sqrt(std::max(1.0e-12, masterGlueRmsSq)) + 0.40 * scPk);
            masterGlueFastDb += ((detDb > masterGlueFastDb) ? glueAtt : glueRelF) * (detDb - masterGlueFastDb);
            masterGlueSlowDb += ((detDb > masterGlueSlowDb) ? glueAtt : glueRelS) * (detDb - masterGlueSlowDb);
            const double envDb = std::max(masterGlueFastDb, masterGlueSlowDb);

            const double thresh = -8.0 - glueAmt * 12.0; // -8..-20 dB
            constexpr double knee = 6.0;
            const double over = envDb - thresh;
            double gr = 0.0;
            if (over > -0.5 * knee)
            {
                const double slope = 0.50 * glueAmt; // up to 2:1 musical bus glue
                if (over < 0.5 * knee)
                {
                    const double x = over + 0.5 * knee;
                    gr = slope * (x * x) / (2.0 * knee);
                }
                else
                {
                    gr = slope * over;
                }
            }
            gr = std::min(gr, 5.0);
            peakGr = std::max(peakGr, gr);
            const double g = nbundle::dsp::dbToLin(-gr + gr * 0.42);
            l *= g; r *= g;
        }

        // Master Tape Sheen & Air (gentle harmonic richness, phase-coherent post-blend air shelf)
        if (colorAmt > 0.005)
        {
            const double drv = 1.0 + colorAmt * 1.1;
            const double normOut = 1.0 / std::max(0.5, drv * (1.0 - 0.08 * colorAmt));
            const double sl = masterSatDc[0].process(masterSat[0].process(l * drv, 0.02 * colorAmt) * normOut);
            const double srSat = masterSatDc[1].process(masterSat[1].process(r * drv, 0.02 * colorAmt) * normOut);
            const double mix = colorAmt * 0.45;
            l = masterAirShelf[0].process(l * (1.0 - mix) + sl * mix);
            r = masterAirShelf[1].process(r * (1.0 - mix) + srSat * mix);
        }

        // Master Width (with 95 Hz Bass Mono Guard)
        if (std::abs(mWidth - 1.0) > 0.005)
        {
            const double lowL = masterMonoLpB[0].process(masterMonoLpA[0].process(l));
            const double lowR = masterMonoLpB[1].process(masterMonoLpA[1].process(r));
            const double hiL  = masterMonoHpB[0].process(masterMonoHpA[0].process(l));
            const double hiR  = masterMonoHpB[1].process(masterMonoHpA[1].process(r));
            const double lowM = 0.5 * (lowL + lowR);
            const double hiM  = 0.5 * (hiL + hiR);
            const double hiS  = 0.5 * (hiL - hiR) * mWidth;
            l = lowM + hiM + hiS;
            r = lowM + hiM - hiS;
        }

        // Optional Analog Console Frequency-Shaped Crosstalk (SSL/Neve desk cohesion, up to -32 dB HF-tilted bleed)
        const double xtAmt = static_cast<double>(consoleCrosstalkAmt.load(std::memory_order_relaxed));
        if (xtAmt > 1.0e-4)
        {
            const double xtCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 2200.0 / sr);
            xtalkLpState[0] += xtCoeff * (l - xtalkLpState[0]);
            xtalkLpState[1] += xtCoeff * (r - xtalkLpState[1]);
            const double hfL = l - xtalkLpState[0];
            const double hfR = r - xtalkLpState[1];
            const double bleed = xtAmt * 0.025; // up to ~-32 dB realistic console bleed
            l += bleed * (0.35 * r + 0.65 * hfR);
            r += bleed * (0.35 * l + 0.65 * hfL);
        }

        // Mastering-Grade 2.0 ms Lookahead BS.1770-4 True Peak Limiter (zero transient clicks, zero ISP!)
        l *= limDrive;
        r *= limDrive;
        double alL = 0.0, alR = 0.0;
        const double tpL = masterTpFir[0].processSampleAligned(l, alL);
        const double tpR = masterTpFir[1].processSampleAligned(r, alR);
        const double tpNow = std::max(tpL, tpR);

        // Read sample exiting the 2.0 ms lookahead ring & write current sample in
        const double outLookL = static_cast<double>(limLookBuf[0][static_cast<size_t>(limLookPos)]);
        const double outLookR = static_cast<double>(limLookBuf[1][static_cast<size_t>(limLookPos)]);
        const double tpAtRead = static_cast<double>(limTpBuf[static_cast<size_t>(limLookPos)]);
        limLookBuf[0][static_cast<size_t>(limLookPos)] = static_cast<float>(alL);
        limLookBuf[1][static_cast<size_t>(limLookPos)] = static_cast<float>(alR);
        limTpBuf[static_cast<size_t>(limLookPos)] = static_cast<float>(tpNow);
        if (++limLookPos >= limLookLen) limLookPos = 0;

        // Window peak across upcoming 2.0 ms lookahead window -> smooth ramp down BEFORE transient hits!
        float winMaxTp = static_cast<float>(tpNow);
        for (int k = 0; k < limLookLen; ++k)
            if (limTpBuf[static_cast<size_t>(k)] > winMaxTp)
                winMaxTp = limTpBuf[static_cast<size_t>(k)];

        const double targetGain = (winMaxTp > limCeil) ? (limCeil / std::max(1.0e-7, static_cast<double>(winMaxTp))) : 1.0;

        // Dual-stage release (fast transient recovery + slow musical body release)
        if (targetGain < masterLimFastGain) masterLimFastGain += limAttC * (targetGain - masterLimFastGain);
        else                                masterLimFastGain += limRelF * (targetGain - masterLimFastGain);

        if (targetGain < masterLimSlowGain) masterLimSlowGain += limAttC * (targetGain - masterLimSlowGain);
        else                                masterLimSlowGain += limRelS * (targetGain - masterLimSlowGain);

        // Combine 70% fast transient envelope + 30% slow program envelope, hard-guarded at ceiling on read sample
        masterLimGain = 0.70 * masterLimFastGain + 0.30 * masterLimSlowGain;
        if (tpAtRead * masterLimGain > limCeil)
            masterLimGain = limCeil / std::max(1.0e-7, tpAtRead);

        const double limGrDb = -nbundle::dsp::linToDb(masterLimGain);
        peakGr = std::max(peakGr, limGrDb);
        alL = outLookL * masterLimGain;
        alR = outLookR * masterLimGain;
        blockMaxTp = std::max(blockMaxTp, tpAtRead * masterLimGain);

        // Latency-aligned Power / Global RAW A-B blend
        const float outL = dryL[static_cast<size_t>(i)] * (1.0f - smPower) + static_cast<float>(alL) * smPower;
        const float outR = dryR[static_cast<size_t>(i)] * (1.0f - smPower) + static_cast<float>(alR) * smPower;
        left[i] = outL; right[i] = outR;

        outPkL = std::max(outPkL, std::abs(outL));
        outPkR = std::max(outPkR, std::abs(outR));

        // BS.1770-4 K-weighted loudness & stereo correlation
        const double kl = kwFilter[0].process(outL);
        const double kr = kwFilter[1].process(outR);
        const double pwr = kl * kl + kr * kr;
        lufsShortAcc += pwr;
        ++lufsShortCount;
        if (pwr > 1.0e-7) { lufsIntAcc += pwr; ++lufsIntCount; }

        corrAccLR = 0.9995 * corrAccLR + 0.0005 * static_cast<double>(outL) * static_cast<double>(outR);
        corrAccLL = 0.9995 * corrAccLL + 0.0005 * static_cast<double>(outL) * static_cast<double>(outL);
        corrAccRR = 0.9995 * corrAccRR + 0.0005 * static_cast<double>(outR) * static_cast<double>(outR);

        updateSpectrum(outL, outR, nullptr);
    }

    const int shortWin = std::max(1, static_cast<int>(sr * 0.40));
    if (lufsShortCount >= shortWin)
    {
        const float sLufs = static_cast<float>(std::max(-60.0, -0.691 + 10.0 * std::log10(std::max(1.0e-10, lufsShortAcc / lufsShortCount))));
        atomLufsS.store(sLufs, std::memory_order_relaxed);
        lufsShortAcc *= 0.65;
        lufsShortCount = static_cast<int>(lufsShortCount * 0.65);
    }
    const float iLufs = (lufsIntCount > 128)
        ? static_cast<float>(std::max(-60.0, -0.691 + 10.0 * std::log10(std::max(1.0e-10, lufsIntAcc / static_cast<double>(lufsIntCount)))))
        : -60.0f;
    const float tpDb = static_cast<float>(std::max(-60.0, nbundle::dsp::linToDb(blockMaxTp)));
    const float corr = static_cast<float>(std::clamp(corrAccLR / std::sqrt(std::max(1.0e-12, corrAccLL * corrAccRR)), -1.0, 1.0));

    atomLufsI.store(iLufs, std::memory_order_relaxed);
    atomTpDb.store(tpDb, std::memory_order_relaxed);
    atomCorr.store(corr, std::memory_order_relaxed);
    atomOutDbL.store(clampDb(outPkL), std::memory_order_relaxed);
    atomOutDbR.store(clampDb(outPkR), std::memory_order_relaxed);
    atomGrDb.store(static_cast<float>(peakGr), std::memory_order_relaxed);

    hub.publishMasterMeters(smoothSpecDb, iLufs, atomLufsS.load(std::memory_order_relaxed), tpDb, corr);
}

LocalMeters NMixProcessor::getMeters() const
{
    LocalMeters m {};
    m.inDbL = atomInDbL.load(std::memory_order_relaxed);
    m.inDbR = atomInDbR.load(std::memory_order_relaxed);
    m.outDbL = atomOutDbL.load(std::memory_order_relaxed);
    m.outDbR = atomOutDbR.load(std::memory_order_relaxed);
    m.grDb = atomGrDb.load(std::memory_order_relaxed);
    m.maskingDb = atomMaskingDb.load(std::memory_order_relaxed);
    m.lufsI = atomLufsI.load(std::memory_order_relaxed);
    m.lufsS = atomLufsS.load(std::memory_order_relaxed);
    m.truePeakDb = atomTpDb.load(std::memory_order_relaxed);
    m.corr = atomCorr.load(std::memory_order_relaxed);
    m.phase = phaseEngine.getTelemetry();
    for (int b = 0; b < kSpecBands; ++b)
        m.specDb[static_cast<size_t>(b)] = atomSpecDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
    for (size_t k = 0; k < 8; ++k)
        m.masterMatchGainsDb[k] = atomMasterMatchDb[k].load(std::memory_order_relaxed);
    return m;
}
} // namespace NMix

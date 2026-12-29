#pragma once

#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NAlignMix
{

static constexpr int kSpectralIrSize   = 1024;
static constexpr int kSpectralIrHalf   = kSpectralIrSize / 2; // 512 samples (~10.7 ms, fits inside 25 ms group PDC!)
static constexpr int kCorrCurvePoints  = 129; // -25 ms .. +25 ms
static constexpr int kWaveSnapshotSize = 128;

enum class GroupAlignState
{
    Idle = 0,
    ArmedWaitingForAudio = 1,
    Analyzing = 2,
    Aligned = 3
};

struct SolveConfig
{
    int   alignMode   { 1 };     // 0=TIME, 1=TIME+PHASE, 2=SPECTRAL
    bool  pdcMode     { true };  // true=PDC +/-25ms, false=ZERO LAT
    float focusHpf    { 40.0f };
    float focusLpf    { 8000.0f };
    float spectralAmt { 75.0f };
};

struct TrackSolution
{
    float delayMs     { 0.0f };
    float fineSamples { 0.0f };
    float stereoSkewSamples { 0.0f }; // L-vs-R internal skew (positive = R late relative to L)
    bool  invert      { false };
    float phaseDeg    { 0.0f };
    float phaseFreq   { 220.0f };
    float corrBefore  { 0.0f };
    float corrAfter   { 0.0f };
    float confidence  { 0.0f };
    bool  hasSpectralIr { false };
    bool  usedMstChain  { false };
    std::array<float, kSpectralIrSize> spectralIr {};
    std::array<float, kCorrCurvePoints> corrCurve {};
    std::array<float, kWaveSnapshotSize> refWave {};
    std::array<float, kWaveSnapshotSize> tgtWave {};
    uint64_t serial   { 0 };
};

// Summary row shown in the GROUP MATRIX OLED across all instances in the same group
struct GroupMemberSummary
{
    uint64_t trackId      { 0 };
    juce::String name;
    bool  isReference     { false };
    bool  isSelf          { false };
    bool  bypassed        { false };
    float levelDb         { -60.0f };
    float appliedDelayMs  { 0.0f };
    bool  appliedInvert   { false };
    float appliedPhaseDeg { 0.0f };
    float corrBefore      { 0.0f };
    float corrAfter       { 0.0f };
    float confidence      { 0.0f };
    bool  aligned         { false };
};

struct GroupStatusSnapshot
{
    int groupIndex { 0 };
    GroupAlignState state { GroupAlignState::Idle };
    int memberCount { 0 };
    juce::String statusMessage;
    std::vector<GroupMemberSummary> members;
};

// Shared per-track channel registered in AlignGroupHub.
struct TrackChannel
{
    static constexpr uint32_t kRingSize = 131072; // ~2.73s @ 48 kHz
    static constexpr uint32_t kRingMask = kRingSize - 1u;

    uint64_t id { 0 };
    std::atomic<int>    groupIndex { 0 };
    std::atomic<bool>   isReference { false };
    std::atomic<bool>   bypassed { false };
    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<float>  levelDb { -60.0f };

    // Live applied state mirrored from instance APVTS for the Group Matrix UI
    std::atomic<float>  appliedDelayMs { 0.0f };
    std::atomic<bool>   appliedInvert { false };
    std::atomic<float>  appliedPhaseDeg { 0.0f };

    // Track name (updated from DAW TrackProperties or user edit)
    mutable juce::SpinLock nameLock;
    juce::String name;

    // Lock-free SPSC/Seqlock timestamped stereo capture ring buffers (raw pre-alignment input)
    std::array<float, kRingSize> ringLeft {};
    std::array<float, kRingSize> ringRight {};
    std::atomic<bool>     isStereoInput { false };
    std::atomic<uint32_t> metaSeq { 0 };
    std::atomic<uint64_t> writePos { 0 };
    std::atomic<int64_t>  lastBlockEndTime { 0 };
    std::atomic<bool>     hasPlayHeadTime { false };

    // Latest solved alignment published by AlignGroupHub
    mutable juce::SpinLock solutionLock;
    TrackSolution solution;
    std::atomic<uint64_t> publishedSolutionSerial { 0 };
    std::atomic<bool>     resetRequested { false };

    // RT-safe audio capture push (0 locks, 0 allocations)
    void pushAudioBlock(const float* left, const float* right, int numSamples,
                        double sr, int64_t blockStartTimeSamples, bool validPlayHead) noexcept
    {
        if (numSamples <= 0 || left == nullptr)
            return;

        sampleRate.store(sr, std::memory_order_relaxed);
        isStereoInput.store(right != nullptr, std::memory_order_relaxed);
        metaSeq.fetch_add(1, std::memory_order_acq_rel); // odd = writing

        uint64_t wp = writePos.load(std::memory_order_relaxed);
        float pk = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = left[i];
            const float r = (right != nullptr) ? right[i] : l;
            const size_t idx = static_cast<size_t>(wp & kRingMask);
            ringLeft[idx]  = l;
            ringRight[idx] = r;
            pk = std::max(pk, std::max(std::abs(l), std::abs(r)));
            ++wp;
        }
        writePos.store(wp, std::memory_order_relaxed);
        lastBlockEndTime.store(blockStartTimeSamples + numSamples, std::memory_order_relaxed);
        hasPlayHeadTime.store(validPlayHead, std::memory_order_relaxed);

        metaSeq.fetch_add(1, std::memory_order_release); // even = consistent
        levelDb.store(static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4, static_cast<double>(pk)))),
                      std::memory_order_relaxed);
    }

    // Read a consistent stereo tail snapshot of length count samples from the ring buffer
    bool readStereoWindow(std::vector<float>& dstL, std::vector<float>& dstR, int count,
                          uint64_t& outEndWritePos, int64_t& outEndTime, bool& outHasTime,
                          bool& outIsStereo, int64_t timeShiftBack = 0) const
    {
        dstL.assign(static_cast<size_t>(count), 0.0f);
        dstR.assign(static_cast<size_t>(count), 0.0f);
        for (int attempt = 0; attempt < 6; ++attempt)
        {
            const uint32_t s1 = metaSeq.load(std::memory_order_acquire);
            if ((s1 & 1u) != 0u)
                continue;

            const uint64_t wp = writePos.load(std::memory_order_relaxed);
            const int64_t endT = lastBlockEndTime.load(std::memory_order_relaxed);
            const bool hasT = hasPlayHeadTime.load(std::memory_order_relaxed);
            const bool st = isStereoInput.load(std::memory_order_relaxed);

            if (wp < static_cast<uint64_t>(count) + static_cast<uint64_t>(std::max<int64_t>(0, timeShiftBack)))
                return false;

            const uint64_t endPos = wp - static_cast<uint64_t>(std::max<int64_t>(0, timeShiftBack));
            const uint64_t startPos = endPos - static_cast<uint64_t>(count);

            for (int i = 0; i < count; ++i)
            {
                const size_t idx = static_cast<size_t>((startPos + static_cast<uint64_t>(i)) & kRingMask);
                dstL[static_cast<size_t>(i)] = ringLeft[idx];
                dstR[static_cast<size_t>(i)] = ringRight[idx];
            }

            const uint32_t s2 = metaSeq.load(std::memory_order_acquire);
            if (s1 == s2)
            {
                outEndWritePos = endPos;
                outEndTime = endT - std::max<int64_t>(0, timeShiftBack);
                outHasTime = hasT;
                outIsStereo = st;
                return true;
            }
        }
        return false;
    }

    // Read a consistent mono-summed tail snapshot of length count samples from the ring buffer
    bool readWindow(std::vector<float>& dst, int count,
                    uint64_t& outEndWritePos, int64_t& outEndTime, bool& outHasTime,
                    int64_t timeShiftBack = 0) const
    {
        std::vector<float> tmpL, tmpR;
        bool isSt = false;
        if (!readStereoWindow(tmpL, tmpR, count, outEndWritePos, outEndTime, outHasTime, isSt, timeShiftBack))
            return false;
        dst.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
            dst[static_cast<size_t>(i)] = isSt ? (0.5f * (tmpL[static_cast<size_t>(i)] + tmpR[static_cast<size_t>(i)]))
                                               : tmpL[static_cast<size_t>(i)];
        return true;
    }

    void setName(const juce::String& newName)
    {
        const juce::SpinLock::ScopedLockType sl(nameLock);
        name = newName;
    }

    juce::String getName() const
    {
        const juce::SpinLock::ScopedLockType sl(nameLock);
        return name;
    }
};

// Shared inter-instance alignment hub (managed via juce::SharedResourcePointer<AlignGroupHub>).
// Coordinates up to 8 groups (A..H) of live multi-mic tracks for 1-click ALIGN GROUP.
class AlignGroupHub
{
public:
    AlignGroupHub();
    ~AlignGroupHub();

    std::shared_ptr<TrackChannel> registerTrack(int groupIndex, const juce::String& initialName = {});
    void unregisterTrack(uint64_t trackId);

    void setTrackGroup(uint64_t trackId, int newGroupIndex);
    void setReferenceTrack(int groupIndex, uint64_t trackId);

    // Request asynchronous 1-click alignment of all tracks in groupIndex.
    // If audio is currently playing -> solves immediately (~30 ms).
    // If audio is silent -> enters ArmedWaitingForAudio and auto-solves as soon as audio plays!
    void requestGroupAlign(int groupIndex, const SolveConfig& cfg);
    void cancelGroupAlign(int groupIndex);
    void resetGroup(int groupIndex);

    // Synchronous solver for deterministic offline CLI testing (nAlignMixAnalysis).
    bool solveGroupSync(int groupIndex, const SolveConfig& cfg);

    GroupStatusSnapshot getGroupStatus(int groupIndex, uint64_t selfTrackId) const;

private:
    class SolverThread : public juce::Thread
    {
    public:
        explicit SolverThread(AlignGroupHub& ownerIn)
            : juce::Thread("nAlignMix-GroupSolver"), owner(ownerIn) {}
        void run() override;
    private:
        AlignGroupHub& owner;
    };

    struct GroupControl
    {
        std::atomic<int> state { static_cast<int>(GroupAlignState::Idle) };
        std::atomic<bool> solvePending { false };
        SolveConfig pendingCfg {};
        mutable juce::SpinLock msgLock;
        juce::String statusMsg { juce::String::fromUTF8("READY \xe2\x80\x94 CLICK ALIGN GROUP") };
    };

    static constexpr int kWinSamples = 32768; // ~0.68 s @ 48 kHz
    static constexpr int kFftOrder   = 16;
    static constexpr int kFftSize    = 1 << kFftOrder; // 65536 (2x zero-padded linear correlation!)

    void ensureGroupHasReferenceLocked(int groupIndex);
    bool runGroupSolveInternal(int groupIndex, const SolveConfig& cfg, bool allowArming);

    static void applyBandpassFilter(std::vector<float>& data, double sr, float hpfHz, float lpfHz);
    static void fractionalShiftBuffer(const std::vector<float>& src, std::vector<float>& dst, double delaySamples);
    static void applySecondOrderAllPass(const std::vector<float>& src, std::vector<float>& dst,
                                        double phaseDeg, double phaseFreqHz, double sr);
    static float computePearsonCorr(const std::vector<float>& a, const std::vector<float>& b, int startIdx, int count);
    void buildSpectralPhaseFir(const std::vector<float>& refWin,
                               const std::vector<float>& tgtAligned,
                               double sr,
                               float focusHpf,
                               float focusLpf,
                               float spectralAmtPct,
                               std::array<float, kSpectralIrSize>& outIr);

    mutable std::mutex registryMutex;
    std::vector<std::shared_ptr<TrackChannel>> tracks;
    std::atomic<uint64_t> nextTrackId { 1 };
    std::atomic<uint64_t> nextSolutionSerial { 1 };

    std::array<GroupControl, params::kGroupCount> groups;

    // Solver-thread FFT workspace (only touched under solverMutex)
    std::mutex solverMutex;
    juce::dsp::FFT corrFft { kFftOrder };
    juce::dsp::FFT specFft { 12 }; // 4096-pt Welch transfer function for Spectral mode
    juce::dsp::FFT firFft  { 11 }; // 2048-pt 2x oversampled synthesis for 1024-tap Spectral FIR

    std::vector<std::complex<float>> fftInR;
    std::vector<std::complex<float>> fftInT;
    std::vector<std::complex<float>> fftOutR;
    std::vector<std::complex<float>> fftOutT;
    std::vector<std::complex<float>> fftProd;
    std::vector<std::complex<float>> fftCorr;

    juce::WaitableEvent wakeEvent;
    SolverThread solverThread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignGroupHub)
};

} // namespace NAlignMix

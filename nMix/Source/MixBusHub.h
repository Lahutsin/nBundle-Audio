#pragma once

#include "Parameters.h"
#include "GenreTargets.h"
#include "SongAnalysis.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>

namespace NMix
{
// Plain value struct representing a complete Track channel's parameters
// (used for bidirectional sync between Master Console and Track Satellite instances).
struct TrackControlState
{
    int trackRole { 0 }; // TrackRole
    float pan { 0.0f };
    float depth { 20.0f };
    float gainDb { 0.0f };
    float widthPct { 100.0f };
    bool solo { false };
    bool mute { false };
    bool power { true };

    bool alignOn { true };
    float alignDelayMs { 0.0f };
    bool alignInvert { false };
    float alignPhaseDeg { 0.0f };
    float alignPhaseFreq { 220.0f };

    bool eqOn { true };
    float hpfHz { 24.0f };
    float lpfHz { 20000.0f };
    float eqLowFreq { 90.0f },  eqLowGain { 0.0f };
    float eqLmfFreq { 380.0f }, eqLmfGain { 0.0f }, eqLmfQ { 1.1f };
    float eqHmfFreq { 2800.0f }, eqHmfGain { 0.0f }, eqHmfQ { 1.1f };
    float eqHighFreq { 8500.0f }, eqHighGain { 0.0f };
    float unmaskAmount { 45.0f };
    float sculptAmount { 0.0f };

    bool compOn { true };
    int compStyle { 0 };
    float compThresh { -16.0f };
    float compRatio { 3.0f };
    float compAttack { 12.0f };
    float compRelease { 120.0f };
    float transientPunch { 0.0f };
    float densityAmount { 0.0f };
    float clipperAmount { 0.0f };

    bool satOn { false };
    int satModel { 0 };
    float satDrive { 22.0f };
    float satTone { 0.0f };

    bool widthOn { true };
    float monoMakerHz { 100.0f };

    bool spaceOn { true };
    float reverbSend { 12.0f };
    float reverbDecay { 1.4f };
    float delaySend { 0.0f };
    int delayDiv { 5 };
};

// Shared inter-instance slot representing one connected TRACK (or MASTER) instance of nMix.
struct MixTrackSlot
{
    static constexpr int kCaptureSize = 16384; // ~340 ms rolling mono capture for GCC-PHAT & Auto-Mix

    int id { 0 };
    std::atomic<bool> active { true };
    std::atomic<bool> isMaster { false };
    std::atomic<int> resolvedRole { static_cast<int>(TrackRole::Auto) };
    std::atomic<int> priority { 4 };
    std::atomic<double> sampleRate { 48000.0 };

    // Lock-free published real-time meters & 32-band spectrum (dB)
    std::array<std::atomic<float>, kSpecBands> specDb {};
    std::array<std::atomic<float>, kSpecBands> maskingDb {};
    std::atomic<float> rmsDb { -60.0f };
    std::atomic<float> peakDb { -60.0f };
    std::atomic<float> outDb { -60.0f };
    std::atomic<float> grDb { 0.0f };
    std::atomic<float> phaseBeforeDeg { 0.0f };
    std::atomic<float> phaseAfterDeg { 0.0f };
    std::atomic<float> maxMaskingDb { 0.0f };
    // Live stage coordinates (atomics for instant 60fps UI + zero-lock reads)
    std::atomic<float> pan { 0.0f };
    std::atomic<float> depth { 20.0f };
    std::atomic<float> gainDb { 0.0f };
    std::atomic<float> widthPct { 100.0f };
    std::atomic<bool> solo { false };
    std::atomic<bool> mute { false };
    std::atomic<bool> power { true };

    // The console takes a consistent snapshot. The audio writer never waits.
    mutable std::mutex scanMutex;
    SongScan scan;
    std::atomic<uint64_t> scanGeneration { 1 };
    std::atomic<uint64_t> activeSamples { 0 };
    std::atomic<float> fullTrueMaxPeak { 0.0f };

    // Rolling mono capture ring + Hub-Synchronized Best-Energy Active Burst Snapshot
    static constexpr int ringSize = kCaptureSize * 2;
    std::array<std::atomic<float>, ringSize> captureRing {};
    std::atomic<int> captureWritePos { 0 };
    std::atomic<uint64_t> totalCapturedSamples { 0 };
    mutable std::mutex burstMutex;
    std::array<float, kCaptureSize> bestBurst {};
    std::atomic<uint64_t> capturedBurstGen { 0 };
    std::atomic<bool> hasBestBurst { false };
    int64_t burstEndSample {};

    // Mutex-guarded metadata + bidirectional control sync
    mutable std::mutex stateMutex;
    juce::String trackName { "Track" };
    TrackControlState currentState {};
    // Only console actions use these callbacks. The processor detaches them
    // before destruction, even if an editor still holds the slot snapshot.
    mutable std::mutex controlMutex;
    std::function<void(const TrackControlState&)> applyControls;
    std::function<TrackControlState()> readControls;
    std::atomic<uint64_t> controlRevision { 0 };
    std::atomic<int> automaticRole { static_cast<int>(TrackRole::Auto) };

    MixTrackSlot()
    {
        for (auto& s : specDb) s.store(-90.0f, std::memory_order_relaxed);
        for (auto& m : maskingDb) m.store(0.0f, std::memory_order_relaxed);
        for (auto& v : captureRing) v.store(0.0f, std::memory_order_relaxed);
    }

    void resetFullTrackStats()
    {
        std::scoped_lock lock(scanMutex, burstMutex);
        scan = {};
        activeSamples.store(0);
        fullTrueMaxPeak.store(0);
        totalCapturedSamples.store(0);
        capturedBurstGen.store(0);
        hasBestBurst.store(false);
        scanGeneration.fetch_add(1, std::memory_order_release);
    }

    float getScannedSeconds() const noexcept
    {
        return static_cast<float>(activeSamples.load() / std::max(8000.0, sampleRate.load()));
    }

    void pushCaptureSample(float mono) noexcept
    {
        const int idx = captureWritePos.load(std::memory_order_relaxed);
        captureRing[static_cast<size_t>(idx)].store(mono, std::memory_order_relaxed);
        captureWritePos.store((idx + 1) & (ringSize - 1), std::memory_order_release);
    }
};

struct ReferenceProfile
{
    bool loaded { false };
    int trackCount { 0 };
    juce::String name;
    juce::String filePath;
    std::array<float, kSpecBands> centerDb {};
    std::array<float, kSpecBands> bandSpreadDb {}; // Per-band corridor half-width (real stdDev when 2+ refs!)
    float integratedLufs { -9.5f };
    float stereoWidth { 1.0f };
};

struct MasterSummary
{
    int numTracks { 0 };
    bool hasAnySolo { false };
    bool globalBypass { false };
    bool phaseLinearGlobal { true };
    GenreId genre { GenreId::ModernPop };
    bool usingReference { false };
    int refTrackCount { 0 };
    juce::String targetName { "Pop: Modern Pop" };
    juce::String statusMessage { "READY - ADD nMix TO TRACKS & MASTER" };
    std::array<float, kSpecBands> sumSpecDb {};
    std::array<float, kSpecBands> targetCenterDb {};
    std::array<float, kSpecBands> targetCorridorPerBand {};
    float targetCorridorDb { 3.2f };
    float targetLufs { -8.5f };
    std::array<float, kSpecBands> totalConflictDb {};
    std::array<float, 4> zoneDeltaDb {}; // LOW, LMF, HMF, HIGH deviation from target
    float masterLufsI { -60.0f };
    float masterLufsS { -60.0f };
    float masterTruePeak { -60.0f };
    float masterCorr { 1.0f };
};

// Process-wide shared Mixing Console Hub via juce::SharedResourcePointer<MixBusHub>.
class MixBusHub
{
public:
    MixBusHub();
    ~MixBusHub();

    std::shared_ptr<MixTrackSlot> registerInstance(const juce::String& defaultName, bool isMaster);
    void unregisterInstance(const std::shared_ptr<MixTrackSlot>& slot);

    std::vector<std::shared_ptr<MixTrackSlot>> getTrackSlotsSnapshot() const;

    // Master -> Track editing, on the message thread even when transport is stopped
    void sendTrackCommand(int trackId, const TrackControlState& newState);
    bool getTrackControlState(int trackId, TrackControlState& outState) const;
    void setTrackName(int trackId, const juce::String& name);

    // Global Console controls
    void setGlobalBypass(bool bypassed) noexcept { globalBypass.store(bypassed, std::memory_order_release); }
    bool isGlobalBypass() const noexcept { return globalBypass.load(std::memory_order_acquire); }

    void setGlobalPhaseLinear(bool lin) noexcept { globalPhaseLinear.store(lin, std::memory_order_release); }
    bool isGlobalPhaseLinear() const noexcept { return globalPhaseLinear.load(std::memory_order_acquire); }

    void setGlobalGenre(GenreId g) noexcept { globalGenre.store(static_cast<int>(g), std::memory_order_release); }
    GenreId getGlobalGenre() const noexcept { return static_cast<GenreId>(std::clamp(globalGenre.load(std::memory_order_acquire), 0, kNumGenres - 1)); }

    bool hasAnyTrackSolo() const noexcept;

    // Each track tries to read the registry without waiting for a writer.
    // Writes 8 surgical half-octave masking cuts (dB <= 0) for [65, 130, 260, 520, 1050, 2100, 4200, 8400 Hz].
    void computeRealTimeMasking(MixTrackSlot& selfSlot, float unmaskAmount01,
                                std::array<float, 8>& outBandCutDb) const noexcept;

    // The target sample is also the capture ID. Only one track can schedule
    // a new burst per cooldown, including under parallel host processing.
    uint64_t checkSyncBurstTrigger(float rms, uint64_t captured) noexcept
    {
        auto target = syncBurstTargetSmp.load(std::memory_order_acquire);
        if (captured >= MixTrackSlot::kCaptureSize && rms > 0.02f && captured >= target + 3072
            && rms > 1.08f * syncBurstBestRms.load(std::memory_order_relaxed))
        {
            const uint64_t next = captured + 1024;
            if (syncBurstTargetSmp.compare_exchange_strong(target, next, std::memory_order_acq_rel))
            {
                syncBurstBestRms.store(rms, std::memory_order_relaxed);
                return next;
            }
        }
        return target;
    }

    // Studio Console Automation Actions
    void resetAllFullTrackScans();
    void applyGenreStageToAllTracks(GenreId genre);
    void runAutoAlignAllTracks();
    void runAutoMix(GenreId genre, bool alignFirst, bool applyStage, juce::UndoManager* undo = nullptr);

    // Async Reference Audio File Loader (1 or multiple WAV/AIFF/FLAC/MP3 tracks averaged into Reference АЧХ!)
    void loadReferenceFileAsync(const juce::File& file);
    void loadReferenceFilesAsync(const juce::Array<juce::File>& files);
    bool loadReferenceBufferSync(const juce::AudioBuffer<float>& buffer, double sampleRate, const juce::String& label);
    bool loadReferenceBuffersSync(const std::vector<const juce::AudioBuffer<float>*>& buffers,
                                  const std::vector<double>& sampleRates,
                                  const juce::String& label);
    void clearReference();
    void restoreReference(const ReferenceProfile& profile);
    ReferenceProfile getReferenceProfile() const;
    bool tryReadTarget(std::array<float, kSpecBands>& target, std::array<float, kSpecBands>& spread) const noexcept;

    // Master telemetry update & UI snapshot
    void publishMasterMeters(const std::array<float, kSpecBands>& masterSpecDb,
                             float lufsI, float lufsS, float truePeak, float corr) noexcept;
    MasterSummary getMasterSummary() const;
    void setStatus(const juce::String& msg);

private:
    int alignTracks(const std::vector<std::shared_ptr<MixTrackSlot>>& tracks, bool automatic);
    static void computeGccPhat(const float* ref, const float* tgt, int len, double sr,
                               float& outDelayMs, bool& outInvert, float& outCorr);

    mutable std::shared_mutex registryMutex;
    mutable std::atomic<bool> lastSolo { false };
    std::vector<std::shared_ptr<MixTrackSlot>> slots;
    int nextTrackId { 1 };

    std::atomic<bool> globalBypass { false };
    std::atomic<bool> globalPhaseLinear { true };
    std::atomic<int> globalGenre { static_cast<int>(GenreId::ModernPop) };
    std::atomic<uint64_t> syncBurstTargetSmp { 0 };
    std::atomic<float> syncBurstBestRms { 0.0f };

    mutable std::mutex refMutex;
    ReferenceProfile refProfile {};
    std::atomic<uint64_t> referenceRevision {};

    mutable std::mutex statusMutex;
    juce::String statusMessage { "READY - PLACE nMix ON TRACKS & MASTER" };

    // Master published telemetry (lock-free)
    std::array<std::atomic<float>, kSpecBands> masterSpec {};
    std::atomic<float> masterLufsI { -60.0f };
    std::atomic<float> masterLufsS { -60.0f };
    std::atomic<float> masterTruePeak { -60.0f };
    std::atomic<float> masterCorr { 1.0f };

    // Declared LAST so jobs join before any member is destroyed
    juce::ThreadPool refPool { 1 };
};
} // namespace NMix

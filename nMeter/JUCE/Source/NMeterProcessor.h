#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NMeter
{
constexpr int kFftOrder        = 12;
constexpr int kFftSize         = 1 << kFftOrder; // 4096
constexpr int kSpectrumBins    = kFftSize / 2 + 1;
constexpr int kFftRingSize     = 8192;
constexpr int kScopePoints     = 512;
constexpr int kScopeRingSize   = 1024;
constexpr int kHistoryPoints   = 300; // 30 seconds at 10 Hz (100 ms blocks)
constexpr int kHistoryRingSize = 512; // power of 2 >= kHistoryPoints

struct TransportInfo
{
    bool    valid          { false };
    bool    isPlaying      { false };
    int64_t samplePosition { 0 };
};

struct HistoryPoint
{
    float momentaryLufs { -70.0f };
    float shortTermLufs { -70.0f };
    float truePeakDb    { -60.0f };
};

struct MeterSnapshot
{
    float    momentaryLufs       { -70.0f };
    float    shortTermLufs       { -70.0f };
    float    integratedLufs      { -70.0f };
    float    lraLu               { 0.0f };
    float    truePeakL           { -60.0f };
    float    truePeakR           { -60.0f };
    float    maxTruePeakDb       { -60.0f };
    uint32_t tpOverCount         { 0 };
    float    tpCeilingDb         { -1.0f };
    float    rmsL                { -60.0f };
    float    rmsR                { -60.0f };
    float    outRmsL             { -60.0f };
    float    outRmsR             { -60.0f };
    float    plrDb               { 0.0f };
    float    correlation         { 1.0f };
    float    balance             { 0.0f };
    float    stereoWidth         { 0.0f };
    float    matchDeltaDb        { 0.0f };
    float    refProgress         { 0.0f };
    float    refLufs             { -14.0f };
    float    refShortTermLufs    { -70.0f };
    float    refLoopStart        { 0.0f };
    float    refLoopEnd          { 1.0f };
    bool     refLoopRegionActive { false };
    bool     refLoaded           { false };
    bool     monitoringRef       { false };
};

struct VisualSnapshot
{
    std::array<float, kSpectrumBins> liveDb {};
    std::array<float, kSpectrumBins> peakHoldDb {};
    std::array<float, kSpectrumBins> sideDb {};
    std::array<float, kSpectrumBins> refDb {};
    bool hasSideSpectrum { false };
    bool hasRefSpectrum  { false };

    std::array<float, kScopePoints> scopeL {};
    std::array<float, kScopePoints> scopeR {};

    std::array<HistoryPoint, kHistoryPoints> history {};
    int historyCount { 0 };

    double sampleRate { 48000.0 };
};

struct ReferenceTrack
{
    juce::String name;
    std::vector<float> left;
    std::vector<float> right;
    int numSamples { 0 };
    double sampleRate { 48000.0 };
    float integratedLufs { -14.0f };
    float lraLu { 0.0f };
    std::array<float, kSpectrumBins> avgSpectrumDb {};
};

class Processor
{
public:
    Processor();
    ~Processor();

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void resetMeters();
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 const TransportInfo& transport = {});

    MeterSnapshot getMeterSnapshot() const noexcept;
    void pullVisualData(VisualSnapshot& out,
                        float slopeDbPerOct,
                        int speedIdx,
                        bool peakHoldOn,
                        bool computeSide = false);

    // Reference track loading (message/background thread only, wait-free swap to audio thread)
    bool loadReferenceFile(const juce::File& file, juce::String& errorOut);
    void loadReferenceFileAsync(const juce::File& file,
                                float preserveLoopStart = 0.0f,
                                float preserveLoopEnd = 1.0f,
                                bool preserveLoopActive = false);
    bool loadReferenceBuffer(const juce::String& trackName,
                             const juce::AudioBuffer<float>& source,
                             double sourceSampleRate,
                             bool resetLoopRegion = true,
                             const juce::String& filePath = {});
    void clearReferenceTrack();
    juce::String getReferenceTrackName() const;
    juce::String getReferenceFilePath() const;
    bool hasReferenceTrack() const noexcept { return activeRefTrack.load(std::memory_order_acquire) != nullptr; }

    // Reference player seek & Loop A/B region controls (lock-free, UI thread safe)
    void seekReference(float normPos) noexcept;
    void setRefLoopA(float normPos) noexcept;
    void setRefLoopB(float normPos) noexcept;
    void setRefLoopRegion(float startNorm, float endNorm, bool active) noexcept;
    void clearRefLoopRegion() noexcept;

    enum class LoudnessTarget
    {
        Custom = 0,
        Spotify,     // -14.0 LUFS, -1.0 dBTP
        AppleMusic,  // -16.0 LUFS, -1.0 dBTP
        YouTube,     // -14.0 LUFS, -1.0 dBTP
        Tidal,       // -14.0 LUFS, -1.0 dBTP
        Club,        //  -8.0 LUFS, -0.3 dBTP
        EbuR128,     // -23.0 LUFS, -1.0 dBTP
        AtscA85      // -24.0 LUFS, -2.0 dBTP
    };

    struct ComplianceReport
    {
        float targetLufs { -14.0f };
        float targetTruePeakDb { -1.0f };
        float measuredLufs { -70.0f };
        float measuredTruePeakDb { -60.0f };
        float loudnessDeltaDb { 0.0f };    // measured - target (positive = louder than target)
        float platformTurnDownDb { 0.0f }; // <= 0 dB gain reduction platform will apply
        bool  lufsPass { false };
        bool  truePeakPass { true };
    };

    ComplianceReport evaluateCompliance(LoudnessTarget target,
                                        float customLufs = -14.0f,
                                        float customTpDb = -1.0f) const noexcept;

    // Export the lock-free 100 ms loudness/true-peak session history as RFC-4180 CSV
    juce::String exportHistoryCsv() const;

    double getSampleRate() const noexcept { return sampleRate; }

private:
    static void analyzeReferenceTrack(ReferenceTrack& track);
    void resampleCurrentRefForSampleRateAsync(double targetSr);
    void pruneRetiredRefTracks();

    double sampleRate { 48000.0 };

    // ITU-R BS.1770-4 K-weighting:
    //  - Live mix (always meters liveL/liveR, isolated from REF A/B)
    //  - Raw REF (pre-gain, for real-time Short-Term loudness matching)
    //  - Monitored REF (post-gain, for REF display metrics when monitoring REF)
    nbundle::dsp::KWeightFilter kwLiveL, kwLiveR;
    nbundle::dsp::KWeightFilter kwRefRawL, kwRefRawR;
    nbundle::dsp::KWeightFilter kwRefMonL, kwRefMonR;

    // 100 ms loudness block accumulators
    int samplesPer100ms { 4800 };
    int blockSampleCount { 0 };
    double liveBlockSumSq { 0.0 };
    double refRawBlockSumSq { 0.0 };
    double refMonBlockSumSq { 0.0 };

    static constexpr int kShortTermBlocks = 30; // 3.0 s
    std::array<double, kShortTermBlocks> liveBlockEnergy {};
    std::array<double, kShortTermBlocks> refRawBlockEnergy {};
    std::array<double, kShortTermBlocks> refMonBlockEnergy {};
    int blockWriteIdx { 0 };
    int liveBlocksFilled { 0 };
    int refBlocksFilled { 0 };

    // BS.1770-4 two-stage gated integrated loudness histogram (-70..+10 LUFS, 0.1 LU bins) - LIVE MIX ONLY
    static constexpr int kHistBins = 800;
    std::array<uint32_t, kHistBins> histCount {};
    std::array<double, kHistBins> histEnergySum {};
    uint64_t histTotalBlocks { 0 };
    double histTotalEnergy { 0.0 };
    float liveIntegratedLufs { -70.0f };

    // EBU R128 LRA (Loudness Range: 10th-95th percentile of 3s Short-Term gated blocks) - LIVE MIX ONLY
    std::array<uint32_t, kHistBins> lraHistCount {};
    std::array<double, kHistBins> lraHistEnergySum {};
    uint64_t lraTotalBlocks { 0 };
    double lraTotalEnergy { 0.0 };
    float liveLraLu { 0.0f };

    // Cached momentary/short-term values for live & ref
    float liveMomLufs { -70.0f };
    float liveStLufs  { -70.0f };
    float refRawStLufs { -70.0f };
    float refMonMomLufs { -70.0f };
    float refMonStLufs  { -70.0f };

    // ITU-R BS.1770-4 4x polyphase FIR True Peak detectors (isolated live vs ref)
    nbundle::dsp::TruePeak4xFir tpFirLiveL, tpFirLiveR;
    nbundle::dsp::TruePeak4xFir tpFirRefL, tpFirRefR;
    float tpCurrentLiveL { 0.0f };
    float tpCurrentLiveR { 0.0f };
    float tpMaxLiveLin   { 0.0f };
    float tpBlockPeakLive { 0.0f };
    uint32_t tpOverCountLive { 0 };
    int tpOverCooldownLive { 0 };

    float tpCurrentRefL { 0.0f };
    float tpCurrentRefR { 0.0f };
    float tpMaxRefLin   { 0.0f };
    float tpBlockPeakRef { 0.0f };
    uint32_t tpOverCountRef { 0 };
    int tpOverCooldownRef { 0 };

    // RMS & phase correlation accumulators
    double rmsSqL { 0.0 }, rmsSqR { 0.0 };
    double outRmsSqL { 0.0 }, outRmsSqR { 0.0 };
    double corrLR { 0.0 }, corrLL { 0.0 }, corrRR { 0.0 };
    double corrMM { 0.0 }, corrSS { 0.0 };
    double rmsCoeff { 0.999 };
    double corrCoeff { 0.999 };
    double tpDecayCoeff { 0.9998 };

    // Audition band LR4 3-band crossover (L & R) + click-free smoothers
    nbundle::dsp::LinkwitzRiley3Band crossoverL, crossoverR;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smPower;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, NMeter::params::kAuditionBandCount> smAuditionGain;
    bool firstBlockAfterReset { true };

    // Reference player state (wait-free audio thread access + safe deferred reclamation)
    struct RetiredRef
    {
        std::unique_ptr<ReferenceTrack> track;
        uint64_t retireEpoch { 0 };
    };
    std::atomic<const ReferenceTrack*> activeRefTrack { nullptr };
    std::atomic<bool> audioInProcess { false };
    std::atomic<uint64_t> audioProcessEpoch { 0 };
    mutable std::mutex refMutex;
    std::unique_ptr<ReferenceTrack> currentOwnedRef;
    std::vector<RetiredRef> retiredRefTracks;
    juce::String refTrackName;
    juce::String refFilePath;
    std::atomic<uint64_t> refLoadGeneration { 0 };

    int64_t refPlayhead { 0 };
    double refCrossfade { 0.0 };
    double matchGainLinSmooth { 1.0 };
    double trackedMatchDeltaDb { 0.0 };
    double lockedMatchDeltaDb { 0.0 };
    bool wasWantRef { false };
    bool wasTransportPlaying { false };
    int64_t expectedTransportPos { 0 };

    std::atomic<bool>  resetRequested { false };
    std::atomic<bool>  refResetRequested { false };
    std::atomic<float> pendingSeekNorm { -1.0f };
    std::atomic<float> refLoopStartNorm { 0.0f };
    std::atomic<float> refLoopEndNorm { 1.0f };
    std::atomic<bool>  refLoopRegionActive { false };

    // Lock-free SPSC ring buffers for FFT (Mid & Side), Goniometer, and Loudness History
    std::array<float, kFftRingSize> fftRingMid {};
    std::array<float, kFftRingSize> fftRingSide {};
    std::atomic<uint32_t> fftWritePos { 0 };

    std::array<float, kScopeRingSize> scopeRingL {};
    std::array<float, kScopeRingSize> scopeRingR {};
    std::atomic<uint32_t> scopeWritePos { 0 };

    std::array<HistoryPoint, kHistoryRingSize> historyRing {};
    std::atomic<uint32_t> historyWritePos { 0 };
    std::atomic<uint32_t> historyTotalWritten { 0 };

    // Consumer-side FFT state (accessed on UI / analysis thread)
    juce::dsp::FFT fft { kFftOrder };
    std::array<float, kFftSize> hannWindow {};
    std::array<float, kFftSize * 2> fftBuffer {};
    std::array<float, kSpectrumBins> smoothSpecDb {};
    std::array<float, kSpectrumBins> peakHoldSpecDb {};
    std::array<float, kSpectrumBins> smoothSideSpecDb {};

    // Atomic meter outputs
    std::atomic<float>    outMomentaryLufs  { -70.0f };
    std::atomic<float>    outShortTermLufs  { -70.0f };
    std::atomic<float>    outIntegratedLufs { -70.0f };
    std::atomic<float>    outLraLu          { 0.0f };
    std::atomic<float>    outTruePeakL      { -60.0f };
    std::atomic<float>    outTruePeakR      { -60.0f };
    std::atomic<float>    outMaxTruePeakDb  { -60.0f };
    std::atomic<uint32_t> outTpOverCount    { 0 };
    std::atomic<float>    outTpCeilingDb    { -1.0f };
    std::atomic<float>    outRmsL           { -60.0f };
    std::atomic<float>    outRmsR           { -60.0f };
    std::atomic<float>    outMonRmsL        { -60.0f };
    std::atomic<float>    outMonRmsR        { -60.0f };
    std::atomic<float>    outPlrDb          { 0.0f };
    std::atomic<float>    outCorrelation    { 1.0f };
    std::atomic<float>    outBalance        { 0.0f };
    std::atomic<float>    outStereoWidth    { 0.0f };
    std::atomic<float>    outMatchDeltaDb   { 0.0f };
    std::atomic<float>    outRefProgress    { 0.0f };
    std::atomic<float>    outRefLufs        { -14.0f };
    std::atomic<float>    outRefStLufs      { -70.0f };
    std::atomic<bool>     outRefLoaded      { false };
    std::atomic<bool>     outMonitoringRef  { false };

    // Declared LAST so background jobs always stop before any Processor member is destroyed!
    juce::ThreadPool refLoadPool { 1 };
};
} // namespace NMeter

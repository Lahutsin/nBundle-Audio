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
constexpr int kFftOrder      = 11;
constexpr int kFftSize       = 1 << kFftOrder; // 2048
constexpr int kSpectrumBins  = kFftSize / 2 + 1;
constexpr int kFftRingSize   = 4096;
constexpr int kScopePoints   = 512;
constexpr int kScopeRingSize = 1024;

struct MeterSnapshot
{
    float momentaryLufs  { -70.0f };
    float shortTermLufs  { -70.0f };
    float integratedLufs { -70.0f };
    float truePeakL      { -60.0f };
    float truePeakR      { -60.0f };
    float maxTruePeakDb  { -60.0f };
    float rmsL           { -60.0f };
    float rmsR           { -60.0f };
    float outRmsL        { -60.0f };
    float outRmsR        { -60.0f };
    float plrDb          { 0.0f };
    float correlation    { 1.0f };
    float balance        { 0.0f };
    float stereoWidth    { 0.0f };
    float matchDeltaDb   { 0.0f };
    float refProgress    { 0.0f };
    float refLufs        { -14.0f };
    bool  refLoaded      { false };
    bool  monitoringRef  { false };
};

struct VisualSnapshot
{
    std::array<float, kSpectrumBins> liveDb {};
    std::array<float, kSpectrumBins> peakHoldDb {};
    std::array<float, kSpectrumBins> refDb {};
    bool hasRefSpectrum { false };

    std::array<float, kScopePoints> scopeL {};
    std::array<float, kScopePoints> scopeR {};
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
    std::array<float, kSpectrumBins> avgSpectrumDb {};
};

class Processor
{
public:
    Processor();
    ~Processor() = default;

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void resetMeters();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state);

    MeterSnapshot getMeterSnapshot() const noexcept;
    void pullVisualData(VisualSnapshot& out, float slopeDbPerOct, int speedIdx, bool peakHoldOn);

    // Reference track loading (message/background thread only, wait-free swap to audio thread)
    bool loadReferenceFile(const juce::File& file, juce::String& errorOut);
    bool loadReferenceBuffer(const juce::String& trackName,
                             const juce::AudioBuffer<float>& source,
                             double sourceSampleRate);
    void clearReferenceTrack();
    juce::String getReferenceTrackName() const;
    bool hasReferenceTrack() const noexcept { return activeRefTrack.load(std::memory_order_acquire) != nullptr; }

    double getSampleRate() const noexcept { return sampleRate; }

private:
    static float computeTruePeak4x(float y0, float y1, float y2, float y3) noexcept;
    static void analyzeReferenceTrack(ReferenceTrack& track);

    double sampleRate { 48000.0 };

    // ITU-R BS.1770-4 K-weighting for main analyzer & dedicated live tracker (for MATCH)
    nbundle::dsp::KWeightFilter kwMainL, kwMainR;
    nbundle::dsp::KWeightFilter kwLiveL, kwLiveR;

    // 100 ms loudness block accumulator
    int samplesPer100ms { 4800 };
    int blockSampleCount { 0 };
    double mainBlockSumSq { 0.0 };
    double liveBlockSumSq { 0.0 };

    static constexpr int kShortTermBlocks = 30; // 3.0 s
    std::array<double, kShortTermBlocks> mainBlockEnergy {};
    std::array<double, kShortTermBlocks> liveBlockEnergy {};
    int blockWriteIdx { 0 };
    int blocksFilled { 0 };

    // BS.1770-4 two-stage gated integrated loudness histogram (-70..+10 LUFS, 0.1 LU bins)
    static constexpr int kHistBins = 800;
    std::array<uint32_t, kHistBins> histCount {};
    std::array<double, kHistBins> histEnergySum {};
    uint64_t histTotalBlocks { 0 };
    double histTotalEnergy { 0.0 };

    // True peak 4-sample history per channel
    std::array<float, 4> tpHistL {};
    std::array<float, 4> tpHistR {};
    float tpCurrentL { 0.0f };
    float tpCurrentR { 0.0f };
    float tpMaxLin   { 0.0f };

    // RMS & phase correlation accumulators
    double rmsSqL { 0.0 }, rmsSqR { 0.0 };
    double outRmsSqL { 0.0 }, outRmsSqR { 0.0 };
    double corrLR { 0.0 }, corrLL { 0.0 }, corrRR { 0.0 };
    double corrMM { 0.0 }, corrSS { 0.0 };
    double rmsCoeff { 0.999 };
    double corrCoeff { 0.999 };
    double tpDecayCoeff { 0.9998 };

    // Audition band LR4 3-band crossover (L & R)
    nbundle::dsp::LinkwitzRiley3Band crossoverL, crossoverR;

    // Reference player state (wait-free audio thread access)
    std::atomic<const ReferenceTrack*> activeRefTrack { nullptr };
    mutable std::mutex refMutex;
    std::vector<std::unique_ptr<ReferenceTrack>> ownedRefTracks;
    juce::String refTrackName;
    int64_t refPlayhead { 0 };
    double refCrossfade { 0.0 };
    double matchGainLinSmooth { 1.0 };
    float liveShortTermLufsForMatch { -14.0f };
    std::atomic<bool> resetRequested { false };

    // Lock-free SPSC ring buffers for FFT & Goniometer
    std::array<float, kFftRingSize> fftRing {};
    std::atomic<uint32_t> fftWritePos { 0 };

    std::array<float, kScopeRingSize> scopeRingL {};
    std::array<float, kScopeRingSize> scopeRingR {};
    std::atomic<uint32_t> scopeWritePos { 0 };

    // Consumer-side FFT state (accessed on UI / analysis thread)
    juce::dsp::FFT fft { kFftOrder };
    std::array<float, kFftSize> hannWindow {};
    std::array<float, kFftSize * 2> fftBuffer {};
    std::array<float, kSpectrumBins> smoothSpecDb {};
    std::array<float, kSpectrumBins> peakHoldSpecDb {};

    // Atomic meter outputs
    std::atomic<float> outMomentaryLufs  { -70.0f };
    std::atomic<float> outShortTermLufs  { -70.0f };
    std::atomic<float> outIntegratedLufs { -70.0f };
    std::atomic<float> outTruePeakL      { -60.0f };
    std::atomic<float> outTruePeakR      { -60.0f };
    std::atomic<float> outMaxTruePeakDb  { -60.0f };
    std::atomic<float> outRmsL           { -60.0f };
    std::atomic<float> outRmsR           { -60.0f };
    std::atomic<float> outMonRmsL        { -60.0f };
    std::atomic<float> outMonRmsR        { -60.0f };
    std::atomic<float> outPlrDb          { 0.0f };
    std::atomic<float> outCorrelation    { 1.0f };
    std::atomic<float> outBalance        { 0.0f };
    std::atomic<float> outStereoWidth    { 0.0f };
    std::atomic<float> outMatchDeltaDb   { 0.0f };
    std::atomic<float> outRefProgress    { 0.0f };
    std::atomic<float> outRefLufs        { -14.0f };
    std::atomic<bool>  outRefLoaded      { false };
    std::atomic<bool>  outMonitoringRef  { false };
};
} // namespace NMeter

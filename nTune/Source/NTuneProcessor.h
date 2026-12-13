#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NTune
{
struct MeterSnapshot
{
    float inLDb { -60.0f };
    float inRDb { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    float detectedHz { 0.0f };
    float targetHz { 0.0f };
    float detectedMidi { 0.0f };
    float targetMidi { 0.0f };
    float centsError { 0.0f };
    float corrCents { 0.0f };
    float confidence { 0.0f };
    bool voiced { false };
    bool unvoiced { false };
    float cpuLoadPct { 0.0f };
};

class Processor
{
public:
    static constexpr int kHistorySize = 160;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts);

    int getLatencySamples() const noexcept { return totalLatencySamples; }

    MeterSnapshot getMeterSnapshot() const noexcept
    {
        MeterSnapshot m;
        m.inLDb        = meterInLDb.load(std::memory_order_relaxed);
        m.inRDb        = meterInRDb.load(std::memory_order_relaxed);
        m.outLDb       = meterOutLDb.load(std::memory_order_relaxed);
        m.outRDb       = meterOutRDb.load(std::memory_order_relaxed);
        m.detectedHz   = meterDetectedHz.load(std::memory_order_relaxed);
        m.targetHz     = meterTargetHz.load(std::memory_order_relaxed);
        m.detectedMidi = meterDetectedMidi.load(std::memory_order_relaxed);
        m.targetMidi   = meterTargetMidi.load(std::memory_order_relaxed);
        m.centsError   = meterCentsError.load(std::memory_order_relaxed);
        m.corrCents    = meterCorrCents.load(std::memory_order_relaxed);
        m.confidence   = meterConfidence.load(std::memory_order_relaxed);
        m.voiced       = meterVoiced.load(std::memory_order_relaxed);
        m.unvoiced     = meterUnvoiced.load(std::memory_order_relaxed);
        return m;
    }

    std::array<float, kHistorySize> getPitchHistory() const noexcept
    {
        std::array<float, kHistorySize> out {};
        const uint32_t wp = historyWritePos.load(std::memory_order_acquire);
        for (int i = 0; i < kHistorySize; ++i)
        {
            const uint32_t idx = (wp + static_cast<uint32_t>(i)) % static_cast<uint32_t>(kHistorySize);
            out[static_cast<size_t>(i)] = pitchHistory[idx].load(std::memory_order_relaxed);
        }
        return out;
    }

    std::array<float, kHistorySize> getTargetHistory() const noexcept
    {
        std::array<float, kHistorySize> out {};
        const uint32_t wp = historyWritePos.load(std::memory_order_acquire);
        for (int i = 0; i < kHistorySize; ++i)
        {
            const uint32_t idx = (wp + static_cast<uint32_t>(i)) % static_cast<uint32_t>(kHistorySize);
            out[static_cast<size_t>(i)] = targetHistory[idx].load(std::memory_order_relaxed);
        }
        return out;
    }

    static double quantizeMidiNote(double midiFloat, int key, int scale, int customMask = 0xFFF) noexcept;
    static uint16_t getActiveNoteMask(int key, int scale, int customMask = 0xFFF) noexcept;
    static double midiToHz(double midi) noexcept;
    static double hzToMidi(double hz) noexcept;
    static juce::String midiToNoteName(int midiNote) noexcept;

private:
    void runYinDetection();
    float readCubic(int ch, double pos) const noexcept;

    double sr { 48000.0 };

    // YIN pitch detector state (2x decimated for low CPU)
    static constexpr int kYinRingSize = 4096;
    static constexpr int kYinRingMask = kYinRingSize - 1;
    std::vector<float> yinInputBuf;
    std::vector<float> yinWorkBuf;
    std::vector<float> yinDiffBuf;
    std::vector<float> yinCmndfBuf;
    int yinWritePos { 0 };
    int yinHopSize { 256 };
    int yinHopCounter { 0 };
    int yinWindowSize { 384 };
    int yinMinTau { 20 };
    int yinMaxTau { 400 };
    double yinSr { 24000.0 };
    float yinPrevMono { 0.0f };
    int yinDecimPhase { 0 };

    // Pitch tracking & smoothing
    double detectedHz { 0.0 };
    double detectedMidi { 69.0 };
    double slowMidi { 69.0 };
    double targetMidi { 69.0 };
    double correctedMidi { 69.0 };
    double pitchConfidence { 0.0 };
    bool isVoiced { false };
    double currentPitchRatio { 1.0 };
    double totalSamples { 0.0 };
    double lastEpochSample { 0.0 };

    // TD-PSOLA ring buffers (stereo-linked)
    static constexpr int kRingSize = 16384;
    static constexpr int kRingMask = kRingSize - 1;
    std::array<std::vector<float>, 2> inRing;
    std::array<std::vector<float>, 2> outRing;
    std::vector<float> winRing;
    int ringWritePos { 0 };
    int inLookback { 2048 };
    int outLookback { 1024 };
    int totalLatencySamples { 3072 };
    double synthCountdown { 0.0 };

    // Bypass crossfade & DC blockers
    std::array<nbundle::dsp::DcBlocker, 2> dcBlockers;
    double powerGain { 1.0 };
    double smoothedMix { 1.0 };
    double smoothedOutGain { 1.0 };
    double smoothedFormantSt { 0.0 };

    // Unvoiced / consonant detection & bypass crossfade
    float framePrevMono { 0.0f };
    float frameLpState { 0.0f };
    float frameLpAlpha { 0.2f };
    double frameEnergySum { 0.0 };
    double frameLfEnergySum { 0.0 };
    double frameHfEnergySum { 0.0 };
    int frameZeroCrossings { 0 };
    int frameSampleCount { 0 };
    bool isUnvoiced { false };
    double unvoicedShiftGain { 1.0 };
    double unvoicedAtkAlpha { 0.01 };
    double unvoicedRelAlpha { 0.003 };

    // Metering & history
    float envInL { 0.0f }, envInR { 0.0f }, envOutL { 0.0f }, envOutR { 0.0f };
    int historyHopSamples { 512 };
    int historyHopCounter { 0 };

    std::atomic<float> meterInLDb { -60.0f };
    std::atomic<float> meterInRDb { -60.0f };
    std::atomic<float> meterOutLDb { -60.0f };
    std::atomic<float> meterOutRDb { -60.0f };
    std::atomic<float> meterDetectedHz { 0.0f };
    std::atomic<float> meterTargetHz { 0.0f };
    std::atomic<float> meterDetectedMidi { 0.0f };
    std::atomic<float> meterTargetMidi { 0.0f };
    std::atomic<float> meterCentsError { 0.0f };
    std::atomic<float> meterCorrCents { 0.0f };
    std::atomic<float> meterConfidence { 0.0f };
    std::atomic<bool>  meterVoiced { false };
    std::atomic<bool>  meterUnvoiced { false };

    std::array<std::atomic<float>, kHistorySize> pitchHistory {};
    std::array<std::atomic<float>, kHistorySize> targetHistory {};
    std::atomic<uint32_t> historyWritePos { 0 };
};
} // namespace NTune

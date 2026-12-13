#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NConv
{
struct MeterSnapshot
{
    float inLDb  { -60.0f };
    float inRDb  { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    float wetLDb { -60.0f };
    float wetRDb { -60.0f };
    float duckGrDb { 0.0f };
    float irLengthMs { 0.0f };
    bool  customIrActive { false };
};

class Processor
{
public:
    static constexpr int kWaveformPoints = 220;

    Processor();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts);

    bool loadCustomIrFromFile(const juce::File& file, juce::String& errorOut);
    void clearCustomIr();
    bool isCustomIrActive() const noexcept { return customIrActive.load(std::memory_order_relaxed); }
    juce::String getCustomIrPath() const;
    juce::String getCustomIrName() const;

    // Force immediate IR rebuild (e.g. after state restore)
    void requestIrRebuild() noexcept { forceRebuild.store(true, std::memory_order_release); }

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<float, kWaveformPoints> getIrWaveform() const noexcept;
    double getColorEqMagnitude(double freqHz, float hpfHz, float lpfHz) const noexcept;
    double getSampleRate() const noexcept { return sr; }

private:
    void rebuildAndLoadIr(int irBank, int irBankB, float irBlendPct,
                          float trimPct, float stretchFactor, float decayPct, bool reverseIr);
    static juce::AudioBuffer<float> generateBuiltInIr(int irBank, double sampleRate);

    double sr { 48000.0 };
    int maxBlock { 512 };

    juce::dsp::Convolution convolution { juce::dsp::Convolution::NonUniform { 512 } };

    // Pre-delay line (stereo)
    std::vector<float> preDelayBufL;
    std::vector<float> preDelayBufR;
    int preDelayWritePos { 0 };
    int preDelayMaxSamples { 16384 };

    // Tail modulation delay line (stereo chorus / pitch-drift)
    std::vector<float> modBufL;
    std::vector<float> modBufR;
    int modWritePos { 0 };
    int modMaxSamples { 4096 };
    double modPhaseL { 0.0 };
    double modPhaseR { 0.25 };

    // Ducking envelope follower
    double duckEnv { 0.0 };
    double duckAttCoeff { 0.0 };
    double duckRelCoeff { 0.0 };

    // Wet tone filters (stereo)
    std::array<nbundle::dsp::Biquad64, 2> hpfFilter;
    std::array<nbundle::dsp::Biquad64, 2> lpfFilter;
    std::array<nbundle::dsp::DcBlocker, 2> dcBlocker;

    // Buffers
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> wetBuffer;

    // Custom IR storage
    mutable juce::CriticalSection customIrLock;
    juce::AudioBuffer<float> rawCustomIr;
    double rawCustomIrSr { 48000.0 };
    juce::String customIrPath;
    std::atomic<bool> customIrActive { false };
    std::atomic<uint32_t> customIrSerial { 0 };
    std::atomic<bool> forceRebuild { true };

    // Cached IR state to detect changes
    int   lastIrBank { -1 };
    int   lastIrBankB { -1 };
    float lastIrBlend { -1.0f };
    float lastIrTrim { -1.0f };
    float lastIrStretch { -1.0f };
    float lastDecay  { -1.0f };
    bool  lastReverse { false };
    bool  lastCustomActive { false };
    uint32_t lastCustomSerial { 0 };

    // Smoothed parameters
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothMix { 0.38f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothWidth { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothOutGain { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothPreDelaySamp { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothTailMod { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothDuck { 0.0f };

    // Metering & OLED waveform
    std::atomic<float> meterInL  { -60.0f };
    std::atomic<float> meterInR  { -60.0f };
    std::atomic<float> meterOutL { -60.0f };
    std::atomic<float> meterOutR { -60.0f };
    std::atomic<float> meterWetL { -60.0f };
    std::atomic<float> meterWetR { -60.0f };
    std::atomic<float> meterDuckGrDb { 0.0f };
    std::atomic<float> activeIrLengthMs { 1200.0f };

    mutable juce::SpinLock waveformLock;
    std::array<float, kWaveformPoints> irWaveform {};
};
} // namespace NConv

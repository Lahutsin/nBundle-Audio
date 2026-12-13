#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NClip
{
struct HistoryFrame
{
    float prePeak    { 0.0f }; // Linear peak after input drive (pre-clip)
    float postPeak   { 0.0f }; // Linear peak after clipping (post-clip)
    float clipDb     { 0.0f }; // Clipped peak reduction in dB (>= 0)
    float ceilingLin { 0.966f };
};

struct MeterSnapshot
{
    float inPeakDbL   { -60.0f };
    float inPeakDbR   { -60.0f };
    float outPeakDbL  { -60.0f };
    float outPeakDbR  { -60.0f };
    float clipDb      { 0.0f };   // Current clipped peak reduction (dB)
    float maxClipDb   { 0.0f };   // Held maximum clip reduction (dB)
    float autoGainDb  { 0.0f };   // Current K-weighted auto-gain offset (dB)
    float lowClipDb   { 0.0f };   // Multiband low clip dB
    float midClipDb   { 0.0f };   // Multiband mid clip dB
    float highClipDb  { 0.0f };   // Multiband high clip dB
    int   latencySmp  { 0 };
};

class Processor
{
public:
    static constexpr int kHistorySize = 240;

    Processor();
    ~Processor() = default;

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state);

    int getLatencySamples() const noexcept { return currentLatency.load(std::memory_order_relaxed); }
    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyHistory(std::array<HistoryFrame, kHistorySize>& dest) const noexcept;
    void resetPeakHold() noexcept;

private:
    double clipSampleSingle(double x, int ch, int mode, double ceilingLin, double kneeNorm) noexcept;
    double clipHardKnee(double u, double kneeNorm) const noexcept;
    double clipSoftKnee(double u, double kneeNorm) const noexcept;
    double clipCubicKnee(double u, double kneeNorm) const noexcept;
    void updateCrossoversIfNeeded(double osSr, double lowHz, double highHz) noexcept;

    double sampleRate { 48000.0 };
    int maxBlockSize { 512 };
    int activeOsIndex { 2 }; // 0=1x, 1=2x, 2=4x, 3=8x

    // Oversamplers (2x, 4x, 8x) - linear-phase equiripple half-band FIR
    std::unique_ptr<juce::dsp::Oversampling<double>> os2x;
    std::unique_ptr<juce::dsp::Oversampling<double>> os4x;
    std::unique_ptr<juce::dsp::Oversampling<double>> os8x;
    juce::AudioBuffer<double> workBuffer;

    // Latency-alignment delay lines for dry input (MIX) and driven pre-clip signal (DELTA)
    std::array<std::vector<double>, 2> dryDelayBuf;
    std::array<std::vector<double>, 2> preClipDelayBuf;
    int delayWritePos { 0 };
    int delayMask { 0 };

    // Per-channel DSP state
    std::array<nbundle::dsp::AdaaTanh, 2> tubeSat;
    std::array<nbundle::dsp::DcBlocker, 2> dcBlocker;
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> crossover;
    double lastOsSr { 0.0 };
    double lastLowXover { -1.0 };
    double lastHighXover { -1.0 };

    // Smoothers
    double smoothDriveLin { 1.0 };
    double smoothCeilingLin { 0.966 };
    double smoothOutLin { 1.0 };
    double smoothMix { 1.0 };
    double smoothLowDrv { 1.0 };
    double smoothMidDrv { 1.0 };
    double smoothHighDrv { 1.0 };

    // K-weighted 1:1 Auto-Gain
    std::array<nbundle::dsp::KWeightFilter, 2> kWeightIn;
    std::array<nbundle::dsp::KWeightFilter, 2> kWeightOut;
    double autoInPower { 1.0e-6 };
    double autoOutPower { 1.0e-6 };
    double smoothAutoGainLin { 1.0 };

    // Scrolling waveform history ring buffer
    std::array<HistoryFrame, kHistorySize> historyRing {};
    std::atomic<int> historyWritePos { 0 };
    int samplesPerFrame { 800 };
    int frameSampleCount { 0 };
    float accPrePeak { 0.0f };
    float accPostPeak { 0.0f };
    float accClipDb { 0.0f };

    // Atomic meters
    std::atomic<float> atomInPeakDbL { -60.0f };
    std::atomic<float> atomInPeakDbR { -60.0f };
    std::atomic<float> atomOutPeakDbL { -60.0f };
    std::atomic<float> atomOutPeakDbR { -60.0f };
    std::atomic<float> atomClipDb { 0.0f };
    std::atomic<float> atomMaxClipDb { 0.0f };
    std::atomic<float> atomAutoGainDb { 0.0f };
    std::atomic<float> atomLowClipDb { 0.0f };
    std::atomic<float> atomMidClipDb { 0.0f };
    std::atomic<float> atomHighClipDb { 0.0f };
    std::atomic<int> currentLatency { 0 };
};
} // namespace NClip

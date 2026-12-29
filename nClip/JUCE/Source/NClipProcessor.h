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

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state);

    int getLatencySamples() const noexcept { return currentLatency.load(std::memory_order_relaxed); }
    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyHistory(std::array<HistoryFrame, kHistorySize>& dest) const noexcept;
    void resetPeakHold() noexcept;

private:
    double clipHardKnee(double u, double kneeNorm) const noexcept;
    double clipSoftKnee(double u, double kneeNorm) const noexcept;
    double clipCubicKnee(double u, double kneeNorm) const noexcept;
    void updateCrossoversIfNeeded(double osSr, double lowHz, double highHz) noexcept;

    struct AdaaClipper
    {
        double xPrev { 0.0 };
        bool initialized { false };

        void reset() noexcept { xPrev = 0.0; initialized = false; }

        static double evalHard(double u, double kneeNorm) noexcept;
        static double antiHard(double u, double kneeNorm) noexcept;
        static double evalSoft(double u, double kneeNorm) noexcept;
        static double antiSoft(double u, double kneeNorm) noexcept;
        static double evalCubic(double u, double kneeNorm) noexcept;
        static double antiCubic(double u, double kneeNorm) noexcept;

        double process(double u, int curve, double kneeNorm) noexcept;
    };

    struct ChannelClipper
    {
        AdaaClipper adaa;
        nbundle::dsp::AdaaTanh tubeSat;
        nbundle::dsp::DcBlocker dcBlocker;
        nbundle::dsp::ThiranHalfSampleDelay halfDelay; // Flat unity magnitude at all frequencies!

        void reset() noexcept
        {
            adaa.reset();
            tubeSat.reset();
            dcBlocker.reset();
            halfDelay.reset();
        }

        void prepareDc(double sr) noexcept
        {
            dcBlocker.prepare(sr, 5.0);
        }

        inline double processHalfDelay(double x) noexcept
        {
            return halfDelay.process(x);
        }
    };

    double clipChannelCurve(double x, ChannelClipper& st, int curve, double ceilingLin, double kneeNorm) noexcept;
    void clipStereoPair(double xL, double xR, std::array<ChannelClipper, 2>& st,
                        std::array<nbundle::dsp::ThiranHalfSampleDelay, 2>& linkedDelay,
                        double& prevPeak, bool& linkedInit,
                        int curve, int stereoMode, double ceilingLin, double kneeNorm,
                        double& outL, double& outR) noexcept;
    void processChunk(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, int numCh);

    struct ParamCache
    {
        nbundle::dsp::CachedParam bypass, clipMode, oversampling, inputDrive, ceiling, knee;
        nbundle::dsp::CachedParam lowDrive, midDrive, highDrive, lowXover, highXover;
        nbundle::dsp::CachedParam mix, outputGain, autoGain, delta, strictCeiling, gainLink;
        nbundle::dsp::CachedParam stereoMode, mbCurve;
        nbundle::dsp::CachedParam lowSolo, midSolo, highSolo, lowBypass, midBypass, highBypass;
    };

    ParamCache pCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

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

    // Per-channel & per-band DSP state
    std::array<ChannelClipper, 2> mainClip;
    std::array<nbundle::dsp::ThiranHalfSampleDelay, 2> mainLinkedDelay;
    double mainPrevPeak { 0.0 };
    bool mainLinkedInit { false };

    std::array<std::array<ChannelClipper, 2>, 3> mbClip;
    std::array<std::array<nbundle::dsp::ThiranHalfSampleDelay, 2>, 3> mbLinkedDelay;
    std::array<double, 3> mbPrevPeak {};
    std::array<bool, 3> mbLinkedInit {};
    std::array<AdaaClipper, 2> mbSumClip;

    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> crossover;
    // Allpass phase matchers for Multiband Mix/Delta (matches LR4 3-band crossover phase with 0 dB ripple)
    std::array<nbundle::dsp::TptSvf64, 2> dryMbApLow;
    std::array<nbundle::dsp::TptSvf64, 2> dryMbApHigh;
    std::array<nbundle::dsp::TptSvf64, 2> preMbApLow;
    std::array<nbundle::dsp::TptSvf64, 2> preMbApHigh;
    double lastBaseLowXover { -1.0 };
    double lastBaseHighXover { -1.0 };
    double lastOsSr { 0.0 };
    double lastLowXover { -1.0 };
    double lastHighXover { -1.0 };

    // Post-OS Strict Ceiling ISP guard
    std::array<nbundle::dsp::TruePeak4xFir, 2> truePeakFir;
    double ispGain { 1.0 };

    // Smooth bypass crossfade (~10 ms linear ramp; 0 = active, 1 = bypassed)
    double bypassMix { 0.0 };
    double bypassStep { 1.0 / 480.0 };

    // Smoothers
    double smoothDriveLin { 1.0 };
    double smoothCeilingLin { 0.966 };
    double smoothKneeNorm { 0.15 };
    double smoothOutLin { 1.0 };
    double smoothMix { 1.0 };
    double smoothLowDrv { 1.0 };
    double smoothMidDrv { 1.0 };
    double smoothHighDrv { 1.0 };
    double smoothLowSolo { 1.0 };
    double smoothMidSolo { 1.0 };
    double smoothHighSolo { 1.0 };
    double smoothLowBypass { 0.0 };
    double smoothMidBypass { 0.0 };
    double smoothHighBypass { 0.0 };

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

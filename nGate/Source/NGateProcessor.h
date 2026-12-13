#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NGate
{
struct MeterSnapshot
{
    float inLDb { -72.0f };
    float inRDb { -72.0f };
    float outLDb { -72.0f };
    float outRDb { -72.0f };
    float grDb { 0.0f };       // Magnitude for MeterBridge (positive = attenuation or boost activity)
    float signedGainDb { 0.0f }; // Signed gain in dB (-80..+18)
    float keyDb { -72.0f };
    int gateState { 0 };       // 0=CLOSED, 1=OPEN, 2=HOLD
    bool scListen { false };
    bool extScActive { false };
    bool delta { false };
};

struct HistoryPoint
{
    float inPeak { 0.0f };
    float outPeak { 0.0f };
    float gainDb { 0.0f };
    float keyDb { -72.0f };
};

class Processor
{
public:
    static constexpr int kHistorySize = 160;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr) noexcept;

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<HistoryPoint, kHistorySize> getHistory() const noexcept;

private:
    struct DelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writePos { 0 };

        void allocate(int minSamples)
        {
            int cap = 64;
            while (cap < minSamples + 8)
                cap <<= 1;
            buf.assign(static_cast<size_t>(cap), 0.0);
            mask = cap - 1;
            writePos = 0;
        }

        void clear() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0);
            writePos = 0;
        }

        inline void write(double x) noexcept
        {
            buf[static_cast<size_t>(writePos)] = x;
            writePos = (writePos + 1) & mask;
        }

        inline double readLinear(double delaySamples) const noexcept
        {
            const double d = std::clamp(delaySamples, 0.0, static_cast<double>(mask - 3));
            const int i0 = static_cast<int>(d);
            const double frac = d - static_cast<double>(i0);
            const int p0 = (writePos - 1 - i0) & mask;
            const int p1 = (p0 - 1) & mask;
            return buf[static_cast<size_t>(p0)] + frac * (buf[static_cast<size_t>(p1)] - buf[static_cast<size_t>(p0)]);
        }
    };

    double sr { 48000.0 };
    std::array<DelayLine, 2> lookaheadDelay;
    double smoothedLookaheadSamples { 0.0 };

    // Sidechain 2-pole HPF + LPF per channel
    std::array<nbundle::dsp::Biquad64, 2> scHpfFilter;
    std::array<nbundle::dsp::Biquad64, 2> scLpfFilter;
    double lastScHpfHz { -1.0 };
    double lastScLpfHz { -1.0 };

    // Dynamic closing 1-pole LPF per channel
    struct OnePoleLpf
    {
        double z1 { 0.0 };
        void reset() noexcept { z1 = 0.0; }
        inline double process(double x, double coeff) noexcept
        {
            z1 += coeff * (x - z1);
            return z1;
        }
    };
    std::array<OnePoleLpf, 2> dynCloseLpf;

    // Detector & Gate envelope state
    double detectorEnv { 0.0 };
    double detAttCoeff { 0.5 };
    double detRelCoeff { 0.01 };
    double currentGainDb { 0.0 };
    int gateState { 0 }; // 0=CLOSED, 1=OPEN, 2=HOLD
    int holdCounter { 0 };

    // Bypass crossfade
    double bypassBlend { 1.0 };

    // Metering & lock-free history
    float meterInL { 0.0f }, meterInR { 0.0f };
    float meterOutL { 0.0f }, meterOutR { 0.0f };
    int historyHopSamples { 384 };
    int historySampleCounter { 0 };
    float blockInPeak { 0.0f };
    float blockOutPeak { 0.0f };

    std::array<HistoryPoint, kHistorySize> historyRing {};
    std::atomic<uint32_t> historyWriteIdx { 0 };

    std::atomic<float> atomicInLDb { -72.0f };
    std::atomic<float> atomicInRDb { -72.0f };
    std::atomic<float> atomicOutLDb { -72.0f };
    std::atomic<float> atomicOutRDb { -72.0f };
    std::atomic<float> atomicGrDb { 0.0f };
    std::atomic<float> atomicSignedGainDb { 0.0f };
    std::atomic<float> atomicKeyDb { -72.0f };
    std::atomic<int>   atomicGateState { 0 };
    std::atomic<bool>  atomicScListen { false };
    std::atomic<bool>  atomicExtScActive { false };
    std::atomic<bool>  atomicDelta { false };
};
} // namespace NGate

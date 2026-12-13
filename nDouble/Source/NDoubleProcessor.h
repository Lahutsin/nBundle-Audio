#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NDouble
{
struct VoiceTelemetry
{
    float pan { 0.0f };         // -1.0 (L) .. +1.0 (R)
    float cents { 0.0f };       // live modulated pitch offset in cents
    float delayMs { 0.0f };     // live delay in ms
    float formant { 0.0f };     // -1.0 .. +1.0
    float level { 0.0f };       // 0.0 .. 1.0 smoothed envelope
    bool active { true };
};

struct MeterSnapshot
{
    float inLDb { -72.0f };
    float inRDb { -72.0f };
    float outLDb { -72.0f };
    float outRDb { -72.0f };
    float correlation { 1.0f };
    float duckGrDb { 0.0f };
    float preDelayMs { 0.0f };
    int activeVoices { 4 };
    std::array<VoiceTelemetry, 4> voices {};
};

class Processor
{
public:
    static constexpr int kNumVoices = 4;
    static constexpr int kAllpassStages = 3;
    static constexpr int kScopePoints = 64;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm = 120.0) noexcept;

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<std::pair<float, float>, kScopePoints> getScopeHistory() const noexcept;

private:
    struct DelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writePos { 0 };

        void allocate(int minSamples)
        {
            int cap = 256;
            while (cap < minSamples + 16)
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

        inline double readCubic(double delaySamples) const noexcept
        {
            const double d = std::clamp(delaySamples, 2.0, static_cast<double>(mask - 4));
            const int i0 = static_cast<int>(d);
            const double t = d - static_cast<double>(i0);
            const int p1 = (writePos - 1 - i0) & mask;
            const int p0 = (p1 + 1) & mask;
            const int p2 = (p1 - 1) & mask;
            const int p3 = (p1 - 2) & mask;

            const double y0 = buf[static_cast<size_t>(p0)];
            const double y1 = buf[static_cast<size_t>(p1)];
            const double y2 = buf[static_cast<size_t>(p2)];
            const double y3 = buf[static_cast<size_t>(p3)];

            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        }
    };

    struct AllpassStage
    {
        DelayLine dl;
        int length { 64 };
        double gain { 0.42 };

        inline double process(double x) noexcept
        {
            const double delayed = dl.readCubic(static_cast<double>(length));
            const double v = x + gain * delayed;
            dl.write(v);
            return delayed - gain * v;
        }
    };

    struct GranularPitchShifter
    {
        DelayLine dl;
        double phase { 0.0 };
        double windowSamples { 2048.0 };

        void prepare(double sampleRate, double initialPhase)
        {
            windowSamples = std::max(512.0, std::round(0.042 * sampleRate));
            dl.allocate(static_cast<int>(windowSamples) + 256);
            phase = initialPhase;
        }

        void reset(double initialPhase) noexcept
        {
            dl.clear();
            phase = initialPhase;
        }

        inline double process(double x, double cents) noexcept
        {
            dl.write(x);

            const double ratio = std::pow(2.0, std::clamp(cents, -1400.0, 1400.0) / 1200.0);
            const double phaseInc = (1.0 - ratio) / windowSamples;

            phase += phaseInc;
            phase -= std::floor(phase);

            const double pA = phase;
            double pB = phase + 0.5;
            if (pB >= 1.0)
                pB -= 1.0;

            const double wA = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * pA));
            const double wB = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * pB));

            const double dA = 4.0 + pA * windowSamples;
            const double dB = 4.0 + pB * windowSamples;

            return wA * dl.readCubic(dA) + wB * dl.readCubic(dB);
        }
    };

    struct VoiceEngine
    {
        DelayLine microDelay;
        GranularPitchShifter shifter;
        std::array<AllpassStage, kAllpassStages> allpass;
        nbundle::dsp::Biquad64 formantLow;
        nbundle::dsp::Biquad64 formantHigh;
        double lfoPhase { 0.0 };
        double lfoRateHz { 0.25 };
        double smoothedDelaySamples { 48.0 };
        double smoothedCents { 0.0 };
        double env { 0.0 };
    };

    double sr { 48000.0 };
    DelayLine preDelayLineL, preDelayLineR;
    double smoothedPreDelaySamples { 0.0 };
    double duckEnv { 0.0 };
    double smoothedDuckNorm { 0.0 };
    std::array<VoiceEngine, kNumVoices> voices;

    nbundle::dsp::Biquad64 wetHpfL, wetHpfR;
    nbundle::dsp::Biquad64 wetLpfL, wetLpfR;
    double cachedHpf { -1.0 };
    double cachedLpf { -1.0 };
    double cachedFormant { -999.0 };

    double bypassMix { 1.0 };
    double smoothedFourVoiceBlend { 1.0 };
    double smoothedWidth { 1.2 };
    double smoothedMix { 0.42 };
    double smoothedOutGain { 1.0 };

    double corrNum { 0.0 };
    double corrDenL { 1.0e-6 };
    double corrDenR { 1.0e-6 };

    std::atomic<float> mInLDb { -72.0f };
    std::atomic<float> mInRDb { -72.0f };
    std::atomic<float> mOutLDb { -72.0f };
    std::atomic<float> mOutRDb { -72.0f };
    std::atomic<float> mCorrelation { 1.0f };
    std::atomic<float> mDuckGrDb { 0.0f };
    std::atomic<float> mPreDelayMs { 0.0f };
    std::atomic<int> mActiveVoices { 4 };

    struct AtomicVoiceTelemetry
    {
        std::atomic<float> pan { 0.0f };
        std::atomic<float> cents { 0.0f };
        std::atomic<float> delayMs { 0.0f };
        std::atomic<float> formant { 0.0f };
        std::atomic<float> level { 0.0f };
        std::atomic<bool> active { true };
    };
    std::array<AtomicVoiceTelemetry, kNumVoices> mVoices;

    std::array<std::atomic<float>, kScopePoints> scopeL {};
    std::array<std::atomic<float>, kScopePoints> scopeR {};
    std::atomic<int> scopeWriteIdx { 0 };
    int scopeDecimCounter { 0 };
};
} // namespace NDouble

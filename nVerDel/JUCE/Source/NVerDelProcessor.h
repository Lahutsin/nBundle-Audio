#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NVerDel
{
struct MeterSnapshot
{
    float inLDb { -72.0f };
    float inRDb { -72.0f };
    float outLDb { -72.0f };
    float outRDb { -72.0f };
    float duckGrDb { 0.0f };
    float revTailEnv { 0.0f };
    float echoEnv { 0.0f };
    float activeDelayMs { 375.0f };
    bool frozen { false };
};

class Processor
{
public:
    static constexpr int kHistorySize = 96;
    static constexpr int kFdnChannels = 8;
    static constexpr int kAllpassStages = 4;
    static constexpr int kErTaps = 6;
    static constexpr int kEchoVoices = 4;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;
    void requestClearTails() const noexcept { clearRequested.store(true, std::memory_order_relaxed); }
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr) noexcept;

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<float, kHistorySize> getRevHistory() const noexcept;
    std::array<float, kHistorySize> getEchoHistory() const noexcept;
    double getColorEqMagnitude(double freqHz, int colorMode, double hpfHz, double lpfHz) const noexcept;

private:
    struct DelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writePos { 0 };

        void allocate(int minSamples)
        {
            int cap = 256;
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
            const double d = std::clamp(delaySamples, 1.0, static_cast<double>(mask - 3));
            const int i0 = static_cast<int>(d);
            const double frac = d - static_cast<double>(i0);
            const int p0 = (writePos - 1 - i0) & mask;
            const int p1 = (p0 - 1) & mask;
            return buf[static_cast<size_t>(p0)] + frac * (buf[static_cast<size_t>(p1)] - buf[static_cast<size_t>(p0)]);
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

    struct AllpassLine
    {
        DelayLine dl;
        int length { 64 };
        double gain { 0.5 };

        inline double process(double x) noexcept
        {
            const double delayed = dl.readLinear(static_cast<double>(length));
            const double v = x + gain * delayed;
            dl.write(v);
            return delayed - gain * v;
        }
    };

    struct PitchGrainHead
    {
        double phaseA { 0.0 };
        double phaseB { 0.5 };
        void reset() noexcept { phaseA = 0.0; phaseB = 0.5; }
    };

    void processReverbSample(double inL, double inR,
                             int revMode, int colorMode,
                             double decaySec, double preDelayMs, double sizePct,
                             double modRateHz, double modDepthPct,
                             bool freezeOn, double diffusion01,
                             double shimmer01, int shimmerPitchIdx,
                             double& outL, double& outR) noexcept;

    void processEchoSample(double inL, double inR,
                           int echoMode, int colorMode, int echoTimeMode,
                           int echoPitch, int echoPattern,
                           double delayMs, double delayMsR, double feedback01,
                           double spread01, double driveDetune01,
                           double echoHpfHz, double echoLpfHz,
                           bool pingPong, bool echoFreeze,
                           double& outL, double& outR) noexcept;

    void updateReverbFilters(int colorMode, double hpfHz, double lpfHz) noexcept;
    void updateEchoFilters(int colorMode) noexcept;
    void updateEchoToneFilters(int echoMode, double driveDetune01) noexcept;
    void updateEchoFeedbackFilters(double hpfHz, double lpfHz) noexcept;
    void updateDuckSidechainFilters(double hpfHz, double lpfHz) noexcept;
    static double hannWindow(double p) noexcept;

    double sr { 48000.0 };

    // Reverb state
    DelayLine preDelayL, preDelayR;
    DelayLine erLineL, erLineR;
    DelayLine revPitchBufL, revPitchBufR;
    PitchGrainHead revPitchL, revPitchR;
    std::array<AllpassLine, kAllpassStages> apL, apR;
    std::array<DelayLine, kFdnChannels> fdnLines;
    std::array<double, kFdnChannels> fdnLpState {};
    std::array<double, kFdnChannels> fdnHpState {};
    std::array<double, kFdnChannels> fdnLfoPhase {};
    double nonlinEnv { 0.0 };
    double nonlinPeak { 0.0 };
    double nonlinHold { 0.0 };
    double smoothPreDelayMs { 18.0 };
    double revFreezeMix { 0.0 };
    double revFreezeRmsSq { 0.0 };
    double revFreezeTargetRms { 0.0 };
    double revFreezeCaptureTimer { 0.0 };
    bool lastRevFreeze { false };

    nbundle::dsp::Biquad64 revHpfL, revHpfR, revLpfL, revLpfR;
    nbundle::dsp::Biquad64 revColorLowL, revColorLowR, revColorHighL, revColorHighR;
    nbundle::dsp::DcBlocker revDcL, revDcR;

    // Echo state
    std::array<DelayLine, kEchoVoices> echoLines;
    std::array<DelayLine, kEchoVoices> echoPitchBuf;
    std::array<PitchGrainHead, kEchoVoices> echoPitchHead;
    std::array<double, kEchoVoices> echoFeedbackState {};
    std::array<double, kEchoVoices> echoLfoPhase {};
    std::array<AllpassLine, 4> echoSpreadAp;
    std::array<nbundle::dsp::AdaaTanh, kEchoVoices> tapeSat;
    std::array<nbundle::dsp::Biquad64, kEchoVoices> echoToneLp;
    std::array<nbundle::dsp::Biquad64, kEchoVoices> echoToneHp;
    std::array<nbundle::dsp::Biquad64, kEchoVoices> echoFbHpf;
    std::array<nbundle::dsp::Biquad64, kEchoVoices> echoFbLpf;
    std::array<nbundle::dsp::Biquad64, 2> echoColorLow;
    std::array<nbundle::dsp::Biquad64, 2> echoColorHigh;
    nbundle::dsp::DcBlocker echoDcL, echoDcR;

    // Reverse / Pitch / LoFi / Freeze / Time-Fade state
    PitchGrainHead pitchL, pitchR;
    double revHeadPhaseA { 0.0 };
    double revHeadPhaseB { 0.5 };
    std::array<double, kEchoVoices> lofiHold {};
    double lofiCounter { 0.0 };
    double smoothDelayMs { 375.0 };
    double smoothDelayMsR { 375.0 };
    double fadeCurMs { 375.0 };
    double fadeCurMsR { 375.0 };
    double fadeNextMs { 375.0 };
    double fadeNextMsR { 375.0 };
    double fadePos { 1.0 };
    bool fadeActive { false };
    double echoFreezeMix { 0.0 };
    double echoFreezeRmsSq { 0.0 };
    double echoFreezeTargetRms { 0.0 };
    double echoFreezeCaptureTimer { 0.0 };
    bool lastEchoFreeze { false };

    // Global ducking & sample-rate-independent smoothing
    double duckEnv { 0.0 };
    nbundle::dsp::Biquad64 duckScHpfL, duckScHpfR, duckScLpfL, duckScLpfR;
    double smoothMix { 0.42 };
    double smoothWidth { 1.0 };
    double smoothOutGain { 1.0 };
    double smoothRevLvl { 0.75 };
    double smoothEchoLvl { 0.65 };
    double smoothCrossSend { 1.0 };
    double delaySmoothCoeff { 0.0025 };
    double preDelaySmoothCoeff { 0.002 };
    double paramSmoothCoeff { 0.002 };
    double freezeSmoothCoeff { 0.0014 };
    double freezeRmsCoeff { 0.0002 };

    // Cached filter params
    int lastRevColor { -1 };
    double lastRevHpf { -1.0 }, lastRevLpf { -1.0 };
    int lastEchoColor { -1 };
    int lastToneEchoMode { -1 };
    double lastToneDriveDetune { -1.0 };
    double lastEchoHpf { -1.0 }, lastEchoLpf { -1.0 };
    bool echoFbHpfActive { false }, echoFbLpfActive { false };
    double lastDuckHpf { -1.0 }, lastDuckLpf { -1.0 };
    bool duckScHpfActive { false }, duckScLpfActive { false };

    // Metering & history
    std::atomic<float> meterInL { -72.0f }, meterInR { -72.0f };
    std::atomic<float> meterOutL { -72.0f }, meterOutR { -72.0f };
    std::atomic<float> meterDuckGr { 0.0f };
    std::atomic<float> meterRevEnv { 0.0f };
    std::atomic<float> meterEchoEnv { 0.0f };
    std::atomic<float> meterActiveDelayMs { 375.0f };
    std::atomic<bool> meterFrozen { false };
    mutable std::atomic<bool> clearRequested { false };

    std::array<float, kHistorySize> revHistory {};
    std::array<float, kHistorySize> echoHistory {};
    int historyWriteIdx { 0 };
    mutable juce::SpinLock historyLock;
};
} // namespace NVerDel

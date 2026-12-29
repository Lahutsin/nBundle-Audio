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

    // Bidirectional Reverb->Echo Cross-Feedback Matrix (0..0.45) & Wet Tail Swell Bloom (0..800 ms)
    void setReverbToEchoSend(float amt01) noexcept { revToEchoSend.store(std::clamp(amt01, 0.0f, 0.45f), std::memory_order_relaxed); }
    float getReverbToEchoSend() const noexcept { return revToEchoSend.load(std::memory_order_relaxed); }
    void setBloomMs(float ms) noexcept { bloomMs.store(std::clamp(ms, 0.0f, 800.0f), std::memory_order_relaxed); }
    float getBloomMs() const noexcept { return bloomMs.load(std::memory_order_relaxed); }

    struct ColorEqModel
    {
        nbundle::dsp::Biquad64 hpf, lpf, cLow, cHigh;
        double sampleRate { 48000.0 };
        void configure(double srIn, int colorMode, double hpfHz, double lpfHz) noexcept;
        double magnitudeAt(double freqHz) const noexcept;
    };

private:
    struct CachedParams
    {
        const juce::AudioProcessorValueTreeState* boundApvts { nullptr };
        nbundle::dsp::CachedParam power, routing, colorMode;
        nbundle::dsp::CachedParam revMode, revDecay, revPreDelay, revPreSync, revPreSyncDiv;
        nbundle::dsp::CachedParam revSize, revDiffusion, revModRate, revModDepth;
        nbundle::dsp::CachedParam revHpf, revLpf, revShimmer, revShimmerPitch, revLevel, freeze;
        nbundle::dsp::CachedParam echoMode, echoDelay, echoSync, echoSyncDiv, echoSyncDivR;
        nbundle::dsp::CachedParam echoPingPong, echoOffset, echoFeedback, echoSpread;
        nbundle::dsp::CachedParam echoDriveDetune, echoHpf, echoLpf, echoTimeMode;
        nbundle::dsp::CachedParam echoPitch, echoPattern, echoLevel, echoFreeze;
        nbundle::dsp::CachedParam crossSend, mix, killDry, width;
        nbundle::dsp::CachedParam duck, duckTarget, duckRelease, duckHpf, duckLpf, extSc, output;

        void ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept;
    };
    CachedParams cachedParams;

    struct DelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writePos { 0 };
        int validSamples { 0 };

        void allocate(int minSamples)
        {
            int cap = 256;
            while (cap < minSamples + 8)
                cap <<= 1;
            buf.assign(static_cast<size_t>(cap), 0.0);
            mask = cap - 1;
            writePos = 0;
            validSamples = 0;
        }

        void clear() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0);
            writePos = 0;
            validSamples = 0;
        }

        // O(1) audio-thread-safe clear without touching megabytes of memory
        inline void fastClear() noexcept
        {
            validSamples = 0;
        }

        inline void write(double x) noexcept
        {
            buf[static_cast<size_t>(writePos)] = x;
            writePos = (writePos + 1) & mask;
            if (validSamples <= mask)
                ++validSamples;
        }

        inline double sampleAtAge(int age) const noexcept
        {
            if (age < 0 || age >= validSamples)
                return 0.0;
            return buf[static_cast<size_t>((writePos - 1 - age) & mask)];
        }

        inline double readLinear(double delaySamples) const noexcept
        {
            if (validSamples == 0)
                return 0.0;
            const double d = std::clamp(delaySamples, 1.0, static_cast<double>(mask - 3));
            const int i0 = static_cast<int>(d);
            const double frac = d - static_cast<double>(i0);
            const double s0 = sampleAtAge(i0);
            const double s1 = sampleAtAge(i0 + 1);
            return s0 + frac * (s1 - s0);
        }

        inline double readCubic(double delaySamples) const noexcept
        {
            if (validSamples == 0)
                return 0.0;
            const double d = std::clamp(delaySamples, 2.0, static_cast<double>(mask - 4));
            const int i0 = static_cast<int>(d);
            const double t = d - static_cast<double>(i0);

            const double y0 = sampleAtAge(i0 - 1);
            const double y1 = sampleAtAge(i0);
            const double y2 = sampleAtAge(i0 + 1);
            const double y3 = sampleAtAge(i0 + 2);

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

    void fastClearTails() noexcept;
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
    double revHeadPhaseLA { 0.0 };
    double revHeadPhaseRA { 0.0 };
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
    double smoothRevSize { 100.0 };
    double smoothPower { 1.0 };
    double smoothKillDry { 0.0 };
    bool firstBlockAfterReset { true };
    double delaySmoothCoeff { 0.0025 };
    double preDelaySmoothCoeff { 0.002 };
    double paramSmoothCoeff { 0.002 };
    double freezeSmoothCoeff { 0.0014 };
    double freezeRmsCoeff { 0.0002 };
    double nonlinPeakDecayCoeff { 0.9992 };
    double nonlinEnvAtkCoeff { 0.015 };
    double nonlinEnvRelCoeff { 0.0018 };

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

    // Metering & lock-free SPSC history ring buffer (zero SpinLocks on audio thread)
    std::atomic<float> meterInL { -72.0f }, meterInR { -72.0f };
    std::atomic<float> meterOutL { -72.0f }, meterOutR { -72.0f };
    std::atomic<float> meterDuckGr { 0.0f };
    std::atomic<float> meterRevEnv { 0.0f };
    std::atomic<float> meterEchoEnv { 0.0f };
    std::atomic<float> meterActiveDelayMs { 375.0f };
    std::atomic<bool> meterFrozen { false };
    mutable std::atomic<bool> clearRequested { false };

    // Bidirectional Reverb->Echo cross-feedback state & Swell Bloom
    std::atomic<float> revToEchoSend { 0.0f };
    std::atomic<float> bloomMs { 0.0f };
    double prevRevOutL { 0.0 }, prevRevOutR { 0.0 };
    double bloomEnv { 1.0 }, bloomTrigEnv { 0.0 };

    std::array<std::atomic<float>, kHistorySize> revHistory {};
    std::array<std::atomic<float>, kHistorySize> echoHistory {};
    std::atomic<int> historyWriteIdx { 0 };
};
} // namespace NVerDel

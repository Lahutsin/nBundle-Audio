#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NVerb
{
struct MeterSnapshot
{
    float inPeakL      { -72.0f };
    float inPeakR      { -72.0f };
    float outPeakL     { -72.0f };
    float outPeakR     { -72.0f };
    float duckGrDb     { 0.0f };   // positive attenuation in dB (0..24)
    float tailEnergyDb { -72.0f }; // current wet tail RMS in dBFS
};

class Processor
{
public:
    static constexpr int kNumLines         = 8;
    static constexpr int kNumDiff          = 4;
    static constexpr int kNumErTaps        = 6;
    static constexpr int kSpringDispStages = 12;
    static constexpr int kHistorySize      = 128;

    static constexpr double kLowShelfHz  = 250.0;
    static constexpr double kHighShelfHz = 4000.0;

    Processor();

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm = 120.0,
                 const juce::AudioBuffer<float>* sidechain = nullptr);

    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyHistory(std::array<float, kHistorySize>& tailDbOut,
                     std::array<float, kHistorySize>& duckDbOut) const noexcept;

    // Selectable Shimmer Interval (-12..+12 st, default +12 st), Dual-Octave Shimmer & Swell Bloom (0..800 ms)
    void setShimmerPitchSemis(float semis) noexcept { shimmerPitchSemis.store(std::clamp(semis, -12.0f, 12.0f), std::memory_order_relaxed); }
    float getShimmerPitchSemis() const noexcept { return shimmerPitchSemis.load(std::memory_order_relaxed); }
    void setDualOctaveShimmer(bool enable) noexcept { dualOctaveShimmer.store(enable, std::memory_order_relaxed); }
    void setBloomMs(float ms) noexcept { bloomMs.store(std::clamp(ms, 0.0f, 800.0f), std::memory_order_relaxed); }
    float getBloomMs() const noexcept { return bloomMs.load(std::memory_order_relaxed); }

    // Analytical magnitude response (dB) of the Tail EQ (HPF + LPF + Low/High Shelf) + Damping contour for the OLED display
    static float computeTailResponseDb(float freqHz,
                                       float hpfHz,
                                       float lpfHz,
                                       float lowShelfDb,
                                       float highShelfDb,
                                       float dampHz,
                                       float sampleRate) noexcept;

    // Cached biquad set for zero-redesign OLED curve drawing
    struct TailResponseModel
    {
        nbundle::dsp::Biquad64 hp, lp, ls, hs;
        double sr { 48000.0 };
        float dampHz { 6800.0f };

        void configure(float hpfHz, float lpfHz, float lowShelfDb, float highShelfDb, float dampFreqHz, float sampleRate) noexcept;
        float evaluateDb(float freqHz) const noexcept;
    };

private:
    struct DelayLine
    {
        std::vector<float> buf;
        int mask { 0 };
        int writePos { 0 };

        void allocate(int minSamples);
        void clear();
        inline void write(float x) noexcept
        {
            buf[static_cast<size_t>(writePos)] = x;
            writePos = (writePos + 1) & mask;
        }
        float readCubic(float delaySamples) const noexcept;
        float readLinear(float delaySamples) const noexcept;
    };

    struct AllpassStage
    {
        DelayLine delay;
        int delaySamples { 128 };
        void allocate(int maxSamples) { delay.allocate(maxSamples); }
        void clear() { delay.clear(); }
        float process(float x, float g, float delaySamp) noexcept;
    };

    struct FirstOrderAllpass
    {
        float x1 { 0.0f };
        float y1 { 0.0f };
        void clear() noexcept { x1 = 0.0f; y1 = 0.0f; }
        inline float process(float x, float a) noexcept
        {
            const float y = a * x + x1 - a * y1;
            x1 = x;
            y1 = y;
            return y;
        }
    };

    struct ShimmerShifter
    {
        std::vector<float> buf;
        int mask { 0 };
        int writePos { 0 };
        float phase { 0.0f };
        float initialPhase { 0.0f };
        int grainSamples { 2048 };
        float lpState { 0.0f };

        void prepare(double sampleRate, float startPhase = 0.0f);
        void clear();
        float processSample(float x, float lpAlpha, float pitchRatio = 2.0f) noexcept;
    };

    static inline void hadamard8(std::array<float, kNumLines>& v) noexcept;

    double sampleRate { 48000.0 };

    // Pre-delay stereo lines
    std::array<DelayLine, 2> preDelayLines;

    // Early reflections stereo delay lines (tapped with 6 prime-spaced taps per side)
    std::array<DelayLine, 2> erLines;

    // Input allpass diffusers (2 channels x 4 stages)
    std::array<std::array<AllpassStage, kNumDiff>, 2> diffusers;

    struct CachedParams
    {
        const juce::AudioProcessorValueTreeState* boundApvts { nullptr };
        nbundle::dsp::CachedParam power, mode, decay, preDelay, preDelaySync, size, diffusion;
        nbundle::dsp::CachedParam dampFreq, modRate, modDepth, hpfFreq, lpfFreq, lowShelfDb, highShelfDb;
        nbundle::dsp::CachedParam duckAmount, duckRelease, width, mix, freeze, killDry, extSc;
        nbundle::dsp::CachedParam outputGain, erLevel, bassMult, highMult;

        void ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept;
    };
    CachedParams cachedParams;

    // 8-channel FDN
    std::array<DelayLine, kNumLines> fdnLines;
    std::array<AllpassStage, kNumLines> fdnInLoopDiff;
    std::array<float, kNumLines> dampLpState {};
    std::array<float, kNumLines> dampHpState {};
    std::array<float, kNumLines> bassLpState {};
    std::array<float, kNumLines> highLpState {};
    std::array<float, kNumLines> lfoPhase {};
    std::array<float, kNumLines> lfoPhase2 {};
    std::array<float, kNumLines> currentDelaySamples {};
    std::array<float, kNumLines> cachedDecayMid {};
    std::array<float, kNumLines> cachedDecayLow {};
    std::array<float, kNumLines> cachedDecayHigh {};

    // Smooth mode switching state
    int   activeMode     { -1 };
    int   pendingMode    { -1 };
    float modeFadeGain   { 1.0f };
    bool  modeFadingOut  { false };

    // Shimmer (+12 st or custom interval / dual-octave) / Blackhole (detuned drift) pitch shifters
    ShimmerShifter shimmerL;
    ShimmerShifter shimmerR;
    ShimmerShifter shimmerSubL;
    ShimmerShifter shimmerSubR;
    std::atomic<float> shimmerPitchSemis { 12.0f };
    std::atomic<bool>  dualOctaveShimmer { false };
    std::atomic<float> bloomMs { 0.0f };
    float bloomEnv { 1.0f };
    float bloomTriggerEnv { 0.0f };

    // Spring dispersive allpass chain (stereo x 12 stages) + resonant tank peak
    std::array<std::array<FirstOrderAllpass, kSpringDispStages>, 2> springDisp;
    std::array<nbundle::dsp::Biquad64, 2> springTankEq;

    // Non-Linear / Gated reverb envelope state
    int   nonlinHoldCounter  { 0 };
    float nonlinGateGain     { 1.0f };
    float nonlinAdaptivePeak { 0.0f };

    // 64-bit Tail EQ (HPF, LPF, Low Shelf, High Shelf)
    std::array<nbundle::dsp::Biquad64, 2> tailHpf;
    std::array<nbundle::dsp::Biquad64, 2> tailLpf;
    std::array<nbundle::dsp::Biquad64, 2> tailLowShelf;
    std::array<nbundle::dsp::Biquad64, 2> tailHighShelf;
    float lastHpfHz       { -1.0f };
    float lastLpfHz       { -1.0f };
    float lastLowShelfDb  { -999.0f };
    float lastHighShelfDb { -999.0f };

    // Self-ducking envelope follower
    float duckEnv { 0.0f };
    float duckGainSmooth { 1.0f };

    // Smoothed controls
    float smoothPreDelaySamp { 0.0f };
    float smoothSize         { 1.0f };
    float smoothDiff         { 0.78f };
    float smoothErLevel      { 0.5f };
    float smoothMix          { 0.32f };
    float smoothOutputGain   { 1.0f };
    float smoothWidth        { 1.0f };
    float smoothPower        { 1.0f };
    float smoothFreeze       { 0.0f };
    float smoothKillDry      { 0.0f };
    float freezeEnergyEst    { 0.0f };

    // Metering & OLED history
    std::atomic<float> meterInL      { -72.0f };
    std::atomic<float> meterInR      { -72.0f };
    std::atomic<float> meterOutL     { -72.0f };
    std::atomic<float> meterOutR     { -72.0f };
    std::atomic<float> meterDuckGr   { 0.0f };
    std::atomic<float> meterTailDb   { -72.0f };

    std::array<std::atomic<float>, kHistorySize> tailHistory {};
    std::array<std::atomic<float>, kHistorySize> duckHistory {};
    std::atomic<int> historyWriteIdx { 0 };
    int historySampleCounter { 0 };
    int historyStepSamples   { 768 };
    float historyTailSqAccum { 0.0f };
    float historyDuckMax     { 0.0f };
};
} // namespace NVerb

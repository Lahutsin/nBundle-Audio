#pragma once

#include <atomic>
#include <cmath>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NDelay
{
struct MeterSnapshot
{
    float inPeakL          { -60.0f };
    float inPeakR          { -60.0f };
    float outPeakL         { -60.0f };
    float outPeakR         { -60.0f };
    float duckGrDb         { 0.0f };
    float effectiveTimeLMs { 375.0f };
    float effectiveTimeRMs { 375.0f };
    float offsetPct        { 0.0f };
    float feedbackPct      { 42.0f };
    float hpfHz            { 120.0f };
    float lpfHz            { 8500.0f };
    float drivePct         { 18.0f };
    float modDepthPct      { 16.0f };
    float mixPct           { 32.0f };
    float outputDb         { 0.0f };
    float wetLevelL        { 0.0f };
    float wetLevelR        { 0.0f };
    float bpm              { 120.0f };
    int   mode             { params::kModeTape };
    bool  pingPongActive   { false };
    bool  freezeActive     { false };
    bool  syncActive       { false };
    bool  powerActive      { true };
    bool  extScActive      { false };
    bool  killDryActive    { false };
    int   timeMode         { params::kTimeModeRepitch };
    float duckThrDb        { -24.0f };
    float crossFbPct       { 0.0f };
    float diffusionPct     { 0.0f };
    int   tapPattern       { params::kTapPatternSingle };
    int   pitchFb          { params::kPitchFbOff };
    bool  msModeActive     { false };
};

// Power-of-two ring buffer with 4-point Hermite cubic interpolation (click-free modulation & pitch glide).
class FractionalDelayLine
{
public:
    void prepare(double sampleRate, double maxDelaySeconds = 2.65);
    void reset() noexcept;

    inline float read(float delaySamples) const noexcept
    {
        const float clamped = juce::jlimit(2.0f, maxDelaySamples, delaySamples);
        const float readPos = static_cast<float>(writePos) - clamped;
        const float floorPos = std::floor(readPos);
        const float frac = readPos - floorPos;

        const int i1 = static_cast<int>(floorPos) & mask;
        const int i0 = (i1 - 1) & mask;
        const int i2 = (i1 + 1) & mask;
        const int i3 = (i1 + 2) & mask;

        const float y0 = buffer[static_cast<size_t>(i0)];
        const float y1 = buffer[static_cast<size_t>(i1)];
        const float y2 = buffer[static_cast<size_t>(i2)];
        const float y3 = buffer[static_cast<size_t>(i3)];

        // 4-point, 3rd-order Hermite interpolation
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    inline void write(float sample) noexcept
    {
        buffer[static_cast<size_t>(writePos)] = sample;
        writePos = (writePos + 1) & mask;
    }

    float getMaxDelaySamples() const noexcept { return maxDelaySamples; }

private:
    std::vector<float> buffer;
    int mask { 0 };
    int writePos { 0 };
    float maxDelaySamples { 2.0f };
};

// Zero-delay-feedback (TPT) 2-pole State Variable Filter for clean feedback HPF & LPF.
class TptSvf
{
public:
    void reset() noexcept { ic1eq = 0.0f; ic2eq = 0.0f; }

    void setCutoff(float freqHz, float q, double sampleRate) noexcept
    {
        const float safeFreq = juce::jlimit(15.0f, static_cast<float>(sampleRate * 0.45), freqHz);
        g = std::tan(juce::MathConstants<float>::pi * safeFreq / static_cast<float>(sampleRate));
        k = 1.0f / std::max(0.25f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    inline float processLowpass(float v0) noexcept
    {
        const float v3 = v0 - ic2eq;
        const float v1 = a1 * ic1eq + a2 * v3;
        const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0f * v1 - ic1eq;
        ic2eq = 2.0f * v2 - ic2eq;
        return v2;
    }

    inline float processHighpass(float v0) noexcept
    {
        const float v3 = v0 - ic2eq;
        const float v1 = a1 * ic1eq + a2 * v3;
        const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0f * v1 - ic1eq;
        ic2eq = 2.0f * v2 - ic2eq;
        return v0 - k * v1 - v2;
    }

private:
    float g { 0.0f }, k { 1.41421356f };
    float a1 { 1.0f }, a2 { 0.0f }, a3 { 0.0f };
    float ic1eq { 0.0f }, ic2eq { 0.0f };
};

// Cascaded 4-stage Schroeder allpass diffuser for feedback smearing.
class AllpassDiffuser
{
public:
    static constexpr int kStages = 4;

    void prepare(double sampleRate, const std::array<double, kStages>& delayMs)
    {
        for (int s = 0; s < kStages; ++s)
        {
            const int len = std::max(8, static_cast<int>(std::lround(delayMs[static_cast<size_t>(s)] * 0.001 * sampleRate)));
            stages[static_cast<size_t>(s)].buf.assign(static_cast<size_t>(len), 0.0f);
            stages[static_cast<size_t>(s)].idx = 0;
            stages[static_cast<size_t>(s)].len = len;
        }
    }

    void reset() noexcept
    {
        for (auto& st : stages)
        {
            std::fill(st.buf.begin(), st.buf.end(), 0.0f);
            st.idx = 0;
        }
    }

    inline float process(float x, float g) noexcept
    {
        float y = x;
        for (auto& st : stages)
        {
            const float d = st.buf[static_cast<size_t>(st.idx)];
            const float v = y - g * d;
            st.buf[static_cast<size_t>(st.idx)] = v;
            if (++st.idx >= st.len)
                st.idx = 0;
            y = d + g * v;
        }
        return y;
    }

private:
    struct Stage
    {
        std::vector<float> buf;
        int idx { 0 };
        int len { 8 };
    };
    std::array<Stage, kStages> stages;
};

// Dual-Hann granular pitch shifter / micro-detuner for Eventide-style shimmer & detuned feedback.
class GranularPitchShifter
{
public:
    void prepare(double sampleRate)
    {
        grainSize = juce::jlimit(512.0f, 8192.0f, static_cast<float>(std::round(0.032 * sampleRate)));
        const int minSize = static_cast<int>(grainSize) + 64;
        int pow2 = 1024;
        while (pow2 < minSize)
            pow2 <<= 1;
        buffer.assign(static_cast<size_t>(pow2), 0.0f);
        mask = pow2 - 1;
        reset();
    }

    void reset() noexcept
    {
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        writePos = 0;
        phase = 0.0f;
    }

    inline float process(float x, float ratio) noexcept
    {
        buffer[static_cast<size_t>(writePos)] = x;
        writePos = (writePos + 1) & mask;

        const float phaseInc = (1.0f - ratio) / grainSize;
        phase += phaseInc;
        if (phase >= 1.0f)      phase -= std::floor(phase);
        else if (phase < 0.0f)  phase -= std::floor(phase);

        float phaseB = phase + 0.5f;
        if (phaseB >= 1.0f)
            phaseB -= 1.0f;

        const float delayA = 4.0f + phase  * grainSize;
        const float delayB = 4.0f + phaseB * grainSize;

        const float sA = std::sin(juce::MathConstants<float>::pi * phase);
        const float wA = sA * sA;
        const float wB = 1.0f - wA;

        return readHermite(delayA) * wA + readHermite(delayB) * wB;
    }

private:
    inline float readHermite(float delaySamples) const noexcept
    {
        const float readPos  = static_cast<float>(writePos) - delaySamples;
        const float floorPos = std::floor(readPos);
        const float frac     = readPos - floorPos;

        const int i1 = static_cast<int>(floorPos) & mask;
        const int i0 = (i1 - 1) & mask;
        const int i2 = (i1 + 1) & mask;
        const int i3 = (i1 + 2) & mask;

        const float y0 = buffer[static_cast<size_t>(i0)];
        const float y1 = buffer[static_cast<size_t>(i1)];
        const float y2 = buffer[static_cast<size_t>(i2)];
        const float y3 = buffer[static_cast<size_t>(i3)];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    std::vector<float> buffer;
    int   mask      { 0 };
    int   writePos  { 0 };
    float grainSize { 1536.0f };
    float phase     { 0.0f };
};

class Processor
{
public:
    Processor() = default;

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm = 120.0,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr);

    MeterSnapshot getMeterSnapshot() const noexcept;

private:
    static float toDb(float linear) noexcept;
    static float safetySoftLimit(float x) noexcept;

    double sampleRate { 48000.0 };
    bool prepared { false };

    FractionalDelayLine delayL;
    FractionalDelayLine delayR;

    // Feedback tone filters
    TptSvf hpfL, hpfR;
    TptSvf lpfL, lpfR;
    // Mode-specific color filters (Tape head / BBD clock rolloff)
    TptSvf modeLpfL, modeLpfR;

    nbundle::dsp::AdaaTanh satL, satR;
    nbundle::dsp::DcBlocker dcL, dcR;
    AllpassDiffuser diffL, diffR;
    GranularPitchShifter pitchL, pitchR;

    // Dual-tap crossfade state for pitch-free FADE time-change mode
    struct FadeTapState
    {
        double tapA { 18000.0 };
        double tapB { 18000.0 };
        float  fadePos { 0.0f };
        bool   active { false };

        void reset(double samples) noexcept
        {
            tapA = samples;
            tapB = samples;
            fadePos = 0.0f;
            active = false;
        }
    };
    FadeTapState fadeL, fadeR;

    // Smoothers
    double smoothDelaySamplesL { 18000.0 };
    double smoothDelaySamplesR { 18000.0 };
    float smoothFeedback      { 0.42f };
    float smoothCrossFb       { 0.0f };
    float smoothDrive         { 0.18f };
    float smoothDiffusion     { 0.0f };
    float smoothModDepthMs    { 1.0f };
    float smoothMix           { 0.32f };
    float smoothWidth         { 1.0f };
    float smoothOutputGain    { 1.0f };
    float smoothPower         { 1.0f };
    float smoothFreeze        { 0.0f };
    float smoothKillDry       { 0.0f };
    float smoothMsMode        { 0.0f };
    float smoothPitchMix      { 0.0f };

    // Clean Freeze RMS stabilization state
    float freezeRmsSq     { 0.0f };
    float freezeTargetRms { 0.25f };
    float freezeStabGain  { 1.0f };

    // LFO & Tape wow/flutter
    double lfoPhase     { 0.0 };
    double flutterPhase { 0.0 };
    double wowPhase     { 0.0 };

    // Ducking envelope
    float duckEnv        { 0.0f };
    float duckGainSmooth { 1.0f };

    // Meter atomics
    std::atomic<float> mInPeakL     { -60.0f };
    std::atomic<float> mInPeakR     { -60.0f };
    std::atomic<float> mOutPeakL    { -60.0f };
    std::atomic<float> mOutPeakR    { -60.0f };
    std::atomic<float> mDuckGrDb    { 0.0f };
    std::atomic<float> mEffTimeLMs  { 375.0f };
    std::atomic<float> mEffTimeRMs  { 375.0f };
    std::atomic<float> mOffsetPct   { 0.0f };
    std::atomic<float> mFeedbackPct { 42.0f };
    std::atomic<float> mHpfHz       { 120.0f };
    std::atomic<float> mLpfHz       { 8500.0f };
    std::atomic<float> mDrivePct    { 18.0f };
    std::atomic<float> mModDepthPct { 16.0f };
    std::atomic<float> mMixPct      { 32.0f };
    std::atomic<float> mOutputDb    { 0.0f };
    std::atomic<float> mWetLevelL   { 0.0f };
    std::atomic<float> mWetLevelR   { 0.0f };
    std::atomic<float> mBpm         { 120.0f };
    std::atomic<int>   mMode        { params::kModeTape };
    std::atomic<bool>  mPingPong    { false };
    std::atomic<bool>  mFreeze      { false };
    std::atomic<bool>  mSync        { false };
    std::atomic<bool>  mPower       { true };
    std::atomic<bool>  mExtSc       { false };
    std::atomic<bool>  mKillDry     { false };
    std::atomic<int>   mTimeMode    { params::kTimeModeRepitch };
    std::atomic<float> mDuckThrDb   { -24.0f };
    std::atomic<float> mCrossFbPct  { 0.0f };
    std::atomic<float> mDiffPct     { 0.0f };
    std::atomic<int>   mTapPattern  { params::kTapPatternSingle };
    std::atomic<int>   mPitchFb     { params::kPitchFbOff };
    std::atomic<bool>  mMsMode      { false };
};
} // namespace NDelay

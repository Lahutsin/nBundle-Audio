#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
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
    float feedbackRPct     { 42.0f };
    float hpfHz            { 120.0f };
    float lpfHz            { 8500.0f };
    float filterQ          { 0.71f };
    float tapWarpPct       { 0.0f };
    float envToLpfPct      { 0.0f };
    bool  liveRevActive    { false };
    int   sendShape        { params::kSendFull };
    bool  throwModeActive  { false };
    bool  throwHoldActive  { false };
    bool  brakeActive      { false };
    float drivePct         { 18.0f };
    float modDepthPct      { 16.0f };
    float mixPct           { 32.0f };
    float outputDb         { 0.0f };
    float wetLevelL        { 0.0f };
    float wetLevelR        { 0.0f };
    float bpm              { 120.0f };
    int   mode             { params::kModeTape };
    int   routingAlgo      { params::kAlgoParallel };
    int   multiplyIdx      { params::kMult1X };
    float delayAdjust      { 1.0f };
    bool  primeActive      { false };
    bool  pingPongActive   { false };
    bool  freezeActive     { false };
    bool  syncActive       { false };
    bool  powerActive      { true };
    bool  extScActive      { false };
    int   extScMode        { params::kExtScDuck };
    bool  killDryActive    { false };
    int   timeMode         { params::kTimeModeRepitch };
    float duckThrDb        { -24.0f };
    float crossFbPct       { 0.0f };
    float diffusionPct     { 0.0f };
    int   tapPattern       { params::kTapPatternSingle };
    int   pitchFb          { params::kPitchFbOff };
    bool  msModeActive     { false };
    int   modShape         { params::kModSine };
    bool  modSyncActive    { false };
    bool  cleanFirstTap    { false };
    int   phaseInv         { params::kPhaseNorm };
    bool  muteLActive      { false };
    bool  muteRActive      { false };
    bool  runawayRisk      { false };

    // Looper / Sampler telemetry
    bool  loopCaptured     { false };
    bool  loopMuted        { false };
    bool  loopReversed     { false };
    bool  trigPlaying      { false };
    bool  trigArmed        { false };
    float loopPlayheadNorm { 0.0f };
    float loopLengthMs     { 0.0f };
    float loopPitchSt      { 0.0f };
    float loopTrimStart    { 0.0f };
    float loopTrimEnd      { 1.0f };
};

// Power-of-two ring buffer with 4-point Hermite cubic interpolation (click-free modulation & pitch glide).
class FractionalDelayLine
{
public:
    void prepare(double sampleRate, double maxDelaySeconds = 16.5);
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

    // Copy the most recent `numSamples` from ring buffer in chronological order into `dst`.
    void copyRecent(float* dst, int numSamples) const noexcept
    {
        if (buffer.empty() || numSamples <= 0)
            return;
        const int n = std::min(numSamples, static_cast<int>(buffer.size()) - 4);
        int start = (writePos - n) & mask;
        for (int i = 0; i < n; ++i)
            dst[i] = buffer[static_cast<size_t>((start + i) & mask)];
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

// Dual-Hann granular pitch shifter / micro-detuner for octave shimmer & detuned feedback.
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

// 12-pole allpass Hilbert pair for clean Bode-style frequency shifting in the feedback loop.
class HilbertFreqShifter
{
public:
    void prepare(double sr) noexcept
    {
        sampleRate = std::max(8000.0, sr);
        reset();
    }

    void reset() noexcept
    {
        for (auto& s : stA) s = {};
        for (auto& s : stB) s = {};
        oscPhase = 0.0;
        prevB = 0.0f;
    }

    inline float process(float x, float shiftHz) noexcept
    {
        // Classic 4+4 pole Hilbert allpass coefficients (accurate 90 deg phase split 20 Hz - 18 kHz)
        static constexpr std::array<float, 4> cA { 0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f };
        static constexpr std::array<float, 4> cB { 0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f };

        float a = x;
        for (size_t i = 0; i < 4; ++i)
            a = stA[i].process(a, cA[i]);

        float b = x;
        for (size_t i = 0; i < 4; ++i)
            b = stB[i].process(b, cB[i]);

        const float bDelayed = prevB;
        prevB = b;

        const float cs = static_cast<float>(std::cos(oscPhase));
        const float sn = static_cast<float>(std::sin(oscPhase));
        oscPhase += nbundle::dsp::kTwoPi * static_cast<double>(shiftHz) / sampleRate;
        if (oscPhase >= nbundle::dsp::kTwoPi)  oscPhase -= nbundle::dsp::kTwoPi;
        else if (oscPhase < 0.0)               oscPhase += nbundle::dsp::kTwoPi;

        return a * cs - bDelayed * sn;
    }

private:
    struct Ap2
    {
        float x1 { 0.0f }, x2 { 0.0f }, y1 { 0.0f }, y2 { 0.0f };
        inline float process(float x, float a) noexcept
        {
            const float y = a * a * (x - y2) + x2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };
    std::array<Ap2, 4> stA {}, stB {};
    float prevB { 0.0f };
    double sampleRate { 48000.0 };
    double oscPhase { 0.0 };
};

// Dual-head Hann-windowed live reverse reader operating over a FractionalDelayLine.
struct LiveReverseHead
{
    double phase { 0.0 };
    void reset() noexcept { phase = 0.0; }

    inline float read(const FractionalDelayLine& dl, float windowSamples, float maxDelaySmp, float modSmp) noexcept
    {
        const float win = juce::jlimit(64.0f, std::max(64.0f, maxDelaySmp * 0.48f), windowSamples);
        phase += 1.0 / static_cast<double>(win);
        if (phase >= 1.0)
            phase -= std::floor(phase);

        double phaseB = phase + 0.5;
        if (phaseB >= 1.0)
            phaseB -= 1.0;

        // Reading backward from writePos means delay grows at 2x speed (2 * phase * win)
        const float dA = juce::jlimit(2.0f, maxDelaySmp, 4.0f + static_cast<float>(phase  * 2.0) * win + modSmp);
        const float dB = juce::jlimit(2.0f, maxDelaySmp, 4.0f + static_cast<float>(phaseB * 2.0) * win + modSmp);

        const float sA = std::sin(juce::MathConstants<float>::pi * static_cast<float>(phase));
        const float wA = sA * sA;
        const float wB = 1.0f - wA;
        return dl.read(dA) * wA + dl.read(dB) * wB;
    }
};

struct TransportInfo
{
    double bpm          { 120.0 };
    double ppqPosition  { 0.0 };
    bool   isPlaying    { false };
};

class Processor
{
public:
    static constexpr int kWaveformBins = 96;

    Processor() = default;

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm = 120.0,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr,
                 const TransportInfo* transport = nullptr);

    MeterSnapshot getMeterSnapshot() const noexcept;

    // One-shot TRIG pad & WAV Loop I/O (thread-safe)
    void triggerPad() noexcept;
    void copyLoopWaveform(std::array<float, kWaveformBins>& dst) const noexcept;
    bool exportLoopToBuffer(juce::AudioBuffer<float>& outBuf, double& outSampleRate,
                            bool trimmedOnly, float trimStartNorm, float trimEndNorm) const;
    bool importLoopFromBuffer(const juce::AudioBuffer<float>& inBuf, double inSampleRate);

    // Zero-crossing snap helper for UI Trim handles
    float snapTrimToZeroCrossing(float normPos) const noexcept;

private:
    static float toDb(float linear) noexcept;
    static float safetySoftLimit(float x) noexcept;
    static float evalVcoShape(double phaseRad, int shape) noexcept;

    void captureLoopFromDelay(int lengthSamples, int multIdxAtCapture) noexcept;
    void rebuildWaveformSummary() noexcept;
    float readLoopHermite(const std::vector<float>& buf, int len, double pos) const noexcept;

    double sampleRate { 48000.0 };
    bool prepared { false };

    FractionalDelayLine delayL;
    FractionalDelayLine delayR;

    // Feedback tone filters
    TptSvf hpfL, hpfR;
    TptSvf lpfL, lpfR;
    // Mode-specific color filters (Tape head / BBD clock rolloff)
    TptSvf modeLpfL, modeLpfR;
    // Multiply clock bandwidth anti-alias filters
    TptSvf multLpfL, multLpfR;

    nbundle::dsp::AdaaTanh satL, satR;
    nbundle::dsp::DcBlocker dcL, dcR;
    AllpassDiffuser diffL, diffR;
    GranularPitchShifter pitchL, pitchR;
    HilbertFreqShifter freqShiftL, freqShiftR;
    LiveReverseHead revHeadL, revHeadR;

    // Transient / Sustain input splitter envelopes
    float transFastEnv { 0.0f };
    float transSlowEnv { 0.0f };
    float lpfEnvFollow { 0.0f };

    // Tape Brake varispeed state
    float smoothBrakeSpeed { 1.0f };
    double brakeAccumDelay { 0.0 };
    float smoothThrowGate  { 1.0f };
    float smoothLiveRev    { 0.0f };

    // Clock-rate sample-and-hold decimation state for 2X/4X/8X lo-fi multiply
    float shHoldL { 0.0f }, shHoldR { 0.0f };
    int   shCounter { 0 };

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
    float smoothFeedbackL     { 0.42f };
    float smoothFeedbackR     { 0.42f };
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
    float smoothDelayAdjust   { 1.0f };
    float smoothMuteL         { 1.0f };
    float smoothMuteR         { 1.0f };
    float smoothLoopPitchSt   { 0.0f };
    float smoothTrigGain      { 1.0f };

    // Clean Freeze RMS stabilization state (used when standard freeze with no varispeed/trim edits)
    float freezeRmsSq     { 0.0f };
    float freezeTargetRms { 0.25f };
    float freezeStabGain  { 1.0f };

    // Looper & One-Shot Sampler memory
    mutable std::mutex loopMutex;
    std::vector<float> loopBufL;
    std::vector<float> loopBufR;
    int   loopLenSamples      { 0 };
    int   loopCaptureMultIdx  { 0 };
    bool  loopHasAudio        { false };
    bool  prevFreezeEff       { false };
    bool  prevLoopMuteEff     { false };
    bool  pendingFreezeState  { false };
    bool  pendingMuteState    { false };
    double loopPlayPos        { 0.0 };
    int    loopOverdubWrite   { 0 };
    float  loopFadeEnv        { 0.0f };

    // One-shot TRIG pad playback state
    std::atomic<bool> trigRequested { false };
    bool   trigArmedState { false };
    bool   trigActive     { false };
    double trigPlayPos    { 0.0 };
    float  trigFadeEnv    { 0.0f };

    // Cached waveform summary for OLED
    std::array<float, kWaveformBins> waveformBins {};

    // LFO / VCO & Tape wow/flutter
    double lfoPhase     { 0.0 };
    double flutterPhase { 0.0 };
    double wowPhase     { 0.0 };

    // Ducking envelope
    float duckEnv        { 0.0f };
    float duckGainSmooth { 1.0f };

    // Bypass Keep-Running transition tracking
    bool prevPowerOn { true };

    // Meter atomics
    std::atomic<float> mInPeakL       { -60.0f };
    std::atomic<float> mInPeakR       { -60.0f };
    std::atomic<float> mOutPeakL      { -60.0f };
    std::atomic<float> mOutPeakR      { -60.0f };
    std::atomic<float> mDuckGrDb      { 0.0f };
    std::atomic<float> mEffTimeLMs    { 375.0f };
    std::atomic<float> mEffTimeRMs    { 375.0f };
    std::atomic<float> mOffsetPct     { 0.0f };
    std::atomic<float> mFeedbackPct   { 42.0f };
    std::atomic<float> mFeedbackRPct  { 42.0f };
    std::atomic<float> mHpfHz         { 120.0f };
    std::atomic<float> mLpfHz         { 8500.0f };
    std::atomic<float> mFilterQ       { 0.71f };
    std::atomic<float> mTapWarpPct    { 0.0f };
    std::atomic<float> mEnvToLpfPct   { 0.0f };
    std::atomic<bool>  mLiveRev       { false };
    std::atomic<int>   mSendShape     { params::kSendFull };
    std::atomic<bool>  mThrowMode     { false };
    std::atomic<bool>  mThrowHold     { false };
    std::atomic<bool>  mBrake         { false };
    std::atomic<float> mDrivePct      { 18.0f };
    std::atomic<float> mModDepthPct   { 16.0f };
    std::atomic<float> mMixPct        { 32.0f };
    std::atomic<float> mOutputDb      { 0.0f };
    std::atomic<float> mWetLevelL     { 0.0f };
    std::atomic<float> mWetLevelR     { 0.0f };
    std::atomic<float> mBpm           { 120.0f };
    std::atomic<int>   mMode          { params::kModeTape };
    std::atomic<int>   mRoutingAlgo   { params::kAlgoParallel };
    std::atomic<int>   mMultiplyIdx   { params::kMult1X };
    std::atomic<float> mDelayAdjust   { 1.0f };
    std::atomic<bool>  mPrimeActive   { false };
    std::atomic<bool>  mPingPong      { false };
    std::atomic<bool>  mFreeze        { false };
    std::atomic<bool>  mSync          { false };
    std::atomic<bool>  mPower         { true };
    std::atomic<bool>  mExtSc         { false };
    std::atomic<int>   mExtScMode     { params::kExtScDuck };
    std::atomic<bool>  mKillDry       { false };
    std::atomic<int>   mTimeMode      { params::kTimeModeRepitch };
    std::atomic<float> mDuckThrDb     { -24.0f };
    std::atomic<float> mCrossFbPct    { 0.0f };
    std::atomic<float> mDiffPct       { 0.0f };
    std::atomic<int>   mTapPattern    { params::kTapPatternSingle };
    std::atomic<int>   mPitchFb       { params::kPitchFbOff };
    std::atomic<bool>  mMsMode        { false };
    std::atomic<int>   mModShape      { params::kModSine };
    std::atomic<bool>  mModSync       { false };
    std::atomic<bool>  mCleanFirstTap { false };
    std::atomic<int>   mPhaseInv      { params::kPhaseNorm };
    std::atomic<bool>  mMuteL         { false };
    std::atomic<bool>  mMuteR         { false };
    std::atomic<bool>  mRunawayRisk   { false };

    std::atomic<bool>  mLoopCaptured  { false };
    std::atomic<bool>  mLoopMuted     { false };
    std::atomic<bool>  mLoopReversed  { false };
    std::atomic<bool>  mTrigPlaying   { false };
    std::atomic<bool>  mTrigArmed     { false };
    std::atomic<float> mLoopPlayNorm  { 0.0f };
    std::atomic<float> mLoopLenMs     { 0.0f };
    std::atomic<float> mLoopPitchSt   { 0.0f };
    std::atomic<float> mLoopTrimStart { 0.0f };
    std::atomic<float> mLoopTrimEnd   { 1.0f };
};
} // namespace NDelay

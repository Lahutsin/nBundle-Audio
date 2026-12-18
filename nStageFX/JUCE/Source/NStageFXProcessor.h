#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NStageFX
{
struct MeterSnapshot
{
    float inDbL   { -60.0f };
    float inDbR   { -60.0f };
    float outDbL  { -60.0f };
    float outDbR  { -60.0f };
    float fxActivity { 0.0f };
    float duckGrDb   { 0.0f };
    float bandLevelLow  { 0.0f };
    float bandLevelMid  { 0.0f };
    float bandLevelHigh { 0.0f };
    float beatPhase     { 0.0f };
    int   overdubStep   { 0 };
    int   overdubCount  { 0 };
    bool  exitActive    { false };
    float exitProgress  { 0.0f };
    bool  rampActive    { false };
    float rampProgress  { 0.0f };
    bool  freezeActive  { false };
    bool  padTriggered  { false };
    int   activePadDiv  { 2 };
    double effectiveBpm { 128.0 };
};

class Processor
{
public:
    static constexpr int kWaveHistorySize = 128;
    static constexpr int kOverdubSteps = 32; // 1 bar @ 1/32 resolution

    Processor() = default;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    void process(juce::AudioBuffer<float>& buffer,
                 juce::MidiBuffer& midi,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm,
                 bool hostPlaying,
                 double hostPpq,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr);

    // Custom sample management (called from message thread)
    bool loadCustomSample(int slotIndex, const juce::AudioBuffer<float>& sampleData, double fileSampleRate, const juce::String& name);
    void clearCustomSample(int slotIndex);
    juce::String getSlotSampleName(int slotIndex) const;
    bool hasCustomSample(int slotIndex) const;

    // Overdub management
    void clearOverdub();

    // Handshakes for UI/Processor thread
    bool consumePendingAutoReset() noexcept { return pendingAutoReset.exchange(false, std::memory_order_acq_rel); }
    bool consumePendingRampComplete() noexcept { return pendingRampComplete.exchange(false, std::memory_order_acq_rel); }
    int  consumePendingMidiSnapshot() noexcept { return pendingMidiSnapshot.exchange(-1, std::memory_order_acq_rel); }
    bool consumePendingMidiFreezeToggle() noexcept { return pendingMidiFreezeToggle.exchange(false, std::memory_order_acq_rel); }

    // Clear all tails/buffers immediately
    void panicClear();

    MeterSnapshot getMeters() const noexcept;
    void copyWaveHistory(std::array<float, kWaveHistorySize>& dstDry,
                         std::array<float, kWaveHistorySize>& dstWet) const noexcept;
    void copyOverdubMask(std::array<uint8_t, kOverdubSteps>& dst) const noexcept;

private:
    struct OnePoleSmoother
    {
        double value { 0.0 };
        double coeff { 0.0 };

        void prepare(double sampleRate, double timeMs, double initVal = 0.0) noexcept
        {
            const double tau = std::max(0.0005, timeMs * 0.001);
            coeff = std::exp(-1.0 / (tau * std::max(8000.0, sampleRate)));
            value = initVal;
        }

        inline double next(double target) noexcept
        {
            value = target + coeff * (value - target);
            return value;
        }
    };

    struct StereoSampleBank
    {
        std::vector<float> left;
        std::vector<float> right;
        juce::String name;
        bool isCustom { false };
    };

    struct PadVoice
    {
        bool active { false };
        int slot { 0 };
        double readPos { 0.0 };
        double step { 1.0 };
        bool reverse { false };
        float gain { 1.0f };
        int ageSamples { 0 };
        float decayCoeff { 1.0f };
        float envGain { 1.0f };
    };

    struct OverdubStepData
    {
        bool active { false };
        int slot { 0 };
        float pitchSt { 0.0f };
        bool reverse { false };
    };

    // Dual-head Hann-windowed granular pitch shifter for Spiral & Reverb Up/Down
    struct GranularPitchShifter
    {
        static constexpr int kBufSize = 4096;
        static constexpr int kBufMask = kBufSize - 1;
        std::array<float, kBufSize> bufL {}, bufR {};
        int writeIdx { 0 };
        double phase { 0.0 };

        void reset() noexcept
        {
            bufL.fill(0.0f);
            bufR.fill(0.0f);
            writeIdx = 0;
            phase = 0.0;
        }

        void process(float inL, float inR, float semitones, float& outL, float& outR) noexcept
        {
            bufL[static_cast<size_t>(writeIdx)] = inL;
            bufR[static_cast<size_t>(writeIdx)] = inR;

            const double ratio = std::pow(2.0, static_cast<double>(semitones) / 12.0);
            const double windowLen = 1024.0;
            const double delta = (1.0 - ratio) / windowLen;
            phase += delta;
            phase -= std::floor(phase);

            auto readTap = [&](double ph, float& tapL, float& tapR) noexcept
            {
                const double delay = 16.0 + ph * windowLen;
                double rpos = static_cast<double>(writeIdx) - delay;
                while (rpos < 0.0) rpos += static_cast<double>(kBufSize);
                const int i0 = static_cast<int>(rpos) & kBufMask;
                const int i1 = (i0 + 1) & kBufMask;
                const float frac = static_cast<float>(rpos - std::floor(rpos));
                tapL = bufL[static_cast<size_t>(i0)] + frac * (bufL[static_cast<size_t>(i1)] - bufL[static_cast<size_t>(i0)]);
                tapR = bufR[static_cast<size_t>(i0)] + frac * (bufR[static_cast<size_t>(i1)] - bufR[static_cast<size_t>(i0)]);
            };

            const double ph1 = phase;
            const double ph2 = phase + 0.5 - std::floor(phase + 0.5);
            const float w1 = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi * ph1));
            const float w2 = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi * ph2));

            float l1 = 0.0f, r1 = 0.0f, l2 = 0.0f, r2 = 0.0f;
            readTap(ph1, l1, r1);
            readTap(ph2, l2, r2);

            outL = l1 * w1 + l2 * w2;
            outR = r1 * w1 + r2 * w2;

            writeIdx = (writeIdx + 1) & kBufMask;
        }
    };

    // 4-Line Hadamard FDN Reverb for Reverb Up / Reverb Down + Freeze
    struct SimpleFdnReverb
    {
        static constexpr int kNumLines = 4;
        static constexpr std::array<int, kNumLines> kBaseDelays { 1487, 1933, 2411, 2953 };
        std::array<std::vector<float>, kNumLines> lines;
        std::array<int, kNumLines> idx {};
        std::array<float, kNumLines> lpState {};

        void prepare(double sr)
        {
            const double scale = std::clamp(sr / 48000.0, 0.5, 4.0);
            for (int i = 0; i < kNumLines; ++i)
            {
                const int len = std::max(256, static_cast<int>(std::round(kBaseDelays[static_cast<size_t>(i)] * scale)));
                lines[static_cast<size_t>(i)].assign(static_cast<size_t>(len), 0.0f);
                idx[static_cast<size_t>(i)] = 0;
                lpState[static_cast<size_t>(i)] = 0.0f;
            }
        }

        void reset() noexcept
        {
            for (int i = 0; i < kNumLines; ++i)
            {
                std::fill(lines[static_cast<size_t>(i)].begin(), lines[static_cast<size_t>(i)].end(), 0.0f);
                idx[static_cast<size_t>(i)] = 0;
                lpState[static_cast<size_t>(i)] = 0.0f;
            }
        }

        void process(float inL, float inR, float feedback, float damp, bool freeze, float& outL, float& outR) noexcept
        {
            float r[kNumLines];
            const float effDamp = freeze ? 0.02f : damp;
            const float effFb   = freeze ? 0.996f : feedback;
            const float inScale = freeze ? 0.0f : 0.65f;

            for (int i = 0; i < kNumLines; ++i)
            {
                auto& line = lines[static_cast<size_t>(i)];
                if (line.empty()) { r[i] = 0.0f; continue; }
                const float raw = line[static_cast<size_t>(idx[static_cast<size_t>(i)])];
                lpState[static_cast<size_t>(i)] += (1.0f - effDamp) * (raw - lpState[static_cast<size_t>(i)]);
                r[i] = lpState[static_cast<size_t>(i)];
            }

            const float h0 = 0.5f * (r[0] + r[1] + r[2] + r[3]);
            const float h1 = 0.5f * (r[0] - r[1] + r[2] - r[3]);
            const float h2 = 0.5f * (r[0] + r[1] - r[2] - r[3]);
            const float h3 = 0.5f * (r[0] - r[1] - r[2] + r[3]);

            const float inputs[kNumLines] = { inL, inR, inL * 0.7f - inR * 0.3f, inR * 0.7f - inL * 0.3f };
            const float mixed[kNumLines]  = { h0, h1, h2, h3 };

            for (int i = 0; i < kNumLines; ++i)
            {
                auto& line = lines[static_cast<size_t>(i)];
                if (line.empty()) continue;
                const float fb = std::tanh(inputs[i] * inScale + mixed[i] * effFb);
                line[static_cast<size_t>(idx[static_cast<size_t>(i)])] = fb;
                idx[static_cast<size_t>(i)] = (idx[static_cast<size_t>(i)] + 1) % static_cast<int>(line.size());
            }

            outL = 0.5f * (r[0] + r[2]);
            outR = 0.5f * (r[1] + r[3]);
        }
    };

    // Per-band beat roll buffer
    struct BandRollBuffer
    {
        std::vector<float> bufL, bufR;
        int writeIdx { 0 };
        bool rolling { false };
        int rollStart { 0 };
        int rollPos { 0 };
        int rollLen { 4096 };
        float env { 0.0f };

        void prepare(int maxSamples)
        {
            bufL.assign(static_cast<size_t>(maxSamples), 0.0f);
            bufR.assign(static_cast<size_t>(maxSamples), 0.0f);
            reset();
        }

        void reset() noexcept
        {
            std::fill(bufL.begin(), bufL.end(), 0.0f);
            std::fill(bufR.begin(), bufR.end(), 0.0f);
            writeIdx = 0;
            rolling = false;
            rollStart = 0;
            rollPos = 0;
            env = 0.0f;
        }
    };

    void synthesizeFactoryDrums(double sr);
    void triggerPadVoice(int slot, float pitchSt, bool reverse, float gain, float decayNorm);
    float nextNoiseSample() noexcept;

    double sr { 48000.0 };
    int maxDelaySamples { 192000 };

    // Clock / Beat tracking
    double internalBeatPhase { 0.0 };
    double lastPadTriggerBeat { -100.0 };
    int lastOverdubStep { -1 };

    // Auto-Build Ramp state
    bool rampRunning { false };
    bool rampWasTriggered { false };
    double rampElapsedBeats { 0.0 };

    // Built-in & Custom Pad Sample Banks (slots 0..3)
    mutable juce::SpinLock sampleLock;
    std::array<StereoSampleBank, 4> factoryBanks;
    std::array<StereoSampleBank, 4> customBanks;
    static constexpr int kMaxPadVoices = 8;
    std::array<PadVoice, kMaxPadVoices> padVoices;
    nbundle::dsp::Biquad64 padToneFiltL, padToneFiltR;

    // Input Roll buffer (Slot 4)
    std::vector<float> inRollL, inRollR;
    int inRollWriteIdx { 0 };
    bool inRollActive { false };
    double inRollStart { 0.0 };
    double inRollPos { 0.0 };

    // Overdub 32-step pattern
    std::array<OverdubStepData, kOverdubSteps> overdubPattern {};
    std::atomic<bool> clearOverdubFlag { false };
    std::atomic<bool> panicClearFlag { false };
    std::atomic<bool> pendingAutoReset { false };
    std::atomic<bool> pendingRampComplete { false };
    std::atomic<int>  pendingMidiSnapshot { -1 };
    std::atomic<bool> pendingMidiFreezeToggle { false };

    // MIDI live state
    bool midiPadHeld { false };
    int midiPadSlot { 0 };
    bool midiChromaticHeld { false };
    float midiChromaticOffsetSt { 0.0f };
    bool midiExitHeld { false };
    bool midiRampTriggerPulse { false };

    // 3-Band LR4 Crossover Filters
    nbundle::dsp::Biquad64 xoLow1L, xoLow2L, xoLow1R, xoLow2R;
    nbundle::dsp::Biquad64 xoHigh1L, xoHigh2L, xoHigh1R, xoHigh2R;
    nbundle::dsp::Biquad64 xoMidHp1L, xoMidHp2L, xoMidHp1R, xoMidHp2R;
    nbundle::dsp::Biquad64 xoMidLp1L, xoMidLp2L, xoMidLp1R, xoMidLp2R;
    std::array<BandRollBuffer, 3> bandBuffers;
    std::array<float, 3> bandChopSmooth { 1.0f, 1.0f, 1.0f };
    std::array<float, 3> bandGateSmooth { 1.0f, 1.0f, 1.0f };

    // Macro FX DSP state
    std::vector<float> macroDelayL, macroDelayR;
    int macroDelayWriteIdx { 0 };
    double macroDelayReadSmooth { 12000.0 };
    GranularPitchShifter macroPitchShifter;
    SimpleFdnReverb macroReverb;
    nbundle::dsp::Biquad64 macroFilterL, macroFilterR;
    nbundle::dsp::Biquad64 macroNoiseFiltL, macroNoiseFiltR;
    uint32_t rngState { 0x12345678u };
    float crushHoldL { 0.0f }, crushHoldR { 0.0f };
    double crushPhase { 0.0 };

    // FX Ducking & Mono Sub state
    float duckEnv { 0.0f };
    nbundle::dsp::Biquad64 monoSubSideHpf1, monoSubSideHpf2;

    // Exit FX DSP state
    std::vector<float> exitBufL, exitBufR;
    int exitWriteIdx { 0 };
    std::vector<float> exitEchoL, exitEchoR;
    int exitEchoWriteIdx { 0 };
    bool exitWasActive { false };
    double exitReadPos { 0.0 };
    double exitProgress { 0.0 };
    float exitCrossfade { 0.0f };

    // Parameter smoothers
    OnePoleSmoother smInGain, smOutGain, smMix;
    OnePoleSmoother smMacroAmt, smMacroSub1, smMacroSub2;
    OnePoleSmoother smBandLow, smBandMid, smBandHigh, smBandSub;
    OnePoleSmoother smPadLevel, smFxDuck, smBuildWidth;

    // Metering & visual history
    std::atomic<float> meterInDbL { -60.0f }, meterInDbR { -60.0f };
    std::atomic<float> meterOutDbL { -60.0f }, meterOutDbR { -60.0f };
    std::atomic<float> meterFxActivity { 0.0f };
    std::atomic<float> meterDuckGrDb { 0.0f };
    std::atomic<float> meterBandLow { 0.0f }, meterBandMid { 0.0f }, meterBandHigh { 0.0f };
    std::atomic<float> meterBeatPhase { 0.0f };
    std::atomic<int>   meterOverdubStep { 0 };
    std::atomic<int>   meterOverdubCount { 0 };
    std::atomic<bool>  meterExitActive { false };
    std::atomic<float> meterExitProgress { 0.0f };
    std::atomic<bool>  meterRampActive { false };
    std::atomic<float> meterRampProgress { 0.0f };
    std::atomic<bool>  meterFreezeActive { false };
    std::atomic<bool>  meterPadTriggered { false };
    std::atomic<int>   meterActivePadDiv { 2 };
    std::atomic<double> meterEffectiveBpm { 128.0 };

    std::array<std::atomic<float>, kWaveHistorySize> waveDry {};
    std::array<std::atomic<float>, kWaveHistorySize> waveWet {};
    std::atomic<int> waveWritePos { 0 };
    int waveDecimCounter { 0 };
    float waveAccDry { 0.0f }, waveAccWet { 0.0f };
    std::array<std::atomic<uint8_t>, kOverdubSteps> overdubMaskAtomic {};
};
} // namespace NStageFX

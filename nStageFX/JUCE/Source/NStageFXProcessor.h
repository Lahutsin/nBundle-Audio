#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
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

    struct OverdubStepData
    {
        bool active { false };
        int slot { 0 };
        float pitchSt { 0.0f };
        bool reverse { false };
    };

    struct DspSnapshot
    {
        bool valid { false };
        int macroMode { 3 };
        float macroAmount { 0.0f };
        float macroSub1 { 50.0f };
        float macroSub2 { 50.0f };
        bool macroFreeze { false };
        int bandMode { 0 };
        float bandLow { 0.0f };
        float bandMid { 0.0f };
        float bandHigh { 0.0f };
        float bandSub { 50.0f };
        float fxDuck { 25.0f };
        float buildWidth { 35.0f };
        float padPitch { 0.0f };
        float padDecay { 100.0f };
        float padTone { 0.0f };
    };

    Processor() = default;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::MidiBuffer& midi,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm,
                 bool hostPlaying,
                 double hostPpq,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr);

    // Custom sample management (called from message or background thread; lock-free publish to audio thread)
    bool loadCustomSample(int slotIndex, const juce::AudioBuffer<float>& sampleData, double fileSampleRate, const juce::String& name);
    void clearCustomSample(int slotIndex);
    juce::String getSlotSampleName(int slotIndex) const;
    bool hasCustomSample(int slotIndex) const;

    // Overdub management & persistence
    void clearOverdub();
    std::array<OverdubStepData, kOverdubSteps> getOverdubPatternSnapshot() const;
    void loadOverdubPattern(const std::array<OverdubStepData, kOverdubSteps>& pattern);

    // Lock-free DSP snapshot publishing (so MIDI snapshots S1-S4 work identically with editor closed)
    void publishSnapshots(const std::array<DspSnapshot, 4>& snaps);

    // Handshakes for tests / processor async sync
    bool consumePendingAutoReset() noexcept { return pendingAutoReset.exchange(false, std::memory_order_acq_rel); }
    bool consumePendingRampComplete() noexcept { return pendingRampComplete.exchange(false, std::memory_order_acq_rel); }
    int  consumePendingMidiSnapshot() noexcept { return pendingMidiSnapshot.exchange(-1, std::memory_order_acq_rel); }
    bool consumePendingMidiFreezeToggle() noexcept { return pendingMidiFreezeToggle.exchange(false, std::memory_order_acq_rel); }

    // Headless processor-side APVTS sync handshakes (separate from test handshakes)
    bool consumeSyncAutoReset() noexcept { return syncAutoReset.exchange(false, std::memory_order_acq_rel); }
    bool consumeSyncRampComplete() noexcept { return syncRampComplete.exchange(false, std::memory_order_acq_rel); }
    int  consumeSyncMidiSnapshot() noexcept { return syncMidiSnapshot.exchange(-1, std::memory_order_acq_rel); }
    int  consumeSyncFreezeState() noexcept { return syncFreezeState.exchange(-1, std::memory_order_acq_rel); }
    bool hasPendingHostSync() const noexcept
    {
        return syncAutoReset.load(std::memory_order_relaxed)
            || syncRampComplete.load(std::memory_order_relaxed)
            || syncMidiSnapshot.load(std::memory_order_relaxed) >= 0
            || syncFreezeState.load(std::memory_order_relaxed) >= 0;
    }

    // Clear all tails/buffers immediately
    void panicClear();

    MeterSnapshot getMeters() const noexcept;
    void copyWaveHistory(std::array<float, kWaveHistorySize>& dstDry,
                         std::array<float, kWaveHistorySize>& dstWet) const noexcept;
    void copyOverdubMask(std::array<uint8_t, kOverdubSteps>& dst) const noexcept;

    // Stage 6 Pro DSP Controls: DJ Send/Return Kill-Dry, Rhythmic Stutter Swing, & Riser Sub-Drop Boost
    void setKillDry(bool on) noexcept { killDryMode.store(on, std::memory_order_relaxed); }
    bool isKillDry() const noexcept { return killDryMode.load(std::memory_order_relaxed); }
    void setStutterSwingPct(float pct) noexcept { stutterSwingPct.store(std::clamp(pct, -50.0f, 50.0f), std::memory_order_relaxed); }
    float getStutterSwingPct() const noexcept { return stutterSwingPct.load(std::memory_order_relaxed); }
    void setRiserSubBoost(float amt01) noexcept { riserSubBoostAmt.store(std::clamp(amt01, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getRiserSubBoost() const noexcept { return riserSubBoostAmt.load(std::memory_order_relaxed); }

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
        uint64_t id { 0 };
    };

    struct PadVoice
    {
        bool active { false };
        int slot { 0 };
        const StereoSampleBank* bank { nullptr };
        double readPos { 0.0 };
        double step { 1.0 };
        bool reverse { false };
        float gain { 1.0f };
        int ageSamples { 0 };
        float decayCoeff { 1.0f };
        float envGain { 1.0f };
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
    void pruneRetiredBanksLocked();
    void triggerPadVoice(int slot, float pitchSt, bool reverse, float gain, float decayNorm);
    float nextNoiseSample() noexcept;

    double sr { 48000.0 };
    int maxDelaySamples { 192000 };

    // Cached APVTS atomic parameter pointers (zero string lookup on the audio thread)
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    nbundle::dsp::CachedParam pPower, pQuantize, pBpmSync, pManualBpm, pInputGain, pOutputGain, pMix;
    nbundle::dsp::CachedParam pMonoSub, pBuildWidth, pFxDuck, pFxDuckMode;
    nbundle::dsp::CachedParam pMacroOn, pMacroMode, pMacroAmount, pMacroSub1, pMacroSub2, pMacroFreeze;
    nbundle::dsp::CachedParam pRampTrigger, pRampBars, pRampCurve, pRampAutoDrop, pRampPadRoll;
    nbundle::dsp::CachedParam pBandOn, pBandMode, pBandLow, pBandMid, pBandHigh, pBandSub;
    nbundle::dsp::CachedParam pPadSlot, pPadActive, pPadPos, pPadPitch, pPadDecay, pPadTone, pPadLevel;
    nbundle::dsp::CachedParam pPadRouting, pPadHold, pPadOverdub, pPadReverse;
    nbundle::dsp::CachedParam pExitMode, pExitTrigger, pExitTime, pExitAutoReset;

    // Clock / Beat tracking
    double internalBeatPhase { 0.0 };
    double lastPadTriggerBeat { -100.0 };
    int lastOverdubStep { -1 };

    // Auto-Build Ramp & headless performance latch state (sampleRate-accurate in process())
    bool rampRunning { false };
    bool rampWasTriggered { false };
    double rampElapsedBeats { 0.0 };
    bool autoDropResetActive { false };
    float lastParamMacroAmt { 0.0f };
    bool lastParamPadHold { false };
    bool lastParamPadActive { false };
    bool effectiveFreeze { false };
    bool lastParamFreeze { false };

    // Double-buffered snapshot store & sample-accurate DSP morphing (works headless with editor closed)
    std::array<std::array<DspSnapshot, 4>, 2> dspSnapshots {};
    std::atomic<int> activeSnapshotBank { 0 };
    bool dspMorphActive { false };
    DspSnapshot dspMorphFrom {};
    DspSnapshot dspMorphTo {};
    double dspMorphElapsedSec { 0.0 };
    bool dspSnapshotOverrideActive { false };
    DspSnapshot dspOverride {};

    // Lock-free Pad Sample Banks (slots 0..3): audio thread only does atomic pointer loads, never locks or frees!
    mutable std::mutex bankEditMutex; // Message/background threads ONLY — never locked on audio thread
    uint64_t nextBankId { 1 };
    struct RetiredBankEntry
    {
        std::shared_ptr<const StereoSampleBank> bank;
        uint64_t retiredAtEpoch { 0 };
    };
    std::array<std::shared_ptr<const StereoSampleBank>, 4> ownedFactoryBanks;
    std::array<std::shared_ptr<const StereoSampleBank>, 4> ownedCustomBanks;
    std::vector<RetiredBankEntry> retiredBanks;
    std::array<std::atomic<const StereoSampleBank*>, 4> activeFactorySlot {};
    std::array<std::atomic<const StereoSampleBank*>, 4> activeCustomSlot {};
    std::atomic<uint64_t> audioProcessEpoch { 0 };

    static constexpr int kMaxPadVoices = 8;
    std::array<PadVoice, kMaxPadVoices> padVoices;
    std::array<std::atomic<uint64_t>, kMaxPadVoices> voiceBankIds {};
    nbundle::dsp::TptSvf64 padToneFiltL, padToneFiltR;

    // Input Roll buffer (Slot 4)
    std::vector<float> inRollL, inRollR;
    int inRollWriteIdx { 0 };
    bool inRollActive { false };
    double inRollStart { 0.0 };
    double inRollPos { 0.0 };

    // Overdub 32-step pattern + lock-free state persistence bridge
    std::array<OverdubStepData, kOverdubSteps> overdubPattern {};
    mutable std::mutex overdubStateMutex;
    std::array<OverdubStepData, kOverdubSteps> pendingOverdubLoad {};
    std::atomic<bool> hasPendingOverdubLoad { false };
    std::array<std::atomic<uint32_t>, kOverdubSteps> overdubPackedAtomic {}; // packed for lock-free state save

    std::atomic<bool> clearOverdubFlag { false };
    std::atomic<bool> panicClearFlag { false };
    std::atomic<bool> pendingAutoReset { false };
    std::atomic<bool> pendingRampComplete { false };
    std::atomic<int>  pendingMidiSnapshot { -1 };
    std::atomic<bool> pendingMidiFreezeToggle { false };

    std::atomic<bool> syncAutoReset { false };
    std::atomic<bool> syncRampComplete { false };
    std::atomic<int>  syncMidiSnapshot { -1 };
    std::atomic<int>  syncFreezeState { -1 };

    // MIDI live state
    bool midiPadHeld { false };
    int midiPadSlot { 0 };
    bool midiChromaticHeld { false };
    float midiChromaticOffsetSt { 0.0f };
    bool midiExitHeld { false };
    bool midiRampTriggerPulse { false };

    // 3-Band Phase-Coherent LR4 Crossover (TPT SVF + Allpass phase match)
    nbundle::dsp::LinkwitzRiley3Band crossoverL, crossoverR;
    std::array<BandRollBuffer, 3> bandBuffers;
    std::array<float, 3> bandChopSmooth { 1.0f, 1.0f, 1.0f };
    std::array<float, 3> bandGateSmooth { 1.0f, 1.0f, 1.0f };

    // Macro FX DSP state (smooth TptSvf64 filters for artifact-free audio-rate sweeps)
    std::vector<float> macroDelayL, macroDelayR;
    int macroDelayWriteIdx { 0 };
    double macroDelayReadSmooth { 12000.0 };
    GranularPitchShifter macroPitchShifter;
    SimpleFdnReverb macroReverb;
    nbundle::dsp::TptSvf64 macroFilterL, macroFilterR;
    nbundle::dsp::TptSvf64 macroNoiseFiltL, macroNoiseFiltR;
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

    // Stage 6 Pro DSP controls & state
    std::atomic<bool>  killDryMode { false };
    std::atomic<float> stutterSwingPct { 0.0f };
    std::atomic<float> riserSubBoostAmt { 0.0f };
    double riserSubPhase { 0.0 };
    double riserSubEnv { 0.0 };
};
} // namespace NStageFX

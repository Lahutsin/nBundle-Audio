#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NConv
{
struct MeterSnapshot
{
    float inLDb  { -60.0f };
    float inRDb  { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    float wetLDb { -60.0f };
    float wetRDb { -60.0f };
    float duckGrDb { 0.0f };
    float irLengthMs { 0.0f };
    float effectivePreDelayMs { 12.0f };
    bool  customIrActive { false };
    bool  customIrBActive { false };
    bool  trueStereoActive { false };
};

class Processor
{
public:
    static constexpr int kWaveformPoints = 220;

    Processor();
    ~Processor();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 const juce::AudioBuffer<float>* sidechainBuffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm = 120.0);
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts)
    {
        process(buffer, nullptr, apvts, 120.0);
    }

    bool loadCustomIrFromFile(const juce::File& file, juce::String& errorOut, bool slotB = false);
    bool loadTrueStereoIrPair(const juce::File& fileL, const juce::File& fileR, juce::String& errorOut, bool slotB = false);
    bool loadCustomIrBuffer(const juce::AudioBuffer<float>& irBuffer, double irSampleRate,
                            const juce::String& displayName, bool slotB = false);
    bool stepCustomIrFolder(int delta, juce::String& errorOut, bool slotB = false);
    int getCustomIrFolderCount(bool slotB = false) const;
    int getCustomIrFolderIndex(bool slotB = false) const;
    void clearCustomIr(bool slotB = false);

    bool isCustomIrActive(bool slotB = false) const noexcept
    {
        return (slotB ? customIrBActive : customIrActive).load(std::memory_order_relaxed);
    }
    bool isTrueStereoActive() const noexcept { return trueStereoActive.load(std::memory_order_relaxed); }
    juce::String getCustomIrPath(bool slotB = false) const;
    juce::String getCustomIrName(bool slotB = false) const;

    // Force immediate background IR rebuild (e.g. after state restore)
    void requestIrRebuild() noexcept
    {
        forceRebuild.store(true, std::memory_order_release);
        irDirty.store(true, std::memory_order_release);
        irWakeEvent.signal();
    }

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<float, kWaveformPoints> getIrWaveform() const noexcept;

    // Independent Early Reflections / Late Tail split & gain shaping (Altiverb / Seventh Heaven style)
    void setErTailSplitMs(float ms) noexcept { erSplitMs.store(std::clamp(ms, 15.0f, 120.0f), std::memory_order_relaxed); requestIrRebuild(); }
    void setErGainDb(float db) noexcept      { erGainDb.store(std::clamp(db, -24.0f, 12.0f), std::memory_order_relaxed); requestIrRebuild(); }
    void setLateGainDb(float db) noexcept    { lateGainDb.store(std::clamp(db, -24.0f, 12.0f), std::memory_order_relaxed); requestIrRebuild(); }
    float getErTailSplitMs() const noexcept  { return erSplitMs.load(std::memory_order_relaxed); }
    float getErGainDb() const noexcept       { return erGainDb.load(std::memory_order_relaxed); }
    float getLateGainDb() const noexcept     { return lateGainDb.load(std::memory_order_relaxed); }
    double getColorEqMagnitude(double freqHz, float hpfHz, float lpfHz,
                               float eqLowDb = 0.0f, float eqMidDb = 0.0f, float eqHighDb = 0.0f) const noexcept;
    double getSampleRate() const noexcept { return sr; }
    int getLatencySamples() const noexcept { return reportedLatencySamples.load(std::memory_order_relaxed); }

    struct TailEqModel
    {
        nbundle::dsp::Biquad64 hp, low, mid, high, lp;
        double sampleRate { 48000.0 };
        void configure(double srIn, float hpfHz, float lpfHz, float eqLowDb, float eqMidDb, float eqHighDb) noexcept;
        double magnitudeAt(double freqHz) const noexcept;
    };

private:
    struct CachedParams
    {
        const juce::AudioProcessorValueTreeState* boundApvts { nullptr };
        nbundle::dsp::CachedParam power, irBank, irBankB, irBlend, irAutoNorm;
        nbundle::dsp::CachedParam preDelay, preDelaySync, preDelayDiv;
        nbundle::dsp::CachedParam irStart, irTrim, irAttack, irStretch, decay, decayLow, decayHigh;
        nbundle::dsp::CachedParam erSplitMs, erGainDb, lateGainDb, reverse;
        nbundle::dsp::CachedParam hpf, eqLowGain, eqMidGain, eqHighGain, lpf;
        nbundle::dsp::CachedParam width, tailMod, duck, extSc, mix, killDry, output;

        void ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept;
    };
    CachedParams cachedParams;

    class IrWorkerThread : public juce::Thread
    {
    public:
        explicit IrWorkerThread(Processor& ownerRef)
            : juce::Thread("nConv-IR-Worker"), owner(ownerRef) {}
        void run() override;
    private:
        Processor& owner;
    };

    struct CustomIrSlot
    {
        juce::AudioBuffer<float> rawIr;
        double sampleRate { 48000.0 };
        juce::String path;
        juce::String displayName;
        std::vector<juce::File> folderFiles;
        int folderIndex { -1 };
    };

    void stopWorkerSafely();
    void rebuildAndLoadIr(int irBank, int irBankB, float irBlendPct, bool irAutoNorm,
                          float startPct, float trimPct, float attackMs,
                          float stretchFactor, float decayPct, float decayLowPct, float decayHighPct,
                          float erSplitValMs, float erGainValDb, float lateGainValDb,
                          bool reverseIr, double targetSr);
    juce::AudioBuffer<float> generateBuiltInIr(int irBank, double sampleRate) const;
    juce::AudioBuffer<float> resampleBufferAntiAliased(const juce::AudioBuffer<float>& src,
                                                       double srcSr, double dstSr) const;

    double sr { 48000.0 };
    int maxBlock { 512 };
    std::atomic<int> reportedLatencySamples { 0 };

    // Dual stereo convolution engines:
    // - Stereo (1/2-ch IR): convL processes (L, R) -> (wetL, wetR)
    // - True Stereo (4-ch IR): convL processes L -> (LL, LR), convR processes R -> (RL, RR)
    juce::dsp::Convolution convL { juce::dsp::Convolution::NonUniform { 512 } };
    juce::dsp::Convolution convR { juce::dsp::Convolution::NonUniform { 512 } };
    std::atomic<bool> trueStereoActive { false };

    // Pre-delay line (stereo, up to 1.05s for tempo-synced divisions)
    std::vector<float> preDelayBufL;
    std::vector<float> preDelayBufR;
    int preDelayWritePos { 0 };
    int preDelayMaxSamples { 52480 };

    // Tail modulation delay line (coherent series stereo pitch-drift, zero comb-filtering)
    std::vector<float> modBufL;
    std::vector<float> modBufR;
    int modWritePos { 0 };
    int modMaxSamples { 4096 };
    double modPhaseL { 0.0 };
    double modPhaseR { 0.25 };
    double modPhase2L { 0.13 };
    double modPhase2R { 0.67 };

    // Ducking envelope follower
    double duckEnv { 0.0 };
    double duckAttCoeff { 0.0 };
    double duckRelCoeff { 0.0 };

    // Wet tone filters (stereo: HPF, 3-band Tail EQ, LPF, DC blocker) + cached coeffs
    std::array<nbundle::dsp::Biquad64, 2> hpfFilter;
    std::array<nbundle::dsp::Biquad64, 2> eqLowFilter;
    std::array<nbundle::dsp::Biquad64, 2> eqMidFilter;
    std::array<nbundle::dsp::Biquad64, 2> eqHighFilter;
    std::array<nbundle::dsp::Biquad64, 2> lpfFilter;
    std::array<nbundle::dsp::DcBlocker, 2> dcBlocker;
    float lastToneHpf { -1.0f };
    float lastToneLpf { -1.0f };
    float lastToneLow { -999.0f };
    float lastToneMid { -999.0f };
    float lastToneHigh { -999.0f };

    // Audio-thread scratch buffers (pre-allocated in prepare())
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> wetBuffer;
    juce::AudioBuffer<float> tsBufL;
    juce::AudioBuffer<float> tsBufR;

    // Custom IR storage (accessed ONLY by UI/message thread and IrWorkerThread — NEVER audio thread)
    mutable juce::CriticalSection customIrLock;
    CustomIrSlot customSlotA;
    CustomIrSlot customSlotB;
    std::atomic<bool> customIrActive { false };
    std::atomic<bool> customIrBActive { false };
    std::atomic<uint32_t> customIrSerial { 0 };
    std::atomic<uint32_t> customIrBSerial { 0 };
    std::atomic<bool> forceRebuild { true };

    // Lock-free atomic snapshot for background IR worker thread
    std::atomic<int>    reqIrBank { 1 };
    std::atomic<int>    reqIrBankB { 2 };
    std::atomic<float>  reqIrBlend { 0.0f };
    std::atomic<bool>   reqIrAutoNorm { false };
    std::atomic<float>  reqIrStart { 0.0f };
    std::atomic<float>  reqIrTrim { 100.0f };
    std::atomic<float>  reqIrAttack { 0.0f };
    std::atomic<float>  reqIrStretch { 1.0f };
    std::atomic<float>  reqDecay { 100.0f };
    std::atomic<float>  reqDecayLow { 100.0f };
    std::atomic<float>  reqDecayHigh { 100.0f };
    std::atomic<float>  reqErSplitMs { 55.0f };
    std::atomic<float>  reqErGainDb { 0.0f };
    std::atomic<float>  reqLateGainDb { 0.0f };
    std::atomic<bool>   reqReverse { false };
    std::atomic<double> reqSampleRate { 48000.0 };
    std::atomic<float>  erSplitMs { 55.0f };
    std::atomic<float>  erGainDb { 0.0f };
    std::atomic<float>  lateGainDb { 0.0f };
    std::atomic<bool>   irDirty { false };
    juce::WaitableEvent irWakeEvent;
    IrWorkerThread      workerThread;

    // Audio-thread-only cached IR state to detect changes lock-free
    int      lastIrBank { -1 };
    int      lastIrBankB { -1 };
    float    lastIrBlend { -1.0f };
    bool     lastIrAutoNorm { false };
    float    lastIrStart { -1.0f };
    float    lastIrTrim { -1.0f };
    float    lastIrAttack { -1.0f };
    float    lastIrStretch { -1.0f };
    float    lastDecay  { -1.0f };
    float    lastDecayLow { -1.0f };
    float    lastDecayHigh { -1.0f };
    float    lastErSplitMs { -1.0f };
    float    lastErGainDb { -999.0f };
    float    lastLateGainDb { -999.0f };
    bool     lastReverse { false };
    bool     lastCustomActive { false };
    bool     lastCustomBActive { false };
    uint32_t lastCustomSerial { 0 };
    uint32_t lastCustomBSerial { 0 };

    // Smoothed parameters
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothMix { 0.38f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothWidth { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothOutGain { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothPreDelaySamp { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothTailMod { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothDuck { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothPower { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothKillDry { 0.0f };
    bool firstBlockAfterPrepare { true };

    // Metering & lock-free OLED waveform
    std::atomic<float> meterInL  { -60.0f };
    std::atomic<float> meterInR  { -60.0f };
    std::atomic<float> meterOutL { -60.0f };
    std::atomic<float> meterOutR { -60.0f };
    std::atomic<float> meterWetL { -60.0f };
    std::atomic<float> meterWetR { -60.0f };
    std::atomic<float> meterDuckGrDb { 0.0f };
    std::atomic<float> activeIrLengthMs { 1200.0f };
    std::atomic<float> activePreDelayMs { 12.0f };

    std::array<std::atomic<float>, kWaveformPoints> irWaveform {};
};
} // namespace NConv

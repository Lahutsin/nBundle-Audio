#pragma once

#include <array>
#include <atomic>
#include <complex>
#include <memory>
#include <mutex>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "PluginHostChain.h"

namespace NPhase
{

struct PhaseTelemetry
{
    float inLDb  { -60.0f };
    float inRDb  { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };

    float phaseRmsBeforeDeg { 0.0f };
    float phaseRmsAfterDeg  { 0.0f };
    float maxGdBeforeMs     { 0.0f };
    float maxGdAfterMs      { 0.0f };
    float meanCoherence     { 0.0f };
    float crestGainDb       { 0.0f }; // Positive = sharper impulse / transient focus
    float firMagRippleDb    { 0.0f };

    int   chainLatencySamples { 0 };
    int   detectedExtraLatency { 0 };
    int   firLatencySamples   { 1024 };
    bool  polarityInverted    { false };
    bool  hasMeasurement      { false };
    bool  usedSweepCalibration{ false };
    bool  isCalibrating       { false };
    float calibrationProgress { 0.0f };
    bool  isLocked            { false };
    bool  driftDetected       { false };
    double sampleRate         { 48000.0 };
};

struct DisplayCurves
{
    static constexpr int kFreqPoints = 192;
    static constexpr int kImpulsePoints = 192;

    std::array<float, kFreqPoints> freqHz {};
    std::array<float, kFreqPoints> phaseBeforeDeg {};
    std::array<float, kFreqPoints> phaseAfterDeg {};
    std::array<float, kFreqPoints> gdBeforeMs {};
    std::array<float, kFreqPoints> gdAfterMs {};
    std::array<float, kFreqPoints> coherence {};
    std::array<float, kFreqPoints> magChainDb {};

    std::array<float, kImpulsePoints> impulseBefore {};
    std::array<float, kImpulsePoints> impulseAfter {};
    bool valid { false };
};

// Deterministic, RT-safe stereo Uniform Partitioned Overlap-Save FFT Convolver.
// Partition size B = 128, FFT size = 256 -> exact latency = firSize / 2 for ANY DAW block size,
// zero hidden background threads, seamless crossfade on kernel swaps.
class FastPartitionedConvolver
{
public:
    static constexpr int kPartOrder = 8;
    static constexpr int kFftSize   = 1 << kPartOrder; // 256
    static constexpr int kBlockSize = kFftSize / 2;    // 128
    static constexpr int kMaxParts  = 64;              // Up to 8192 taps

    struct Kernel
    {
        int firSize { 2048 };
        int numParts { 16 };
        // [channel][part][fftBin]
        std::array<std::vector<std::array<std::complex<float>, kFftSize>>, 2> parts;
    };

    FastPartitionedConvolver();
    ~FastPartitionedConvolver();

    void prepare(double sampleRate);
    void reset();

    // Build a new partitioned kernel from 2-channel time-domain FIR (centered at firSize/2).
    // Safe to call from worker/message thread; audio thread picks it up lock-free and crossfades.
    void loadKernel(const std::vector<float>& irL,
                    const std::vector<float>& irR,
                    bool instantSwap = false);

    void loadIdentity(int firSize, bool instantSwap = true);

    // RT-safe sample-accurate block processing (in-place 2 channels; 0 locks, 0 allocations/deletes).
    void process(juce::AudioBuffer<float>& buffer) noexcept;

    // Reclaim retired kernels safely on message/worker thread.
    void collectGarbage();

private:
    struct OwnedKernelEntry
    {
        std::shared_ptr<const Kernel> kernel;
        uint64_t retireAfterEpoch { 0 };
        bool retired { false };
    };

    void reclaimRetiredLocked();
    void computePartitionOutput(const Kernel& k, int ch, std::array<float, kBlockSize>& outBlock) noexcept;

    juce::dsp::FFT audioFft { kPartOrder };
    juce::dsp::FFT buildFft { kPartOrder };

    // Non-RT ownership & off-thread reclamation (NEVER locked on RT audio thread)
    std::mutex ownerMutex;
    std::vector<OwnedKernelEntry> ownedKernels;

    // Lock-free RT-thread handoff & epoch tracking
    std::atomic<const Kernel*> pendingKernelPtr { nullptr };
    std::atomic<bool> pendingInstantFlag { false };
    std::atomic<const Kernel*> rtUsingActive { nullptr };
    std::atomic<const Kernel*> rtUsingFading { nullptr };
    std::atomic<uint64_t> rtEpoch { 0 };

    const Kernel* activeKernel { nullptr };
    const Kernel* fadingKernel { nullptr };

    // Overlap-Save audio state (pre-allocated, 0 audio-thread allocations)
    std::array<std::array<float, kBlockSize>, 2> prevIn {};
    std::array<std::array<float, kBlockSize>, 2> curIn {};
    std::array<std::array<float, kBlockSize>, 2> outActive {};
    std::array<std::array<float, kBlockSize>, 2> outFading {};
    int accumPos { 0 };

    // Frequency-domain delay line (ring buffer of last kMaxParts input FFTs per channel)
    std::array<std::array<std::array<std::complex<float>, kFftSize>, kMaxParts>, 2> fdl {};
    int fdlWriteIdx { 0 };

    std::array<std::complex<float>, kFftSize> fftWorkIn {};
    std::array<std::complex<float>, kFftSize> fftWorkSpec {};
    std::array<std::complex<float>, kFftSize> fftWorkOut {};

    // Crossfade state
    bool crossfading { false };
    int fadePos { 0 };
    int fadeLen { 1024 };
};

// Core phase measurement (Farina Log-Sweep + Welch Live Dual-FFT) and
// Transparent Unity-Magnitude All-Pass FIR Linearizer.
class PhaseEngine
{
public:
    PhaseEngine();
    ~PhaseEngine();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    void process(juce::AudioBuffer<float>& buffer,
                 juce::MidiBuffer& midi,
                 juce::AudioPlayHead* playHead,
                 PluginHostChain& chain,
                 juce::AudioProcessorValueTreeState& apvts,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr);

    void triggerCalibration() noexcept;
    void resetMeasurement();
    void onChainModified(bool hasActiveSlots, bool isLocked);
    void collectGarbage() { convolver.collectGarbage(); }

    // DAW State persistence for calibrated / locked phase correction
    std::unique_ptr<juce::XmlElement> saveCalibrationToXml() const;
    bool loadCalibrationFromXml(const juce::XmlElement& xml, juce::AudioProcessorValueTreeState& apvts);

    // Synchronous offline helpers (for deterministic CLI tests in nPhaseAnalysis).
    void runAnalysisNow();
    bool runCalibrationSync(PluginHostChain& chain, juce::AudioProcessorValueTreeState& apvts);

    PhaseTelemetry getTelemetry() const noexcept;
    DisplayCurves getDisplayCurves() const;

    int getFirLatencySamples(juce::AudioProcessorValueTreeState& apvts) const noexcept;
    int getTotalLatencySamples(const PluginHostChain& chain, juce::AudioProcessorValueTreeState& apvts) const noexcept;

private:
    class WorkerThread : public juce::Thread
    {
    public:
        explicit WorkerThread(PhaseEngine& ownerIn)
            : juce::Thread("nPhase-AnalysisWorker"), owner(ownerIn) {}
        void run() override;
    private:
        PhaseEngine& owner;
    };

    struct SimpleDelayLine
    {
        std::vector<float> buf;
        int mask { 0 };
        int writeIdx { 0 };

        void prepare(int minSamples)
        {
            int sz = 1;
            while (sz < minSamples + 16)
                sz <<= 1;
            buf.assign(static_cast<size_t>(sz), 0.0f);
            mask = sz - 1;
            writeIdx = 0;
        }

        void reset()
        {
            std::fill(buf.begin(), buf.end(), 0.0f);
            writeIdx = 0;
        }

        inline void push(float x) noexcept
        {
            buf[static_cast<size_t>(writeIdx)] = x;
            writeIdx = (writeIdx + 1) & mask;
        }

        inline float read(int delaySamples) const noexcept
        {
            const int d = std::clamp(delaySamples, 0, mask - 1);
            const int idx = (writeIdx - 1 - d) & mask;
            return buf[static_cast<size_t>(idx)];
        }
    };

    struct FirParamsSnapshot
    {
        float amount        { 1.0f };
        float transparency  { 0.6f };
        float lowLimitHz    { 40.0f };
        float highLimitHz   { 20000.0f };
        float coherenceMin  { 0.6f };
        int   quality       { 1 };
        int   channelMode   { 0 }; // 0=LINKED, 1=DUAL, 2=M/S
        bool  autoPolarity  { true };
        bool  autoLearn     { true };
        bool  lockCurve     { false };
        double sampleRate   { 48000.0 };
    };

    enum class CalState
    {
        Idle,
        FadeOut,
        WarmUp,
        SweepRun,
        FadeIn
    };

    static constexpr int kMeasFftOrder = 13;
    static constexpr int kMeasFftSize  = 1 << kMeasFftOrder; // 8192
    static constexpr int kMeasBins     = kMeasFftSize / 2 + 1;

    static constexpr int kSweepFftOrder = 16;
    static constexpr int kSweepFftSize  = 1 << kSweepFftOrder; // 65536
    static constexpr int kSweepLen      = 24576; // ~0.51s @ 48kHz -> 2nd harmonic >2400 smp left of main peak!

    static constexpr uint32_t kFifoSize = 32768;
    static constexpr uint32_t kFifoMask = kFifoSize - 1u;

    void prepareSweepSignal(double sampleRate);
    void processChunk(juce::AudioBuffer<float>& buffer,
                      juce::MidiBuffer& midi,
                      juce::AudioPlayHead* playHead,
                      PluginHostChain& chain,
                      juce::AudioProcessorValueTreeState& apvts,
                      const juce::AudioBuffer<float>* sidechainBuffer = nullptr);
    void processCalibrationBlock(juce::AudioBuffer<float>& buffer,
                                 PluginHostChain& chain,
                                 juce::AudioPlayHead* playHead);

    void processPendingWork(bool instantKernelSwap = false);
    void analyzeSweepCapture(const FirParamsSnapshot& cfg);
    void analyzeLiveFifo(const FirParamsSnapshot& cfg, uint32_t writePos, bool instantKernelSwap);
    void rebuildCorrectionFirAndDisplay(const FirParamsSnapshot& cfg, bool fromSweep, bool instantKernelSwap);

    void deconvolveSweepChannel(const std::vector<float>& captured,
                                int totalCaptureSamples,
                                int reportedLatency,
                                std::vector<std::complex<float>>& outH,
                                std::vector<float>& outCoh,
                                std::vector<float>& outImpulse,
                                int& outExtraLatency,
                                bool& outPolInverted);

    void synthesizeAllPassFir(const std::vector<std::complex<float>>& measH,
                              const std::vector<float>& measCoh,
                              bool polarityInverted,
                              const FirParamsSnapshot& cfg,
                              std::vector<float>& outFir,
                              std::vector<std::complex<float>>& outFirSpectrum,
                              float& outRippleDb);

    double sr { 48000.0 };
    int maxBlock { 512 };

    FastPartitionedConvolver convolver;

    std::array<SimpleDelayLine, 2> dryFullDelay;
    std::array<SimpleDelayLine, 2> dryChainDelay;
    std::array<SimpleDelayLine, 2> rawFirDelay;

    juce::AudioBuffer<float> dryScratch;
    juce::AudioBuffer<float> wetScratch;
    juce::AudioBuffer<float> rawDelayedScratch;
    juce::AudioBuffer<float> fixedScratch;
    juce::MidiBuffer emptyMidi;
    juce::MidiBuffer chunkMidiScratch;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothFix { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothMix { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothTrim { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothPower { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothMsBlend { 0.0f };
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 5> smoothMonGain;
    bool firstBlockAfterReset { true };

    std::atomic<bool> calibrationRequested { false };
    CalState calState { CalState::Idle };
    int calSampleCounter { 0 };
    int calFadeSamples { 480 };
    int calWarmupSamples { 1024 };
    int calTotalCaptureSamples { 36864 };
    int calPassIndex { 0 };
    int calNumPasses { 1 };
    int calReportedLatency { 0 };
    bool calIsMidSide { false };

    std::vector<float> sweepTemplate;
    std::vector<float> calRecL;
    std::vector<float> calRecR;
    std::vector<float> calRecSideL;
    std::vector<float> calRecSideR;

    std::atomic<bool> sweepCaptureReady { false };
    std::vector<float> sweepHandOffL;
    std::vector<float> sweepHandOffR;
    std::vector<float> sweepHandOffSideL;
    std::vector<float> sweepHandOffSideR;
    int sweepHandOffLen { 0 };
    int sweepHandOffLatency { 0 };
    bool sweepHandOffMidSide { false };

    std::array<float, kFifoSize> fifoDryL {};
    std::array<float, kFifoSize> fifoDryR {};
    std::array<float, kFifoSize> fifoWetL {};
    std::array<float, kFifoSize> fifoWetR {};
    std::atomic<uint32_t> fifoWritePos { 0 };
    std::atomic<uint32_t> lastLiveAnalyzedPos { 0 };

    std::atomic<float> atomAmount { 100.0f };
    std::atomic<float> atomTransparency { 60.0f };
    std::atomic<float> atomLowLimitHz { 40.0f };
    std::atomic<float> atomHighLimitHz { 20000.0f };
    std::atomic<float> atomCoherenceMin { 60.0f };
    std::atomic<int>   atomQuality { 1 };
    std::atomic<int>   atomChannelMode { 0 };
    std::atomic<bool>  atomAutoPolarity { true };
    std::atomic<bool>  atomAutoLearn { true };
    std::atomic<bool>  atomLockCurve { false };
    std::atomic<double> atomSampleRate { 48000.0 };
    std::atomic<bool>  firRebuildDirty { false };
    std::atomic<bool>  resetMeasRequested { false };

    uint64_t lastSeenChainParamRev { 0 };
    uint64_t lastCalibratedChainParamRev { 0 };
    uint64_t lastSeenTopologyRev { 0 };

    mutable std::mutex workerMutex;
    juce::dsp::FFT measFft { kMeasFftOrder };
    juce::dsp::FFT sweepFft { kSweepFftOrder };
    std::vector<float> hannWindow;

    std::array<std::vector<std::complex<float>>, 2> measuredH;
    std::array<std::vector<float>, 2> measuredCoh;
    std::array<std::vector<float>, 2> measuredImpulse;
    std::array<bool, 2> measuredPolInv { false, false };
    bool hasValidMeasurement { false };
    bool measurementFromSweep { false };
    int  measuredExtraLatency { 0 };

    std::array<std::vector<double>, 2> accSxx;
    std::array<std::vector<double>, 2> accSyy;
    std::array<std::vector<std::complex<double>>, 2> accSxy;
    int liveFrameCount { 0 };

    // Pre-allocated worker FFT scratch buffers (zero per-frame heap allocations!)
    std::vector<std::complex<float>> liveInX;
    std::vector<std::complex<float>> liveInY;
    std::vector<std::complex<float>> liveSpecX;
    std::vector<std::complex<float>> liveSpecY;
    std::vector<std::complex<float>> liveFullH;
    std::vector<std::complex<float>> liveIrT;

    std::vector<std::complex<float>> sweepFftInX;
    std::vector<std::complex<float>> sweepFftInY;
    std::vector<std::complex<float>> sweepSpecX;
    std::vector<std::complex<float>> sweepSpecY;
    std::vector<std::complex<float>> sweepSpecH;
    std::vector<std::complex<float>> sweepIrFull;

    FirParamsSnapshot lastBuiltCfg {};
    bool hasBuiltFir { false };
    int  lastLoadedQuality { -1 };

    mutable juce::SpinLock displayLock;
    DisplayCurves displayCurves;

    std::atomic<float> meterInLDb { -60.0f };
    std::atomic<float> meterInRDb { -60.0f };
    std::atomic<float> meterOutLDb { -60.0f };
    std::atomic<float> meterOutRDb { -60.0f };
    std::atomic<float> atomPhaseRmsBefore { 0.0f };
    std::atomic<float> atomPhaseRmsAfter { 0.0f };
    std::atomic<float> atomMaxGdBefore { 0.0f };
    std::atomic<float> atomMaxGdAfter { 0.0f };
    std::atomic<float> atomMeanCoh { 0.0f };
    std::atomic<float> atomCrestGainDb { 0.0f };
    std::atomic<float> atomFirRippleDb { 0.0f };
    std::atomic<int>   atomChainLat { 0 };
    std::atomic<int>   atomExtraLat { 0 };
    std::atomic<int>   atomFirLat { 1024 };
    std::atomic<bool>  atomPolInv { false };
    std::atomic<bool>  atomHasMeas { false };
    std::atomic<uint64_t> calibrationSerial { 0 };
    std::atomic<bool>  atomUsedSweep { false };
    std::atomic<bool>  atomIsCalib { false };
    std::atomic<float> atomCalibProg { 0.0f };
    std::atomic<bool>  atomDrift { false };

    juce::WaitableEvent wakeEvent;
    WorkerThread workerThread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhaseEngine)
};

} // namespace NPhase

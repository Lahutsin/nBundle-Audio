#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NEQ
{
struct BiquadCoeffs
{
    double b0 { 1.0 };
    double b1 { 0.0 };
    double b2 { 0.0 };
    double a1 { 0.0 };
    double a2 { 0.0 };
};

struct BandSpec
{
    bool enabled { true };
    bool bell { true };
    float freqHz { 1000.0f };
    float gainDb { 0.0f };
    float q { 1.0f };
    float dynThreshDb { -18.0f };
    float dynRangeDb { 0.0f };
    int placement { params::placeStereo }; // 0=ST, 1=M, 2=S
};

struct PathParams
{
    bool blackMode { false };
    bool hpfEnable { false };
    float hpfFreqHz { 25.0f };
    int hpfSlope { 1 }; // 0=6, 1=12, 2=18, 3=24 dB/oct
    bool lpfEnable { false };
    float lpfFreqHz { 22000.0f };
    int lpfSlope { 1 };
    std::array<BandSpec, params::bandCount> bands; // 0:LF, 1:LMF, 2:HMF, 3:HF
};

struct GlobalParams
{
    bool enabled { true };
    bool midSideMode { false };
    bool linkChannels { true };
    int eqModel { params::modelClean };
    int phaseMode { params::phaseMinimum };
    int oversamplingIndex { 1 }; // 0=1x, 1=2x, 2=4x, 3=8x
    float drivePct { 0.0f };
    float stereoWidthPct { 100.0f };
    float inputGainDb { 0.0f };
    float outputGainDb { 0.0f };
    bool autoGain { false };
    bool delta { false };
    bool softClip { false };
    int soloBand { 0 }; // 0=Off, 1=LF, 2=LMF, 3=HMF, 4=HF
    bool extSidechain { false };
    int linPhaseRes { params::linResMed }; // 0=LOW(1025), 1=MED(2049), 2=HIGH(4097)
    float spectralDynDepthDb { 0.0f };
    float spectralDynThreshDb { -18.0f };
    float spectralDynLowHz { 250.0f };
    float spectralDynHighHz { 8000.0f };
    std::array<PathParams, params::pathCount> path;
};

// Expandable Precision Band Bank (16 extra bands + 4 classic analog bands = 20 bands total!)
static constexpr int kExtraBandCount = 16;
static constexpr int kHubSpecBands   = 32;
static constexpr int kHubMaxSlots    = 64;

enum class ExtraBandType
{
    Bell = 0,
    LowShelf,
    HighShelf,
    Notch,
    BandPass,
    AllPass,
    Tilt
};

struct ExtraBandSpec
{
    bool enabled { false };
    ExtraBandType type { ExtraBandType::Bell };
    float freqHz { 1000.0f };
    float gainDb { 0.0f };
    float q { 1.0f };
    int placement { params::placeStereo }; // 0=ST, 1=M, 2=S
};

struct InstanceInfo
{
    int slotId { -1 };
    juce::String name;
    std::array<float, kHubSpecBands> spectrumDb {};
};

// Lock-free Cross-Instance Hub (FabFilter Pro-Q 4 Instance List & Collision Visualizer)
struct InstanceHub
{
    struct Slot
    {
        std::atomic<bool> active { false };
        std::array<std::atomic<float>, kHubSpecBands> specDb {};
        std::atomic<uint32_t> heartbeat { 0 };
        juce::String name;
    };

    std::mutex nameMutex;
    std::array<Slot, kHubMaxSlots> slots {};

    int acquireSlot(const juce::String& label)
    {
        std::lock_guard<std::mutex> lock(nameMutex);
        for (int i = 0; i < kHubMaxSlots; ++i)
        {
            bool expected = false;
            if (slots[static_cast<size_t>(i)].active.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
            {
                slots[static_cast<size_t>(i)].name = label.isNotEmpty() ? label : ("nEQ #" + juce::String(i + 1));
                for (auto& v : slots[static_cast<size_t>(i)].specDb)
                    v.store(-90.0f, std::memory_order_relaxed);
                slots[static_cast<size_t>(i)].heartbeat.store(0u, std::memory_order_relaxed);
                return i;
            }
        }
        return -1;
    }

    void releaseSlot(int id) noexcept
    {
        if (id >= 0 && id < kHubMaxSlots)
            slots[static_cast<size_t>(id)].active.store(false, std::memory_order_release);
    }

    void setSlotName(int id, const juce::String& label)
    {
        if (id < 0 || id >= kHubMaxSlots) return;
        std::lock_guard<std::mutex> lock(nameMutex);
        slots[static_cast<size_t>(id)].name = label;
    }

    std::vector<InstanceInfo> getActiveInstances()
    {
        std::vector<InstanceInfo> out;
        std::lock_guard<std::mutex> lock(nameMutex);
        for (int i = 0; i < kHubMaxSlots; ++i)
        {
            const auto& s = slots[static_cast<size_t>(i)];
            if (!s.active.load(std::memory_order_acquire))
                continue;
            InstanceInfo info;
            info.slotId = i;
            info.name = s.name;
            for (int b = 0; b < kHubSpecBands; ++b)
                info.spectrumDb[static_cast<size_t>(b)] = s.specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
            out.push_back(std::move(info));
        }
        return out;
    }

    void computeCollisions(int selfId, std::array<float, kHubSpecBands>& outCollision01, int compareSlotId = -1) const noexcept
    {
        outCollision01.fill(0.0f);
        if (selfId < 0 || selfId >= kHubMaxSlots)
            return;
        const auto& self = slots[static_cast<size_t>(selfId)];
        for (int b = 0; b < kHubSpecBands; ++b)
        {
            const float myDb = self.specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
            if (myDb < -52.0f) continue;
            float maxOtherDb = -90.0f;
            for (int i = 0; i < kHubMaxSlots; ++i)
            {
                if (i == selfId) continue;
                if (compareSlotId >= 0 && i != compareSlotId) continue;
                const auto& other = slots[static_cast<size_t>(i)];
                if (!other.active.load(std::memory_order_acquire)) continue;
                maxOtherDb = std::max(maxOtherDb, other.specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed));
            }
            if (maxOtherDb > -52.0f)
            {
                // Collision peaks when both tracks share strong energy within +/-6 dB in the same frequency band
                const float energyFactor = std::clamp((std::min(myDb, maxOtherDb) + 48.0f) / 36.0f, 0.0f, 1.0f);
                const float closeness = std::clamp(1.0f - std::abs(myDb - maxOtherDb) / 14.0f, 0.0f, 1.0f);
                outCollision01[static_cast<size_t>(b)] = energyFactor * closeness;
            }
        }
    }
};

struct MeterSnapshot
{
    float inPeakL { 0.0f };
    float inPeakR { 0.0f };
    float outPeakL { 0.0f };
    float outPeakR { 0.0f };
    float autoGainDb { 0.0f };
    std::array<std::array<float, params::bandCount>, params::pathCount> dynGainDb {};
};

class Processor
{
public:
    static constexpr int kRtaFftOrder = 11; // 2048-point RTA
    static constexpr int kRtaFftSize = 1 << kRtaFftOrder;

    Processor();
    ~Processor();

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset() noexcept;
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 const juce::AudioBuffer<float>* sidechain = nullptr,
                 bool synchronousLinPhase = false) noexcept;

    int getLatencySamples() const noexcept { return reportedLatencySamples.load(std::memory_order_relaxed); }

    MeterSnapshot getMeterSnapshot() const noexcept;
    void copyRtaBuffers(std::array<float, kRtaFftSize>& preOut, std::array<float, kRtaFftSize>& postOut) const noexcept;

    // Pro-Q style Spectrum EQ Match (4-band spectral target capture & least-squares match solve)
    void captureMatchReference(const float* monoSamples, int numSamples, double sampleRate);
    void captureMatchSource(const float* monoSamples, int numSamples, double sampleRate);
    void captureMatchReferenceLive();
    void captureMatchSourceLive();
    bool hasMatchProfiles() const noexcept { return hasMatchRef && hasMatchSrc; }
    bool solveEqMatch(juce::AudioProcessorValueTreeState& state, float amountPct = 100.0f) const;

    // Dynamic EQ Attack/Release speed multiplier (0.25x fast transient .. 4.0x smooth mastering)
    void setDynSpeedScale(float scale) noexcept { dynSpeedScale.store(juce::jlimit(0.25f, 4.0f, scale), std::memory_order_relaxed); }
    float getDynSpeedScale() const noexcept { return dynSpeedScale.load(std::memory_order_relaxed); }

    // 20-Band Expandable Precision EQ Bank (16 extra bands beyond LF/LMF/HMF/HF)
    void setExtraBand(int index, const ExtraBandSpec& spec) noexcept;
    ExtraBandSpec getExtraBand(int index) const noexcept;
    void clearExtraBands() noexcept;

    // Cross-Instance Hub (Instance List & Collision Visualizer)
    void setInstanceName(const juce::String& name);
    int getInstanceSlotId() const noexcept { return hubSlotId; }
    std::vector<InstanceInfo> getActiveInstances() const;
    void computeCollisions(std::array<float, kHubSpecBands>& outCollision01, int compareSlotId = -1) const noexcept;
    void publishInstanceSpectrumNow() noexcept;

    // Analytical magnitude in dB for UI curve rendering & offline analysis
    // placementFilter: 0 = all bands, 1 = ST + M only, 2 = ST + S only
    static double computePathMagnitudeDb(const PathParams& path,
                                         int eqModel,
                                         double frequencyHz,
                                         double sampleRate,
                                         const std::array<float, params::bandCount>* dynOffsetsDb = nullptr,
                                         int placementFilter = 0) noexcept;

    static double computeBandMagnitudeDb(const BandSpec& band,
                                         int bandIndex,
                                         bool blackMode,
                                         int eqModel,
                                         double frequencyHz,
                                         double sampleRate,
                                         float dynOffsetDb = 0.0f) noexcept;

    static GlobalParams readParameters(juce::AudioProcessorValueTreeState& state) noexcept;

private:
    struct BiquadState
    {
        double z1 { 0.0 };
        double z2 { 0.0 };
        BiquadCoeffs coeffs;

        void reset() noexcept { z1 = 0.0; z2 = 0.0; }

        inline double processSample(double x) noexcept
        {
            const double y = coeffs.b0 * x + z1;
            z1 = coeffs.b1 * x - coeffs.a1 * y + z2;
            z2 = coeffs.b2 * x - coeffs.a2 * y;
            return y;
        }
    };

    struct CachedBandParams
    {
        nbundle::dsp::CachedParam enable;
        nbundle::dsp::CachedParam bell;
        nbundle::dsp::CachedParam freq;
        nbundle::dsp::CachedParam gain;
        nbundle::dsp::CachedParam q;
        nbundle::dsp::CachedParam dynThresh;
        nbundle::dsp::CachedParam dynRange;
        nbundle::dsp::CachedParam place;
    };

    struct CachedPathParams
    {
        nbundle::dsp::CachedParam blackMode;
        nbundle::dsp::CachedParam hpfEnable;
        nbundle::dsp::CachedParam hpfFreq;
        nbundle::dsp::CachedParam hpfSlope;
        nbundle::dsp::CachedParam lpfEnable;
        nbundle::dsp::CachedParam lpfFreq;
        nbundle::dsp::CachedParam lpfSlope;
        std::array<CachedBandParams, params::bandCount> bands;
    };

    struct CachedGlobalParams
    {
        nbundle::dsp::CachedParam eqIn;
        nbundle::dsp::CachedParam msMode;
        nbundle::dsp::CachedParam linkChannels;
        nbundle::dsp::CachedParam eqModel;
        nbundle::dsp::CachedParam phaseMode;
        nbundle::dsp::CachedParam oversampling;
        nbundle::dsp::CachedParam drive;
        nbundle::dsp::CachedParam stereoWidth;
        nbundle::dsp::CachedParam inputGain;
        nbundle::dsp::CachedParam outputGain;
        nbundle::dsp::CachedParam autoGain;
        nbundle::dsp::CachedParam delta;
        nbundle::dsp::CachedParam softClip;
        nbundle::dsp::CachedParam soloBand;
        nbundle::dsp::CachedParam extSc;
        nbundle::dsp::CachedParam linPhaseRes;
        nbundle::dsp::CachedParam spectralDynDepth;
        nbundle::dsp::CachedParam spectralDynThresh;
        nbundle::dsp::CachedParam spectralDynLowHz;
        nbundle::dsp::CachedParam spectralDynHighHz;
        std::array<CachedPathParams, params::pathCount> path;
    };

    GlobalParams readParametersCached(juce::AudioProcessorValueTreeState& state) noexcept;

    struct DynamicBandState
    {
        BiquadState detectorFilter;
        double envelope { 0.0 };
        double smoothedDynGainDb { 0.0 };
        double attackCoeff { 0.99 };
        double releaseCoeff { 0.999 };
        nbundle::dsp::TptSvf64 dynamicDeltaFilter; // Zero-delay feedback SVF for zipper-free dynamic modulation

        void reset() noexcept
        {
            detectorFilter.reset();
            envelope = 0.0;
            smoothedDynGainDb = 0.0;
            dynamicDeltaFilter.reset();
            dynamicDeltaFilter.setUnity();
        }
    };

    struct LinearPhaseEngine
    {
        static constexpr int kMinFftOrder = 11; // 2048 FFT, 1025 taps (LOW)
        static constexpr int kMaxFftOrder = 13; // 8192 FFT, 4097 taps (HIGH)
        static constexpr int kMaxFftSize = 1 << kMaxFftOrder;
        static constexpr int kMaxHopSize = kMaxFftSize / 2;
        static constexpr int kFreshBit = 4;

        struct KernelSlot
        {
            std::vector<float> freq;
            int resIndex { params::linResMed };
            uint64_t seq { 0 };
        };

        struct KernelRequest
        {
            PathParams path {};
            int eqModel { 0 };
            double sampleRate { 44100.0 };
            int placementFilter { 0 };
            int resIndex { params::linResMed };
            uint64_t seq { 0 };
        };

        int activeResIndex { params::linResMed };
        int fftOrder { 12 };
        int fftSize { 4096 };
        int hopSize { 2048 };
        int kernelSize { 2049 };

        // Audio-thread-owned FFTs & scratch buffers
        std::array<std::unique_ptr<juce::dsp::FFT>, params::kLinPhaseResCount> ffts;
        std::vector<float> prevKernelFreq;  // Previous kernel spectrum for click-free crossfade
        std::vector<float> prevInputFreq;   // Previous hop input spectrum for dip-free OLA tail crossfade
        std::vector<float> inputBuf;
        std::vector<float> overlapBuf;
        std::vector<float> outFifo;
        std::vector<float> workBuf;
        std::vector<float> workBufPrev;
        std::vector<float> newTimeBuf;
        std::vector<float> newOverlapBuf;
        int inputPos { 0 };
        int outReadPos { 0 };
        bool hasPrevKernel { false };
        bool hasPrevInputFreq { false };
        bool needsCrossfade { false };

        // Lock-free triple-buffered kernel slots
        std::array<KernelSlot, 3> kernelSlots;
        int audioActiveSlot { 0 };
        int workerBuildSlot { 1 };
        std::atomic<int> sharedSlot { 2 };

        // Worker-thread-owned FFTs & scratch buffers
        std::array<std::unique_ptr<juce::dsp::FFT>, params::kLinPhaseResCount> workerFfts;
        std::vector<float> workerWorkBuf;
        std::vector<float> workerCausalBuf;
        uint64_t workerLastSeq { 0 };

        // Lock-free seqlock request mailbox (audio -> worker)
        std::atomic<uint64_t> reqSeqLock { 0 };
        KernelRequest reqMailbox {};
        std::atomic<uint64_t> requestedSeq { 0 };
        uint64_t localReqSeq { 0 };

        void prepare(double sampleRate);
        bool setResolution(int resIndex) noexcept;
        void reset() noexcept;
        void writeUnityKernel(KernelSlot& slot, int resIndex) noexcept;
        void submitKernelRequest(const PathParams& path, int eqModel, double sampleRate, int placementFilter) noexcept;
        void updateKernelSync(const PathParams& path, int eqModel, double sampleRate, int placementFilter) noexcept;
        bool workerPollAndBuild() noexcept;
        void trySwapReadyKernel() noexcept;
        void synthesizeKernel(const KernelRequest& req, KernelSlot& dst,
                              juce::dsp::FFT& fft, std::vector<float>& scratchWork,
                              std::vector<float>& scratchCausal) noexcept;
        void processBlock(float* samples, int numSamples) noexcept;
        int getLatency() const noexcept { return kernelSize / 2 + hopSize; }
    };

    struct PathState
    {
        std::array<BiquadState, 2> hpfStages; // Up to 24 dB/oct (2 biquads)
        std::array<BiquadState, 2> lpfStages;
        std::array<BiquadState, params::bandCount> bandFilters;
        std::array<DynamicBandState, params::bandCount> dynBands;
        BiquadState soloFilter;

        nbundle::dsp::AdaaTanh preSat;
        nbundle::dsp::AdaaTanh postSat;
        nbundle::dsp::AdaaTanh clipSat;
        nbundle::dsp::ThiranHalfSampleDelay preDryDelay;
        nbundle::dsp::ThiranHalfSampleDelay postDryDelay;
        nbundle::dsp::DcBlocker preDcBlocker;
        nbundle::dsp::DcBlocker postDcBlocker;
        double lfBloomState { 0.0 };
        double lfBloomAlpha { 0.02 };

        LinearPhaseEngine linPhase;
        PathParams lastLinParams {};
        int lastLinModel { -1 };
        int lastLinPlacementFilter { -1 };
        bool linKernelValid { false };

        void reset() noexcept;
    };

    // Pro-Q 4 / Soothe2-style WOLA STFT Spectral Dynamics Engine (zero alloc on audio thread, 0 latency when depth==0)
    struct SpectralDynamicsEngine
    {
        static constexpr int kFftOrder = 10;
        static constexpr int kFftSize  = 1 << kFftOrder; // 1024
        static constexpr int kHopSize  = kFftSize / 4;   // 256 (75% overlap, Hann^2 COLA = 1.5 exact)
        static constexpr int kNumBins  = kFftSize / 2 + 1;

        juce::dsp::FFT fft { kFftOrder };
        std::array<float, kFftSize> hann {};
        std::array<std::array<float, kFftSize>, 2> inRing {};
        std::array<std::array<float, kFftSize>, 2> outAccum {};
        std::array<float, kFftSize * 2> fftWork {};
        std::array<float, kNumBins> magBuf {};
        std::array<std::array<float, kNumBins>, 2> binGainSmooth {};
        std::array<float, kNumBins> tmpGain {};
        int hopCounter { 0 };
        int ringPos { 0 };
        double sr { 48000.0 };

        void prepare(double sampleRate) noexcept;
        void reset() noexcept;
        void processBlock(float* ch0, float* ch1, int numSamples,
                          float depthDb, float threshDb, float lowHz, float highHz) noexcept;
        static constexpr int getLatency() noexcept { return kFftSize - kHopSize; } // 768 samples
    };

    // Analytical filter design (Vicanek analog-matched, zero Nyquist cramping)
    static BiquadCoeffs makeIdentity() noexcept { return { 1.0, 0.0, 0.0, 0.0, 0.0 }; }
    static BiquadCoeffs makeMatchedPeak(double sampleRate, double freqHz, double q, double gainDb) noexcept;
    static BiquadCoeffs makeMatchedLowShelf(double sampleRate, double freqHz, double q, double gainDb) noexcept;
    static BiquadCoeffs makeMatchedHighShelf(double sampleRate, double freqHz, double q, double gainDb) noexcept;
    static BiquadCoeffs makeFirstOrderHpf(double sampleRate, double freqHz) noexcept;
    static BiquadCoeffs makeFirstOrderLpf(double sampleRate, double freqHz) noexcept;
    static BiquadCoeffs makeSecondOrderHpf(double sampleRate, double freqHz, double q) noexcept;
    static BiquadCoeffs makeSecondOrderLpf(double sampleRate, double freqHz, double q) noexcept;
    static BiquadCoeffs makeDetectorBandpass(double sampleRate, double freqHz, double q) noexcept;

    static double effectiveBandQ(const BandSpec& band, int bandIndex, bool blackMode, int eqModel, double totalGainDb) noexcept;
    static BiquadCoeffs computeBandCoeffs(const BandSpec& band, int bandIndex, bool blackMode, int eqModel, double sampleRate, double totalGainDb) noexcept;
    static void updateDynamicSvf(nbundle::dsp::TptSvf64& svf, const BandSpec& band, int bandIndex, bool blackMode, int eqModel,
                                 double sampleRate, double staticGainDb, double dynGainDb) noexcept;
    static void computeSlopeFilters(bool isHpf, bool enabled, float freqHz, int slopeIndex, double sampleRate, std::array<BiquadCoeffs, 2>& out) noexcept;
    static double biquadMagnitudeSquared(const BiquadCoeffs& c, double omega) noexcept;

    void processChunk(juce::AudioBuffer<float>& buffer,
                      const GlobalParams& p,
                      const float* scIn0,
                      const float* scIn1,
                      bool synchronousLinPhase) noexcept;
    void startKernelWorker();
    void stopKernelWorker() noexcept;
    void updateOversamplingAndLatency(const GlobalParams& p) noexcept;
    double processAnalogueStage(PathState& st, double sample, double drive, int modelIndex, bool isPost) noexcept;
    double processSoftClip(PathState& st, double sample) noexcept;
    void pushRtaSamples(float preMono, float postMono) noexcept;

    double currentSampleRate { 44100.0 };
    int maxBlockSize { 512 };
    int activeOsIndex { 0 }; // 0=1x, 1=2x, 2=4x, 3=8x
    int activePhaseMode { params::phaseMinimum };
    std::atomic<int> reportedLatencySamples { 0 };

    CachedGlobalParams cachedParams;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

    // Background worker thread for lock-free Linear Phase FFT kernel synthesis
    std::thread kernelWorkerThread;
    std::atomic<bool> workerStop { false };
    std::atomic<bool> workerLinPhaseActive { false };
    std::atomic<bool> workerHasWork { false };

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 4> oversamplers;
    std::array<PathState, params::pathCount> pathStates;

    // Smoothed global controls
    juce::LinearSmoothedValue<float> smoothInGain;
    juce::LinearSmoothedValue<float> smoothOutGain;
    juce::LinearSmoothedValue<float> smoothWidth;
    juce::LinearSmoothedValue<float> smoothDrive;
    juce::LinearSmoothedValue<float> smoothBypassMix;
    juce::LinearSmoothedValue<float> smoothMsMix;
    juce::LinearSmoothedValue<float> smoothAutoGain;

    // Exact ITU-R BS.1770-4 K-weighted linked auto-gain
    std::array<nbundle::dsp::KWeightFilter, params::pathCount> kWeightDry;
    std::array<nbundle::dsp::KWeightFilter, params::pathCount> kWeightWet;
    double dryKPowerAvg { 1.0e-6 };
    double wetKPowerAvg { 1.0e-6 };

    // Dry & Sidechain delay lines for latency-aligned bypass, DELTA & Linear-Phase Ext-SC DynEQ
    static constexpr int kMaxDelaySamples = 16384;
    std::array<std::vector<float>, params::pathCount> dryDelayBuf;
    std::array<std::vector<float>, params::pathCount> scDelayBuf;
    int dryDelayWritePos { 0 };
    int scDelayWritePos { 0 };
    juce::AudioBuffer<float> dryAlignedBuf;
    juce::AudioBuffer<float> scWorkBuf;

    // Dynamic EQ speed scale & Spectrum EQ Match profiles (LF/LMF/HMF/HF dB)
    std::atomic<float> dynSpeedScale { 1.0f };
    std::array<float, params::bandCount> matchRefBandDb {};
    std::array<float, params::bandCount> matchSrcBandDb {};
    bool hasMatchRef { false };
    bool hasMatchSrc { false };
    static std::array<float, params::bandCount> computeFourBandProfileDb(const float* mono, int count, double sr);

    // Meters & RTA ring buffers
    std::atomic<float> meterInL { 0.0f };
    std::atomic<float> meterInR { 0.0f };
    std::atomic<float> meterOutL { 0.0f };
    std::atomic<float> meterOutR { 0.0f };
    std::atomic<float> meterAutoGainDb { 0.0f };
    std::array<std::array<std::atomic<float>, params::bandCount>, params::pathCount> meterDynGainDb {};

    std::array<float, kRtaFftSize> rtaPreRing {};
    std::array<float, kRtaFftSize> rtaPostRing {};
    std::atomic<int> rtaWritePos { 0 };

    // Pro-Q 4 Upgrades: Spectral Dynamics + 16 Extra Precision Bands (20 total) + Cross-Instance Hub
    SpectralDynamicsEngine spectralDyn;
    bool spectralDynWasActive { false };

    std::array<ExtraBandSpec, kExtraBandCount> extraBandSpecs {};
    std::atomic<uint32_t> extraBandVersion { 0 };
    uint32_t appliedExtraBandVersion { 0 };
    bool anyExtraBandEnabled { false };
    std::array<std::array<nbundle::dsp::TptSvf64, kExtraBandCount>, 2> extraBandFilters;
    std::array<std::array<nbundle::dsp::TptSvf64, kExtraBandCount>, 2> extraTiltHighFilters;

    juce::SharedResourcePointer<InstanceHub> instanceHub;
    int hubSlotId { -1 };
    int hubPublishCounter { 0 };
    juce::dsp::FFT hubFft { 10 }; // 1024-pt lightweight spectrum publish for Collision Visualizer
    std::array<float, 2048> hubFftBuf {};
};
} // namespace NEQ

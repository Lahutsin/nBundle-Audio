#pragma once

#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <mutex>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NRass
{
// Exact 10-octave 1/48-octave logarithmic grid: f[i] = 20.0 * 2^(i / 48.0) Hz (20 Hz .. 20480 Hz)
inline constexpr int kNumFreqBins     = 481;
inline constexpr int kIrDisplayPoints = 512;
inline constexpr int kSpectroHistory  = 96;
inline constexpr int kSpectroCols     = 160;
inline constexpr int kSplHistoryPts   = 120;
inline constexpr int kMaxTraces       = 4;
inline constexpr int kNumIsoOctaves   = 7; // 125, 250, 500, 1000, 2000, 4000, 8000 Hz
inline constexpr std::array<double, kNumIsoOctaves> kIsoOctaveCentersHz {
    125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0
};
inline constexpr int kMaxMrStages     = 8;
inline constexpr int kMrFftOrder      = 10;
inline constexpr int kMrFftSize       = 1 << kMrFftOrder; // 1024

inline double binToFreqHz(int binIdx) noexcept
{
    return 20.0 * std::pow(2.0, static_cast<double>(std::clamp(binIdx, 0, kNumFreqBins - 1)) / 48.0);
}

inline float freqHzToBinFloat(double freqHz) noexcept
{
    const double clamped = std::clamp(freqHz, 20.0, 20480.0);
    return static_cast<float>(48.0 * std::log2(clamped / 20.0));
}

struct TraceSnapshot
{
    bool active { false };
    bool visible { true };
    juce::String label;
    std::array<float, kNumFreqBins> magDb {};
    std::array<float, kNumFreqBins> phaseDeg {};
    std::array<float, kNumFreqBins> coherence {};
    std::array<float, kNumFreqBins> rtaDb {};
};

struct AnalysisSnapshot
{
    float inLDb  { -60.0f };
    float inRDb  { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };

    // Transfer Function & RTA on 481-bin 1/48-oct grid
    std::array<float, kNumFreqBins> tfMagDb {};
    std::array<float, kNumFreqBins> tfPhaseDeg {};
    std::array<float, kNumFreqBins> coherence {};
    std::array<float, kNumFreqBins> rtaMeasDb {};
    std::array<float, kNumFreqBins> rtaRefDb {};
    std::array<float, kNumFreqBins> rtaPeakDb {};

    // Dedicated Stereo Mix Frequency Analyzer (MIX SPECTRUM view: L+R Total, Mid, Side, Peak, Per-Band Correlation)
    std::array<float, kNumFreqBins> mixTotalDb {};
    std::array<float, kNumFreqBins> mixMidDb {};
    std::array<float, kNumFreqBins> mixSideDb {};
    std::array<float, kNumFreqBins> mixPeakDb {};
    std::array<float, kNumFreqBins> mixStereoCorr {};

    // Live IR / ETC / Schroeder decay (-10 ms .. +90 ms window around direct arrival / Ref Delay)
    std::array<float, kIrDisplayPoints> irWave {};
    std::array<float, kIrDisplayPoints> etcDb {};
    std::array<float, kIrDisplayPoints> schroederDb {};
    float irWindowStartMs { -10.0f };
    float irWindowSpanMs  { 100.0f };
    float edtSec          { 0.0f };
    float rt60Sec         { 0.0f };
    bool  rt60Valid       { false };
    float c50Db           { 0.0f };
    float c80Db           { 0.0f };
    std::array<float, kNumIsoOctaves> rt60Octave {};
    std::array<float, kNumIsoOctaves> c50Octave {};
    std::array<float, kNumIsoOctaves> c80Octave {};
    bool  micCalActive    { false };

    // Delay Finder telemetry
    float detectedDelayMs     { 0.0f };
    float detectedDistanceM   { 0.0f };
    bool  detectedInvert      { false };
    bool  delayValid          { false };
    float avgCoherence        { 0.0f };

    // SPL & LEQ telemetry
    float splFastA  { 30.0f };
    float splFastC  { 30.0f };
    float splFastZ  { 30.0f };
    float splLeqA   { 30.0f };
    float splLeqC   { 30.0f };
    float splLeqA1m { 30.0f };
    float splLeqA15m { 30.0f };
    float splPeakC  { 30.0f };
    float splAlarmThresholdDb { 99.0f };
    float splAlarmExposureSec { 0.0f };
    bool  splAlarmActive { false };
    float dbfsFastA { -90.0f };
    float dbfsFastC { -90.0f };
    float dbfsFastZ { -90.0f };

    std::array<float, kSplHistoryPts> splHistA {};
    std::array<float, kSplHistoryPts> splHistC {};
    std::array<float, kSplHistoryPts> splHistLeq {};

    bool   extScActive { false };
    bool   linkRxActive { false };
    bool   frozen { false };
    double sampleRate { 48000.0 };
};

// Lock-free inter-instance Pre/Post measurement bus hub (4 buses A..D)
struct RassLinkHub
{
    static constexpr uint32_t kBusBufSize = 65536;
    static constexpr uint32_t kBusBufMask = kBusBufSize - 1u;

    struct Bus
    {
        std::array<std::atomic<float>, kBusBufSize> samples {};
        std::atomic<int64_t>  lastTimelineStart { -1 };
        std::atomic<uint32_t> freeRunWritePos { 0 };
        std::atomic<bool>     timelineValid { false };
        std::atomic<uint32_t> txHeartbeat { 0 };
    };

    std::array<Bus, 4> buses {};
};

class Engine
{
public:
    Engine();
    ~Engine();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void clearAveragesAndPeaks();

    void bindParameters(juce::AudioProcessorValueTreeState& apvts);

    void process(juce::AudioBuffer<float>& mainBuffer,
                 const juce::AudioBuffer<float>* sidechainBuffer,
                 juce::AudioPlayHead* playHead);

    // Runs multi-resolution FFT + IR analysis immediately on calling thread (used by offline unit tests & screenshot)
    void runAnalysisNow();

    bool consumeTrackedDelayUpdate(float& outDelayMs) noexcept;

    void setFrozen(bool shouldFreeze) noexcept { atomFrozen.store(shouldFreeze, std::memory_order_relaxed); }
    bool isFrozen() const noexcept { return atomFrozen.load(std::memory_order_relaxed); }

    AnalysisSnapshot getSnapshot() const noexcept;
    void getSpectrograph(std::array<uint8_t, kSpectroHistory * kSpectroCols>& outGrid,
                         int& outWriteRow) const noexcept;

    // Measurement microphone calibration curve (.cal / .txt: "freqHz magDb [phaseDeg]")
    bool loadMicCalibrationFile(const juce::File& file);
    bool setMicCalibrationText(const juce::String& name, const juce::String& text);
    void clearMicCalibration();
    bool hasMicCalibration() const noexcept { return atomMicCalActive.load(std::memory_order_acquire); }
    juce::String getMicCalibrationName() const;
    std::unique_ptr<juce::XmlElement> saveMicCalibrationToXml() const;
    bool loadMicCalibrationFromXml(const juce::XmlElement& xml);

    // Smaart v9-grade Spatial Averaging (Power/Magnitude or Complex Vector average across multiple captured mics)
    static bool computeSpatialAverage(const std::vector<const TraceSnapshot*>& inputs,
                                      bool complexVectorMode,
                                      TraceSnapshot& outAvg) noexcept;

    // Target Curves (Flat, Harman, Live PA Tilt -6 dB, Custom)
    enum class TargetCurve { None = 0, Flat, Harman, LivePaTilt, Custom };
    static void buildTargetCurve(TargetCurve curve, std::array<float, kNumFreqBins>& outDb) noexcept;

    // Concert SPL Logger (1m / 15m sliding LAeq, Alarm threshold & timestamped CSV log export)
    void setSplAlarmThresholdDb(float dbA) noexcept { atomSplAlarmThresh.store(std::clamp(dbA, 60.0f, 130.0f), std::memory_order_relaxed); }
    float getSplAlarmThresholdDb() const noexcept { return atomSplAlarmThresh.load(std::memory_order_relaxed); }
    juce::String exportSplLogCsv() const;

private:
    class Worker : public juce::Thread
    {
    public:
        explicit Worker(Engine& ownerIn) : juce::Thread("nRASSWorker"), owner(ownerIn) {}
        void run() override;
    private:
        Engine& owner;
    };

    struct MrStage
    {
        double stageSr { 48000.0 };
        int    hopSize { 512 };
        int    hopCounter { 0 };
        int    ringWrite { 0 };
        int    filled { 0 };
        uint64_t frameCount { 0 };
        bool   decimPhase { false };

        std::array<float, kMrFftSize> ringRef {};
        std::array<float, kMrFftSize> ringMeas {};

        // 6th-order Butterworth anti-alias lowpass (fc = 0.175 * stageSr) before decimate-by-2
        std::array<nbundle::dsp::Biquad64, 3> aaRef {};
        std::array<nbundle::dsp::Biquad64, 3> aaMeas {};

        std::vector<int> ownedBins;

        void reset() noexcept
        {
            hopCounter = 0;
            ringWrite = 0;
            filled = 0;
            frameCount = 0;
            decimPhase = false;
            ringRef.fill(0.0f);
            ringMeas.fill(0.0f);
            for (auto& f : aaRef) f.reset();
            for (auto& f : aaMeas) f.reset();
        }
    };

    struct BinMapping
    {
        int   stage { 0 };
        float uCenter { 1.0f };
        float uLo { 1.0f };
        float uHi { 2.0f };
    };

    void configureWeightingFilters(double sampleRate) noexcept;
    void configureMrStagesLocked(double sampleRate);
    void pushMrPairLocked(int stageIdx, double refSmp, double measSmp,
                          double avgTimeSec, bool cohWeight);
    void evaluateMrStageFftLocked(MrStage& st, int stageIdx, double avgTimeSec, bool cohWeight);
    void runMixSpectrumFftFromFifoLocked(uint32_t latestWritePos, double avgTimeSec);
    void runLiveIrFromFifoLocked(uint32_t latestWritePos);
    void rebuildPublishedSnapshotLocked();
    void runWorkerIterationLocked();

    static float readFifoCatmullRom(const std::vector<float>& ring, uint32_t mask, double pos) noexcept;

    // Shared inter-instance Link Hub
    juce::SharedResourcePointer<RassLinkHub> linkHub;

    // Lock-free cached parameters
    nbundle::dsp::CachedParam pPower;
    nbundle::dsp::CachedParam pViewMode;
    nbundle::dsp::CachedParam pRouteMode;
    nbundle::dsp::CachedParam pLinkBus;
    nbundle::dsp::CachedParam pRefDelayMs;
    nbundle::dsp::CachedParam pFineSamples;
    nbundle::dsp::CachedParam pInvertMeas;
    nbundle::dsp::CachedParam pDelayTrack;
    nbundle::dsp::CachedParam pAutoNorm;
    nbundle::dsp::CachedParam pSmoothOct;
    nbundle::dsp::CachedParam pAvgMode;
    nbundle::dsp::CachedParam pCohWeight;
    nbundle::dsp::CachedParam pAvgTimeSec;
    nbundle::dsp::CachedParam pCohBlankPct;
    nbundle::dsp::CachedParam pMagRangeDb;
    nbundle::dsp::CachedParam pRtaTilt;
    nbundle::dsp::CachedParam pGenMode;
    nbundle::dsp::CachedParam pGenToRef;
    nbundle::dsp::CachedParam pGenLevelDb;
    nbundle::dsp::CachedParam pGenFreqHz;
    nbundle::dsp::CachedParam pSplWeight;
    nbundle::dsp::CachedParam pSplCalDb;

    // Audio-thread generator & SPL state (only touched on audio thread)
    double sr { 48000.0 };
    uint32_t rngState { 0xA341316Cu };
    double pink0 { 0.0 }, pink1 { 0.0 }, pink2 { 0.0 }, pink3 { 0.0 }, pink4 { 0.0 }, pink5 { 0.0 }, pink6 { 0.0 };
    double genPhase { 0.0 };
    double sweepPos { 0.0 };
    double smoothedGenGain { 0.0 };
    double genSmoothCoeff { 0.01 };

    // IEC 61672 C-Weighting (2 biquads) + cascaded A-Weighting stage (+1 biquad)
    nbundle::dsp::Biquad64 cWtHp;
    nbundle::dsp::Biquad64 cWtLp;
    double cWtGain { 1.0 };
    nbundle::dsp::Biquad64 aWtExtraHp;
    double aWtExtraGain { 1.0 };

    double fastRmsCoeff { 0.0001 };
    double envSqA { 0.0 };
    double envSqC { 0.0 };
    double envSqZ { 0.0 };
    double leqSumA { 0.0 };
    double leqSumC { 0.0 };
    uint64_t leqCount { 0 };
    double peakAbsC { 0.0 };
    int splHistSampleCounter { 0 };
    int splHistIntervalSamples { 12000 }; // 250 ms -> 30 s over 120 points

    uint32_t lastSeenLinkHeartbeat { 0 };
    int linkActiveHoldBlocks { 0 };

    // Audio -> Worker SPSC ring buffer (262,144 samples = ~5.46 s @ 48 kHz)
    static constexpr uint32_t kFifoSize = 262144;
    static constexpr uint32_t kFifoMask = kFifoSize - 1u;
    std::vector<float> fifoRef;
    std::vector<float> fifoMeas;
    std::atomic<uint32_t> fifoWritePos { 0 };

    // Audio -> Worker atomic telemetry
    std::atomic<float> atomInLDb  { -60.0f };
    std::atomic<float> atomInRDb  { -60.0f };
    std::atomic<float> atomOutLDb { -60.0f };
    std::atomic<float> atomOutRDb { -60.0f };
    std::atomic<float> atomDbfsA  { -90.0f };
    std::atomic<float> atomDbfsC  { -90.0f };
    std::atomic<float> atomDbfsZ  { -90.0f };
    std::atomic<float> atomLeqDbA { -90.0f };
    std::atomic<float> atomLeqDbC { -90.0f };
    std::atomic<float> atomPeakDbC { -90.0f };
    std::atomic<bool>  atomExtSc  { false };
    std::atomic<bool>  atomLinkRx { false };
    std::atomic<bool>  atomClearReq { false };
    std::atomic<bool>  atomFrozen { false };
    std::atomic<float> atomPendingTrackMs { 0.0f };
    std::atomic<bool>  atomTrackDirty { false };

    // SPL history ring (updated at 4 Hz) + 1m/15m sliding LAeq compliance logger
    std::array<std::atomic<float>, kSplHistoryPts> atomSplHistA {};
    std::array<std::atomic<float>, kSplHistoryPts> atomSplHistC {};
    std::array<std::atomic<float>, kSplHistoryPts> atomSplHistLeq {};
    std::atomic<int> atomSplHistWrite { 0 };

    static constexpr int kSplLogCapacity = 3600; // 15 minutes at 4 Hz (0.25 s stride)
    std::vector<float> splLogPowA;
    int splLogWrite { 0 };
    int splLogCount { 0 };
    double splAlarmSecAcc { 0.0 };
    std::atomic<float> atomSplAlarmThresh { 99.0f };
    std::atomic<float> atomSplLeq1mDb { -90.0f };
    std::atomic<float> atomSplLeq15mDb { -90.0f };
    std::atomic<float> atomSplAlarmSec { 0.0f };
    std::atomic<bool>  atomSplAlarmActive { false };

    // Worker-only multi-resolution FFT & Live IR DSP workspace (guarded by analysisMutex)
    mutable std::mutex analysisMutex;
    int numActiveStages { 7 };
    std::array<MrStage, kMaxMrStages> stages {};
    std::array<BinMapping, kNumFreqBins> binMap {};
    juce::dsp::FFT mrFft { kMrFftOrder };
    std::array<float, kMrFftSize> mrHann {};
    std::array<float, kMrFftSize * 2> fftBufRef {};
    std::array<float, kMrFftSize * 2> fftBufMeas {};

    uint32_t mrReadPos { 0 };
    uint32_t lastIrWritePos { 0 };
    double appliedDelayState { 0.0 };
    bool   appliedInvertState { false };
    bool   appliedMixModeState { false };

    // Averaged spectral estimators on 481-point 1/48-octave grid
    std::array<double, kNumFreqBins> avgGxx {};
    std::array<double, kNumFreqBins> avgGyy {};
    std::array<std::complex<double>, kNumFreqBins> avgGxy {};
    std::array<double, kNumFreqBins> avgPolarMagSq {};
    std::array<std::complex<double>, kNumFreqBins> avgPolarPhasor {};
    std::array<float, kNumFreqBins> rtaPeakHoldDb {};
    std::array<float, kNumFreqBins> mixPeakHoldDb {};

    // High-definition 8192/16384-pt Blackman-Harris Mastering Spectrum workspace (MIX SPECTRUM view)
    int mixFftOrder { 13 };
    int mixFftSize  { 8192 };
    double mixBinNormScale { 1.0 };
    uint32_t lastMixFftWritePos { 0 };
    uint64_t mixFftFrameCount { 0 };
    std::unique_ptr<juce::dsp::FFT> mixFft;
    std::vector<float> mixBhWindow;
    std::vector<float> mixBufMid;
    std::vector<float> mixBufSide;
    std::vector<double> mixBinAvgMid;
    std::vector<double> mixBinAvgSide;
    std::array<double, kNumFreqBins> mixGridMid {};
    std::array<double, kNumFreqBins> mixGridSide {};

    // Wide-range Live IR / Delay Finder workspace (16K window zero-padded to 32K FFT)
    int irFftOrder { 15 };
    int irFftSize  { 32768 };
    int irWinSize  { 16384 };
    uint64_t irFrameCount { 0 };
    std::unique_ptr<juce::dsp::FFT> irFft;
    std::vector<float> irHann;
    std::vector<float> irBufRef;
    std::vector<float> irBufMeas;
    std::vector<float> irTimeOut;
    std::vector<double> irAvgGxx;
    std::vector<std::complex<double>> irAvgGxy;

    // Live IR / Delay results
    std::array<float, kIrDisplayPoints> curIrWave {};
    std::array<float, kIrDisplayPoints> curEtcDb {};
    std::array<float, kIrDisplayPoints> curSchroederDb {};
    float curEdtSec { 0.0f };
    float curRt60Sec { 0.0f };
    bool  curRt60Valid { false };
    float curC50Db { 0.0f };
    float curC80Db { 0.0f };
    std::array<float, kNumIsoOctaves> curRt60Octave {};
    std::array<float, kNumIsoOctaves> curC50Octave {};
    std::array<float, kNumIsoOctaves> curC80Octave {};

    // Microphone calibration correction curve on the 481-bin 1/48-octave grid
    mutable std::mutex micCalMutex;
    std::atomic<bool> atomMicCalActive { false };
    juce::String micCalName;
    std::array<float, kNumFreqBins> micCalMagDb {};
    std::array<float, kNumFreqBins> micCalPhaseDeg {};
    float curDetDelayMs { 0.0f };
    float curDetDistM { 0.0f };
    bool  curDetInvert { false };
    bool  curDelayValid { false };
    int   delayTrackCounter { 0 };

    // Scrolling Spectrograph ring buffer (quantized 0..255 for minimal memory & fast copy)
    mutable std::mutex snapshotMutex;
    AnalysisSnapshot latestSnapshot {};
    std::array<uint8_t, kSpectroHistory * kSpectroCols> spectroGrid {};
    int spectroWriteRow { 0 };
    int spectroDecimCounter { 0 };

    Worker worker;
};
} // namespace NRass

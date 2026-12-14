#pragma once

#include <array>
#include <atomic>
#include <complex>
#include <mutex>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NAlign
{
struct MeterSnapshot
{
    float inLDb { -60.0f };
    float inRDb { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    float scDb { -60.0f };

    float correlationBefore { 0.0f };
    float correlationAfter  { 0.0f };
    float suggestedDelayMs  { 0.0f };
    bool  suggestedPolarity { false };
    bool  detectorValid     { false };
    bool  extSidechainActive { false };
    bool  pdcActive         { false };
    double sampleRate       { 48000.0 };
};

class Processor
{
public:
    static constexpr int kCorrCurvePoints = 129; // -20 ms .. +20 ms (idx 64 = 0 ms)
    static constexpr int kScopeSize       = 256;
    static constexpr int kWaveformSize    = 128;

    Processor();
    ~Processor();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    void process(juce::AudioBuffer<float>& mainBuffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 const juce::AudioBuffer<float>* sidechainBuffer);

    // Off-audio-thread analysis trigger (used by worker thread and offline tests)
    void runAnalysisNow();

    // Consumes any pending Auto-Track delayMs update for safe message-thread APVTS sync
    bool consumeAutoTrackParamUpdate(float& outDelayMs) noexcept;

    // 1-click AUTO PHASE solver (message thread): sweeps phaseDeg + invert on captured Ref/Tgt
    bool computeOptimalPhase(double phaseFreqHz,
                             double currentDelayMs,
                             double currentFineSamples,
                             float& outPhaseDeg,
                             bool& outInvert) const;

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<float, kCorrCurvePoints> getCorrelationCurve() const noexcept;
    void getPhaseScope(std::array<float, kScopeSize>& refOut,
                       std::array<float, kScopeSize>& tgtOut) const noexcept;
    void getWaveformSnapshot(std::array<float, kWaveformSize>& refOut,
                             std::array<float, kWaveformSize>& tgtOut) const noexcept;

private:
    class AnalysisWorker : public juce::Thread
    {
    public:
        explicit AnalysisWorker(Processor& ownerIn)
            : juce::Thread("nAlignAnalysisWorker"), owner(ownerIn) {}

        void run() override;

    private:
        Processor& owner;
    };

    struct FractionalDelayLine
    {
        std::vector<double> buffer;
        int mask { 0 };
        int writeIdx { 0 };

        void prepare(int minSamples)
        {
            int size = 1;
            while (size < minSamples + 16)
                size <<= 1;
            buffer.assign(static_cast<size_t>(size), 0.0);
            mask = size - 1;
            writeIdx = 0;
        }

        void reset()
        {
            std::fill(buffer.begin(), buffer.end(), 0.0);
            writeIdx = 0;
        }

        inline void push(double x) noexcept
        {
            buffer[static_cast<size_t>(writeIdx)] = x;
            writeIdx = (writeIdx + 1) & mask;
        }

        inline double readFractional(double delaySamples) const noexcept
        {
            const double maxD = static_cast<double>(mask - 4);
            const double d = std::clamp(delaySamples, 0.0, maxD);
            const int intD = static_cast<int>(std::floor(d));
            const double frac = d - static_cast<double>(intD);
            const int latest = (writeIdx - 1) & mask;

            if (intD == 0)
            {
                const double x0 = buffer[static_cast<size_t>(latest)];
                if (frac < 1.0e-7)
                    return x0;
                const double x1 = buffer[static_cast<size_t>((latest - 1) & mask)];
                const double x2 = buffer[static_cast<size_t>((latest - 2) & mask)];
                const double c0 = 0.5 * (1.0 - frac) * (2.0 - frac);
                const double c1 = frac * (2.0 - frac);
                const double c2 = -0.5 * frac * (1.0 - frac);
                return c0 * x0 + c1 * x1 + c2 * x2;
            }

            const double xm1 = buffer[static_cast<size_t>((latest - intD + 1) & mask)];
            const double x0  = buffer[static_cast<size_t>((latest - intD)     & mask)];
            const double xp1 = buffer[static_cast<size_t>((latest - intD - 1) & mask)];
            const double xp2 = buffer[static_cast<size_t>((latest - intD - 2) & mask)];

            const double t = frac;
            const double t2 = t * t;
            const double t3 = t2 * t;
            return 0.5 * ((2.0 * x0)
                        + (-xm1 + xp1) * t
                        + (2.0 * xm1 - 5.0 * x0 + 4.0 * xp1 - xp2) * t2
                        + (-xm1 + 3.0 * x0 - 3.0 * xp1 + xp2) * t3);
        }
    };

    struct AllPassStage
    {
        double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 };
        double a1 { 0.0 }, a2 { 0.0 };
        double z1 { 0.0 }, z2 { 0.0 };

        void reset() noexcept { z1 = 0.0; z2 = 0.0; }
        void setUnity() noexcept { b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0; }

        void setFromOmegaC(double omegaC, double q = 0.70710678) noexcept
        {
            const double g = std::clamp(omegaC, 1.0e-5, 1.0e3);
            const double g2 = g * g;
            const double gOverQ = g / std::max(0.2, q);
            const double denom = 1.0 + gOverQ + g2;
            b0 = (1.0 - gOverQ + g2) / denom;
            b1 = 2.0 * (g2 - 1.0) / denom;
            b2 = 1.0;
            a1 = b1;
            a2 = b0;
        }

        inline double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct BiquadFilter
    {
        double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 };
        double a1 { 0.0 }, a2 { 0.0 };
        double z1 { 0.0 }, z2 { 0.0 };

        void reset() noexcept { z1 = 0.0; z2 = 0.0; }

        void setButterworthLP(double fc, double sampleRate) noexcept
        {
            const double f = std::clamp(fc, 20.0, sampleRate * 0.45);
            const double g = std::tan(nbundle::dsp::kPi * f / sampleRate);
            const double g2 = g * g;
            constexpr double sqrt2 = 1.4142135623730951;
            const double denom = 1.0 + sqrt2 * g + g2;
            b0 = g2 / denom;
            b1 = 2.0 * g2 / denom;
            b2 = b0;
            a1 = 2.0 * (g2 - 1.0) / denom;
            a2 = (1.0 - sqrt2 * g + g2) / denom;
        }

        void setButterworthHP(double fc, double sampleRate) noexcept
        {
            const double f = std::clamp(fc, 20.0, sampleRate * 0.45);
            const double g = std::tan(nbundle::dsp::kPi * f / sampleRate);
            const double g2 = g * g;
            constexpr double sqrt2 = 1.4142135623730951;
            const double denom = 1.0 + sqrt2 * g + g2;
            b0 = 1.0 / denom;
            b1 = -2.0 / denom;
            b2 = b0;
            a1 = 2.0 * (g2 - 1.0) / denom;
            a2 = (1.0 - sqrt2 * g + g2) / denom;
        }

        inline double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    static void configureAllPassPair(AllPassStage& s0, AllPassStage& s1,
                                     double phaseDeg, double phaseFreqHz, double sampleRate) noexcept;
    void updateAllPassCoeffs(double phaseDeg, double phaseFreqHz);
    void updateLowBandCoeffs(double lowPhaseDeg, double lowXoverHz);
    inline double applyTargetPhase(int ch, double x) noexcept;
    void runCrossCorrelationFromFifo(uint32_t writePos);

    double sr { 48000.0 };
    std::array<FractionalDelayLine, 2> delayLines;
    std::array<FractionalDelayLine, 2> scDelayLines;
    std::array<std::array<AllPassStage, 2>, 2> allPass;    // [channel][stage]
    std::array<std::array<BiquadFilter, 2>, 2> xoverLP;    // [channel][stage] (LR4)
    std::array<std::array<BiquadFilter, 2>, 2> xoverHP;    // [channel][stage] (LR4)
    std::array<std::array<AllPassStage, 2>, 2> lowAllPass; // [channel][stage]

    // Smoothed parameters
    double smoothedDelaySamples { 0.0 };
    double smoothedPdcBias { 0.0 };
    double smoothedMix { 1.0 };
    double smoothedTrimLin { 1.0 };
    double smoothedPhaseWet { 0.0 };
    double smoothedLowPhaseWet { 0.0 };
    double delaySmoothCoeff { 0.05 };
    double paramSmoothCoeff { 0.01 };
    double lastPhaseDeg { -1.0 };
    double lastPhaseFreq { -1.0 };
    double lastLowPhaseDeg { -999.0 };
    double lastLowXoverHz { -1.0 };

    // RT-safe Auto-Track state (no APVTS mutation on audio thread)
    int autoTrackIntervalSamples { 9600 }; // ~200 ms at 48 kHz
    int autoTrackCounter { 0 };
    float autoTrackPeak { 0.0f };
    bool autoTrackActive { false };
    float autoTrackDelayMs { 0.0f };
    std::atomic<float> pendingAutoTrackDelayMs { 0.0f };
    std::atomic<bool>  autoTrackParamDirty { false };

    // Lock-free SPSC ring buffer (Audio thread writes, AnalysisWorker / AutoPhase reads)
    static constexpr uint32_t kFifoSize = 16384;
    static constexpr uint32_t kFifoMask = kFifoSize - 1u;
    std::array<float, kFifoSize> fifoRefRaw {};
    std::array<float, kFifoSize> fifoTgtRaw {};
    std::array<float, kFifoSize> fifoRefPost {};
    std::array<float, kFifoSize> fifoTgtPost {};
    std::atomic<uint32_t> fifoWritePos { 0 };
    std::atomic<uint32_t> lastAnalyzedPos { 0 };

    // Detector parameters published from audio thread to worker thread
    std::atomic<int>    atomDetectMode { 0 };
    std::atomic<float>  atomFocusHpf { 20.0f };
    std::atomic<float>  atomFocusLpf { 20000.0f };
    std::atomic<double> atomSampleRate { 48000.0 };

    // Off-audio-thread FFT GCC-PHAT workspace (only touched under analysisMutex, NEVER on audio thread)
    static constexpr int kFftOrder = 13;
    static constexpr int kFftSize  = 1 << kFftOrder; // 8192
    static constexpr int kCorrWin  = 4096;           // Symmetric Hann-windowed block zero-padded to 8192
    juce::dsp::FFT fft { kFftOrder };
    std::vector<std::complex<float>> fftInRef;
    std::vector<std::complex<float>> fftInTgt;
    std::vector<std::complex<float>> fftOutRef;
    std::vector<std::complex<float>> fftOutTgt;
    std::vector<std::complex<float>> fftProd;
    std::vector<std::complex<float>> fftCorr;
    std::vector<float> workRef;
    std::vector<float> workTgt;
    std::vector<float> hannWindow;
    mutable std::mutex analysisMutex;
    AnalysisWorker analysisWorker;

    // Scope ring buffers
    std::array<float, kScopeSize> scopeRefRing {};
    std::array<float, kScopeSize> scopeTgtRing {};
    int scopeIdx { 0 };

    // Snapshot data for UI
    std::atomic<float> meterInLDb { -60.0f };
    std::atomic<float> meterInRDb { -60.0f };
    std::atomic<float> meterOutLDb { -60.0f };
    std::atomic<float> meterOutRDb { -60.0f };
    std::atomic<float> meterScDb { -60.0f };

    std::atomic<float> atomCorrBefore { 0.0f };
    std::atomic<float> atomCorrAfter  { 0.0f };
    std::atomic<float> atomSuggDelayMs { 0.0f };
    std::atomic<bool>  atomSuggPol { false };
    std::atomic<bool>  atomDetValid { false };
    std::atomic<bool>  atomExtSc { false };
    std::atomic<bool>  atomPdcActive { false };

    std::array<std::atomic<float>, kCorrCurvePoints> atomCorrCurve {};
    std::array<std::atomic<float>, kScopeSize> atomScopeRef {};
    std::array<std::atomic<float>, kScopeSize> atomScopeTgt {};
    std::array<std::atomic<float>, kWaveformSize> atomWaveRef {};
    std::array<std::atomic<float>, kWaveformSize> atomWaveTgt {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Processor)
};
} // namespace NAlign

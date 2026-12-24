#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <complex>
#include <memory>
#include <mutex>
#include <vector>

namespace NMix
{
// Exact description of every linear IIR filter currently active in a track or master chain.
// Used to analytically compute H(e^jw) in < 0.3 ms without any audio sweep!
struct FilterCascadeSpec
{
    double sampleRate { 48000.0 };
    double preRingGuard { 0.60 }; // 0..1

    // Optional align 2nd-order all-pass
    bool alignApOn { false };
    double alignPhaseDeg { 0.0 };
    double alignPhaseFreq { 220.0 };

    // EQ filters (when eqOn)
    bool eqOn { false };
    double hpfHz { 24.0 };        // 24 dB/oct (2x Butterworth 2nd order) if > 21 Hz
    double lpfHz { 20000.0 };     // 12 dB/oct if < 19800 Hz
    double lowFreq { 90.0 },  lowGainDb { 0.0 };
    double lmfFreq { 380.0 }, lmfGainDb { 0.0 }, lmfQ { 1.1 };
    double hmfFreq { 2800.0 }, hmfGainDb { 0.0 }, hmfQ { 1.1 };
    double highFreq { 8500.0 }, highGainDb { 0.0 };

    // Optional Master 8-band tonal match EQ
    bool masterMatchOn { false };
    std::array<double, 8> masterBandFreqs { 45.0, 95.0, 210.0, 480.0, 1100.0, 2600.0, 6200.0, 12500.0 };
    std::array<double, 8> masterBandGains {};

    bool roughlyEquals(const FilterCascadeSpec& o) const noexcept
    {
        auto eq = [](double a, double b, double eps = 1.0e-3) { return std::abs(a - b) <= eps; };
        if (!eq(sampleRate, o.sampleRate, 1.0) || !eq(preRingGuard, o.preRingGuard, 0.005)) return false;
        if (alignApOn != o.alignApOn || !eq(alignPhaseDeg, o.alignPhaseDeg, 0.25) || !eq(alignPhaseFreq, o.alignPhaseFreq, 0.5)) return false;
        if (eqOn != o.eqOn) return false;
        if (eqOn)
        {
            if (!eq(hpfHz, o.hpfHz, 0.25) || !eq(lpfHz, o.lpfHz, 5.0)) return false;
            if (!eq(lowFreq, o.lowFreq, 0.5) || !eq(lowGainDb, o.lowGainDb, 0.04)) return false;
            if (!eq(lmfFreq, o.lmfFreq, 1.0) || !eq(lmfGainDb, o.lmfGainDb, 0.04) || !eq(lmfQ, o.lmfQ, 0.02)) return false;
            if (!eq(hmfFreq, o.hmfFreq, 2.0) || !eq(hmfGainDb, o.hmfGainDb, 0.04) || !eq(hmfQ, o.hmfQ, 0.02)) return false;
            if (!eq(highFreq, o.highFreq, 5.0) || !eq(highGainDb, o.highGainDb, 0.04)) return false;
        }
        if (masterMatchOn != o.masterMatchOn) return false;
        if (masterMatchOn)
        {
            for (size_t i = 0; i < 8; ++i)
                if (!eq(masterBandGains[i], o.masterBandGains[i], 0.22))
                    return false;
        }
        return true;
    }
};

struct PhaseTelemetry
{
    static constexpr int kPlotPoints = 64;
    std::array<float, kPlotPoints> phaseBeforeDeg {};
    std::array<float, kPlotPoints> phaseAfterDeg {};
    float rmsBeforeDeg { 0.0f };
    float rmsAfterDeg { 0.0f };
    bool active { false };
};

// Sub-millisecond analytical Unity-Magnitude All-Pass FIR phase linearizer.
// Uniform 1024-tap FIR (exact 512-sample PDC) partitioned into 8 x 128-sample FFT blocks.
// Four kernel slots keep both sides of the 16 ms crossfade alive until the audio thread releases them.
class AnalyticalPhaseEngine
{
public:
    static constexpr int kFirSize     = 1024;
    static constexpr int kHalfN       = 512;
    static constexpr int kBlockSize   = 128;
    static constexpr int kFftOrder    = 8; // 256-pt partition FFT
    static constexpr int kFftSize     = 256;
    static constexpr int kNumParts    = kFirSize / kBlockSize; // 8
    static constexpr int kSynthOrder  = 11; // 2048-pt 2x oversampled synthesis FFT
    static constexpr int kSynthFft    = 2048;

    AnalyticalPhaseEngine();
    ~AnalyticalPhaseEngine();

    void prepare(double sampleRate);
    void reset() noexcept;

    // Request async kernel rebuild whenever any IIR module changes (never blocks RT thread).
    void requestUpdate(const FilterCascadeSpec& spec) noexcept;

    // Synchronous rebuild (used by offline bounces & analysis tests).
    void updateSynchronous(const FilterCascadeSpec& spec);

    // Direct partition zero plus FFT tail keeps the delay at kHalfN.
    static constexpr int kLatencySamples = kHalfN; // 512 samples exact!

    void processStereo(float* left, float* right, int numSamples, bool enabled) noexcept;

    // Poll telemetry safely on UI thread.
    PhaseTelemetry getTelemetry() const;
    // Audio-thread only, valid until the next processStereo call.
    const PhaseTelemetry& activeTelemetry() const noexcept { return activeKernel->telemetry; }

    // Evaluate exact analytical complex response H(e^jw) of a FilterCascadeSpec at frequency hz.
    static std::complex<double> evalCascadeResponse(const FilterCascadeSpec& spec, double freqHz) noexcept;

private:
    struct Kernel
    {
        std::array<float, kFirSize> ir {};
        // Partition 0 (taps 0..127) runs direct/zero-block-delay for exact 512-sample PDC!
        // Partitions 1..7 (taps 128..1023) run in 256-pt FFT domain (block-aligned with 128-sample delay).
        std::array<std::array<float, kFftSize * 2>, kNumParts> partFreq {};
        PhaseTelemetry telemetry {};
    };

    class WorkerThread final : public juce::Thread
    {
    public:
        explicit WorkerThread(AnalyticalPhaseEngine& o) : juce::Thread("nMixPhaseWorker"), owner(o) {}
        void run() override { owner.workerLoop(); }
    private:
        AnalyticalPhaseEngine& owner;
    };

    void workerLoop();
    std::shared_ptr<Kernel> synthesizeKernel(const FilterCascadeSpec& spec);
    void publishKernel(std::shared_ptr<Kernel> k);

    void runBlockConvolve(const Kernel& k, int ch, const float* inBlock, float* outBlock) noexcept;

    double sr { 48000.0 };
    juce::dsp::FFT partFft { kFftOrder };
    juce::dsp::FFT kernelPartFft { kFftOrder };
    juce::dsp::FFT synthFft { kSynthOrder };

    std::mutex requestMutex, synthesisMutex;
    FilterCascadeSpec pendingReq {};
    FilterCascadeSpec lastSubmittedSpec {};
    bool hasSubmittedOnce { false }, lastWasOffline { false };
    bool reqDirty { false };

    // Two indices belong to the audio thread. The publisher can only recycle
    // the other two. An exchange transfers ownership of the complete kernel.
    static constexpr int readyBit = 4;
    std::array<std::shared_ptr<Kernel>, 4> kernels;
    std::atomic<int> exchangeIndex { 2 };
    int writing { 3 }, current { 0 }, spare { 1 };

    const Kernel* activeKernel { nullptr };
    const Kernel* prevKernel { nullptr };
    int crossfadePos { 0 };
    int crossfadeLen { 768 };

    // RT convolution state (per channel L/R, for active & crossfade-out kernels)
    struct ConvState
    {
        std::array<float, kBlockSize> inAccum {};
        std::array<float, kBlockSize> outReady {};
        std::array<float, kBlockSize> overlap {};
        std::array<float, kBlockSize> prevInBlock {};
        std::array<std::array<float, kFftSize * 2>, kNumParts> fdl {};
        int fdlPos { 0 };
        int accumPos { 0 };
        std::array<float, kFftSize * 2> workFreq {};
        std::array<float, kFftSize * 2> accFreq {};
        // Direct-form ring for Partition 0 (exact zero block delay!)
        std::array<float, kBlockSize> directRing {};
        int directPos { 0 };

        void reset() noexcept
        {
            inAccum.fill(0.0f); outReady.fill(0.0f); overlap.fill(0.0f);
            prevInBlock.fill(0.0f);
            for (auto& f : fdl) f.fill(0.0f);
            fdlPos = 0; accumPos = 0;
            directRing.fill(0.0f); directPos = 0;
        }
    };

    std::array<ConvState, 2> stateActive {};
    std::array<ConvState, 2> statePrev {};

    // Bypass delay line matching kLatencySamples (512 samples) so toggling Phase Linear is phase-aligned
    std::array<std::array<float, kLatencySamples + 4>, 2> dryDelay {};
    int dryDelayPos { 0 };
    float wetSmooth { 1.0f };

    mutable std::mutex telemetryMutex;
    PhaseTelemetry latestTelemetry {};

    std::unique_ptr<WorkerThread> worker;
};
} // namespace NMix

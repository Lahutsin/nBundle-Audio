#pragma once

#include <array>
#include <atomic>
#include <complex>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"
#include "AlignGroupHub.h"

namespace NAlignMix
{

struct MeterSnapshot
{
    float inLDb  { -60.0f };
    float inRDb  { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    double sampleRate { 48000.0 };
    int pdcSamples { 1200 };
    bool spectralActive { false };
};

// Lightweight 8-partition Overlap-Save FFT convolver for 1024-tap Spectral Phase FIR
// (exact total latency = kSpectralIrHalf (512) + kBlockSize (128) = 640 samples).
// Lock-free and deallocation-free on the real-time audio thread via epoch-based off-thread reclamation.
class SpectralFirConvolver
{
public:
    static constexpr int kPartOrder = 8;
    static constexpr int kFftSize   = 1 << kPartOrder; // 256
    static constexpr int kBlockSize = kFftSize / 2;    // 128
    static constexpr int kNumParts  = 8;               // 8 * 128 = 1024 taps
    static constexpr int kLatencySamples = kSpectralIrHalf + kBlockSize; // 640 samples

    struct Kernel
    {
        std::array<std::array<std::complex<float>, kFftSize>, kNumParts> parts {};
    };

    SpectralFirConvolver();
    ~SpectralFirConvolver();
    void reset();
    void loadIr(const std::array<float, kSpectralIrSize>& ir);
    void loadIdentity();
    void process(juce::AudioBuffer<float>& buf) noexcept;

private:
    struct RetiredEntry
    {
        std::shared_ptr<const Kernel> kernel;
        uint64_t safeEpoch { 0 };
    };

    void reclaimRetiredLocked();

    juce::dsp::FFT audioFft { kPartOrder };
    juce::dsp::FFT buildFft { kPartOrder };

    // Non-RT ownership & off-thread reclamation (NEVER locked on audio thread)
    std::mutex ownerMutex;
    std::shared_ptr<const Kernel> ownedKernel;
    std::vector<RetiredEntry> retiredKernels;

    // Lock-free RT-thread handoff & epoch tracking
    std::atomic<const Kernel*> publishedKernel { nullptr };
    std::atomic<uint64_t> rtEpoch { 0 };

    std::array<std::array<float, kBlockSize>, 2> prevIn {};
    std::array<std::array<float, kBlockSize>, 2> curIn {};
    std::array<std::array<float, kBlockSize>, 2> outBuf {};
    int accumPos { 0 };

    std::array<std::array<std::array<std::complex<float>, kFftSize>, kNumParts>, 2> fdl {};
    int fdlWriteIdx { 0 };

    std::array<std::complex<float>, kFftSize> workIn {};
    std::array<std::complex<float>, kFftSize> workSpec {};
    std::array<std::complex<float>, kFftSize> workOut {};
};

class DspProcessor
{
public:
    DspProcessor();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    void loadSpectralIr(const std::array<float, kSpectralIrSize>& ir);
    void clearSpectralIr();
    bool getSavedSpectralIr(std::array<float, kSpectralIrSize>& outIr) const;

    void setStereoSkewSamples(double skewSamples) noexcept { targetStereoSkewSamples.store(std::clamp(skewSamples, -512.0, 512.0), std::memory_order_relaxed); }
    double getStereoSkewSamples() const noexcept { return targetStereoSkewSamples.load(std::memory_order_relaxed); }

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioPlayHead* playHead,
                 TrackChannel* hubChannel,
                 juce::AudioProcessorValueTreeState& apvts);

    int computePdcSamples(juce::AudioProcessorValueTreeState& apvts) const noexcept;
    MeterSnapshot getMeterSnapshot() const noexcept;

private:
    struct FractionalDelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writeIdx { 0 };

        void prepare(int minSamples)
        {
            int sz = 1;
            while (sz < minSamples + 32)
                sz <<= 1;
            buf.assign(static_cast<size_t>(sz), 0.0);
            mask = sz - 1;
            writeIdx = 0;
        }

        void reset()
        {
            std::fill(buf.begin(), buf.end(), 0.0);
            writeIdx = 0;
        }

        inline void push(double x) noexcept
        {
            buf[static_cast<size_t>(writeIdx)] = x;
            writeIdx = (writeIdx + 1) & mask;
        }

        inline double readFractional(double delaySamples) const noexcept
        {
            const double d = std::clamp(delaySamples, 0.0, static_cast<double>(mask - 4));
            const int intD = static_cast<int>(std::floor(d));
            const double t = d - static_cast<double>(intD);
            const int latest = (writeIdx - 1) & mask;

            if (intD == 0)
            {
                const double x0 = buf[static_cast<size_t>(latest)];
                if (t < 1.0e-7) return x0;
                const double x1 = buf[static_cast<size_t>((latest - 1) & mask)];
                const double x2 = buf[static_cast<size_t>((latest - 2) & mask)];
                return 0.5 * (1.0 - t) * (2.0 - t) * x0
                     + t * (2.0 - t) * x1
                     - 0.5 * t * (1.0 - t) * x2;
            }

            const double xm1 = buf[static_cast<size_t>((latest - intD + 1) & mask)];
            const double x0  = buf[static_cast<size_t>((latest - intD)     & mask)];
            const double xp1 = buf[static_cast<size_t>((latest - intD - 1) & mask)];
            const double xp2 = buf[static_cast<size_t>((latest - intD - 2) & mask)];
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
        nbundle::dsp::TptSvf64 svf;

        void reset() noexcept { svf.reset(); }
        void setUnity() noexcept { svf.setUnity(); }

        void setFromOmegaC(double omegaC) noexcept
        {
            const double g = std::clamp(omegaC, 1.0e-5, 250.0);
            constexpr double k = 1.0 / 0.70710678;
            svf.g = g;
            svf.k = k;
            svf.a1 = 1.0 / (1.0 + g * (g + k));
            svf.a2 = g * svf.a1;
            svf.a3 = g * svf.a2;
            svf.m0 = 1.0;
            svf.m1 = -2.0 * k;
            svf.m2 = 0.0;
        }

        inline double process(double x) noexcept
        {
            return svf.process(x);
        }
    };

    void updateAllPassCoeffs(double phaseDeg, double phaseFreqHz);

    double sr { 48000.0 };
    int maxBlock { 512 };

    std::array<FractionalDelayLine, 2> wetDelay;
    std::array<FractionalDelayLine, 2> dryPdcDelay;
    std::array<std::array<AllPassStage, 2>, 2> allPass;
    SpectralFirConvolver spectralConv;

    juce::AudioBuffer<float> dryScratch;
    juce::AudioBuffer<float> wetScratch;

    double smoothedDelaySamples { 0.0 };
    double smoothedStereoSkew   { 0.0 };
    std::atomic<double> targetStereoSkewSamples { 0.0 };
    double smoothedPolarity { 1.0 };
    double smoothedMix { 1.0 };
    double smoothedTrim { 1.0 };
    double smoothedPower { 1.0 };
    double smoothedPhaseDeg { 0.0 };
    double smoothedPhaseFreq { 220.0 };
    double delaySmoothCoeff { 0.04 };
    double paramSmoothCoeff { 0.01 };

    double lastPhaseDeg { -1.0 };
    double lastPhaseFreq { -1.0 };
    bool firstBlockAfterReset { true };
    mutable std::mutex savedSpectralIrMutex;
    std::array<float, kSpectralIrSize> savedSpectralIr {};
    std::atomic<bool> hasCustomSpectralIr { false };

    std::atomic<float> meterInLDb  { -60.0f };
    std::atomic<float> meterInRDb  { -60.0f };
    std::atomic<float> meterOutLDb { -60.0f };
    std::atomic<float> meterOutRDb { -60.0f };
    std::atomic<int>   atomPdcSamples { 1200 };
    std::atomic<double> atomSr { 48000.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DspProcessor)
};

} // namespace NAlignMix

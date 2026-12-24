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

// Lightweight 8-partition Overlap-Save FFT convolver for 1024-tap Spectral Phase FIR (exact latency = 512 samples).
class SpectralFirConvolver
{
public:
    static constexpr int kPartOrder = 8;
    static constexpr int kFftSize   = 1 << kPartOrder; // 256
    static constexpr int kBlockSize = kFftSize / 2;    // 128
    static constexpr int kNumParts  = 8;               // 8 * 128 = 1024 taps

    struct Kernel
    {
        std::array<std::array<std::complex<float>, kFftSize>, kNumParts> parts {};
    };

    SpectralFirConvolver();
    void reset();
    void loadIr(const std::array<float, kSpectralIrSize>& ir);
    void loadIdentity();
    void process(juce::AudioBuffer<float>& buf) noexcept;

private:
    juce::dsp::FFT audioFft { kPartOrder };
    juce::dsp::FFT buildFft { kPartOrder };

    mutable juce::SpinLock swapLock;
    std::shared_ptr<const Kernel> activeKernel;
    std::shared_ptr<const Kernel> pendingKernel;
    std::array<std::shared_ptr<const Kernel>, 4> retiredRing {};
    size_t retiredIdx { 0 };
    bool hasPending { false };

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
        double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 }, a1 { 0.0 }, a2 { 0.0 };
        double z1 { 0.0 }, z2 { 0.0 };

        void reset() noexcept { z1 = 0.0; z2 = 0.0; }
        void setUnity() noexcept { b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0; }

        void setFromOmegaC(double omegaC) noexcept
        {
            const double g = std::clamp(omegaC, 1.0e-5, 1.0e3);
            const double g2 = g * g;
            const double gOverQ = g / 0.70710678;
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
    double smoothedPolarity { 1.0 };
    double smoothedMix { 1.0 };
    double smoothedTrim { 1.0 };
    double smoothedPower { 1.0 };
    double smoothedApWet { 0.0 };
    double delaySmoothCoeff { 0.04 };
    double paramSmoothCoeff { 0.01 };

    double lastPhaseDeg { -1.0 };
    double lastPhaseFreq { -1.0 };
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

#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NDeEss
{
inline constexpr int kResonanceBands = 16;
inline constexpr int kSpectrumBins   = 128;
inline constexpr int kFftOrder       = 11;
inline constexpr int kFftSize        = 1 << kFftOrder; // 2048

struct MeterSnapshot
{
    float inDbL        { -60.0f };
    float inDbR        { -60.0f };
    float outDbL       { -60.0f };
    float outDbR       { -60.0f };
    float currentGrDb  { 0.0f };   // Positive dB of attenuation (0..24)
    float peakGrDb     { 0.0f };   // Peak-hold GR (0..24)
    float detectorDb   { -60.0f }; // Active sidechain detector level
    int   activeMode   { 0 };
    bool  relativeOn   { true };
    bool  deltaOn      { false };
    bool  bypassed     { false };
    std::array<float, kResonanceBands> bandFreqsHz {};
    std::array<float, kResonanceBands> bandGrDb    {};
};

struct SpectrumSnapshot
{
    std::array<float, kSpectrumBins> preDb  {}; // -72..0 dB
    std::array<float, kSpectrumBins> postDb {}; // -72..0 dB
    std::array<float, kSpectrumBins> grCurveDb {}; // 0..-24 dB (negative = attenuation)
    std::array<float, kResonanceBands> bandFreqsHz {};
    std::array<float, kResonanceBands> bandGrDb    {};
};

class Processor
{
public:
    Processor();

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state);

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }

    MeterSnapshot getMeters() const noexcept;
    void copySpectrum(SpectrumSnapshot& dst) const noexcept;
    void resetPeakMeters() noexcept;

    static float binIndexToFreq(int idx) noexcept;

private:
    void updateDetectorFilters(double freqHz, double widthQ, double sharpness01, int mode);
    void updateDynamicFilters(int mode, double freqHz, double widthQ, double sharpness01);
    void computeFftAndCurve(int mode, double freqHz, double widthQ, double mix01, bool bypassed);
    static double computeSoftKneeGr(double overDb, double kneeDb, double ratio, double maxRangeDb) noexcept;

    double sampleRate { 48000.0 };
    int maxBlockSize { 512 };
    std::atomic<int> currentLatencySamples { 0 };

    // Lookahead delay buffer (stereo, up to 10ms headroom)
    std::vector<double> delayBufL;
    std::vector<double> delayBufR;
    int delayBufSize { 2048 };
    int delayWritePos { 0 };

    // Broadband RMS reference (for Relative / Auto threshold)
    double broadbandRmsSq { 1.0e-10 };

    // Single-band detector filters (Vocal / Wideband / Split / Master)
    nbundle::dsp::Biquad64 detFilterL1, detFilterR1;
    nbundle::dsp::Biquad64 detFilterL2, detFilterR2;
    double singleEnv { 1.0e-7 };
    double singleGrDb { 0.0 };

    // Vocal dynamic peaking filter & Master dynamic high-shelf filter
    nbundle::dsp::Biquad64 dynFilterL, dynFilterR;

    // Split-band LR4 crossover (Low = LP1->LP2, High = HP1->HP2)
    nbundle::dsp::Biquad64 splitLpL1, splitLpL2, splitHpL1, splitHpL2;
    nbundle::dsp::Biquad64 splitLpR1, splitLpR2, splitHpR1, splitHpR2;

    // 16-band Resonance Suppressor
    std::array<double, kResonanceBands> resFreqs {};
    std::array<nbundle::dsp::Biquad64, kResonanceBands> resDetL, resDetR;
    std::array<nbundle::dsp::Biquad64, kResonanceBands> resNotchL, resNotchR;
    std::array<double, kResonanceBands> resEnv {};
    std::array<double, kResonanceBands> resGrDb {};

    // DC blockers at output
    nbundle::dsp::DcBlocker dcL, dcR;

    // Parameter tracking to avoid redundant filter coefficient recalculation
    double lastDetFreq { -1.0 };
    double lastDetWidth { -1.0 };
    double lastDetSharp { -1.0 };
    int    lastMode { -1 };
    double lastSplitFreq { -1.0 };
    int    coeffUpdateCounter { 0 };

    // Smooth output gain & mix
    double smoothOutGain { 1.0 };
    double smoothMix { 1.0 };

    // Real-time 2048-pt FFT for Pre & Post spectrum
    juce::dsp::FFT fft { kFftOrder };
    std::array<float, kFftSize> hannWindow {};
    std::array<float, kFftSize> preRing {};
    std::array<float, kFftSize> postRing {};
    std::array<float, kFftSize * 2> fftWork {};
    int fftWritePos { 0 };
    int fftHopCounter { 0 };
    std::array<float, kSpectrumBins> smoothPreDb {};
    std::array<float, kSpectrumBins> smoothPostDb {};
    std::array<float, kSpectrumBins> smoothGrCurveDb {};

    // Thread-safe snapshots
    mutable juce::SpinLock meterLock;
    MeterSnapshot meterSnap {};
    float peakGrHold { 0.0f };

    mutable juce::SpinLock spectrumLock;
    SpectrumSnapshot spectrumSnap {};
};
} // namespace NDeEss

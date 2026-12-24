#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NDeEss
{
inline constexpr int kResonanceBands    = 16;
inline constexpr int kSpectrumBins      = 128;
inline constexpr int kFftOrder          = 11;
inline constexpr int kFftSize           = 1 << kFftOrder; // 2048
inline constexpr int kAnalyzerRingSize  = 16384;          // Power of 2, 8x FFT size
inline constexpr int kAnalyzerRingMask  = kAnalyzerRingSize - 1;

inline constexpr int kSpecFftOrder      = 10;
inline constexpr int kSpecFftSize       = 1 << kSpecFftOrder;     // 1024
inline constexpr int kSpecFftMask       = kSpecFftSize - 1;
inline constexpr int kSpecHopSize       = kSpecFftSize / 4;       // 256 (75% overlap)
inline constexpr int kSpecBins          = (kSpecFftSize / 2) + 1; // 513
inline constexpr int kSpecIrFlatLen     = 160;                    // Flat center preserves surgical narrowband depth
inline constexpr int kSpecIrHalfLen     = 256;                    // 512-tap Tukey impulse window prevents circular wrap-around

struct MeterSnapshot
{
    float inDbL        { -60.0f };
    float inDbR        { -60.0f };
    float outDbL       { -60.0f };
    float outDbR       { -60.0f };
    float currentGrDb  { 0.0f };   // Positive dB of attenuation (0..24)
    float peakGrDb     { 0.0f };   // Peak-hold GR (0..24)
    float detectorDb   { -60.0f }; // Active sidechain detector level
    float voicedGuard  { 0.0f };   // 0..1 voiced formant guard activity in VOCAL Relative mode
    int   activeMode   { 0 };
    int   channelMode  { 0 };
    bool  relativeOn   { true };
    bool  deltaOn      { false };
    bool  scListenOn   { false };
    bool  extScOn      { false };
    bool  extScConnected { false };
    bool  bypassed     { false };
    std::array<float, kResonanceBands> bandFreqsHz {};
    std::array<float, kResonanceBands> bandGrDb    {};
};

struct SpectrumSnapshot
{
    std::array<float, kSpectrumBins> preDb     {}; // -72..0 dB
    std::array<float, kSpectrumBins> postDb    {}; // -72..0 dB
    std::array<float, kSpectrumBins> grCurveDb {}; // 0..-24 dB (negative = attenuation)
    std::array<float, kResonanceBands> bandFreqsHz {};
    std::array<float, kResonanceBands> bandGrDb    {};
};

class Processor
{
public:
    Processor();

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec, double initialLookaheadMs = 1.5, int initialMode = 0);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 const juce::AudioBuffer<float>* externalSidechain = nullptr);

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }

    MeterSnapshot getMeters() const noexcept;
    void copySpectrum(SpectrumSnapshot& dst) const noexcept;
    void updateSpectrumOnUiThread(SpectrumSnapshot& dst) noexcept;
    void resetPeakMeters() noexcept;

    static float binIndexToFreq(int idx) noexcept;
    static double evalSensitivityDb(double freqHz, double sensLowDb, double sensMidDb, double sensHighDb) noexcept;

private:
    struct CurveParamsSnapshot
    {
        double sampleRate   { 48000.0 };
        int    mode         { 0 };
        double freqHz       { 6500.0 };
        double widthQ       { 1.6 };
        double sharpness01  { 0.55 };
        double mix01        { 1.0 };
        double singleGrDb   { 0.0 };
        bool   bypassed     { false };
        std::array<double, kResonanceBands> resFreqs {};
        std::array<double, kResonanceBands> resEffGrDb {};
        std::array<float, kSpecBins> specGrDb {};
    };

    void processSpectralFrame(int chMode, bool useExtSc, bool scListenOn,
                              double freqHz, double widthQ, double threshDb,
                              double maxRange, double sharp01, double kneeDb, double ratio,
                              double hopAtt, double hopRel, bool relativeOn,
                              double bbDbL, double bbDbR,
                              double sensLowDb, double sensMidDb, double sensHighDb) noexcept;

    void updateDetectorFilters(double freqHz, double widthQ, double sharpness01, int mode);
    void updateDynamicFilters(int mode, double freqHz, double widthQ, double sharpness01,
                              double grL, double grR);
    double normalizeResonanceGr(const std::array<double, kResonanceBands>& rawGr,
                                std::array<double, kResonanceBands>& effGr,
                                double maxRangeDb) const noexcept;
    static double computeSoftKneeGr(double overDb, double kneeDb, double ratio, double maxRangeDb) noexcept;

    struct CachedParams
    {
        nbundle::dsp::CachedParam bypass, mode, channelMode, freq, width, threshold, range, sharpness;
        nbundle::dsp::CachedParam attack, release, lookahead, relative, delta, scListen, extSc;
        nbundle::dsp::CachedParam mix, output, sensLow, sensMid, sensHigh;
    };

    CachedParams cachedParams;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

    void clearSpectralState() noexcept;
    void windowSpectralGainMask(const std::array<double, kSpecBins>& grDbArr,
                                std::array<float, kSpecBins>& outLinGain) noexcept;

    double sampleRate { 48000.0 };
    int maxBlockSize { 512 };
    std::atomic<int> currentLatencySamples { 0 };

    // Lookahead delay buffer (stereo, up to 12 ms headroom)
    std::vector<double> delayBufL;
    std::vector<double> delayBufR;
    int delayBufSize { 2048 };
    int delayWritePos { 0 };
    double smoothLookSamples { 0.0 };
    bool delayInitialized { false };

    // Click-free ~10 ms bypass crossfade (1.0 = active, 0.0 = bypassed)
    double activeFade { 1.0 };

    // Broadband RMS & 200-1200 Hz Vocal Formant RMS references (per-channel for Dual-Mono/M/S)
    double broadbandRmsSqL { 1.0e-10 };
    double broadbandRmsSqR { 1.0e-10 };
    double formantRmsSqL   { 1.0e-10 };
    double formantRmsSqR   { 1.0e-10 };
    nbundle::dsp::Biquad64 formantHpL, formantLpL;
    nbundle::dsp::Biquad64 formantHpR, formantLpR;

    // Single-band detector filters (Vocal / Wideband / Split / Master)
    nbundle::dsp::Biquad64 detFilterL1, detFilterR1;
    nbundle::dsp::Biquad64 detFilterL2, detFilterR2;
    double singleEnvL { 1.0e-7 };
    double singleEnvR { 1.0e-7 };
    double singleGrDbL { 0.0 };
    double singleGrDbR { 0.0 };

    // Zero-Delay Feedback TPT SVF dynamic peaking (Vocal) & dynamic high-shelf (Master)
    nbundle::dsp::TptSvf64 dynFilterL, dynFilterR;

    // Split-band LR4 crossover (Low = LP1->LP2, High = HP1->HP2)
    nbundle::dsp::Biquad64 splitLpL1, splitLpL2, splitHpL1, splitHpL2;
    nbundle::dsp::Biquad64 splitLpR1, splitLpR2, splitHpR1, splitHpR2;

    // 16-band Overlap-Normalized Resonance Suppressor (TPT SVF notches)
    std::array<double, kResonanceBands> resFreqs {};
    std::array<std::array<double, kResonanceBands>, kResonanceBands> resOverlap {};
    std::array<nbundle::dsp::Biquad64, kResonanceBands> resDetL, resDetR;
    std::array<nbundle::dsp::TptSvf64, kResonanceBands> resNotchL, resNotchR;
    std::array<double, kResonanceBands> resEnvL {};
    std::array<double, kResonanceBands> resEnvR {};
    std::array<double, kResonanceBands> resGrDbL {};
    std::array<double, kResonanceBands> resGrDbR {};
    std::array<double, kResonanceBands> resEffGrDbL {};
    std::array<double, kResonanceBands> resEffGrDbR {};

    // High-Resolution 513-bin STFT 1024-pt 75% Overlap-Add Spectral Suppressor (zero-allocation)
    juce::dsp::FFT specFft { kSpecFftOrder };
    std::array<float, kSpecFftSize> specHann {};
    std::array<float, kSpecIrHalfLen + 1> specIrWindow {};
    std::array<std::array<float, kSpecFftSize>, 2> specInRing {};
    std::array<std::array<float, kSpecFftSize>, 2> specDetRing {};
    std::array<std::array<float, kSpecFftSize>, 2> specOutRing {};
    std::array<float, kSpecFftSize * 2> specFftL {};
    std::array<float, kSpecFftSize * 2> specFftR {};
    std::array<float, kSpecFftSize * 2> specDetFftL {};
    std::array<float, kSpecFftSize * 2> specDetFftR {};
    std::array<float, kSpecFftSize * 2> specGainWork {};
    std::array<std::array<float, kSpecBins>, 2> specGainLin {};
    std::array<double, kSpecBins> specBinDb {};
    std::array<double, kSpecBins + 1> specPrefixDb {};
    std::array<double, kSpecBins> specTargetGr {};
    std::array<double, kSpecBins> specSmoothGr {};
    std::array<std::array<double, kSpecBins>, 2> specGrDb {};
    std::array<float, kSpecBins> specVisGrDb {};
    int    specPos { 0 };
    int    specHopCounter { 0 };
    double specLastMaxGrDb { 0.0 };
    double specLastDetDb { -72.0 };
    bool   wasSpectralMode { false };
    double specModeFade { 1.0 };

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

    // Lock-free audio-to-UI ring buffer (audio thread writes only, UI thread reads & runs FFT)
    std::array<float, kAnalyzerRingSize> preRing {};
    std::array<float, kAnalyzerRingSize> postRing {};
    std::atomic<uint64_t> analyzerWriteCount { 0 };

    // UI-thread-only FFT & curve computation state (never touched on audio thread)
    juce::dsp::FFT fft { kFftOrder };
    std::array<float, kFftSize> hannWindow {};
    std::array<float, kFftSize> uiPreCopy {};
    std::array<float, kFftSize> uiPostCopy {};
    std::array<float, kFftSize * 2> fftWork {};
    uint64_t lastAnalyzerReadCount { 0 };
    std::array<float, kSpectrumBins> smoothPreDb {};
    std::array<float, kSpectrumBins> smoothPostDb {};
    std::array<float, kSpectrumBins> smoothGrCurveDb {};

    // Thread-safe snapshots
    mutable juce::SpinLock meterLock;
    MeterSnapshot meterSnap {};
    float peakGrHold { 0.0f };

    mutable juce::SpinLock curveLock;
    CurveParamsSnapshot curveParams {};

    mutable juce::SpinLock spectrumLock;
    SpectrumSnapshot spectrumSnap {};
};
} // namespace NDeEss

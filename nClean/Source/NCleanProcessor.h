#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NClean
{
inline constexpr int kFftOrder      = 10;
inline constexpr int kFftSize       = 1 << kFftOrder; // 1024
inline constexpr int kHopSize       = kFftSize / 4;   // 256 (75% overlap)
inline constexpr int kNumBins       = kFftSize / 2 + 1; // 513
inline constexpr int kPdcSamples    = kFftSize;       // Exact 1024-sample PDC
inline constexpr int kMaxHarmonics  = 8;
inline constexpr int kSpecPoints    = 96;             // Log-spaced OLED display bins
inline constexpr int kThreshBands   = 5;              // 5-node multi-band spectral threshold curve (RX Voice De-noise)
inline constexpr int kNeuralBands   = 22;             // 22-band ERB recurrent speech-presence network (Clarity Vx / RNNoise style)

struct MeterSnapshot
{
    float inPeakDbL { -60.0f };
    float inPeakDbR { -60.0f };
    float outPeakDbL { -60.0f };
    float outPeakDbR { -60.0f };
    float avgReductionDb { 0.0f };
    float humReductionDb { 0.0f };
    float clickActivity { 0.0f };
    uint32_t recentClicks { 0 };
    bool isLearning { false };
    bool hasLearnedProfile { false };
    int pdcSamples { kPdcSamples };
    double sampleRate { 48000.0 };

    std::array<float, kSpecPoints> inSpecDb {};
    std::array<float, kSpecPoints> outSpecDb {};
    std::array<float, kSpecPoints> noiseFloorDb {};
    std::array<float, kSpecPoints> reductionDb {};
};

class DspProcessor
{
public:
    DspProcessor();

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer, int numInputChannels) noexcept;

    int getLatencySamples() const noexcept { return kPdcSamples; }
    MeterSnapshot getMeterSnapshot() const noexcept;

    // Learned noise profile serialization & control
    bool getLearnedNoiseProfile(std::array<float, kNumBins>& outPsd, double& outSampleRate) const noexcept;
    void loadLearnedNoiseProfile(const std::array<float, kNumBins>& psd, double savedSampleRate) noexcept;
    void clearLearnedNoiseProfile() noexcept;
    bool hasLearnedNoiseProfile() const noexcept { return hasLearnedProfile.load(std::memory_order_acquire); }

    // 5-Node Multi-Band Spectral Threshold Shaping (120 Hz, 500 Hz, 1.5 kHz, 4 kHz, 10 kHz, -18..+18 dB)
    void setBandThresholdOffsetDb(int bandIndex, float offsetDb) noexcept;
    float getBandThresholdOffsetDb(int bandIndex) const noexcept;
    void resetBandThresholdOffsets() noexcept;

private:
    static constexpr int kOlaMask       = (kFftSize * 2) - 1; // 2047
    static constexpr int kInMask        = kFftSize - 1;       // 1023
    static constexpr int kDelayBufSize  = kFftSize * 2;       // 2048
    static constexpr int kDelayMask     = kDelayBufSize - 1;
    static constexpr int kMinSubWindows = 4;
    static constexpr int kMinSubWinLen  = 24;                 // ~0.13s per sub-window
    static constexpr int kMaxEarlyHops  = 16;                 // supports ~21 ms direct/early guard up to 192 kHz
    static constexpr int kGainIrHalfLen = 256;                // 513-tap zero-phase Tukey IR window against circular time-aliasing

    struct DeClickChannel
    {
        std::array<double, 4> cleanHist {};
        std::array<double, 4> rawHist {};
        double envSlow { 1.0e-5 };
        double sigEnv { 1.0e-4 };
        int warmSamples { 0 };
        int repairRun { 0 };
        int cooldown { 0 };
        double lastSlope { 0.0 };

        void reset() noexcept
        {
            cleanHist.fill(0.0);
            rawHist.fill(0.0);
            envSlow = 1.0e-5;
            sigEnv = 1.0e-4;
            warmSamples = 0;
            repairRun = 0;
            cooldown = 0;
            lastSlope = 0.0;
        }
    };

    void updateStage1Filters(float rumbleHz, int deHumMode, float deHumAmtPct, int harmonics) noexcept;
    void windowSpectralGainMask(std::array<float, kNumBins>& gains) noexcept;
    double processDeClickSample(int ch, double x, float amount, float sens, bool& clickedOut) noexcept;
    void processDeClipFrame(float* frame, int len, float amountPct, float threshDb) noexcept;
    void computeNeuralVoiceMask(float denoiseThreshDb, float gMinDn, std::array<float, kNumBins>& outGains) noexcept;
    void processSpectralFrame(int activeChannels,
                              int denoiseMode,
                              bool learnNow,
                              float deClipAmtPct,
                              float deClipThreshDb,
                              float denoiseRedDb,
                              float denoiseThreshDb,
                              float smoothnessPct,
                              float dereverbAmtPct,
                              float dereverbTailMs,
                              float dereverbFocusPct,
                              float voiceFocusPct) noexcept;
    void publishTelemetry(float inL, float inR, float outL, float outR,
                          float humDb, float clickAct, uint32_t clicks,
                          bool learnNow) noexcept;

    double sr { 48000.0 };
    bool paramsBound { false };

    // Cached atomic parameter readers (zero string lookup on audio thread)
    nbundle::dsp::CachedParam pPower;
    nbundle::dsp::CachedParam pListenMode;
    nbundle::dsp::CachedParam pMix;
    nbundle::dsp::CachedParam pOutTrimDb;
    nbundle::dsp::CachedParam pRumbleHz;
    nbundle::dsp::CachedParam pDeHumMode;
    nbundle::dsp::CachedParam pDeHumAmount;
    nbundle::dsp::CachedParam pDeHumHarmonics;
    nbundle::dsp::CachedParam pDeClickAmount;
    nbundle::dsp::CachedParam pDeClickSens;
    nbundle::dsp::CachedParam pDeClipAmount;
    nbundle::dsp::CachedParam pDeClipThresh;
    nbundle::dsp::CachedParam pDePlosiveAmount;
    nbundle::dsp::CachedParam pDenoiseMode;
    nbundle::dsp::CachedParam pLearnNoise;
    nbundle::dsp::CachedParam pDenoiseReduction;
    nbundle::dsp::CachedParam pDenoiseThresh;
    nbundle::dsp::CachedParam pSmoothness;
    nbundle::dsp::CachedParam pDereverbAmount;
    nbundle::dsp::CachedParam pDereverbTailMs;
    nbundle::dsp::CachedParam pDereverbFocus;
    nbundle::dsp::CachedParam pVoiceFocus;

    // Stage 1: Rumble 24 dB/oct Butterworth HPF + 8-harmonic TPT SVF surgical notches
    std::array<std::array<nbundle::dsp::TptSvf64, 2>, 2> rumbleHpf {};
    std::array<std::array<nbundle::dsp::TptSvf64, kMaxHarmonics>, 2> humNotches {};
    float lastRumbleHz { -1.0f };
    int lastDeHumMode { -1 };
    float lastDeHumAmt { -1.0f };
    int lastDeHumHarmonics { -1 };
    double rumbleBlend { 0.0 };
    double humBlend { 0.0 };
    double humEnergyIn { 0.0 };
    double humEnergyRemoved { 0.0 };

    // Stage 2: Zero-Latency De-Click
    std::array<DeClickChannel, 2> deClickCh {};
    double clickEnvAlpha { 0.001 };
    double sigEnvAlpha { 0.002 };
    int maxClickRunSamples { 96 };
    float clickMeterSmooth { 0.0f };
    uint32_t clickCounterAccum { 0 };
    int clickCounterDecaySamples { 0 };

    // Stage 2b: Zero-Latency Dynamic De-Plosive (20-165 Hz sub-burst detector + TPT SVF dynamic low-shelf)
    std::array<nbundle::dsp::TptSvf64, 2> plosiveLowLp {};
    std::array<nbundle::dsp::TptSvf64, 2> plosiveMidBp {};
    std::array<nbundle::dsp::TptSvf64, 2> plosiveShelf {};
    double plosiveEnvLowFast { 0.0 };
    double plosiveEnvLowSlow { 1.0e-4 };
    double plosiveEnvMid { 1.0e-4 };
    double plosiveGainDbSmooth { 0.0 };
    double plosiveAtkFast { 0.01 };
    double plosiveRelFast { 0.001 };
    double plosiveSlowCoeff { 0.0001 };
    double plosiveMidCoeff { 0.002 };

    // 5-Node Multi-Band Spectral Threshold Shaping (lock-free atomic dB offsets)
    std::array<std::atomic<float>, kThreshBands> bandThreshOffsetDb {};
    std::array<float, kNumBins> bandThreshDbPerBin {};

    // Neural-Style 22-Band ERB Recurrent Voice Isolator State (zero-alloc, RT-safe)
    std::array<int, kNeuralBands + 1> neuralBandEdges {};
    std::array<float, kNeuralBands> neuralGruH {};
    std::array<float, kNeuralBands> neuralBandPrevLog {};
    std::array<float, kNumBins> curMag {};
    float neuralVoiceGruH { 0.0f };

    // Stage 3: STFT 1024-pt Hann OLA (75% overlap, exact 1024-smp latency)
    juce::dsp::FFT fft { kFftOrder };
    std::array<float, kFftSize> analysisWin {};
    std::array<float, kFftSize> synthesisWin {};
    std::array<std::array<float, kFftSize>, 2> inRing {};
    std::array<std::array<float, kFftSize * 2>, 2> olaRing {};
    std::array<std::array<float, kDelayBufSize>, 2> dryDelay {};
    std::array<std::array<float, kDelayBufSize>, 2> stage2Delay {};
    int inWritePos { 0 };
    int outReadPos { 0 };
    int delayWritePos { 0 };
    int hopCount { 0 };

    // Scratch FFT buffers (audio-thread owned, zero allocation)
    std::array<std::array<float, kFftSize * 2>, 2> fftWork {};
    std::array<float, kFftSize * 2> gainMaskWork {};
    std::array<float, kGainIrHalfLen + 1> gainIrWindow {};
    std::array<float, kNumBins> curPower {};
    std::array<float, kNumBins> smoothedPower {};
    std::array<float, kNumBins> prevCleanPsd {};
    std::array<float, kNumBins> adaptiveNoisePsd {};
    std::array<float, kNumBins> learnedNoisePsd {};
    std::array<float, kNumBins> noiseSmoothed {};
    std::array<float, kNumBins> gainRaw {};
    std::array<float, kNumBins> gainSmooth {};
    std::array<float, kNumBins> gainPrev {};

    // Minimum-statistics sub-window tracker
    std::array<std::array<float, kNumBins>, kMinSubWindows> minSubWin {};
    int minSubSlot { 0 };
    int minSubFrame { 0 };
    std::array<float, kNumBins> speechProb {};
    int adaptiveFrameCount { 0 };

    // Learn state
    bool wasLearning { false };
    int learnFrameCount { 0 };
    std::atomic<bool> hasLearnedProfile { false };
    double learnedProfileSr { 48000.0 };

    // De-reverb per-bin late tail estimator
    std::array<std::array<float, kNumBins>, kMaxEarlyHops> earlyPowerHist {};
    int earlyHops { 4 };
    int earlyHistPos { 0 };
    std::array<float, kNumBins> lateReverbPsd {};

    // Smoothers for Power / Mix / Output Trim
    double powerGain { 1.0 };
    double mixSmooth { 1.0 };
    double outGainSmooth { 1.0 };
    double paramCoeff { 0.002 };

    // Precomputed OLED log-frequency bin mapping (96 display points across 20 Hz .. 20 kHz)
    std::array<float, kSpecPoints> specBinLow {};
    std::array<float, kSpecPoints> specBinHigh {};
    std::array<float, kSpecPoints> dispInDb {};
    std::array<float, kSpecPoints> dispOutDb {};
    std::array<float, kSpecPoints> dispNoiseDb {};
    std::array<float, kSpecPoints> dispRedDb {};
    float dispAvgRedDb { 0.0f };

    // Thread-safe snapshots (UI & state serialization)
    mutable juce::SpinLock telemetryLock;
    MeterSnapshot telemetry {};

    mutable juce::SpinLock profileLock;
    std::array<float, kNumBins> savedLearnedPsd {};
    bool savedProfileValid { false };
    double savedProfileSr { 48000.0 };
    std::atomic<bool> pendingProfileReload { false };
};
} // namespace NClean

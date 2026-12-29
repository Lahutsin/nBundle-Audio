#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NSat
{
struct MeterSnapshot
{
    float inDbL { -60.0f };
    float inDbR { -60.0f };
    float outDbL { -60.0f };
    float outDbR { -60.0f };
    float satActivityDb { 0.0f };
    float autoGainDb { 0.0f };
    std::array<float, 3> bandInDb { -60.0f, -60.0f, -60.0f };
    std::array<float, 3> bandSatNorm { 0.0f, 0.0f, 0.0f };
    float liveInPeak { 0.0f };
    float liveOutPeak { 0.0f };
};

// First-order Antiderivative Antialiasing (ADAA1) Hard Clipper
struct AdaaHardClip
{
    double xPrev { 0.0 };
    bool initialized { false };

    void reset() noexcept { xPrev = 0.0; initialized = false; }

    static inline double f(double u) noexcept
    {
        return std::clamp(u, -1.0, 1.0);
    }

    static inline double F(double u) noexcept
    {
        const double au = std::abs(u);
        return (au <= 1.0) ? (0.5 * u * u) : (au - 0.5);
    }

    inline double process(double x, double bias = 0.0) noexcept
    {
        const double fb = (bias == 0.0) ? 0.0 : f(bias);
        if (!initialized)
        {
            initialized = true;
            xPrev = x;
            return f(x + bias) - fb;
        }
        const double dx = x - xPrev;
        double y = 0.0;
        if (std::abs(dx) < 1.0e-4)
        {
            y = f(0.5 * (x + xPrev) + bias) - fb;
        }
        else
        {
            const double F1 = F(x + bias) - x * fb;
            const double F0 = F(xPrev + bias) - xPrev * fb;
            y = (F1 - F0) / dx;
        }
        xPrev = x;
        return y;
    }
};

// First-order Antiderivative Antialiasing (ADAA1) Soft Clipper (atan-based)
struct AdaaAtan
{
    double xPrev { 0.0 };
    bool initialized { false };

    void reset() noexcept { xPrev = 0.0; initialized = false; }

    static inline double F(double u) noexcept
    {
        return u * std::atan(u) - 0.5 * std::log1p(u * u);
    }

    inline double process(double x, double bias = 0.0) noexcept
    {
        constexpr double invHalfPi = 2.0 / nbundle::dsp::kPi;
        const double fb = (bias == 0.0) ? 0.0 : std::atan(bias);
        if (!initialized)
        {
            initialized = true;
            xPrev = x;
            return (std::atan(x + bias) - fb) * invHalfPi;
        }
        const double dx = x - xPrev;
        double y = 0.0;
        if (std::abs(dx) < 1.0e-4)
        {
            y = (std::atan(0.5 * (x + xPrev) + bias) - fb) * invHalfPi;
        }
        else
        {
            const double F1 = F(x + bias) - x * fb;
            const double F0 = F(xPrev + bias) - xPrev * fb;
            y = ((F1 - F0) / dx) * invHalfPi;
        }
        xPrev = x;
        return y;
    }
};

// First-order Antiderivative Antialiasing (ADAA1) C-infinity smooth sqrt warp: f(u) = sqrt(u^2 + 0.25) - 0.5
struct AdaaSmoothSqrt
{
    double xPrev { 0.0 };
    bool initialized { false };

    void reset() noexcept { xPrev = 0.0; initialized = false; }

    static inline double f(double u) noexcept
    {
        return std::sqrt(u * u + 0.25) - 0.5;
    }

    static inline double F(double u) noexcept
    {
        const double r = std::sqrt(u * u + 0.25);
        return 0.5 * (u * r + 0.25 * std::asinh(2.0 * u)) - 0.5 * u;
    }

    inline double process(double x) noexcept
    {
        if (!initialized)
        {
            initialized = true;
            xPrev = x;
            return f(x);
        }
        const double dx = x - xPrev;
        double y = 0.0;
        if (std::abs(dx) < 1.0e-4)
            y = f(0.5 * (x + xPrev));
        else
            y = (F(x) - F(xPrev)) / dx;
        xPrev = x;
        return y;
    }
};

class Processor
{
public:
    Processor() = default;

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 const juce::AudioBuffer<float>* sidechain = nullptr);

    // Stage 5 Pro DSP Controls (lock-free, RT-safe, 100% backwards-compatible defaults)
    void setFeedbackSatAmt(float amt) noexcept { feedbackSatAmt.store(std::clamp(amt, 0.0f, 0.45f), std::memory_order_relaxed); }
    float getFeedbackSatAmt() const noexcept { return feedbackSatAmt.load(std::memory_order_relaxed); }
    void setExtScDriveAmt(float amt) noexcept { extScDriveAmt.store(std::clamp(amt, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getExtScDriveAmt() const noexcept { return extScDriveAmt.load(std::memory_order_relaxed); }
    void setEnvToToneDb(float db) noexcept { envToToneDb.store(std::clamp(db, -6.0f, 6.0f), std::memory_order_relaxed); }
    float getEnvToToneDb() const noexcept { return envToToneDb.load(std::memory_order_relaxed); }

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }
    MeterSnapshot getMeterSnapshot() const noexcept;

    // Pure mathematical transfer curve evaluation for UI visualization (x in [-1, 1])
    static double evalTransferCurve(int modelIdx, double x, double drive01, double biasNorm) noexcept;

private:
    struct CachedParams
    {
        nbundle::dsp::CachedParam power, model, multiband, lowXover, highXover;
        nbundle::dsp::CachedParam lowDrive, lowLevel, lowSolo, lowBypass, lowModel;
        nbundle::dsp::CachedParam midDrive, midLevel, midSolo, midBypass, midModel;
        nbundle::dsp::CachedParam highDrive, highLevel, highSolo, highBypass, highModel;
        nbundle::dsp::CachedParam bias, sag, envDrive, wowFlutter, tone, msBalance, preHpf, postLpf;
        nbundle::dsp::CachedParam oversampling, autoGain, delta, mix, output;
    };

    struct BandShaper
    {
        nbundle::dsp::AdaaTanh tanhShaper;
        nbundle::dsp::AdaaTanh hystShaper;
        AdaaAtan atanShaper;
        AdaaHardClip hardClipShaper;
        AdaaSmoothSqrt triodeWarp;
        nbundle::dsp::ThiranHalfSampleDelay dryDelay;
        nbundle::dsp::ThiranHalfSampleDelay dryDelay2;
        nbundle::dsp::ThiranHalfSampleDelay cascadeDelay;
        nbundle::dsp::DcBlocker dcBlock;
        nbundle::dsp::Biquad64 tapePreEmph;
        nbundle::dsp::Biquad64 tapeDeEmph;
        nbundle::dsp::Biquad64 tapeHeadBump;
        int cachedTapeModel { -1 };
        double cachedOsSr { 0.0 };
        double hfEraseState { 0.0 };
        double fluxState { 0.0 };
        double hystState { 0.0 };
        double fluxCoeff { 0.01 };
        double hystCoeff { 0.05 };
        double sagEnv { 0.0 };
        double sagAtt { 0.002 };
        double sagRel { 0.0001 };
        double fastEnv { 0.0 };
        double slowEnv { 0.0 };
        double fastCoeff { 0.002 };
        double slowCoeff { 0.0002 };
        double fbState { 0.0 };

        void prepare(double osSr) noexcept
        {
            const double safeSr = std::max(8000.0, osSr);
            dcBlock.prepare(safeSr, 5.0);
            sagAtt    = 1.0 - std::exp(-1.0 / (0.006 * safeSr));
            sagRel    = 1.0 - std::exp(-1.0 / (0.085 * safeSr));
            fastCoeff = 1.0 - std::exp(-1.0 / (0.005 * safeSr));
            slowCoeff = 1.0 - std::exp(-1.0 / (0.065 * safeSr));
            reset();
        }

        void reset() noexcept
        {
            tanhShaper.reset();
            hystShaper.reset();
            atanShaper.reset();
            hardClipShaper.reset();
            triodeWarp.reset();
            dryDelay.reset();
            dryDelay2.reset();
            cascadeDelay.reset();
            dcBlock.reset();
            tapePreEmph.reset();
            tapeDeEmph.reset();
            tapeHeadBump.reset();
            cachedTapeModel = -1;
            cachedOsSr = 0.0;
            hfEraseState = 0.0;
            fluxState = 0.0;
            hystState = 0.0;
            sagEnv = 0.0;
            fastEnv = 0.0;
            slowEnv = 0.0;
            fbState = 0.0;
        }

        void updateTapeFilters(int modelIdx, double osSr) noexcept
        {
            if (cachedTapeModel == modelIdx && cachedOsSr == osSr)
                return;
            const double safeSr = std::max(8000.0, osSr);
            cachedTapeModel = modelIdx;
            cachedOsSr = safeSr;
            hfEraseState = 0.0;
            fluxState = 0.0;
            hystState = 0.0;
            if (modelIdx == 0) // TAPE 15: NAB pre/de-emphasis + 60 Hz head bump + 2" magnetic hysteresis
            {
                tapePreEmph.setShelf(safeSr, 2400.0, 0.65, 4.5, true);
                tapeDeEmph.setShelf(safeSr, 2400.0, 0.65, -4.5, true);
                tapeHeadBump.setPeak(safeSr, 60.0, 1.10, 1.5);
                fluxCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 220.0 / safeSr);
                hystCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 950.0 / safeSr);
            }
            else if (modelIdx == 1) // TAPE 30: CCIR/AES pre/de-emphasis + 72 Hz head bump + mastering hysteresis
            {
                tapePreEmph.setShelf(safeSr, 3600.0, 0.65, 3.2, true);
                tapeDeEmph.setShelf(safeSr, 3600.0, 0.65, -3.2, true);
                tapeHeadBump.setPeak(safeSr, 72.0, 1.25, 0.9);
                fluxCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 260.0 / safeSr);
                hystCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 1400.0 / safeSr);
            }
            else if (modelIdx == 4) // XFMR: iron-core transformer flux & lamination hysteresis
            {
                tapePreEmph.setUnity();
                tapeDeEmph.setUnity();
                tapeHeadBump.setUnity();
                fluxCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 140.0 / safeSr);
                hystCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 480.0 / safeSr);
            }
            else
            {
                tapePreEmph.setUnity();
                tapeDeEmph.setUnity();
                tapeHeadBump.setUnity();
                fluxCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 180.0 / safeSr);
                hystCoeff = 1.0 - std::exp(-nbundle::dsp::kTwoPi * 800.0 / safeSr);
            }
        }
    };

    double processShaper(BandShaper& sh, int modelIdx, double x, double drive01, double biasNorm, double sag01, double envDriveNorm, double osSr, double fbAmt = 0.0, double scDriveBoost = 0.0) noexcept;
    void processChunk(juce::AudioBuffer<float>& buffer,
                      bool powerOn, bool mbOn, double lowXo, double highXo,
                      const std::array<double, 3>& targetDrive,
                      const std::array<double, 3>& targetBandGain,
                      const std::array<bool, 3>& bandSolo,
                      const std::array<bool, 3>& bandBypass,
                      const std::array<int, 3>& bandModelIdx,
                      bool anySolo,
                      double targetBias, double targetSag, double targetEnvDrive,
                      double wowPct, double toneDb, double targetMs,
                      double preHpfHz, double postLpfHz,
                      bool autoGainOn, bool deltaOn, double targetMix, double targetOut,
                      double targetFbAmt, double scDriveBoost, double targetEnvToneDb) noexcept;
    void updateOversampledState(int osIdx);

    CachedParams cachedParams;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

    double baseSampleRate { 48000.0 };
    int maxBlockSize { 512 };
    int activeOsIdx { 1 };
    double activeOsSampleRate { 96000.0 };

    // 4-channel oversamplers: ch 0,1 = wet L/R, ch 2,3 = dry phase-matched L/R
    std::unique_ptr<juce::dsp::Oversampling<float>> os2x;
    std::unique_ptr<juce::dsp::Oversampling<float>> os4x;
    juce::AudioBuffer<float> osWorkBuf;

    // Per-channel 3-band Linkwitz-Riley crossovers (at oversampled rate): L/R path + dedicated M/S path
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> crossovers;
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> msCrossovers;
    double cachedLowXover { -1.0 };
    double cachedHighXover { -1.0 };

    // Per-channel, per-band shapers (2 channels x 3 bands): L/R path + dedicated M/S path
    std::array<std::array<BandShaper, 3>, 2> shapers;
    std::array<std::array<BandShaper, 3>, 2> msShapers;

    // Wow & Flutter fractional delay lines (base sample rate)
    static constexpr int kWowBufSize = 2048;
    std::array<std::vector<double>, 2> wowBuffer;
    int wowWritePos { 0 };
    std::array<double, 2> wowPhase { 0.0, 1.3 };
    std::array<double, 2> flutterPhase { 0.0, 2.1 };
    double smoothedWowDepth { 0.0 };

    // Latency-aligned dry delay buffer for bypass (base sample rate)
    static constexpr int kDryDelaySize = 1024;
    std::array<std::vector<float>, 2> dryDelayBuf;
    int dryDelayWritePos { 0 };
    juce::AudioBuffer<float> dryAlignedBuffer;

    // Oversampled-rate TptSvf64 allpass phase reference for exact Multiband dry/DELTA null across all frequencies
    std::array<nbundle::dsp::TptSvf64, 2> dryApLow;
    std::array<nbundle::dsp::TptSvf64, 2> dryApHigh;
    bool cachedMbOn { true };

    // Pre HPF & Post LPF Tone Guard (base sample rate)
    std::array<nbundle::dsp::Biquad64, 2> preHpfFilter;
    std::array<nbundle::dsp::Biquad64, 2> postLpfFilter;
    double cachedPreHpfHz { -1.0 };
    double cachedPostLpfHz { -1.0 };
    bool preHpfActive { false };
    bool postLpfActive { false };

    // Tilt Tone EQ (base sample rate)
    std::array<nbundle::dsp::Biquad64, 2> toneLowShelf;
    std::array<nbundle::dsp::Biquad64, 2> toneHighShelf;
    double cachedToneDb { -999.0 };

    // 1:1 K-Weighted Auto-Gain
    std::array<nbundle::dsp::KWeightFilter, 2> kWeightIn;
    std::array<nbundle::dsp::KWeightFilter, 2> kWeightWet;
    double autoInEnergy { 1.0e-6 };
    double autoWetEnergy { 1.0e-6 };
    double smoothedAutoGain { 1.0 };

    // Smoothers
    double smoothedMix { 1.0 };
    double smoothedOutGain { 1.0 };
    double smoothedMsBal { 0.0 };
    double smoothedBias { 0.0 };
    double smoothedSag { 0.0 };
    double smoothedEnvDrive { 0.0 };
    std::array<double, 3> smoothedDrive { 0.32, 0.38, 0.25 };
    std::array<double, 3> smoothedBandGain { 1.0, 1.0, 1.0 };

    // Atomic meters
    std::atomic<int> currentLatencySamples { 0 };
    std::atomic<float> atomInDbL { -60.0f };
    std::atomic<float> atomInDbR { -60.0f };
    std::atomic<float> atomOutDbL { -60.0f };
    std::atomic<float> atomOutDbR { -60.0f };
    std::atomic<float> atomSatActivityDb { 0.0f };
    std::atomic<float> atomAutoGainDb { 0.0f };
    std::array<std::atomic<float>, 3> atomBandInDb;
    std::array<std::atomic<float>, 3> atomBandSatNorm;
    std::atomic<float> atomLiveInPeak { 0.0f };
    std::atomic<float> atomLiveOutPeak { 0.0f };

    // Stage 5 Pro DSP state
    std::atomic<float> feedbackSatAmt { 0.0f };
    std::atomic<float> extScDriveAmt { 0.0f };
    std::atomic<float> envToToneDb { 0.0f };
    double scEnvState { 0.0 };
    double dynToneEnv { 0.0 };
    double smoothedFbAmt { 0.0 };
};
} // namespace NSat

#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NStrip
{
struct MeterSnapshot
{
    float inDbL { -60.0f };
    float inDbR { -60.0f };
    float outDbL { -60.0f };
    float outDbR { -60.0f };
    float compGrDb { 0.0f };       // Positive dB reduction (0..30)
    float gateGrDb { 0.0f };       // Positive dB reduction (0..40)
    float preampSatPct { 0.0f };   // 0..100% live saturation activity
    float preampHeadroomDb { -60.0f };
    float autoGainDb { 0.0f };
    float compInDb { -60.0f };
    float compOutDb { -60.0f };
    std::array<float, 4> eqDynGainDb { 0.0f, 0.0f, 0.0f, 0.0f };
};

class Processor
{
public:
    static constexpr int kRtaFftOrder = 11;
    static constexpr int kRtaFftSize  = 1 << kRtaFftOrder; // 2048
    static constexpr int kHistorySize = 128;

    Processor();

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 const juce::AudioBuffer<float>* externalSidechain,
                 juce::AudioProcessorValueTreeState& state);

    int getLatencySamples() const noexcept { return reportedLatencySamples.load(std::memory_order_relaxed); }

    MeterSnapshot getMeters() const noexcept;
    void copyRtaBuffers(std::array<float, kRtaFftSize>& preOut,
                        std::array<float, kRtaFftSize>& postOut) const noexcept;
    void copyDynamicsHistory(std::array<float, kHistorySize>& compGrOut,
                             std::array<float, kHistorySize>& gateGrOut) const noexcept;

    // Static or live-dynamic curve evaluation for the OLED EQ & Filter display (dB at freqHz)
    double evaluateEqAndFilterMagnitudeDb(double freqHz,
                                          juce::AudioProcessorValueTreeState& state,
                                          double sampleRate,
                                          const std::array<float, 4>* dynOffsetsDb = nullptr) const noexcept;

    // Static preamp transfer curve evaluation for the OLED Preamp Transfer view
    static double evaluatePreampTransfer(double inputSample,
                                         int preModel,
                                         bool isLine,
                                         double preGainDb,
                                         double preDrivePct,
                                         double harmMorphPct,
                                         bool autoTrim) noexcept;

private:
    struct Biquad64
    {
        double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 };
        double a1 { 0.0 }, a2 { 0.0 };
        double z1 { 0.0 }, z2 { 0.0 };

        void reset() noexcept { z1 = 0.0; z2 = 0.0; }
        void setUnity() noexcept { b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0; }

        inline double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        double magnitudeAt(double freqHz, double sampleRate) const noexcept;
    };

    struct OnePole64
    {
        double a0 { 1.0 }, b1 { 0.0 }, z1 { 0.0 };
        void reset() noexcept { z1 = 0.0; }
        void setLowpass(double freqHz, double sr) noexcept
        {
            const double w = std::exp(-2.0 * juce::MathConstants<double>::pi * std::clamp(freqHz, 1.0, sr * 0.45) / sr);
            b1 = w;
            a0 = 1.0 - w;
        }
        inline double process(double x) noexcept
        {
            z1 = a0 * x + b1 * z1;
            return z1;
        }
    };

    struct DcBlocker64
    {
        double x1 { 0.0 }, y1 { 0.0 }, r { 0.9992 };
        void prepare(double sr, double cutoffHz = 5.0) noexcept
        {
            r = std::exp(-2.0 * juce::MathConstants<double>::pi * cutoffHz / std::max(8000.0, sr));
        }
        void reset() noexcept { x1 = 0.0; y1 = 0.0; }
        inline double process(double x) noexcept
        {
            const double y = x - x1 + r * y1;
            x1 = x;
            y1 = y;
            return y;
        }
    };

    struct AdaaTanhState
    {
        double xPrev { 0.0 };
        double FPrev { 0.0 };
        bool initialized { false };

        void reset() noexcept { xPrev = 0.0; initialized = false; }

        static inline double logCoshSafe(double u) noexcept
        {
            const double au = std::abs(u);
            return au + std::log1p(std::exp(-2.0 * au)) - 0.693147180559945309417;
        }

        inline double process(double x, double bias = 0.0) noexcept
        {
            const double tb = (bias == 0.0) ? 0.0 : std::tanh(bias);
            if (!initialized)
            {
                initialized = true;
                xPrev = x;
                return std::tanh(x + bias) - tb;
            }
            const double dx = x - xPrev;
            double y = 0.0;
            if (std::abs(dx) < 1.0e-4)
            {
                const double xm = 0.5 * (x + xPrev);
                y = std::tanh(xm + bias) - tb;
            }
            else
            {
                // Always evaluate both endpoints on the SAME bias curve so modulating
                // DRIVE / H2-H3 never produces division-by-dx clicks or crackles!
                const double F  = logCoshSafe(x + bias) - x * tb;
                const double Fp = logCoshSafe(xPrev + bias) - xPrev * tb;
                y = (F - Fp) / dx;
            }
            xPrev = x;
            return y;
        }
    };

    struct AdaaQuadState
    {
        double xPrev { 0.0 };
        bool initialized { false };

        void reset() noexcept { xPrev = 0.0; initialized = false; }

        // Exact closed-form ADAA1 for f(x) = x^2: (x^3 - xPrev^3) / (3*(x - xPrev)) = (x^2 + x*xPrev + xPrev^2) / 3.
        inline double process(double x) noexcept
        {
            if (!initialized)
            {
                initialized = true;
                xPrev = x;
                return x * x;
            }
            const double y = (x * x + x * xPrev + xPrev * xPrev) * (1.0 / 3.0);
            xPrev = x;
            return y;
        }
    };

    struct PreampChannelState
    {
        Biquad64 xfmrSubHpf;
        Biquad64 xfmrLfBody;
        Biquad64 xfmrHfSheen;
        Biquad64 xfmrUltrasonic;
        OnePole64 lfFluxIntegrator;
        AdaaTanhState lfFluxAdaa;
        nbundle::dsp::ThiranHalfSampleDelay lfFluxDelay;
        AdaaTanhState stage1Adaa;
        AdaaQuadState h2QuadAdaa;
        AdaaTanhState stage2Adaa;
        DcBlocker64 dcBlocker;

        void reset() noexcept
        {
            xfmrSubHpf.reset();
            xfmrLfBody.reset();
            xfmrHfSheen.reset();
            xfmrUltrasonic.reset();
            lfFluxIntegrator.reset();
            lfFluxAdaa.reset();
            lfFluxDelay.reset();
            stage1Adaa.reset();
            h2QuadAdaa.reset();
            stage2Adaa.reset();
            dcBlocker.reset();
        }
    };

    struct ChannelFilterState
    {
        std::array<Biquad64, 2> hpfStages; // up to 24 dB/oct
        std::array<Biquad64, 2> lpfStages;
        std::array<nbundle::dsp::TptSvf64, 4> eqBands; // TPT SVF: click-free audio-rate Dynamic EQ modulation
        std::array<Biquad64, 4> eqDynDet;              // Per-band Dynamic EQ detector filters
        nbundle::dsp::TptSvf64 lfShoulderDip;          // Vintage resonant shelf shoulder (TPT SVF)
        nbundle::dsp::TptSvf64 hfShoulderDip;          // Vintage resonant shelf shoulder (TPT SVF)
        Biquad64 airShelf;                             // Vicanek analog-matched 18 kHz passive air shelf
        Biquad64 scHpf;                                // Compressor internal SC HPF
        Biquad64 scTilt;                               // LF-weighted sidechain tilt (punch protection)

        void reset() noexcept
        {
            for (auto& s : hpfStages) s.reset();
            for (auto& s : lpfStages) s.reset();
            for (auto& b : eqBands)   b.reset();
            for (auto& d : eqDynDet)  d.reset();
            lfShoulderDip.reset();
            hfShoulderDip.reset();
            airShelf.reset();
            scHpf.reset();
            scTilt.reset();
        }
    };

    struct KWeightFilter
    {
        Biquad64 highShelf;
        Biquad64 highPass;
        void prepare(double sr) noexcept;
        void reset() noexcept { highShelf.reset(); highPass.reset(); }
        inline double process(double x) noexcept { return highPass.process(highShelf.process(x)); }
    };

    // Coefficient design helpers (64-bit Vicanek analog-matched & Butterworth)
    static void designVicanekPeak(Biquad64& bq, double sr, double freqHz, double q, double gainDb) noexcept;
    static void designVicanekHighShelf(Biquad64& bq, double sr, double freqHz, double slopeQ, double gainDb) noexcept;
    static void designAnalogShelf(Biquad64& bq, double sr, double freqHz, double slopeQ, double gainDb, bool isHighShelf) noexcept;
    static void designButterworthHpf(std::array<Biquad64, 2>& stages, double sr, double freqHz, int slopeIdx) noexcept;
    static void designButterworthLpf(std::array<Biquad64, 2>& stages, double sr, double freqHz, int slopeIdx) noexcept;
    static void designFirstOrderHpf(Biquad64& bq, double sr, double freqHz) noexcept;
    static void designFirstOrderLpf(Biquad64& bq, double sr, double freqHz) noexcept;
    static void designDetectorBandpass(Biquad64& bq, double sr, double freqHz, double q) noexcept;
    static void designSecondOrderLpf(Biquad64& bq, double sr, double freqHz, double q) noexcept;
    static void designSecondOrderHpf(Biquad64& bq, double sr, double freqHz, double q) noexcept;

    void designEqBandForChannel(int ch, int bandIdx, double osRate, int voicing, bool analogTol,
                                bool enabled, bool bell, double freqHz, double q, double totalGainDb) noexcept;

    void updatePreampVoicing(double osRate, int model, bool isLine, int impIdx, bool analogTol) noexcept;
    void updateFiltersAndEq(double osRate, bool analogTol, int numChannels) noexcept;

    double processPreampSample(int ch, double x, int model, bool isLine,
                               double driveLinear, double biasAmount,
                               double fluxAmount, double stage2Drive,
                               double harmMorphNorm, double trimScale) noexcept;

    void processChunk(juce::AudioBuffer<float>& buffer,
                      const juce::AudioBuffer<float>* externalSidechain,
                      int startSample,
                      int numSamples,
                      int numChannels,
                      juce::AudioProcessorValueTreeState& state);

    void processOversampledBlock(float* const* data,
                                 const float* const* scData,
                                 int numChannels,
                                 int numSamples,
                                 double osRate,
                                 int osIdx,
                                 int gateLookaheadOsSamples,
                                 juce::AudioProcessorValueTreeState& state);

    struct ParamCache
    {
        nbundle::dsp::CachedParam stripIn, oversampling, autoGain, delta, scListen, globalMix, outputGain, outDrive, softClip;
        nbundle::dsp::CachedParam extSc, eqPreDyn, filtToSc, eqToSc, msMode, analogMode, stereoWidth;
        nbundle::dsp::CachedParam preIn, preMicLine, preModel, preGain, preDrive, preHarmMorph, preImpedance, preAutoTrim, prePad, prePhase;
        nbundle::dsp::CachedParam hpfEnable, hpfFreq, hpfSlope, lpfEnable, lpfFreq, lpfSlope;
        nbundle::dsp::CachedParam compIn, compMode, compDetRms, compThresh, compRatio, compAttack, compFastAtk, compRelease, compAutoRel, compKnee, compMakeup, compScHpf, compScTilt, compMix;
        nbundle::dsp::CachedParam gateIn, gateExpMode, gateExpRatio, gateInvert, gateThresh, gateRange, gateAttack, gateLookahead, gateHold, gateRelease, gateHysteresis;
        nbundle::dsp::CachedParam eqIn, eqVoicing, eqScale, eqAir;
        nbundle::dsp::CachedParam lfEnable, lfBell, lfPlacement, lfGain, lfFreq, lfDynThresh, lfDynRange;
        nbundle::dsp::CachedParam lmfEnable, lmfPlacement, lmfGain, lmfFreq, lmfQ, lmfDynThresh, lmfDynRange;
        nbundle::dsp::CachedParam hmfEnable, hmfPlacement, hmfGain, hmfFreq, hmfQ, hmfDynThresh, hmfDynRange;
        nbundle::dsp::CachedParam hfEnable, hfBell, hfPlacement, hfGain, hfFreq, hfDynThresh, hfDynRange;
    };

    struct PreampVoicingCache
    {
        bool valid { false };
        double osRate { 0.0 };
        int model { -1 };
        bool isLine { false };
        int impIdx { -1 };
        bool analogTol { false };
    };

    struct FilterEqCache
    {
        bool valid { false };
        double osRate { 0.0 };
        bool analogTol { false };
        int numChannels { 0 };
        bool hpfOn { false }, lpfOn { false };
        double hpfF { 0.0 }, lpfF { 0.0 };
        int hpfSl { -1 }, lpfSl { -1 };
        double scHpfF { 0.0 };
        int scTiltIdx { -1 };
        int voicing { -1 };
        double airDb { 0.0 };
        std::array<bool, 4> bandEn {};
        std::array<bool, 4> bandBell {};
        std::array<int, 4> bandPlace {};
        std::array<double, 4> bandFreq {};
        std::array<double, 4> bandQ {};
        std::array<double, 4> bandTotalG {};
    };

    ParamCache pCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    PreampVoicingCache lastPreVoicing;
    FilterEqCache lastFilterEq;

    double sampleRate { 44100.0 };
    int maxBlockSize { 512 };
    int currentOsIndex { 1 }; // 0=1x, 1=2x, 2=4x, 3=8x

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 4> oversamplers;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 4> scOversamplers;

    // Latency-aligned dry delay buffer for GLOBAL MIX & DELTA
    juce::AudioBuffer<float> dryDelayBuf;
    int dryDelayWritePos { 0 };
    int dryDelayCapacity { 8192 };
    juce::AudioBuffer<float> dryScratch;
    juce::AudioBuffer<float> scScratch;
    int scratchCapacity { 4096 };

    // Gate lookahead delay buffer (4 ch: 0=audioL, 1=audioR, 2=scL, 3=scR)
    juce::AudioBuffer<float> gateDelayBuf;
    int gateDelayWritePos { 0 };
    int gateDelayCapacity { 16384 };
    bool wasGateLookaheadActive { false };
    int prevGateLookaheadOs { 0 };

    // DSP states
    std::array<PreampChannelState, 2> preampCh;
    std::array<ChannelFilterState, 2> filterCh;
    std::array<AdaaTanhState, 2> diodeCompAdaa;
    std::array<AdaaTanhState, 2> outDriveAdaa;
    std::array<AdaaTanhState, 2> softClipAdaa;
    std::array<DcBlocker64, 2> outDcBlocker;
    std::array<KWeightFilter, 2> kWeightIn;
    std::array<KWeightFilter, 2> kWeightOut;

    // Dynamics detector states (ch 0 = L or Mid, ch 1 = R or Side; linked in Stereo, unlinked in M/S)
    std::array<double, 2> compEnvFast { 0.0, 0.0 };
    std::array<double, 2> compEnvSlow { 0.0, 0.0 };
    std::array<double, 2> compRmsPower { 0.0, 0.0 };
    std::array<double, 2> compGainSmooth { 1.0, 1.0 };
    std::array<double, 2> compFbGain { 1.0, 1.0 };       // Feedback VCA previous gain
    std::array<double, 2> gateEnv { 0.0, 0.0 };
    std::array<double, 2> gateGainSmooth { 1.0, 1.0 };
    std::array<int, 2> gateHoldCounter { 0, 0 };
    std::array<bool, 2> gateIsOpen { false, false };

    // Per-band Dynamic EQ states (stereo-linked)
    std::array<double, 4> eqDynEnv { 0.0, 0.0, 0.0, 0.0 };
    std::array<double, 4> eqDynGainSmooth { 0.0, 0.0, 0.0, 0.0 };
    std::array<std::atomic<float>, 4> meterEqDynGain {};

    // Auto-gain K-weighted ITU-R BS.1770-4 sample-by-sample loudness tracker
    double autoInPower { 0.0 };
    double autoOutPower { 0.0 };
    double autoGainLin { 1.0 };
    double autoGainBlend { 0.0 };
    double autoPwrAtkCoeff { 0.0 };
    double autoPwrRelCoeff { 0.0 };
    double autoFolAtkCoeff { 0.0 };
    double autoFolRelCoeff { 0.0 };

    // Smoothed linear gains & nonlinear drive states (zero zipper noise)
    double smoothPreGain { 1.0 };
    double smoothPreTrim { 1.0 };
    double smoothBias { 0.18 };
    double smoothFlux { 0.44 };
    double smoothStage2 { 0.48 };
    double smoothHarmNorm { 0.0 };
    double smoothOutDrive { 0.12 };
    double smoothOutGain { 1.0 };
    double smoothGlobalMix { 1.0 };
    double smoothCompMix { 1.0 };
    double smoothWidth { 1.0 };
    double smoothBypassMix { 1.0 };
    double smoothPreIn { 1.0 };
    double smoothEqIn { 1.0 };
    double smoothCompIn { 0.0 };
    double smoothGateIn { 0.0 };
    double smoothClipIn { 0.0 };
    bool moduleSmoothersInit { false };

    // Metering & visual buffers
    std::atomic<int> reportedLatencySamples { 0 };
    std::atomic<float> meterInL { -60.0f };
    std::atomic<float> meterInR { -60.0f };
    std::atomic<float> meterOutL { -60.0f };
    std::atomic<float> meterOutR { -60.0f };
    std::atomic<float> meterCompGr { 0.0f };
    std::atomic<float> meterGateGr { 0.0f };
    std::atomic<float> meterPreSat { 0.0f };
    std::atomic<float> meterPreHeadroom { -60.0f };
    std::atomic<float> meterAutoGain { 0.0f };
    std::atomic<float> meterCompIn { -60.0f };
    std::atomic<float> meterCompOut { -60.0f };

    std::array<float, kRtaFftSize> rtaPreRing {};
    std::array<float, kRtaFftSize> rtaPostRing {};
    std::atomic<int> rtaWriteIndex { 0 };

    std::array<float, kHistorySize> histCompGr {};
    std::array<float, kHistorySize> histGateGr {};
    std::atomic<int> histWriteIndex { 0 };
    int histSampleAccum { 0 };
    float histPeakComp { 0.0f };
    float histPeakGate { 0.0f };
};
} // namespace NStrip

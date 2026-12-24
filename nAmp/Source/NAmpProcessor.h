#pragma once

#include <array>
#include <atomic>
#include <complex>
#include <memory>
#include <mutex>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NAmp
{
struct MeterSnapshot
{
    float inDbL   { -60.0f };
    float inDbR   { -60.0f };
    float outDbL  { -60.0f };
    float outDbR  { -60.0f };
    float grDb    { 0.0f };     // Combined gate + power-tube sag reduction for MeterBridge
    float sagDb   { 0.0f };     // Virtual power-supply tube sag (0..12 dB)
    bool  gateOpen { true };
    bool  customCabAActive { false };
    bool  customCabBActive { false };
};

class Processor
{
public:
    static constexpr int kMaxIrTaps   = 1024;
    static constexpr int kBuiltInTaps = 384;
    static constexpr int kCurvePoints = 128;
    static constexpr int kSpecFftOrder = 10;
    static constexpr int kSpecFftSize  = 1 << kSpecFftOrder; // 1024

    struct CurveParams
    {
        int   ampModel  { 0 };
        float bass      { 5.0f };
        float mid       { 5.0f };
        float treble    { 5.0f };
        float presence  { 5.0f };
        float depth     { 5.0f };
        bool  bright    { false };
        bool  cabOn     { true };
        int   cabA      { 0 };
        int   cabB      { 1 };
        float cabBlend  { 25.0f };
        float cabAHpf   { 75.0f };
        float cabALpf   { 9500.0f };
        float cabBHpf   { 80.0f };
        float cabBLpf   { 8800.0f };
        float cabAir    { 30.0f };
        bool  cabBPhase { false };
    };

    Processor();
    ~Processor() = default;

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts);

    // Custom WAV IR management (Cab A: slotB = false, Cab B: slotB = true)
    bool loadCustomIrFromFile(const juce::File& file, juce::String& errorOut, bool slotB = false);
    bool loadCustomIrBuffer(const juce::AudioBuffer<float>& irBuffer, double irSampleRate,
                            const juce::String& displayName, const juce::String& sourcePath, bool slotB = false);
    void clearCustomIr(bool slotB = false);

    bool isCustomIrActive(bool slotB = false) const noexcept
    {
        return (slotB ? customCabBActive : customCabAActive).load(std::memory_order_relaxed);
    }
    juce::String getCustomIrPath(bool slotB = false) const;
    juce::String getCustomIrName(bool slotB = false) const;

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_relaxed); }
    double getSampleRate() const noexcept { return baseSampleRate; }
    MeterSnapshot getMeterSnapshot() const noexcept;

    // UI visualization helpers (safe to call from message thread)
    void computeCombinedResponseCurve(const CurveParams& p,
                                      std::array<float, kCurvePoints>& toneDbOut,
                                      std::array<float, kCurvePoints>& totalDbOut) const noexcept;
    void getLiveSpectrumDb(std::array<float, kCurvePoints>& specDbOut) noexcept;

    static float curveIndexToFreq(int idx) noexcept;

private:
    struct CachedParams
    {
        const juce::AudioProcessorValueTreeState* boundApvts { nullptr };
        nbundle::dsp::CachedParam power, input, output, oversampling, cabOn;
        nbundle::dsp::CachedParam gateThresh, odOn, odDrive, odTone, odLevel;
        nbundle::dsp::CachedParam ampModel, gain, bass, mid, treble, presence, depth, master, bright;
        nbundle::dsp::CachedParam cabA, cabB, cabBlend, cabAHpf, cabALpf, cabBHpf, cabBLpf, cabAir, cabBPhase, roomMix;

        void ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept;
    };
    CachedParams cached;

    struct CabIrData
    {
        std::array<float, kMaxIrTaps> taps {};
        int length { kBuiltInTaps };
        std::array<std::complex<float>, kCurvePoints> curveResponse {};
        juce::String name;
        juce::String path;
    };

    // Zero-latency direct FIR convolver with doubled history buffer (branchless SIMD dot product)
    // and click-free crossfade on IR swap.
    struct DirectCabConvolver
    {
        std::array<float, kMaxIrTaps> activeTaps {};
        std::array<float, kMaxIrTaps> prevTaps {};
        int activeLen { kBuiltInTaps };
        int prevLen   { kBuiltInTaps };
        int xfadeRemaining { 0 };
        int xfadeTotal     { 512 };

        std::array<std::array<float, kMaxIrTaps * 2>, 2> hist {};
        std::array<int, 2> writePos { 0, 0 };

        void prepare(double sr) noexcept
        {
            xfadeTotal = std::max(64, static_cast<int>(sr * 0.012));
            reset();
        }

        void reset() noexcept
        {
            for (auto& h : hist)
                h.fill(0.0f);
            writePos = { 0, 0 };
            xfadeRemaining = 0;
        }

        void loadTaps(const float* src, int len, bool immediate = false) noexcept
        {
            const int clampedLen = std::clamp(len, 1, kMaxIrTaps);
            if (!immediate)
            {
                prevTaps = activeTaps;
                prevLen = activeLen;
                xfadeRemaining = xfadeTotal;
            }
            else
            {
                xfadeRemaining = 0;
            }
            std::copy(src, src + clampedLen, activeTaps.begin());
            if (clampedLen < kMaxIrTaps)
                std::fill(activeTaps.begin() + clampedLen, activeTaps.end(), 0.0f);
            activeLen = clampedLen;
        }

        inline float processSample(int ch, float x) noexcept
        {
            auto& h = hist[static_cast<size_t>(ch)];
            int pos = writePos[static_cast<size_t>(ch)];
            if (--pos < 0)
                pos += kMaxIrTaps;
            h[static_cast<size_t>(pos)] = x;
            h[static_cast<size_t>(pos + kMaxIrTaps)] = x;
            writePos[static_cast<size_t>(ch)] = pos;

            const float* __restrict hPtr = h.data() + pos;
            const float* __restrict kPtr = activeTaps.data();
            float acc0 = 0.0f, acc1 = 0.0f, acc2 = 0.0f, acc3 = 0.0f;
            const int n = activeLen;
            int i = 0;
            for (; i + 3 < n; i += 4)
            {
                acc0 += kPtr[i]     * hPtr[i];
                acc1 += kPtr[i + 1] * hPtr[i + 1];
                acc2 += kPtr[i + 2] * hPtr[i + 2];
                acc3 += kPtr[i + 3] * hPtr[i + 3];
            }
            float acc = (acc0 + acc1) + (acc2 + acc3);
            for (; i < n; ++i)
                acc += kPtr[i] * hPtr[i];

            if (xfadeRemaining > 0)
            {
                const float* __restrict pPtr = prevTaps.data();
                float accPrev = 0.0f;
                const int pn = prevLen;
                for (int i = 0; i < pn; ++i)
                    accPrev += pPtr[i] * hPtr[i];

                const float alpha = 1.0f - static_cast<float>(xfadeRemaining) / static_cast<float>(xfadeTotal);
                acc = accPrev * (1.0f - alpha) + acc * alpha;
            }
            return acc;
        }

        inline void pushSampleOnly(int ch, float x) noexcept
        {
            auto& h = hist[static_cast<size_t>(ch)];
            int pos = writePos[static_cast<size_t>(ch)];
            if (--pos < 0)
                pos += kMaxIrTaps;
            h[static_cast<size_t>(pos)] = x;
            h[static_cast<size_t>(pos + kMaxIrTaps)] = x;
            writePos[static_cast<size_t>(ch)] = pos;
        }

        inline void advanceCrossfade() noexcept
        {
            if (xfadeRemaining > 0)
                --xfadeRemaining;
        }
    };

    // Fast 1st-order RC coupling filter (authentic 6 dB/oct tube inter-stage coupling cap & Miller LPF)
    struct OnePoleRc
    {
        double a { 0.0 };
        double z { 0.0 };
        void setCutoff(double sr, double freqHz) noexcept
        {
            const double w = nbundle::dsp::kTwoPi * std::clamp(freqHz, 5.0, sr * 0.45) / std::max(8000.0, sr);
            a = w / (1.0 + w);
        }
        void reset() noexcept { z = 0.0; }
        inline double processLp(double x) noexcept { z += a * (x - z); return z; }
        inline double processHp(double x) noexcept { z += a * (x - z); return x - z; }
    };

    // Exact ADAA1 smooth triode saturator: f(u) = u / sqrt(1 + u^2), F(u) = sqrt(1 + u^2)
    // Caches F(xPrev) for 1 single sqrt() per sample (zero exp/log overhead, authentic soft triode knee).
    struct FastAdaaTriode
    {
        double xPrev { 0.0 };
        double fPrev { 1.0 };
        double cachedBias { 0.0 };
        double cachedFb { 0.0 };
        bool initialized { false };

        void reset() noexcept { xPrev = 0.0; fPrev = 1.0; initialized = false; }

        static inline double f(double u) noexcept { return u / std::sqrt(1.0 + u * u); }
        static inline double F(double u) noexcept { return std::sqrt(1.0 + u * u); }

        inline double process(double x, double bias = 0.0) noexcept
        {
            if (bias != cachedBias)
            {
                cachedBias = bias;
                cachedFb = (bias == 0.0) ? 0.0 : f(bias);
            }
            const double u = x + bias;
            const double Fcur = F(u);
            if (!initialized)
            {
                initialized = true;
                xPrev = x;
                fPrev = Fcur;
                return f(u) - cachedFb;
            }
            const double dx = x - xPrev;
            double y = 0.0;
            if (std::abs(dx) < 1.0e-4)
                y = f(0.5 * (x + xPrev) + bias) - cachedFb;
            else
                y = (Fcur - fPrev) / dx - cachedFb;
            xPrev = x;
            fPrev = Fcur;
            return y;
        }
    };

    // Per-channel oversampled tube preamp + tone stack + power amp state
    struct ChannelAmpState
    {
        // Overdrive pedal (Tube Screamer topology with ADAA1 tanh diode clipping)
        OnePoleRc odPreHpf;
        OnePoleRc odClipHpf;
        nbundle::dsp::TptSvf64 odMidPeak;
        OnePoleRc odToneLpf;
        nbundle::dsp::AdaaTanh odClipper;
        nbundle::dsp::DcBlocker odDc;

        // Preamp stages (up to 4 cascaded triodes with authentic 1st-order RC coupling & Miller caps)
        OnePoleRc preInputHpf;
        nbundle::dsp::TptSvf64 brightShelf;
        nbundle::dsp::TptSvf64 voicingFilter1;
        nbundle::dsp::TptSvf64 voicingFilter2;

        FastAdaaTriode triode1;
        OnePoleRc interHpf1;
        OnePoleRc interLpf1;
        nbundle::dsp::DcBlocker dc1;

        FastAdaaTriode triode2;
        OnePoleRc interHpf2;
        OnePoleRc interLpf2;
        nbundle::dsp::DcBlocker dc2;

        FastAdaaTriode triode3;
        OnePoleRc interHpf3;
        OnePoleRc interLpf3;
        nbundle::dsp::DcBlocker dc3;

        FastAdaaTriode triode4;
        OnePoleRc postPreLpf;
        nbundle::dsp::DcBlocker dc4;

        // Interactive 3-band Tone Stack
        nbundle::dsp::TptSvf64 tsBass;
        nbundle::dsp::TptSvf64 tsMid;
        nbundle::dsp::TptSvf64 tsTreble;

        // Power Amp + Sag (NFB Presence & Depth run linearly at base rate after downsample)
        FastAdaaTriode powerTube;
        nbundle::dsp::DcBlocker powerDc;
        double sagEnv { 0.0 };

        void prepare(double osSr) noexcept;
        void reset() noexcept;
    };

    // Compact stereo Studio Room Mic ambience (4-line Hadamard FDN + early taps)
    struct StereoRoomEngine
    {
        static constexpr int kNumLines = 4;
        static constexpr int kMaxDelay = 4096;
        std::array<std::array<float, kMaxDelay>, kNumLines> bufL {};
        std::array<std::array<float, kMaxDelay>, kNumLines> bufR {};
        std::array<int, kNumLines> idxL {};
        std::array<int, kNumLines> idxR {};
        std::array<int, kNumLines> lenL { 353, 563, 859, 1109 };
        std::array<int, kNumLines> lenR { 421, 631, 929, 1283 };
        std::array<float, kNumLines> dampL {};
        std::array<float, kNumLines> dampR {};
        float dampCoeff { 0.45f };
        float feedback { 0.42f };
        nbundle::dsp::TptSvf64 roomHpfL, roomHpfR;

        void prepare(double sr) noexcept;
        void reset() noexcept;
        void processSample(float inL, float inR, float& outL, float& outR) noexcept;
    };

    void updateOversamplingMode(int osIdx);
    void buildAllBuiltInCabs(double sr);
    CabIrData synthesizeBuiltInCab(int cabIdx, double sr) const;
    static double evalBuiltInCabAcousticMag(int cabIdx, double freqHz) noexcept;
    static void computeIrCurveResponse(CabIrData& data, double sr);
    static void configureToneFilters(double osSr, double baseSr, int ampModel, float bass, float mid, float treble,
                                     float presence, float depth, bool bright,
                                     nbundle::dsp::TptSvf64& brightShelf,
                                     nbundle::dsp::TptSvf64& tsBass,
                                     nbundle::dsp::TptSvf64& tsMid,
                                     nbundle::dsp::TptSvf64& tsTreble,
                                     nbundle::dsp::TptSvf64& nfbPresence,
                                     nbundle::dsp::TptSvf64& nfbDepth) noexcept;
    static void configureToneBiquadsForPlot(double sr, int ampModel, float bass, float mid, float treble,
                                            float presence, float depth, bool bright,
                                            nbundle::dsp::Biquad64& brightShelf,
                                            nbundle::dsp::Biquad64& tsBass,
                                            nbundle::dsp::Biquad64& tsMid,
                                            nbundle::dsp::Biquad64& tsTreble,
                                            nbundle::dsp::Biquad64& nfbPresence,
                                            nbundle::dsp::Biquad64& nfbDepth) noexcept;

    double baseSampleRate { 48000.0 };
    double activeOsSampleRate { 192000.0 };
    int preparedBlockSize { 512 };
    int activeOsIdx { -1 };
    std::atomic<int> currentLatencySamples { 0 };

    std::unique_ptr<juce::dsp::Oversampling<float>> os2x;
    std::unique_ptr<juce::dsp::Oversampling<float>> os4x;
    juce::AudioBuffer<float> workBuffer;

    // Exact-PDC dry bypass delay line (dynamically sized >= preparedBlockSize + 512)
    std::array<std::vector<float>, 2> dryDelayBuf;
    int dryDelaySize { 2048 };
    int dryDelayWritePos { 0 };
    float powerMixSmooth { 1.0f };

    // Noise Gate state (linked stereo)
    double gateEnv { 0.0 };
    double gateGain { 1.0 };
    int gateHoldSamples { 0 };
    bool gateIsOpen { true };
    double gateEnvCoeff { 0.05 };
    double gateAttCoeff { 0.02 };
    double gateRelCoeff { 0.0005 };
    int gateHoldMax { 720 };

    // Smoothed controls
    double inputGainSm { 1.0 };
    double outputGainSm { 1.0 };
    double cabBlendSm { 0.25 };
    double roomMixSm { 0.18 };
    double cabOnSm { 1.0 };
    double sagAttCoeff { 0.001 };
    double sagRelCoeff { 0.00005 };

    // Per-channel oversampled amp DSP
    std::array<ChannelAmpState, 2> ampCh;
    int lastConfiguredAmpModel { -1 };

    // Dual Cabinet IR engine (base rate, zero latency)
    std::array<CabIrData, params::kCabCount> builtInCabs;
    mutable std::mutex customIrMutex;
    std::shared_ptr<CabIrData> customCabA;
    std::shared_ptr<CabIrData> customCabB;
    std::atomic<bool> customCabAActive { false };
    std::atomic<bool> customCabBActive { false };
    std::atomic<uint32_t> cabAGen { 0 };
    std::atomic<uint32_t> cabBGen { 0 };
    uint32_t rtCabAGen { 0 };
    uint32_t rtCabBGen { 0 };
    int rtBuiltInCabA { -1 };
    int rtBuiltInCabB { -1 };

    DirectCabConvolver convA;
    DirectCabConvolver convB;
    std::array<nbundle::dsp::TptSvf64, 2> nfbPresenceBase, nfbDepthBase;
    std::array<nbundle::dsp::DcBlocker, 2> postOsDcBlock;
    std::array<nbundle::dsp::TptSvf64, 2> cabAHpfFilter, cabALpfFilter;
    std::array<nbundle::dsp::TptSvf64, 2> cabBHpfFilter, cabBLpfFilter;
    std::array<nbundle::dsp::TptSvf64, 2> cabAirLowShelf, cabAirHighShelf;

    StereoRoomEngine roomEngine;

    // Lock-free post-amp spectrum ring buffer (audio writes, UI reads)
    std::array<float, kSpecFftSize> specRing {};
    std::atomic<int> specWritePos { 0 };
    juce::dsp::FFT specFft { kSpecFftOrder };
    std::array<float, kCurvePoints> smoothedSpecDb {};

    // Atomic meters
    std::atomic<float> meterInDbL  { -60.0f };
    std::atomic<float> meterInDbR  { -60.0f };
    std::atomic<float> meterOutDbL { -60.0f };
    std::atomic<float> meterOutDbR { -60.0f };
    std::atomic<float> meterGrDb   { 0.0f };
    std::atomic<float> meterSagDb  { 0.0f };
    std::atomic<bool>  meterGateOpen { true };

    juce::AudioFormatManager formatManager;
};
} // namespace NAmp

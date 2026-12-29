#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NTape
{
static constexpr int kScopeSize = 128;

struct TapeTelemetry
{
    float inDbL { -60.0f };
    float inDbR { -60.0f };
    float outDbL { -60.0f };
    float outDbR { -60.0f };
    float grActivityDb { 0.0f };      // Combined saturation compression + dropout dip activity
    float wobbleExcursion { 0.0f };   // Normalized instantaneous pitch/delay excursion (-1..+1)
    float wowCents { 0.0f };          // Approximate pitch excursion in cents
    float dropoutDepthL { 0.0f };     // 0..1 instantaneous dropout intensity L
    float dropoutDepthR { 0.0f };     // 0..1 instantaneous dropout intensity R
    float crackleFlash { 0.0f };      // 0..1 recent crackle pop indicator
    float noiseFollowEnv { 0.0f };    // 0..1 envelope follower activity
    float autoGainDb { 0.0f };        // Current auto-gain compensation in dB
    bool  powered { true };
    int   latencySamples { 0 };
};

struct ScopeSnapshot
{
    std::array<float, kScopeSize> wave {};
    std::array<float, kScopeSize> wobbleRibbon {};
    int writePos { 0 };
    int wobblePos { 0 };
};

class NTapeProcessor
{
public:
    NTapeProcessor();
    ~NTapeProcessor() = default;

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer);

    int getLatencySamples() const noexcept { return reportedLatencySamples; }
    TapeTelemetry getTelemetry() const noexcept;
    ScopeSnapshot getScopeSnapshot() const noexcept;

    // Stage 5 Pro DSP Controls: Authentic Tape Stop/Brake & Azimuth Stereo Head Phase Skew
    void setTapeBrake(bool active) noexcept { tapeBrakeActive.store(active, std::memory_order_relaxed); }
    bool isTapeBrakeActive() const noexcept { return tapeBrakeActive.load(std::memory_order_relaxed); }
    void setBrakeTimeMs(float ms) noexcept { brakeTimeMs.store(std::clamp(ms, 50.0f, 2000.0f), std::memory_order_relaxed); }
    float getBrakeTimeMs() const noexcept { return brakeTimeMs.load(std::memory_order_relaxed); }
    void setAzimuthSkewMs(float ms) noexcept { azimuthSkewMs.store(std::clamp(ms, -0.5f, 0.5f), std::memory_order_relaxed); }
    float getAzimuthSkewMs() const noexcept { return azimuthSkewMs.load(std::memory_order_relaxed); }

    // Analytical combined frequency response (Tone HPF + Tone LPF + Tape Head-Bump) in dB for the OLED plot.
    double computeToneResponseDb(double freqHz, double sampleRateOverride = 0.0) const noexcept;

private:
    void processChunk(juce::AudioBuffer<float>& buffer, int startSample, int numSamples);

    // Fast deterministic xorshift64* PRNG
    struct Rng
    {
        uint64_t state { 0x9e3779b97f4a7c15ULL };
        void seed(uint64_t s) noexcept { state = (s == 0) ? 0x9e3779b97f4a7c15ULL : s; }
        inline uint64_t nextU64() noexcept
        {
            uint64_t x = state;
            x ^= x >> 12;
            x ^= x << 25;
            x ^= x >> 27;
            state = x;
            return x * 0x2545F4914F6CDD1DULL;
        }
        inline double nextUni01() noexcept
        {
            return static_cast<double>(nextU64() >> 11) * (1.0 / 9007199254740992.0);
        }
        inline double nextBipolar() noexcept { return nextUni01() * 2.0 - 1.0; }
    };

    // Paul Kellet 7-pole pink noise filter
    struct PinkFilter
    {
        double b0 { 0 }, b1 { 0 }, b2 { 0 }, b3 { 0 }, b4 { 0 }, b5 { 0 }, b6 { 0 };
        void reset() noexcept { b0 = b1 = b2 = b3 = b4 = b5 = b6 = 0.0; }
        inline double process(double white) noexcept
        {
            b0 = 0.99886 * b0 + white * 0.0555179;
            b1 = 0.99332 * b1 + white * 0.0750759;
            b2 = 0.96900 * b2 + white * 0.1538520;
            b3 = 0.86650 * b3 + white * 0.3104856;
            b4 = 0.55000 * b4 + white * 0.5329522;
            b5 = -0.7616 * b5 - white * 0.0168980;
            const double pink = b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362;
            b6 = white * 0.115926;
            return pink * 0.11;
        }
    };

    // Smooth circular delay line with 4-pt Cubic Hermite interpolation
    struct HermiteDelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writeIdx { 0 };

        void prepare(int maxSamples)
        {
            int sz = 64;
            while (sz < maxSamples + 16)
                sz <<= 1;
            buf.assign(static_cast<size_t>(sz), 0.0);
            mask = sz - 1;
            writeIdx = 0;
        }

        void reset() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0);
            writeIdx = 0;
        }

        inline void push(double x) noexcept
        {
            buf[static_cast<size_t>(writeIdx)] = x;
        }

        inline double readHermite(double delaySamples) const noexcept
        {
            if (delaySamples <= 1.0e-5)
                return buf[static_cast<size_t>(writeIdx)];

            const double maxD = static_cast<double>(mask - 4);
            const double d = std::clamp(delaySamples, 0.0, maxD);
            const int i = static_cast<int>(d);
            const double f = d - static_cast<double>(i);

            if (i == 0)
            {
                const double y0 = buf[static_cast<size_t>(writeIdx)];
                const double y1 = buf[static_cast<size_t>((writeIdx - 1) & mask)];
                const double y2 = buf[static_cast<size_t>((writeIdx - 2) & mask)];
                const double ym1 = 2.0 * y0 - y1;
                const double c0 = y0;
                const double c1 = 0.5 * (y1 - ym1);
                const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
                const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
                return ((c3 * f + c2) * f + c1) * f + c0;
            }

            const double ym1 = buf[static_cast<size_t>((writeIdx - (i - 1)) & mask)];
            const double y0  = buf[static_cast<size_t>((writeIdx - i) & mask)];
            const double y1  = buf[static_cast<size_t>((writeIdx - (i + 1)) & mask)];
            const double y2  = buf[static_cast<size_t>((writeIdx - (i + 2)) & mask)];

            const double c0 = y0;
            const double c1 = 0.5 * (y1 - ym1);
            const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
            const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
            return ((c3 * f + c2) * f + c1) * f + c0;
        }

        inline void advance() noexcept
        {
            writeIdx = (writeIdx + 1) & mask;
        }
    };

    // Compact 4-Line Hadamard FDN Vintage Spring/Plate Space
    struct VintageSpaceFdn
    {
        static constexpr int kLines = 4;
        std::array<std::vector<double>, kLines> lines;
        std::array<int, kLines> lengths { 1109, 1523, 1987, 2591 };
        std::array<int, kLines> ptrs { 0, 0, 0, 0 };
        std::array<double, kLines> lpStates { 0.0, 0.0, 0.0, 0.0 };
        std::array<double, kLines> hpStates { 0.0, 0.0, 0.0, 0.0 };
        std::array<double, kLines> prevIn { 0.0, 0.0, 0.0, 0.0 };

        // Input allpass diffuser
        std::array<std::vector<double>, 2> apBuf;
        std::array<int, 2> apLen { 317, 353 };
        std::array<int, 2> apPtr { 0, 0 };

        double sr { 48000.0 };
        double dampCoeff { 0.35 };
        double hpCoeff { 0.985 };
        std::array<double, kLines> fbGains { 0.7, 0.7, 0.7, 0.7 };

        void prepare(double sampleRate);
        void reset() noexcept;
        void updateDecay(double decaySec) noexcept;
        void process(double inL, double inR, double& outL, double& outR) noexcept;
    };

    // Cached parameters (zero string lookup on audio thread)
    nbundle::dsp::CachedParam pPower, pMagnitude, pInputDb, pOutputDb, pMix, pAutoGain;
    nbundle::dsp::CachedParam pNoiseOn, pNoiseType, pNoiseLevel, pNoiseFollow, pNoiseTone;
    nbundle::dsp::CachedParam pWobbleOn, pWowDepth, pWowRate, pFlutterDepth, pFlutterRate, pWobbleStereo;
    nbundle::dsp::CachedParam pSatOn, pSatModel, pSatDrive, pSatBias, pSatFocus;
    nbundle::dsp::CachedParam pDigitalOn, pBitDepth, pSrReduce, pCrushSmooth;
    nbundle::dsp::CachedParam pMagOn, pWear, pDropouts, pStereoWear;
    nbundle::dsp::CachedParam pSpaceOn, pSpaceDecay, pSpaceMix, pToneHpf, pToneLpf, pWidth;

    double sr { 48000.0 };
    int preparedMaxBlock { 512 };
    int reportedLatencySamples { 0 };
    bool needsHalfSampleDryAlign { false };

    // 2x Oversampler for Magnetic Tape Saturation
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::AudioBuffer<float> wetScratch;
    std::vector<float> wobbleTraceScratch;
    juce::AudioBuffer<float> dryDelayBuf;
    int dryDelayLen { 1 };
    int dryDelayWrite { 0 };
    std::array<nbundle::dsp::ThiranHalfSampleDelay, 2> dryHalfSampleDelay;

    // 1. Noise & Vinyl state
    std::array<Rng, 2> noiseRng;
    std::array<PinkFilter, 2> noisePink;
    std::array<nbundle::dsp::TptSvf64, 2> noiseLowShelf, noiseHighShelf, noiseBandFilter;
    std::array<double, 2> crackleEnv { 0.0, 0.0 };
    std::array<double, 2> crackleVal { 0.0, 0.0 };
    double humPhase { 0.0 };
    double radioFadeEnv { 0.7 };
    double noiseFollowEnv { 0.0 };
    double noiseEnvAtt { 0.01 };
    double noiseEnvRel { 0.0002 };

    // 2. Wobble state
    std::array<HermiteDelayLine, 2> wobbleDelay;
    double wowPhase1 { 0.0 }, wowPhase2 { 0.31 };
    double flutterPhase1 { 0.0 }, flutterPhase2 { 0.73 };
    std::array<double, 2> wowDriftLp1 { 0.0, 0.0 };
    std::array<double, 2> wowDriftLp2 { 0.0, 0.0 };
    std::array<double, 2> flutterDriftLp { 0.0, 0.0 };
    std::array<Rng, 2> wobbleRng;
    double smoothWobbleBase { 0.0 };

    // 2b. Tape Stop / Brake & Azimuth Stereo Head Phase Skew state
    std::array<HermiteDelayLine, 2> brakeDelay;
    double brakeSpeed { 1.0 };
    double brakeReadOffset { 0.0 };
    double smoothAzimuthMs { 0.0 };
    std::atomic<bool> tapeBrakeActive { false };
    std::atomic<float> brakeTimeMs { 350.0f };
    std::atomic<float> azimuthSkewMs { 0.0f };

    // 3. Saturation (2x OS) state
    std::array<nbundle::dsp::TptSvf64, 2> satHeadBump;
    std::array<nbundle::dsp::TptSvf64, 2> satPreShelf;
    std::array<nbundle::dsp::TptSvf64, 2> satPostLp;
    std::array<nbundle::dsp::AdaaTanh, 2> satAdaa1;
    std::array<nbundle::dsp::AdaaTanh, 2> satAdaa2;
    std::array<nbundle::dsp::DcBlocker, 2> satDcBlock;

    // 4. Digital Crush state
    std::array<double, 2> srHoldPhase { 0.0, 0.0 };
    std::array<double, 2> srHeldSample { 0.0, 0.0 };
    std::array<nbundle::dsp::TptSvf64, 2> crushSmoothLp;
    Rng ditherRng;

    // 5. Magnetic Wear & Dropouts state
    std::array<Rng, 2> magRng;
    std::array<double, 2> wearDrift1 { 0.0, 0.0 };
    std::array<double, 2> wearDrift2 { 0.0, 0.0 };
    std::array<double, 2> dropoutTarget { 0.0, 0.0 };
    std::array<double, 2> dropoutEnv { 0.0, 0.0 };
    std::array<int, 2>    dropoutHoldSamples { 0, 0 };
    std::array<nbundle::dsp::TptSvf64, 2> magWearFilter;

    // 6. Space & Tone state
    VintageSpaceFdn spaceFdn;
    std::array<nbundle::dsp::TptSvf64, 2> toneHpfFilter;
    std::array<nbundle::dsp::TptSvf64, 2> toneLpfFilter;

    // Global smoothers & Auto-Gain
    double smoothMag { 1.0 };
    double smoothMix { 1.0 };
    double smoothPower { 1.0 };
    double smoothInGain { 1.0 };
    double smoothOutGain { 1.0 };
    double smoothAutoGain { 1.0 };
    double rmsInAcc { 0.0 };
    double rmsWetAcc { 0.0 };

    // Lock-free telemetry atomics
    std::atomic<float> telInDbL { -60.0f };
    std::atomic<float> telInDbR { -60.0f };
    std::atomic<float> telOutDbL { -60.0f };
    std::atomic<float> telOutDbR { -60.0f };
    std::atomic<float> telGrActivityDb { 0.0f };
    std::atomic<float> telWobbleExc { 0.0f };
    std::atomic<float> telWowCents { 0.0f };
    std::atomic<float> telDropL { 0.0f };
    std::atomic<float> telDropR { 0.0f };
    std::atomic<float> telCrackle { 0.0f };
    std::atomic<float> telNoiseEnv { 0.0f };
    std::atomic<float> telAutoGainDb { 0.0f };
    std::atomic<bool>  telPowered { true };

    // Scope ring buffer (atomic floats for lock-free UI reads)
    std::array<std::atomic<float>, kScopeSize> scopeWave;
    std::array<std::atomic<float>, kScopeSize> scopeWobble;
    std::atomic<int> scopeWritePos { 0 };
    std::atomic<int> wobbleWritePos { 0 };
    int scopeDecimCounter { 0 };
    int wobbleDecimCounter { 0 };

    // Cached tone params for UI analytical curve
    std::atomic<float> cachedToneHpf { 35.0f };
    std::atomic<float> cachedToneLpf { 14500.0f };
    std::atomic<float> cachedMagnitude { 1.0f };
    std::atomic<float> cachedHeadBumpDb { 0.0f };
    std::atomic<float> cachedHeadBumpHz { 75.0f };
};
} // namespace NTape

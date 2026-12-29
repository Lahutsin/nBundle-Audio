#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NMod
{
struct MeterSnapshot
{
    float inDbL           { -60.0f };
    float inDbR           { -60.0f };
    float outDbL          { -60.0f };
    float outDbR          { -60.0f };
    float lfoPhaseL       { 0.0f };   // 0 .. 2*pi
    float lfoPhaseR       { 0.0f };   // 0 .. 2*pi
    float lfoValL         { 0.0f };   // -1 .. +1
    float lfoValR         { 0.0f };   // -1 .. +1
    float modActivity     { 0.0f };   // 0 .. 1
    float effectiveRateHz { 0.55f };
    float bpm             { 120.0f };
    bool  syncActive      { false };
    int   mode            { 0 };
    int   voicesIdx       { 1 };
    float depthPct        { 62.0f };
    float feedbackPct     { 14.0f };
    float envModPct       { 0.0f };
    float dynEnv          { 0.0f };
    bool  envInvert       { false };
    bool  extSc           { false };
    bool  tzfActive       { true };
    int   barberpole      { 0 };
    int   lfoShape        { 0 };
    float centerFreqPct   { 50.0f };
    bool  harmonicTrem    { false };
    float driftPos        { 0.0f };
    float spreadDeg       { 110.0f };
    float warmthPct       { 42.0f };
    float hpfHz           { 95.0f };
    float widthPct        { 120.0f };
    float mixPct          { 50.0f };
};

class Processor
{
public:
    Processor() = default;

    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset() noexcept;
    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 double hostBpm,
                 bool hostIsPlaying = false,
                 bool hasHostPpq = false,
                 double hostPpqPosition = 0.0,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr) noexcept;

    int computeLatencySamples(juce::AudioProcessorValueTreeState& state) const noexcept;
    int getCurrentLatencySamples() const noexcept { return aLatencySamples.load(std::memory_order_relaxed); }

    static double evalLfoWave(double phaseRad, double driftCycles, int shapeIdx) noexcept;
    static double evalTremoloWave(double phaseRad, int shapeIdx) noexcept;

    // Stereo Cross-Feedback Matrix (-0.5..+0.5) & LFO Phase Asymmetry / Skew (-0.8..+0.8)
    void setCrossFeedback(float amt) noexcept { crossFbAmt.store(std::clamp(amt, -0.5f, 0.5f), std::memory_order_relaxed); }
    float getCrossFeedback() const noexcept   { return crossFbAmt.load(std::memory_order_relaxed); }
    void setLfoSkew(float skew) noexcept      { lfoSkewAmt.store(std::clamp(skew, -0.8f, 0.8f), std::memory_order_relaxed); }
    float getLfoSkew() const noexcept         { return lfoSkewAmt.load(std::memory_order_relaxed); }

    MeterSnapshot getMeters() const noexcept;

private:
    struct FracDelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writeIdx { 0 };

        void allocate(int minSize)
        {
            int sz = 1;
            while (sz < minSize)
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
            writeIdx = (writeIdx + 1) & mask;
        }

        // 4-point cubic Hermite interpolation (exact delaySamples after push())
        inline double read(double delaySamples) const noexcept
        {
            const double d = std::clamp(delaySamples, 2.0, static_cast<double>(mask - 3));
            const double readPos = static_cast<double>(writeIdx - 1) - d;
            const int i1 = static_cast<int>(std::floor(readPos));
            const double frac = readPos - static_cast<double>(i1);

            const double y0 = buf[static_cast<size_t>((i1 - 1) & mask)];
            const double y1 = buf[static_cast<size_t>(i1 & mask)];
            const double y2 = buf[static_cast<size_t>((i1 + 1) & mask)];
            const double y3 = buf[static_cast<size_t>((i1 + 2) & mask)];

            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * frac + c2) * frac + c1) * frac + c0;
        }
    };

    struct Allpass1
    {
        double xPrev { 0.0 };
        double yPrev { 0.0 };

        void reset() noexcept { xPrev = 0.0; yPrev = 0.0; }

        inline double process(double x, double a) noexcept
        {
            const double y = a * (x - yPrev) + xPrev;
            xPrev = x;
            yPrev = y;
            return y;
        }
    };

    double sampleRate { 48000.0 };

    // Delay lines for Chorus / Dimension / Flanger + TZ dry & sub reference
    std::array<FracDelayLine, 2> mainDelay;
    std::array<FracDelayLine, 2> dryRefDelay;
    FracDelayLine subRefDelay;

    // 12-stage allpass phaser per channel + 4-voice quadrature Barberpole phaser banks
    static constexpr int kBarberpoleVoices = 4;
    std::array<std::array<Allpass1, 12>, 2> phaserStages;
    std::array<std::array<std::array<Allpass1, 12>, kBarberpoleVoices>, 2> barberStages;
    std::array<std::array<double, kBarberpoleVoices>, 2> barberFbState {{ { 0.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0, 0.0 } }};
    std::array<std::array<double, kBarberpoleVoices>, 2> barberPrevU   {{ { -1.0, -1.0, -1.0, -1.0 }, { -1.0, -1.0, -1.0, -1.0 } }};
    std::array<double, 2> phaserFbState { 0.0, 0.0 };
    std::array<double, 2> delayFbState  { 0.0, 0.0 };

    // Analog BBD / Optical Warmth filters, soft-knee compander & ADAA saturators
    std::array<nbundle::dsp::Biquad64, 2> warmthLpf;
    std::array<nbundle::dsp::Biquad64, 2> warmthPre;
    std::array<nbundle::dsp::Biquad64, 2> bbdPreEmph;
    std::array<nbundle::dsp::Biquad64, 2> bbdDeEmph;
    std::array<double, 2> bbdCompEnv { 0.0, 0.0 };
    std::array<double, 2> bbdExpEnv  { 0.0, 0.0 };
    std::array<nbundle::dsp::AdaaTanh, 2> warmthSat;
    std::array<nbundle::dsp::AdaaTanh, 2> fbSat;
    std::array<nbundle::dsp::DcBlocker, 2> dcBlock;

    // Sub-bass protection HPF/LPF split (keeps sub-bass clean & mono)
    std::array<nbundle::dsp::Biquad64, 2> subHpfA;
    std::array<nbundle::dsp::Biquad64, 2> subHpfB;
    std::array<nbundle::dsp::Biquad64, 2> subLpfA;
    std::array<nbundle::dsp::Biquad64, 2> subLpfB;

    // Master LFO phase & continuous drift clock (periodic mod 1024 cycles)
    double lfoPhase { 0.0 };
    double driftPos { 0.0 };
    std::atomic<float> crossFbAmt { 0.0f };
    std::atomic<float> lfoSkewAmt { 0.0f };

    // Parameter smoothers
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smRate;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smDepth;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smFeedback;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smEnvMod;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smManual;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smSpread;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smWarmth;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smWidth;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smMix;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smOutGain;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smBypass;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear> smTzfPolarity;

    // Cached APVTS atomic parameter pointers (zero string lookup on the audio thread)
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    nbundle::dsp::CachedParam pPower, pMode, pSync, pRate, pSyncDiv, pDepth, pFeedback;
    nbundle::dsp::CachedParam pEnvMod, pEnvInvert, pExtSc, pTzf, pBarberpole, pVoices;
    nbundle::dsp::CachedParam pLfoShape, pCenterFreq, pHarmonicTrem, pSpread, pWarmth;
    nbundle::dsp::CachedParam pHpf, pWidth, pMix, pOutput;

    double lastCrossoverHz { -1.0 };
    double lastWarmth      { -1.0 };
    int    lastMode        { -1 };

    // Metering state
    double envInL  { 1.0e-6 }, envInR  { 1.0e-6 };
    double envOutL { 1.0e-6 }, envOutR { 1.0e-6 };
    double dynEnv  { 0.0 };

    std::atomic<float> aInDbL           { -60.0f };
    std::atomic<float> aInDbR           { -60.0f };
    std::atomic<float> aOutDbL          { -60.0f };
    std::atomic<float> aOutDbR          { -60.0f };
    std::atomic<float> aLfoPhaseL       { 0.0f };
    std::atomic<float> aLfoPhaseR       { 0.0f };
    std::atomic<float> aLfoValL         { 0.0f };
    std::atomic<float> aLfoValR         { 0.0f };
    std::atomic<float> aModActivity     { 0.0f };
    std::atomic<float> aEffectiveRateHz { 0.55f };
    std::atomic<float> aBpm             { 120.0f };
    std::atomic<bool>  aSyncActive      { false };
    std::atomic<int>   aMode            { 0 };
    std::atomic<int>   aVoicesIdx       { 1 };
    std::atomic<float> aDepthPct        { 62.0f };
    std::atomic<float> aFeedbackPct     { 14.0f };
    std::atomic<float> aEnvModPct       { 0.0f };
    std::atomic<float> aDynEnv          { 0.0f };
    std::atomic<bool>  aEnvInvert       { false };
    std::atomic<bool>  aExtSc           { false };
    std::atomic<bool>  aTzfActive       { true };
    std::atomic<int>   aBarberpole      { 0 };
    std::atomic<int>   aLfoShape        { 0 };
    std::atomic<float> aCenterFreqPct   { 50.0f };
    std::atomic<bool>  aHarmonicTrem    { false };
    std::atomic<float> aDriftPos        { 0.0f };
    std::atomic<int>   aLatencySamples  { 0 };
    std::atomic<float> aSpreadDeg       { 110.0f };
    std::atomic<float> aWarmthPct       { 42.0f };
    std::atomic<float> aHpfHz           { 95.0f };
    std::atomic<float> aWidthPct        { 120.0f };
    std::atomic<float> aMixPct          { 50.0f };
};
} // namespace NMod

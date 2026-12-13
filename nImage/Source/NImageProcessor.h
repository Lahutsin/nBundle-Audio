#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NImage
{
struct MeterSnapshot
{
    static constexpr int kGoniometerPoints = 128;
    static constexpr int kHistorySize = 96;

    float inLDb { -72.0f };
    float inRDb { -72.0f };
    float outLDb { -72.0f };
    float outRDb { -72.0f };
    float overallCorr { 1.0f };
    float dynReduction { 0.0f };
    std::array<float, 3> bandCorr { 1.0f, 1.0f, 1.0f };
    std::array<float, 3> bandWidth { 0.0f, 0.0f, 0.0f };
    std::array<float, kGoniometerPoints> gonioX {};
    std::array<float, kGoniometerPoints> gonioY {};
    std::array<std::array<float, kHistorySize>, 3> bandWidthHistory {};
};

class Processor
{
public:
    static constexpr int kGoniometerPoints = MeterSnapshot::kGoniometerPoints;
    static constexpr int kHistorySize = MeterSnapshot::kHistorySize;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts) noexcept;

    MeterSnapshot getMeterSnapshot() const noexcept;

private:
    struct Allpass2
    {
        nbundle::dsp::Biquad64 bq;
        void set(double sr, double freqHz, double q = 0.70710678) noexcept
        {
            const double fs = std::max(8000.0, sr);
            const double fc = std::clamp(freqHz, 20.0, fs * 0.45);
            const double w0 = nbundle::dsp::kTwoPi * fc / fs;
            const double cw = std::cos(w0);
            const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
            const double inv = 1.0 / (1.0 + alpha);
            bq.b0 = (1.0 - alpha) * inv;
            bq.b1 = (-2.0 * cw) * inv;
            bq.b2 = (1.0 + alpha) * inv;
            bq.a1 = bq.b1;
            bq.a2 = bq.b0;
        }
        void reset() noexcept { bq.reset(); }
        inline double process(double x) noexcept { return bq.process(x); }
    };

    double sr { 48000.0 };

    // Stereoize pseudo-stereo synthesizer
    nbundle::dsp::Biquad64 stereoizeHpf;
    std::array<Allpass2, 4> stereoizeAp;
    std::vector<double> haasDelayBuf;
    int haasWritePos { 0 };
    int haasDelaySamples { 192 };

    // 3-band LR4 crossover (L and R)
    nbundle::dsp::LinkwitzRiley3Band xoverL;
    nbundle::dsp::LinkwitzRiley3Band xoverR;
    double lastXoverLow { -1.0 };
    double lastXoverHigh { -1.0 };

    // Mono Maker LR4 crossover (L and R)
    nbundle::dsp::Biquad64 mmLpL1, mmLpL2, mmHpL1, mmHpL2;
    nbundle::dsp::Biquad64 mmLpR1, mmLpR2, mmHpR1, mmHpR2;
    double lastMonoMakerFreq { -1.0 };

    // Parameter smoothers
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smStereoize;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smDynWidth;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 3> smWidth;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 3> smPan;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 3> smSoloGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smOutGain;

    // Dynamic / Transient-Safe Width detector state
    double fastEnv { 0.0 };
    double slowEnv { 0.0 };
    double dynGainEnv { 0.0 };
    double fastEnvCoeff { 0.02 };
    double slowEnvCoeff { 0.001 };
    double dynAttCoeff { 0.1 };
    double dynRelCoeff { 0.005 };

    // Metering state (audio thread)
    double corrEnvNum { 0.0 }, corrEnvL2 { 0.0 }, corrEnvR2 { 0.0 };
    std::array<double, 3> bandNum {}, bandL2 {}, bandR2 {}, bandM2 {}, bandS2 {};
    double meterCoeff { 0.001 };

    std::atomic<float> atInLDb { -72.0f };
    std::atomic<float> atInRDb { -72.0f };
    std::atomic<float> atOutLDb { -72.0f };
    std::atomic<float> atOutRDb { -72.0f };
    std::atomic<float> atOverallCorr { 1.0f };
    std::atomic<float> atDynReduction { 0.0f };
    std::array<std::atomic<float>, 3> atBandCorr {};
    std::array<std::atomic<float>, 3> atBandWidth {};

    // Goniometer ring buffer
    std::array<std::atomic<float>, kGoniometerPoints> atGonioX {};
    std::array<std::atomic<float>, kGoniometerPoints> atGonioY {};
    int gonioDecimCounter { 0 };
    int gonioWriteIdx { 0 };

    // Per-band width history ring buffer
    std::array<std::array<std::atomic<float>, kHistorySize>, 3> atBandWidthHistory {};
    std::atomic<int> atHistoryWriteIdx { 0 };
};
} // namespace NImage

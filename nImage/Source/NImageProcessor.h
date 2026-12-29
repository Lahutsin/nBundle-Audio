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
    float autoGainDb { 0.0f };
    std::array<float, 3> bandCorr { 1.0f, 1.0f, 1.0f };
    std::array<float, 3> bandWidth { 0.0f, 0.0f, 0.0f };
    std::array<float, 3> bandCorrGuardGr { 0.0f, 0.0f, 0.0f };
    std::array<float, kGoniometerPoints> gonioX {};
    std::array<float, kGoniometerPoints> gonioY {};
    int gonioWriteIdx { 0 };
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

    // Stage 5 Pro DSP Controls: Adjustable Stereoize Haas Delay (0.5..25 ms) & Side-Channel Tilt EQ (-6..+6 dB)
    void setStereoizeDelayMs(float ms) noexcept { stereoizeDelayMs.store(std::clamp(ms, 0.5f, 25.0f), std::memory_order_relaxed); }
    float getStereoizeDelayMs() const noexcept { return stereoizeDelayMs.load(std::memory_order_relaxed); }
    void setSideTiltDb(float db) noexcept { sideTiltDb.store(std::clamp(db, -6.0f, 6.0f), std::memory_order_relaxed); }
    float getSideTiltDb() const noexcept { return sideTiltDb.load(std::memory_order_relaxed); }

private:
    struct Allpass2
    {
        nbundle::dsp::TptSvf64 svf;
        void set(double sr, double freqHz, double q = 0.70710678) noexcept
        {
            svf.setAllpass(sr, freqHz, q);
        }
        void reset() noexcept { svf.reset(); }
        inline double process(double x) noexcept { return svf.process(x); }
    };

    double sr { 48000.0 };

    // Stereoize pseudo-stereo synthesizer
    nbundle::dsp::TptSvf64 stereoizeHpf;
    std::array<Allpass2, 4> stereoizeAp;
    std::vector<double> haasDelayBuf;
    int haasWritePos { 0 };
    int haasDelaySamples { 192 };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smHaasDelaySmp;

    // Side-Channel Tilt EQ (shapes stereo air vs low-mid sides without coloring Mid)
    nbundle::dsp::TptSvf64 sideTiltLowShelf;
    nbundle::dsp::TptSvf64 sideTiltHighShelf;
    double lastSideTiltDb { 0.0 };
    std::atomic<float> stereoizeDelayMs { 4.2f };
    std::atomic<float> sideTiltDb { 0.0f };

    // 3-band LR4 crossover (L and R)
    nbundle::dsp::LinkwitzRiley3Band xoverL;
    nbundle::dsp::LinkwitzRiley3Band xoverR;
    double lastXoverLow { -1.0 };
    double lastXoverHigh { -1.0 };

    // Mono Maker LR4 crossover (L and R) - TPT SVF for click-free frequency automation
    nbundle::dsp::TptSvf64 mmLpL1, mmLpL2, mmHpL1, mmHpL2;
    nbundle::dsp::TptSvf64 mmLpR1, mmLpR2, mmHpR1, mmHpR2;
    double lastMonoMakerFreq { -1.0 };

    // Parameter smoothers
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smPower;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smMonoMaker;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smStereoize;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smHaasBlend;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smDynWidth;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 3> smWidth;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 3> smPan;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 3> smSoloGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smOutGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smMonLL, smMonLR, smMonRL, smMonRR;
    bool firstBlockAfterReset { true };

    // Per-band Dynamic / Transient-Safe Width detector state
    std::array<double, 3> fastEnv {};
    std::array<double, 3> slowEnv {};
    std::array<double, 3> dynGainEnv {};
    double fastEnvCoeff { 0.02 };
    double slowEnvCoeff { 0.001 };
    double dynAttCoeff { 0.1 };
    double dynRelCoeff { 0.005 };

    // Per-band Correlation Guard (Auto Phase-Safe) state
    std::array<double, 3> cgNum {}, cgL2 {}, cgR2 {}, cgM2 {}, cgS2 {}, cgMS {};
    std::array<double, 3> cgGainEnv { 1.0, 1.0, 1.0 };
    std::array<bool, 3> cgActive { false, false, false };
    double cgDetCoeff { 0.001 };
    double cgAttCoeff { 0.01 };
    double cgRelCoeff { 0.0005 };

    // K-weighted RMS Auto-Gain state
    nbundle::dsp::Biquad64 agInShelfL, agInShelfR, agInHpL, agInHpR;
    nbundle::dsp::Biquad64 agOutShelfL, agOutShelfR, agOutHpL, agOutHpR;
    double agInPow { 0.0 };
    double agOutPow { 0.0 };
    double agGainEnv { 1.0 };
    double agEnvCoeff { 0.0001 };
    double agGainCoeff { 0.0002 };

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
    std::atomic<float> atAutoGainDb { 0.0f };
    std::array<std::atomic<float>, 3> atBandCorr {};
    std::array<std::atomic<float>, 3> atBandWidth {};
    std::array<std::atomic<float>, 3> atBandCorrGuardGr {};

    // Goniometer ring buffer
    std::array<std::atomic<float>, kGoniometerPoints> atGonioX {};
    std::array<std::atomic<float>, kGoniometerPoints> atGonioY {};
    std::atomic<int> atGonioWriteIdx { 0 };
    int gonioDecimCounter { 0 };
    int gonioWriteIdx { 0 };

    // Per-band width history ring buffer (fixed ~15 ms sample-time stride)
    std::array<std::array<std::atomic<float>, kHistorySize>, 3> atBandWidthHistory {};
    std::atomic<int> atHistoryWriteIdx { 0 };
    int historySampleCounter { 0 };
    int historyStrideSamples { 720 };
    int historyWriteIdx { 0 };
};
} // namespace NImage

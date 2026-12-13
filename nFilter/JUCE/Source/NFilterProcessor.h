#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NFilter
{
struct MeterSnapshot
{
    float inLDb       { -90.0f };
    float inRDb       { -90.0f };
    float outLDb      { -90.0f };
    float outRDb      { -90.0f };
    float modCutoffL  { 1200.0f };
    float modCutoffR  { 1200.0f };
    float modCutoffBL { 1200.0f };
    float modCutoffBR { 1200.0f };
    float lfoValue    { 0.0f };
    float envValue    { 0.0f };
    float stepValue   { 0.0f };
    int   stepIndex   { 0 };
    bool  trigActive  { false };
    bool  powerOn     { true };
};

class Processor
{
public:
    Processor() = default;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 double hostBpm);

    MeterSnapshot getMeterSnapshot() const noexcept;

    // Evaluates theoretical magnitude response in dB at freqHz for OLED plotting
    static double evaluateResponseDb(int mode,
                                     double freqHz,
                                     double cutoffHz,
                                     double resonancePct,
                                     double sampleRate) noexcept;

private:
    struct SvfStage
    {
        double ic1eq { 0.0 };
        double ic2eq { 0.0 };

        void reset() noexcept { ic1eq = 0.0; ic2eq = 0.0; }

        // Returns { lp, bp, hp, notch }
        inline void process(double v0, double g, double k, double driveAmt,
                            double& lpOut, double& bpOut, double& hpOut, double& notchOut) noexcept
        {
            const double a1 = 1.0 / (1.0 + g * (g + k));
            const double a2 = g * a1;
            const double a3 = g * a2;

            const double v3 = v0 - ic2eq;
            double v1 = a1 * ic1eq + a2 * v3;
            double v2 = ic2eq + a2 * ic1eq + a3 * v3;

            if (driveAmt > 1.0e-4)
            {
                const double drv = 1.0 + driveAmt * 3.5;
                v1 = std::tanh(v1 * drv) / drv;
                v2 = std::tanh(v2 * drv) / drv;
            }

            ic1eq = 2.0 * v1 - ic1eq;
            ic2eq = 2.0 * v2 - ic2eq;

            lpOut = v2;
            bpOut = v1;
            hpOut = v0 - k * v1 - v2;
            notchOut = v0 - k * v1;
        }
    };

    struct CombChannel
    {
        std::vector<double> delayBuf;
        int writeIdx { 0 };
        double lpState { 0.0 };
        SvfStage formantBp1;
        SvfStage formantBp2;

        void prepare(int maxSamples)
        {
            delayBuf.assign(static_cast<size_t>(std::max(64, maxSamples)), 0.0);
            reset();
        }

        void reset() noexcept
        {
            std::fill(delayBuf.begin(), delayBuf.end(), 0.0);
            writeIdx = 0;
            lpState = 0.0;
            formantBp1.reset();
            formantBp2.reset();
        }
    };

    struct FilterUnit
    {
        std::array<SvfStage, 2> stage1; // L/R
        std::array<SvfStage, 2> stage2; // L/R for 24dB modes
        std::array<CombChannel, 2> comb;

        void prepare(int maxSamples)
        {
            for (int ch = 0; ch < 2; ++ch)
                comb[static_cast<size_t>(ch)].prepare(maxSamples);
        }

        void reset() noexcept
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                stage1[static_cast<size_t>(ch)].reset();
                stage2[static_cast<size_t>(ch)].reset();
                comb[static_cast<size_t>(ch)].reset();
            }
        }
    };

    double processFilterUnit(FilterUnit& unit,
                             int ch,
                             int mode,
                             double x,
                             double g,
                             double kSvf,
                             double fc,
                             double drive,
                             double res,
                             double maxFreq) noexcept;

    double evalLfoWave(int shape, double phase01, double& shHold, double prevPhase01, uint32_t& rng) noexcept;

    double sr { 48000.0 };
    FilterUnit filterA;
    FilterUnit filterB;

    // Smoothed parameters
    double smCutoff { 1200.0 };
    double smRes    { 0.25 };
    double smDrive  { 0.12 };
    double smSpread { 0.0 };
    double smMix    { 1.0 };
    double smOutGain{ 1.0 };
    double smStepVal{ 0.5 };
    double smBMorph { 0.0 };

    // Modulation state
    double lfoPhase { 0.0 };
    double prevLfoPhaseL { 0.0 };
    double prevLfoPhaseR { 0.0 };
    double shHoldL { 0.0 };
    double shHoldR { 0.0 };
    uint32_t rngStateL { 0x12345678u };
    uint32_t rngStateR { 0x87654321u };

    double envFollower { 0.0 };
    double stepPhase { 0.0 };

    // Transient trigger state
    double trigEnv { 0.0 };
    bool   trigWasAbove { false };
    int    trigHoldoff { 0 };
    int    trigFlashSamples { 0 };

    // Atomics for UI
    std::atomic<float> meterInL { -90.0f };
    std::atomic<float> meterInR { -90.0f };
    std::atomic<float> meterOutL { -90.0f };
    std::atomic<float> meterOutR { -90.0f };
    std::atomic<float> meterModCutoffL { 1200.0f };
    std::atomic<float> meterModCutoffR { 1200.0f };
    std::atomic<float> meterModCutoffBL { 1200.0f };
    std::atomic<float> meterModCutoffBR { 1200.0f };
    std::atomic<float> meterLfo { 0.0f };
    std::atomic<float> meterEnv { 0.0f };
    std::atomic<float> meterStepVal { 0.0f };
    std::atomic<int>   meterStepIdx { 0 };
    std::atomic<bool>  meterTrigActive { false };
    std::atomic<bool>  meterPower { true };
};
} // namespace NFilter

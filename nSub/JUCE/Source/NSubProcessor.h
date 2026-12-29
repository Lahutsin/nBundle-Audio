#pragma once

#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NSub
{
struct MeterSnapshot
{
    float inDbL { -60.0f };
    float inDbR { -60.0f };
    float outDbL { -60.0f };
    float outDbR { -60.0f };
    float subActivity { 0.0f };  // 0..1 normalized sub generator energy
    float harmActivity { 0.0f }; // 0..1 normalized psychoacoustic harmonics energy
    float subDb { -60.0f };
    float harmDb { -60.0f };
    float autoGainDb { 0.0f };
    float phaseCorr { 0.0f };       // -1..+1 sub-to-dry low-end correlation
    float optimalPhaseDeg { 0.0f }; // 0..360 solved optimal sub phase
    float subLimGrDb { 0.0f };      // 0..24 dB sub limiter gain reduction
};

class Processor
{
public:
    static constexpr int kFftOrder = 13; // 8192-point FFT (~5.86 Hz bin spacing at 48 kHz)
    static constexpr int kFftSize  = 1 << kFftOrder;

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& state,
                 const juce::AudioBuffer<float>* sidechain = nullptr);

    // Stage 5 Pro DSP Controls: External Sidechain Sub Ducking & Sub-Fifth Harmonic Voicing
    void setExtScDuckAmt(float amt) noexcept { extScDuckAmt.store(std::clamp(amt, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getExtScDuckAmt() const noexcept { return extScDuckAmt.load(std::memory_order_relaxed); }
    void setSubFifthBlend(float amt) noexcept { subFifthBlend.store(std::clamp(amt, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getSubFifthBlend() const noexcept { return subFifthBlend.load(std::memory_order_relaxed); }

    MeterSnapshot getMeterSnapshot() const noexcept;
    void copySpectrumBuffers(std::array<float, kFftSize>& preOut,
                             std::array<float, kFftSize>& postOut) const noexcept;
    int getLatencySamples() const noexcept { return 0; }

private:
    static constexpr int kYinRingSize = 1024;
    static constexpr int kYinMaxTau   = 480;
    static constexpr int kYinHop      = 128;

    void updateFilters(double xoverHz, double subLpHz, double harmCutHz, double hpfHz);
    void updateYinPitch(double maxSubLpHz);

    struct CachedParams
    {
        nbundle::dsp::CachedParam bypass, xoverFreq, subLevel, subLp, subPhase, subMode;
        nbundle::dsp::CachedParam harmonics, oddEven, harmShape, harmCutoff;
        nbundle::dsp::CachedParam punch, subTight, subLimit, origBass;
        nbundle::dsp::CachedParam subMono, hpfOn, hpfFreq, soloLow, autoGain, delta, mix, output;
    };

    CachedParams cachedParams;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };

    double sampleRate { 48000.0 };

    // Cached filter frequencies to avoid unnecessary trig recomputation
    double lastXoverHz { -1.0 };
    double lastSubLpHz { -1.0 };
    double lastResHz { -1.0 };
    double lastHarmCutHz { -1.0 };
    double lastHpfHz { -1.0 };

    // LR4 2-band phase-coherent crossover (2 channels)
    std::array<nbundle::dsp::Biquad64, 2> xoverLp1, xoverLp2;
    std::array<nbundle::dsp::Biquad64, 2> xoverHp1, xoverHp2;

    // Sub-octave generator path (mono): DIVIDER / PLL SYNTH / RESONATOR
    nbundle::dsp::Biquad64 subDetHp;
    nbundle::dsp::Biquad64 subDetLp;
    nbundle::dsp::Biquad64 subSmoothLp1;
    nbundle::dsp::Biquad64 subSmoothLp2;
    nbundle::dsp::Biquad64 subResBp;
    nbundle::dsp::DcBlocker subDc;
    nbundle::dsp::AdaaTanh subLimiter;
    double subFlipState { 1.0 };
    bool subAbovePos { false };
    double subEnv { 0.0 };
    double subAllpassZ1 { 0.0 };
    double subQuadAllpassZ1 { 0.0 };
    double lastCachedPhaseDeg { -1.0 };
    double cachedPhaseA { 1.0 };
    double cachedPhasePol { 1.0 };

    // PLL Synth phase-locked pitch-tracked sine sub-octave oscillator (decimated low-band YIN + 2nd-harmonic phase detector)
    double pllPhase { 0.0 };
    double pllFreqHz { 35.0 };
    double pllTargetFreqHz { 35.0 };
    double pllPhaseErrLp { 0.0 };
    std::array<double, 3> pllFreqHist { 70.0, 70.0, 70.0 };
    int pllHistIdx { 0 };
    nbundle::dsp::Biquad64 yinAaLp;
    std::array<float, kYinRingSize> yinRing {};
    std::array<float, kYinRingSize> yinWork {};
    std::array<float, kYinMaxTau + 2> yinCmndf {};
    int yinDecim { 4 };
    int yinDecimCount { 0 };
    double yinDecimAccum { 0.0 };
    int yinWritePos { 0 };
    int yinFilled { 0 };
    int yinHopCounter { 0 };
    bool yinLocked { false };

    // Real-time sub-to-dry phase correlation & optimal phase estimator
    double subPostQuadAllpassZ1 { 0.0 };
    double corrXY { 0.0 };
    double corrXX { 0.0 };
    double corrYY { 0.0 };
    double refCorr0 { 0.0 };
    double refCorr90 { 0.0 };
    double lastSolvedPhaseDeg { 0.0 };

    // Psychoacoustic upper harmonics path (mono, ADAA1 anti-aliased)
    nbundle::dsp::AdaaTanh harmInputSat;
    nbundle::dsp::AdaaTanh harmEvenAdaa;
    nbundle::dsp::AdaaTanh harmOddAdaa;
    nbundle::dsp::AdaaTanh harmH4Sat;
    nbundle::dsp::DcBlocker harmEvenDc;
    nbundle::dsp::DcBlocker harmOddDc;
    nbundle::dsp::DcBlocker harmH4Dc;
    nbundle::dsp::Biquad64 harmHp1, harmHp2;
    nbundle::dsp::Biquad64 harmLp1, harmLp2;
    nbundle::dsp::AdaaTanh harmLimiter;
    double harmRmsEnv { 0.05 };

    // Low-end punch / transient shaper, sub-band tightener & soft-knee sub limiter
    double fastLowEnv { 0.0 };
    double slowLowEnv { 0.0 };
    double subTightEnv { 0.0 };
    double subLimGrDb { 0.0 };

    // 24 dB/oct Butterworth Sub-Sonic HPF (2 channels)
    std::array<nbundle::dsp::Biquad64, 2> subSonicHp1, subSonicHp2;

    // K-weighted 1:1 Auto-Gain
    std::array<nbundle::dsp::KWeightFilter, 2> kwDry, kwWet;
    double kwDryPower { 1.0e-5 };
    double kwWetPower { 1.0e-5 };
    double smoothAutoGain { 1.0 };

    // Smoothed controls
    double smSubLevel { 0.4 };
    double smSubPhaseDeg { 0.0 };
    double smHarmonics { 0.45 };
    double smOddEven { -0.2 };
    double smHarmShape { 0.0 };
    double smPunch { 0.3 };
    double smSubTight { 0.0 };
    double smSubLimitDb { 0.0 };
    double smOrigBassGain { 1.0 };
    double smMix { 1.0 };
    double smOutGain { 1.0 };

    // Lock-free circular spectrum buffers
    std::array<float, kFftSize> preRing {};
    std::array<float, kFftSize> postRing {};
    std::atomic<uint32_t> ringWriteIdx { 0 };

    // Atomic meters
    std::atomic<float> mInDbL { -60.0f };
    std::atomic<float> mInDbR { -60.0f };
    std::atomic<float> mOutDbL { -60.0f };
    std::atomic<float> mOutDbR { -60.0f };
    std::atomic<float> mSubAct { 0.0f };
    std::atomic<float> mHarmAct { 0.0f };
    std::atomic<float> mSubDb { -60.0f };
    std::atomic<float> mHarmDb { -60.0f };
    std::atomic<float> mAutoGainDb { 0.0f };
    std::atomic<float> mPhaseCorr { 0.0f };
    std::atomic<float> mOptimalPhaseDeg { 0.0f };
    std::atomic<float> mSubLimGrDb { 0.0f };

    // Stage 5 Pro DSP state
    std::atomic<float> extScDuckAmt { 0.0f };
    std::atomic<float> subFifthBlend { 0.0f };
    double scDuckEnv { 0.0 };
    double smSubFifth { 0.0 };
    double pllFifthPhase { 0.0 };
};
} // namespace NSub

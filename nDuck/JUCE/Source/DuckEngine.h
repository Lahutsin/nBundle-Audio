#pragma once

#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DspHelpers.h"
#include "DuckAnalysis.h"
#include "DuckCurve.h"
#include "Parameters.h"

namespace NDuck
{
/** Real-time part of nDuck. Does not allocate in process().

    Signal flow per sample:
      input -> [phase rotate] -> [bass mono] = PRE -> duck -> track gain = POST
      sidechain (or input) -> SC gain -> SC EQ -> envelope -> trigger (threshold, hold) */
class DuckEngine
{
public:
    static constexpr int kMaxChannels = 2;

    struct Settings
    {
        bool power { true };
        params::TriggerMode mode { params::TriggerMode::sync };
        double cycleQuarterNotes { 1.0 };
        float depth { 1.0f };       // 0..1
        float offset { 0.0f };      // -0.5..0.5 of a cycle
        float smoothMs { 1.0f };
        float fadeMs { 10.0f };     // raised-cosine transition into each new cycle
        float mix { 1.0f };         // 0..1
        float outputDb { 0.0f };

        float thresholdDb { -18.0f };
        float holdMs { 60.0f };
        float lookaheadMs { 0.0f };
        float scGainDb { 0.0f };
        params::ScFilterType scFilter { params::ScFilterType::off };
        float scFreq { 150.0f };
        float scQ { 0.71f };
        bool scListen { false };

        bool splitMode { false };
        float splitFreq { 180.0f };
        float highDepth { 0.0f };   // 0..1
        params::ChannelMode channelMode { params::ChannelMode::stereo };
        bool delta { false };

        bool rotateOn { false };
        float rotateDeg { 0.0f };
        bool bassMono { false };
        float bassMonoFreq { 120.0f };
        float matchFreq { 120.0f };
    };

    struct Transport
    {
        bool isPlaying { false };
        bool hasPpq { false };
        double ppqPosition { 0.0 };
        double bpm { 120.0 };
    };

    static constexpr double kFallbackBpm = 120.0;
    static constexpr float kTriggerHysteresisDb = 3.0f;
    static constexpr double kEnvelopeReleaseMs = 50.0;
    static constexpr double kRampMs = 10.0;
    static constexpr double kMaxLookaheadMs = 15.0;

    void prepare(double sampleRate);
    void reset();
    void setLut(const DuckCurve::Lut& newLut) noexcept { lut = newLut; }
    const DuckCurve::Lut& getLut() const noexcept { return lut; }

    /** Processes main in place. sidechain may be nullptr; then the main input drives the detector. */
    void process(juce::AudioBuffer<float>& main,
                 const juce::AudioBuffer<float>* sidechain,
                 const juce::MidiBuffer& midi,
                 const Settings& settings,
                 const Transport& transport) noexcept;

    float getDisplayPhase() const noexcept { return displayPhase; }
    float getCurrentDuckGain() const noexcept { return currentDuckGain; }
    float getBlockMinGain() const noexcept { return blockMinGain; }
    /** Peak of the trigger detector in the last block (after SC gain and EQ), linear. */
    float getDetectorPeak() const noexcept { return detectorPeak; }
    uint32_t getCycleStartCount() const noexcept { return cycleStartCount; }
    int getLatencySamples() const noexcept { return reportedLatencySamples; }

    DuckAnalysis& getAnalysis() noexcept { return analysis; }

private:
    void updateFilters(const Settings& settings) noexcept;

    double sampleRate { 44100.0 };
    DuckCurve::Lut lut {};

    // Timing
    double freePhase { 0.0 };
    double freeQn { 0.0 };
    double oneShotPos { 2.0 };      // >= 1 means idle
    double qnSinceTrigger { 0.0 };
    bool oneShotPending { false };
    float lastSyncPhase { 0.0f };
    uint32_t cycleStartCount { 0 };

    // Trigger detector
    dsp::Biquad scFilter;
    params::ScFilterType scFilterType { params::ScFilterType::off };
    float scFilterFreq { -1.0f }, scFilterQ { -1.0f };
    float envelope { 0.0f };
    float envelopeRelease { 0.0f };
    bool triggerArmed { true };
    int samplesSinceTrigger { 1 << 30 };

    // Tools
    std::array<dsp::HilbertPair, kMaxChannels> rotators;
    dsp::LinkwitzRiley monoSplitSide, monoAllpassMid;
    bool monoWasActive { false };
    std::array<dsp::LinkwitzRiley, kMaxChannels> splitFilters;
    bool splitWasActive { false };

    // Lookahead delay buffer (AUDIO trigger mode)
    std::array<std::vector<float>, kMaxChannels> lookaheadBuf;
    int lookaheadBufSize { 1 };
    int maxLookaheadSamples { 0 };
    int lookaheadWriteIdx { 0 };
    int reportedLatencySamples { 0 };

    float smoothedGain { 1.0f };
    float smoothedHighGain { 1.0f };
    float lastCurveValue { 1.0f };
    float transitionFrom { 1.0f };
    double samplesSinceCycleStart { 1.0e9 };
    bool firstBlock { true };
    bool firstSample { true };

    juce::SmoothedValue<float> powerRamp, depthRamp, highDepthRamp, mixRamp, outputRamp;
    juce::SmoothedValue<float> rotateMixRamp, rotateCosRamp, rotateSinRamp, monoRamp, listenRamp;
    juce::SmoothedValue<float> splitMixRamp, midWeightRamp, sideWeightRamp, deltaRamp, lookaheadSamplesRamp;

    DuckAnalysis analysis;

    float displayPhase { 0.0f };
    float currentDuckGain { 1.0f };
    float blockMinGain { 1.0f };
    float detectorPeak { 0.0f };
};
} // namespace NDuck

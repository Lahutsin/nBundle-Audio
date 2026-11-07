#pragma once

#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DspHelpers.h"

namespace NDuck
{
/** Everything the UI shows about the signals: scopes, spectrum feed, phase/clash statistics
    and the Phase Match measurement. push() and endBlock() run on the audio thread; the
    getters and requestPhaseMatch() are safe on the UI thread. */
class DuckAnalysis
{
public:
    // Behind the curve, averaged over whole cycles: the kick, and the track (after ducking and
    // Bass Mono) both un-rotated (x) and as its two 90-degree components (re, im). The UI draws
    // the bass as cos(t) re + sin(t) im with the *current* rotation, so turning ROTATE shows
    // immediately even though the picture is averaged over many cycles.
    using CurveScope = dsp::FrameScope<4, 1024>;
    enum CurveSignal { curveSc = 0, curveTrack = 1, curveTrackRe = 2, curveTrackIm = 3 };

    // Big scope: kick (SC), pre, post and the applied gain over a beat window.
    using BeatScope = dsp::ScopeBank<4, 2048>;
    enum BeatSignal { beatSc = 0, beatPre = 1, beatPost = 2, beatGain = 3 };

    enum SpectrumSignal { specSc = 0, specPre = 1, specPost = 2, numSpectrumSignals = 3 };

    struct Sample
    {
        float sc;          // sidechain mono (after SC gain, before SC EQ)
        float raw;         // track mono before any processing
        float pre;         // track mono after phase/mono tools, before ducking
        float post;        // track mono at the output
        float gain;        // duck gain applied (1 = none)
        float trackGain;   // total gain on the track (duck x track gain x power), without rotation
        float curvePhase;  // [0, 1)
        double scopeQn;    // quarter notes since the scope reference (bar/beat or trigger)
    };

    struct PhaseStats
    {
        bool sidechainPresent { false };
        float bestAngleDeg { 0.0f };   // running estimate (slow average)
        float bestCorrelation { 0.0f };
        float originalCorrelation { 0.0f };
        float correlation { 0.0f };    // post track vs SC (<1.5 kHz), short average
        float trackVsScDb { -100.0f }; // post track level relative to SC (<1.5 kHz)
        float overlapDb { -100.0f };   // track level while the kick plays, relative to the kick
        float duckedDb { 0.0f };       // average gain while the kick plays
    };

    enum class MatchState { idle = 0, listening = 1, done = 2, failed = 3 };

    struct MatchResult
    {
        float angleDeg { 0.0f };
        float bestCorrelation { 0.0f };
        float originalCorrelation { 0.0f };
    };

    void prepare(double sampleRate);
    void reset();

    void setScopeWindow(double quarterNotes) noexcept { scopeWindowQn.store(quarterNotes); }
    double getScopeWindow() const noexcept { return scopeWindowQn.load(); }

    /** Phase-shifting stage after the rotator in the audio path (Bass Mono allpass on the mid).
        Phase Match runs the track through it too, so the angle is right for the real output.
        Audio thread, once per block. */
    void setDownstreamChain(bool bassMonoOn, float bassMonoHz) noexcept;

    /** Phase Match looks at kick and bass below this frequency. Audio thread, once per block. */
    void setMatchFrequency(float hz) noexcept;

    /** UI thread: starts a fresh measurement over `seconds` of kick (only while the kick plays). */
    void requestPhaseMatch(double seconds) noexcept;
    MatchState getMatchState() const noexcept { return static_cast<MatchState>(matchState.load()); }
    float getMatchProgress() const noexcept { return matchProgress.load(); }
    /** UI thread: returns the finished result and sets the state back to idle. */
    MatchResult takeMatchResult() noexcept;

    void push(const Sample& s, bool scActive) noexcept;
    void endBlock() noexcept;

    const CurveScope& getCurveScope() const noexcept { return curveScope; }
    const BeatScope& getBeatScope() const noexcept { return beatScope; }
    PhaseStats getPhaseStats() const noexcept;

    /** UI thread: pulls up to maxSamples new samples per signal. Returns the count read. */
    int readSpectrumSamples(float* sc, float* pre, float* post, int maxSamples) noexcept;

private:
    void flushStaging() noexcept;
    void designMatchFilters() noexcept;

    double sampleRate { 48000.0 };
    std::atomic<double> scopeWindowQn { 1.0 };
    double blockScopeWindow { 1.0 };

    CurveScope curveScope;
    BeatScope beatScope;

    // Spectrum feed
    static constexpr int kFifoSize = 1 << 15;
    static constexpr int kStagingSize = 512;
    juce::AbstractFifo fifo { kFifoSize };
    juce::AudioBuffer<float> fifoBuffer { numSpectrumSignals, kFifoSize };
    juce::AudioBuffer<float> staging { numSpectrumSignals, kStagingSize };
    int stagingCount { 0 };

    // Phase / clash statistics
    std::array<dsp::Biquad, 2> lpMatchTrack, lpMatchSc; // 4th-order low-pass at the match frequency
    dsp::Biquad lpMeterTrack, lpMeterSc;
    dsp::HilbertPair hilbert;
    dsp::HilbertPair displayHilbert; // full band, for the curve background
    dsp::LinkwitzRiley chainMono;
    bool chainMonoOn { false };
    float chainMonoHz { 0.0f };
    float matchHz { 120.0f };

    double slowDecay { 0.0 }, fastDecay { 0.0 };
    float kickEnvelope { 0.0f }, kickPeak { 0.0f }, envelopeRelease { 0.0f }, peakRelease { 0.0f };
    double ca { 0.0 }, cb { 0.0 }, c0 { 0.0 }, pTrack { 0.0 }, pSc { 0.0 };
    double sts { 0.0 }, stt { 0.0 }, sss { 0.0 };
    double wtt { 0.0 }, wss { 0.0 }, wg { 0.0 }, w { 0.0 };
    int scPresentHold { 0 };

    // Phase Match session
    std::atomic<int> requestedMatchSamples { 0 };
    std::atomic<int> matchState { 0 };
    std::atomic<float> matchProgress { 0.0f };
    std::atomic<float> resultAngle { 0.0f }, resultBest { 0.0f }, resultOrig { 0.0f };
    int sessionTarget { 0 }, sessionCount { 0 }, sessionElapsed { 0 };
    double sa { 0.0 }, sb { 0.0 }, s0 { 0.0 }, sTrack { 0.0 }, sSc { 0.0 };

    std::atomic<bool> aScPresent { false };
    std::atomic<float> aBestAngle { 0.0f }, aBestCorr { 0.0f }, aOrigCorr { 0.0f }, aCorr { 0.0f },
                       aTrackVsSc { -100.0f }, aOverlap { -100.0f }, aDucked { 0.0f };
};
} // namespace NDuck

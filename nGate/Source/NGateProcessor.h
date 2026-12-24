#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NGate
{
struct MeterSnapshot
{
    float inLDb { -72.0f };
    float inRDb { -72.0f };
    float outLDb { -72.0f };
    float outRDb { -72.0f };
    float grDb { 0.0f };       // Magnitude for MeterBridge (positive = attenuation or boost activity)
    float signedGainDb { 0.0f }; // Signed gain in dB (-80..+18)
    float keyDb { -72.0f };
    int gateState { 0 };       // 0=CLOSED, 1=OPEN, 2=HOLD
    bool scListen { false };
    bool extScActive { false };
    bool delta { false };
};

struct HistoryPoint
{
    float inPeak { 0.0f };
    float outPeak { 0.0f };
    float gainDb { 0.0f };
    float keyDb { -72.0f };
};

class Processor
{
public:
    static constexpr int kHistorySize = 160;

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioProcessorValueTreeState& apvts,
                 const juce::AudioBuffer<float>* sidechainBuffer = nullptr,
                 juce::MidiBuffer* midiMessages = nullptr) noexcept;

    MeterSnapshot getMeterSnapshot() const noexcept;
    std::array<HistoryPoint, kHistorySize> getHistory() const noexcept;

private:
    struct DelayLine
    {
        std::vector<double> buf;
        int mask { 0 };
        int writePos { 0 };

        void allocate(int minSamples)
        {
            int cap = 64;
            while (cap < minSamples + 8)
                cap <<= 1;
            buf.assign(static_cast<size_t>(cap), 0.0);
            mask = cap - 1;
            writePos = 0;
        }

        void clear() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0);
            writePos = 0;
        }

        inline void write(double x) noexcept
        {
            buf[static_cast<size_t>(writePos)] = x;
            writePos = (writePos + 1) & mask;
        }

        inline double readCubic(double delaySamples) const noexcept
        {
            const double d = std::clamp(delaySamples, 0.0, static_cast<double>(mask - 4));
            if (d <= 1.0e-6)
                return buf[static_cast<size_t>((writePos - 1) & mask)];

            const int i0 = static_cast<int>(d);
            const double t = d - static_cast<double>(i0);
            if (i0 == 0)
            {
                // 3-point Lagrange for 0 < d < 1 (no future sample at d = -1)
                const double y0 = buf[static_cast<size_t>((writePos - 1) & mask)];
                const double y1 = buf[static_cast<size_t>((writePos - 2) & mask)];
                const double y2 = buf[static_cast<size_t>((writePos - 3) & mask)];
                return y0 * (0.5 * (t - 1.0) * (t - 2.0))
                     - y1 * (t * (t - 2.0))
                     + y2 * (0.5 * t * (t - 1.0));
            }

            // 4-point Catmull-Rom / cubic Hermite (flat HF response across fractional delays)
            const int pm1 = (writePos - 1 - (i0 - 1)) & mask;
            const int p0  = (writePos - 1 - i0) & mask;
            const int p1  = (writePos - 1 - (i0 + 1)) & mask;
            const int p2  = (writePos - 1 - (i0 + 2)) & mask;

            const double ym1 = buf[static_cast<size_t>(pm1)];
            const double y0  = buf[static_cast<size_t>(p0)];
            const double y1  = buf[static_cast<size_t>(p1)];
            const double y2  = buf[static_cast<size_t>(p2)];

            const double c0 = y0;
            const double c1 = 0.5 * (y1 - ym1);
            const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
            const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
            return ((c3 * t + c2) * t + c1) * t + c0;
        }
    };

    struct AtomicHistoryPoint
    {
        std::atomic<float> inPeak { 0.0f };
        std::atomic<float> outPeak { 0.0f };
        std::atomic<float> gainDb { 0.0f };
        std::atomic<float> keyDb { -72.0f };
    };

    const juce::AudioProcessorValueTreeState* boundApvts { nullptr };
    nbundle::dsp::CachedParam pPower, pMode, pThreshold, pHysteresis, pRange;
    nbundle::dsp::CachedParam pAttack, pHold, pRelease, pLookahead;
    nbundle::dsp::CachedParam pScHpf, pScLpf, pScListen, pExtSc, pDelta;
    nbundle::dsp::CachedParam pDynClose, pMix, pOutput;
    nbundle::dsp::CachedParam pRatio, pKnee, pScSlope, pStereoMode;
    nbundle::dsp::CachedParam pMidiTrigger, pMidiOut, pMidiNote;
    nbundle::dsp::CachedParam pTrigMode, pSplitGate, pSplitFreq;

    double sr { 48000.0 };
    std::array<DelayLine, 2> lookaheadDelay;
    std::array<DelayLine, 2> scListenDelay;
    double smoothedLookaheadSamples { 0.0 };

    // Sidechain 2-pole / 4-pole (12 or 24 dB/oct Butterworth) TPT SVF HPF + LPF per channel
    std::array<nbundle::dsp::TptSvf64, 2> scHpfA;
    std::array<nbundle::dsp::TptSvf64, 2> scHpfB;
    std::array<nbundle::dsp::TptSvf64, 2> scLpfA;
    std::array<nbundle::dsp::TptSvf64, 2> scLpfB;
    double lastScHpfHz { -1.0 };
    double lastScLpfHz { -1.0 };
    int lastScSlope { -1 };
    bool wasHpfActive { false };
    bool wasLpfActive { false };

    // Dynamic closing trapezoidal TPT 1-pole LPF per channel (click-free audio-rate modulation)
    struct TptOnePoleLpf
    {
        double s { 0.0 };
        void reset() noexcept { s = 0.0; }
        inline void snap(double x) noexcept { s = x; }
        inline double process(double x, double g) noexcept
        {
            const double v = (x - s) * (g / (1.0 + g));
            const double y = v + s;
            s = y + v;
            return y;
        }
    };
    std::array<TptOnePoleLpf, 2> dynCloseLpf;

    // 2-Band Split-Band Gate LR4 crossover (TPT SVF-based) + phase-matched dry allpass
    std::array<nbundle::dsp::TptSvf64, 2> splitLpfA;
    std::array<nbundle::dsp::TptSvf64, 2> splitLpfB;
    std::array<nbundle::dsp::TptSvf64, 2> splitHpfA;
    std::array<nbundle::dsp::TptSvf64, 2> splitHpfB;
    std::array<nbundle::dsp::TptSvf64, 2> drySplitAllpass;
    double lastSplitFreqHz { -1.0 };
    bool wasSplitActive { false };
    double smoothedSplitGate { 0.0 };

    // Per-channel Detector & Gate envelope state (supports LINKED, DUAL-MONO, M-S)
    struct GateChannelState
    {
        double detectorEnv { 0.0 };
        double envFast { 0.0 };
        double envSlow { 0.0 };
        double currentGainDb { 0.0 };
        double highGainDb { 0.0 };
        int gateState { 0 }; // 0=CLOSED, 1=OPEN, 2=HOLD
        int holdCounter { 0 };

        void reset() noexcept
        {
            detectorEnv = 0.0;
            envFast = 0.0;
            envSlow = 0.0;
            currentGainDb = 0.0;
            highGainDb = 0.0;
            gateState = 0;
            holdCounter = 0;
        }
    };
    std::array<GateChannelState, 2> gateCh;
    double detAttCoeff { 0.5 };
    double detRelCoeff { 0.01 };
    double transFastCoeff { 0.05 };
    double transSlowCoeff { 0.001 };

    // Per-sample smoothers (bypass, scListen, delta, mix, outGain)
    double bypassBlend { 1.0 };
    double smoothedScListen { 0.0 };
    double smoothedDelta { 0.0 };
    double smoothedMix { 1.0 };
    double smoothedOutGain { 1.0 };
    bool smoothersInitialized { false };

    // MIDI trigger input & note output state
    int midiActiveNoteCount { 0 };
    bool midiOutNoteActive { false };
    int midiOutLastNote { 36 };
    juce::MidiBuffer midiOutScratch;

    // Metering & lock-free history
    float meterInL { 0.0f }, meterInR { 0.0f };
    float meterOutL { 0.0f }, meterOutR { 0.0f };
    int historyHopSamples { 384 };
    int historySampleCounter { 0 };
    float blockInPeak { 0.0f };
    float blockOutPeak { 0.0f };

    std::array<AtomicHistoryPoint, kHistorySize> historyRing {};
    std::atomic<int> historyWriteIdx { 0 };

    std::atomic<float> atomicInLDb { -72.0f };
    std::atomic<float> atomicInRDb { -72.0f };
    std::atomic<float> atomicOutLDb { -72.0f };
    std::atomic<float> atomicOutRDb { -72.0f };
    std::atomic<float> atomicGrDb { 0.0f };
    std::atomic<float> atomicSignedGainDb { 0.0f };
    std::atomic<float> atomicKeyDb { -72.0f };
    std::atomic<int>   atomicGateState { 0 };
    std::atomic<bool>  atomicScListen { false };
    std::atomic<bool>  atomicExtScActive { false };
    std::atomic<bool>  atomicDelta { false };
};
} // namespace NGate

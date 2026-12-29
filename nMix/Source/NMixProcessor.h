#pragma once

#include "Parameters.h"
#include "GenreTargets.h"
#include "MixBusHub.h"
#include "AnalyticalPhaseEngine.h"
#include "NBundleDsp.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace NMix
{
struct LocalMeters
{
    float inDbL { -60.0f }, inDbR { -60.0f };
    float outDbL { -60.0f }, outDbR { -60.0f };
    float grDb { 0.0f };
    float maskingDb { 0.0f };
    float lufsI { -60.0f }, lufsS { -60.0f }, truePeakDb { -60.0f }, corr { 1.0f };
    PhaseTelemetry phase {};
    std::array<float, kSpecBands> specDb {};
    std::array<float, 8> masterMatchGainsDb {};
};

class NMixProcessor
{
public:
    NMixProcessor();
    ~NMixProcessor() = default;

    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;
    void updateLatency(bool globalPhase) noexcept;

    int getLatencySamples() const noexcept { return currentLatencySamples.load(std::memory_order_acquire); }

    void process(juce::AudioBuffer<float>& buffer,
                 juce::AudioPlayHead* playHead,
                 MixBusHub& hub,
                 MixTrackSlot& slot,
                 bool isOffline);

    // Build a TrackControlState snapshot from the current APVTS/cached values
    TrackControlState readTrackStateFromParams() const noexcept;
    void updateSlotMirrors(MixTrackSlot& slot) noexcept;

    LocalMeters getMeters() const;
    void resetMasterLoudness() noexcept;

    // Stage 6 Pro DSP Controls: Analog Console Crosstalk & Master Loudness Target Helper
    void setConsoleCrosstalkAmt(float amt01) noexcept { consoleCrosstalkAmt.store(std::clamp(amt01, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getConsoleCrosstalkAmt() const noexcept { return consoleCrosstalkAmt.load(std::memory_order_relaxed); }
    void setMasterTargetLufs(float lufs) noexcept { masterTargetLufs.store(std::clamp(lufs, -24.0f, -4.0f), std::memory_order_relaxed); }
    float getMasterTargetLufs() const noexcept { return masterTargetLufs.load(std::memory_order_relaxed); }
    float getMasterTargetGainDeltaDb() const noexcept
    {
        const float cur = atomLufsI.load(std::memory_order_relaxed);
        if (cur <= -59.0f) return 0.0f;
        return std::clamp(masterTargetLufs.load(std::memory_order_relaxed) - cur, -18.0f, 18.0f);
    }

private:
    void processChunk(float* left, float* right, int numSamples,
                      double bpm, MixBusHub& hub, MixTrackSlot& slot, bool isOffline);
    void processTrackChunk(float* left, float* right, int numSamples,
                           double bpm, MixBusHub& hub, MixTrackSlot& slot, bool isOffline);
    void processMasterChunk(float* left, float* right, int numSamples,
                            MixBusHub& hub, MixTrackSlot& slot, bool isOffline);

    void analyseInput(float l, float r, MixTrackSlot* track) noexcept;
    void updateSpectrum(float l, float r, MixTrackSlot* track) noexcept;
    static float readHermite(const std::vector<float>& ring, int writePos, double delaySamples) noexcept;

    double sr { 48000.0 };
    int preparedMaxBlock { 512 };
    std::atomic<int> currentLatencySamples { 0 };
    bool firstBlock { true };

    // Cached atomic parameter pointers (ZERO string lookup on audio thread)
    struct ParamCache
    {
        nbundle::dsp::CachedParam power, instanceRole, trackRole, genre, phaseLinearMode, preRingGuard;
        nbundle::dsp::CachedParam pan, depth, gainDb, widthPct, solo, mute;
        nbundle::dsp::CachedParam alignOn, alignDelayMs, alignInvert, alignPhaseDeg, alignPhaseFreq;
        nbundle::dsp::CachedParam eqOn, hpfHz, lpfHz, eqLowFreq, eqLowGain, eqLmfFreq, eqLmfGain, eqLmfQ;
        nbundle::dsp::CachedParam eqHmfFreq, eqHmfGain, eqHmfQ, eqHighFreq, eqHighGain, unmaskAmount, sculptAmount;
        nbundle::dsp::CachedParam compOn, compStyle, compThresh, compRatio, compAttack, compRelease, transientPunch, densityAmount, clipperAmount;
        nbundle::dsp::CachedParam satOn, satModel, satDrive, satTone;
        nbundle::dsp::CachedParam widthOn, monoMakerHz;
        nbundle::dsp::CachedParam spaceOn, reverbSend, reverbDecay, delaySend, delayDiv;
        nbundle::dsp::CachedParam masterTonalAmt, masterGlue, masterColor, masterWidth, masterDrive, masterCeiling;

        void bind(juce::AudioProcessorValueTreeState& state) noexcept;
    } pc;

    // Track DSP state
    std::array<std::vector<float>, 2> alignDelayBuf;
    int alignDelayPos { 0 };
    std::array<nbundle::dsp::TptSvf64, 2> alignAp;

    // 4-band Track EQ + 24 dB/oct HPF + 12 dB/oct LPF
    std::array<nbundle::dsp::TptSvf64, 2> hpfA, hpfB, lpf;
    std::array<nbundle::dsp::TptSvf64, 2> eqLow, eqLmf, eqHmf, eqHigh;

    // 8-band Dynamic Spectral Sculptor (feedforward pre-EQ per-role target shaping!)
    std::array<std::array<nbundle::dsp::TptSvf64, 8>, 2> sculptFilters;
    std::array<double, 8> smoothSculptDb {};
    std::array<float, kSpecBands> trackPreSpecDb {};

    // 8-band Surgical Real-Time Anti-Masking Dynamic EQ filters (Q=1.95 half-octave pockets!)
    std::array<std::array<nbundle::dsp::TptSvf64, 8>, 2> unmaskFilters;
    std::array<float, 8> smoothUnmaskDb {};

    // Comp + Density (Surgical Upward Compression) + Multiband ADAA Soft Clipper + Transient Shaper
    double trFastEnv { 0.0 }, trSlowEnv { 0.0 };
    std::array<nbundle::dsp::TptSvf64, 2> compScHpf;
    double compRmsSq { 0.0 };
    double compEnvFastDb { -60.0 };
    double compEnvSlowDb { -60.0 };
    double compAutoMakeupSm { 1.0 };
    double densityEnvSq { 0.0 };
    double densityGainSm { 1.0 };
    // Multiband 2-way (250 Hz LR4) ADAA Soft Clipper
    std::array<nbundle::dsp::TptSvf64, 2> clipLpA, clipLpB, clipHpA, clipHpB;
    std::array<nbundle::dsp::AdaaTanh, 2> clipLowShaper, clipHiShaper;
    std::array<nbundle::dsp::ThiranHalfSampleDelay, 2> clipDryDelay;

    // 3-Band LR4 Harmonic Exciter (Low < 220 Hz, Mid 220-3.5k, High > 3.5k -> zero mud, zero harsh fizz!)
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> exciterSplit;
    std::array<nbundle::dsp::AdaaTanh, 2> satShaperLow, satShaper, satShaperHigh;
    std::array<nbundle::dsp::ThiranHalfSampleDelay, 2> satDryDelay;
    std::array<nbundle::dsp::TptSvf64, 2> satToneFilter;
    std::array<nbundle::dsp::DcBlocker, 2> satDc;

    // Width + Bass Mono LR4
    std::array<nbundle::dsp::TptSvf64, 2> mmLpA, mmLpB, mmHpA, mmHpB;

    // Space: Psychoacoustic High-Shelf Air + 4-stage Schroeder Diffuser + Modulated Hadamard FDN
    //        + Wet Band-Pass HPF/LPF + Tape-Filtered Sync Delay + Wet Auto-Ducking!
    std::array<nbundle::dsp::TptSvf64, 2> depthAirShelf;
    std::array<std::vector<float>, 2> revPreDelayBuf;
    int revPrePos { 0 };
    std::array<std::vector<float>, 4> diffBufL, diffBufR;
    std::array<int, 4> diffPos {};
    std::array<std::vector<float>, 4> fdnBuf;
    std::array<int, 4> fdnPos {};
    std::array<float, 4> fdnDampState {};
    double revLfoPhaseA { 0.0 }, revLfoPhaseB { 0.0 };
    std::array<nbundle::dsp::TptSvf64, 2> revWetHpf, revWetLpf;
    std::array<nbundle::dsp::TptSvf64, 2> dlyFbHpf, dlyFbLpf;
    double spaceDuckEnv { 0.0 };
    std::array<std::vector<float>, 2> stereoDelayBuf;
    int stereoDelayPos { 0 };

    // Bypass / Global A-B alignment buffer
    std::array<std::vector<float>, 2> bypassDelayBuf;
    int bypassDelayPos { 0 };

    // Smoothers & transparent per-track -0.3 dBFS zero-clip ceiling limiter
    float smPower { 1.0f };
    float smPanL { 0.7071f }, smPanR { 0.7071f };
    float smGainLin { 1.0f };
    float smMuteGain { 1.0f };
    float smPolarity { 1.0f };
    float smAlignDelaySmp { 0.0f };
    float smWidth { 1.0f };
    float smDepth { 0.2f };
    double trackCeilingGain { 1.0 };

    // Master Bus Finishing DSP (Feedforward Pre-EQ Tonal Match + SC-HPF Bus Glue + 2ms Lookahead BS.1770-4 Limiter)
    std::array<std::array<nbundle::dsp::TptSvf64, 8>, 2> masterMatchEq;
    std::array<double, 8> smoothMasterMatchDb {};
    // Pre-EQ Feedforward Master Spectrum Analyzer (prevents feedback oscillation!)
    std::array<float, kSpecBands> masterTarget {}, masterSpread {};
    std::array<float, kSpecBands> masterPreEqSpecDb {};
    std::array<nbundle::dsp::TptSvf64, 2> masterGlueScHpf;
    double masterGlueRmsSq { 0.0 };
    double masterGlueFastDb { -60.0 };
    double masterGlueSlowDb { -60.0 };
    std::array<nbundle::dsp::AdaaTanh, 2> masterSat;
    std::array<nbundle::dsp::DcBlocker, 2> masterSatDc;
    std::array<nbundle::dsp::TptSvf64, 2> masterAirShelf;
    std::array<nbundle::dsp::TptSvf64, 2> masterMonoLpA, masterMonoLpB, masterMonoHpA, masterMonoHpB;
    std::array<nbundle::dsp::TruePeak4xFir, 2> masterTpFir;
    // 2.0 ms smooth Lookahead Limiter ring + dual-stage release envelope
    std::array<std::vector<float>, 2> limLookBuf;
    std::vector<float> limTpBuf;
    int limLookLen { 96 };
    int limLookPos { 0 };
    double masterLimFastGain { 1.0 };
    double masterLimSlowGain { 1.0 };
    double masterLimGain { 1.0 };

    // Master BS.1770-4 Loudness Metering
    std::array<nbundle::dsp::KWeightFilter, 2> kwFilter;
    double lufsShortAcc { 0.0 }, lufsIntAcc { 0.0 };
    int lufsShortCount { 0 };
    uint64_t lufsIntCount { 0 };
    double corrAccLR { 0.0 }, corrAccLL { 0.0 }, corrAccRR { 0.0 };
    std::atomic<bool> resetLoudnessReq { false };

    // Sub-millisecond Analytical Phase Linearizer
    AnalyticalPhaseEngine phaseEngine;

    StereoAnalyser inputAnalyser, outputAnalyser;
    uint64_t scanGeneration {};
    int64_t timelineSample {};
    bool wasMaster {};
    std::array<float, kSpecBands> smoothSpecDb {};

    // Live UI Meters
    std::atomic<float> atomInDbL { -60.0f }, atomInDbR { -60.0f };
    std::atomic<float> atomOutDbL { -60.0f }, atomOutDbR { -60.0f };
    std::atomic<float> atomGrDb { 0.0f };
    std::atomic<float> atomMaskingDb { 0.0f };
    std::atomic<float> atomLufsI { -60.0f }, atomLufsS { -60.0f }, atomTpDb { -60.0f }, atomCorr { 1.0f };
    std::array<std::atomic<float>, kSpecBands> atomSpecDb {};
    std::array<std::atomic<float>, 8> atomMasterMatchDb {};

    // Stage 6 Pro DSP state: Analog Console Crosstalk & Master Target LUFS
    std::atomic<float> consoleCrosstalkAmt { 0.0f };
    std::atomic<float> masterTargetLufs { -14.0f };
    std::array<double, 2> xtalkLpState { 0.0, 0.0 };
};
} // namespace NMix

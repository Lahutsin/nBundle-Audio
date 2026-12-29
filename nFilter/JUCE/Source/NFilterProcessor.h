#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NFilter
{
struct TransportInfo
{
    double bpm         { 120.0 };
    bool   isPlaying   { false };
    bool   hasPpq      { false };
    double ppqPosition { 0.0 };
};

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
    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void process(juce::AudioBuffer<float>& buffer,
                 const juce::AudioBuffer<float>* sidechainBuffer,
                 const juce::MidiBuffer& midiMessages,
                 juce::AudioProcessorValueTreeState& apvts,
                 const TransportInfo& transport);

    int getLatencySamples() const noexcept { return latencySamples; }
    MeterSnapshot getMeterSnapshot() const noexcept;

    // Stage 5 Pro DSP Controls: Audio-Rate Cutoff FM, Step Sequencer Swing, Analog Micro-Drift
    void setAudioRateFmAmt(float amt) noexcept { audioRateFmAmt.store(std::clamp(amt, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getAudioRateFmAmt() const noexcept { return audioRateFmAmt.load(std::memory_order_relaxed); }
    void setStepSwingPct(float pct) noexcept { stepSwingPct.store(std::clamp(pct, -50.0f, 50.0f), std::memory_order_relaxed); }
    float getStepSwingPct() const noexcept { return stepSwingPct.load(std::memory_order_relaxed); }
    void setAnalogDrift(float amt) noexcept { analogDriftAmt.store(std::clamp(amt, 0.0f, 1.0f), std::memory_order_relaxed); }
    float getAnalogDrift() const noexcept { return analogDriftAmt.load(std::memory_order_relaxed); }

    // Evaluates theoretical magnitude response in dB at freqHz for OLED plotting
    static double evaluateResponseDb(int mode,
                                     double freqHz,
                                     double cutoffHz,
                                     double resonancePct,
                                     double sampleRate) noexcept;

    struct FormantParams
    {
        std::array<double, 3> freq {};
        std::array<double, 3> gain {};
        std::array<double, 3> k {};
        double boost { 1.0 };
        double morphPos { 0.0 }; // 0=A, 1=E, 2=I, 3=O, 4=U
    };

    static FormantParams computeFormantParams(double cutoffHz, double res01) noexcept;
    static const char* getVowelLabel(double cutoffHz) noexcept;

private:
    struct SvfStage
    {
        double ic1eq { 0.0 };
        double ic2eq { 0.0 };

        void reset() noexcept { ic1eq = 0.0; ic2eq = 0.0; }

        // Energy-conserving nonlinear TPT SVF (C^1 continuous across resonance, zero click at k < 0.08)
        inline void process(double v0, double g, double k, double driveAmt,
                            double& lpOut, double& bpOut, double& hpOut, double& notchOut) noexcept
        {
            const double a1 = 1.0 / (1.0 + g * (g + k));
            const double a2 = g * a1;
            const double a3 = g * a2;

            const double v3 = v0 - ic2eq;
            double v1 = a1 * ic1eq + a2 * v3;
            double v2 = ic2eq + a2 * ic1eq + a3 * v3;

            // Smooth C^1 ramp when approaching self-oscillation (k < 0.08) or when drive > 0
            const double resU = std::clamp((0.08 - k) / 0.06, 0.0, 1.0);
            const double resSmooth = resU * resU * (3.0 - 2.0 * resU);
            const double drvU = std::clamp(driveAmt * 8.0, 0.0, 1.0);
            const double satBlend = std::max(drvU, resSmooth);

            if (satBlend > 1.0e-6)
            {
                const double drv = 0.45 + drvU * (0.55 + driveAmt * 2.5);
                const double v1Sat = std::tanh(v1 * drv) / drv;
                v1 = v1 + satBlend * (v1Sat - v1);
                // Recompute v2 from saturated v1 to preserve trapezoidal integrator conservation
                v2 = ic2eq + g * v1;
                const double hp = v0 - k * v1 - v2;
                ic1eq = v1 + g * hp;
                ic2eq = v2 + g * v1;
                if (resSmooth > 1.0e-3)
                    ic2eq = std::tanh(ic2eq * 0.25) * 4.0;
                lpOut = v2;
                bpOut = v1;
                hpOut = hp;
                notchOut = v0 - k * v1;
                return;
            }

            ic1eq = 2.0 * v1 - ic1eq;
            ic2eq = 2.0 * v2 - ic2eq;

            lpOut = v2;
            bpOut = v1;
            hpOut = v0 - k * v1 - v2;
            notchOut = v0 - k * v1;
        }
    };

    // Nonlinear 4-Pole Zero-Delay Feedback Transistor Ladder (LP 24dB)
    struct Ladder4Pole
    {
        std::array<double, 4> s { 0.0, 0.0, 0.0, 0.0 };
        double exciteSign { 1.0 };

        void reset() noexcept { s.fill(0.0); }

        inline double process(double x, double g, double res, double driveAmt) noexcept
        {
            const double inv1pg = 1.0 / (1.0 + g);
            const double G = g * inv1pg;
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double G4 = G2 * G2;

            const double S = (G3 * s[0] + G2 * s[1] + G * s[2] + s[3]) * inv1pg;

            // k = 4.0 is exact self-oscillation threshold; up to 4.22 for smooth self-oscillation at 100%
            const double k = res * 4.22;

            // Tiny zero-mean thermal excitation when near/above self-oscillation so silence can oscillate
            exciteSign = -exciteSign;
            const double tinyExcite = (res > 0.94) ? (exciteSign * 1.0e-7) : 0.0;

            // Full passband bass compensation (keeps low end at unity 0 dB as resonance rises)
            const double inComp = x * (1.0 + k * 0.95) + tinyExcite;
            double u = (inComp - k * S) / (1.0 + k * G4);

            // Nonlinear transistor saturation bounds self-oscillation cleanly
            const double satDrive = 1.0 + driveAmt * 1.8;
            u = std::tanh(u * satDrive) / satDrive;

            double stageIn = u;
            for (int i = 0; i < 4; ++i)
            {
                const double v = (stageIn - s[static_cast<size_t>(i)]) * G;
                const double y = v + s[static_cast<size_t>(i)];
                s[static_cast<size_t>(i)] = y + v;
                stageIn = y;
            }
            return stageIn;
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
        std::array<Ladder4Pole, 2> ladder;           // L/R 4-pole ZDF ladder (LP 24dB)
        std::array<SvfStage, 2> stage1;              // L/R primary SVF
        std::array<SvfStage, 2> stage2;              // L/R staggered-Q stage 2 (HP 24dB)
        std::array<CombChannel, 2> comb;             // L/R Hermite cubic comb/formant
        std::array<std::array<SvfStage, 3>, 2> formant; // L/R 3-band parallel ZDF SVF vowel formant bank
        std::array<nbundle::dsp::AdaaTanh, 2> driveSat;
        std::array<nbundle::dsp::AdaaTanh, 2> postDriveSat;
        std::array<nbundle::dsp::AdaaTanh, 2> combSat;

        void prepare(int maxSamples)
        {
            for (int ch = 0; ch < 2; ++ch)
                comb[static_cast<size_t>(ch)].prepare(maxSamples);
        }

        void reset() noexcept
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                ladder[static_cast<size_t>(ch)].reset();
                stage1[static_cast<size_t>(ch)].reset();
                stage2[static_cast<size_t>(ch)].reset();
                comb[static_cast<size_t>(ch)].reset();
                for (int b = 0; b < 3; ++b)
                    formant[static_cast<size_t>(ch)][static_cast<size_t>(b)].reset();
                driveSat[static_cast<size_t>(ch)].reset();
                postDriveSat[static_cast<size_t>(ch)].reset();
                combSat[static_cast<size_t>(ch)].reset();
            }
        }
    };

    double processFilterUnit(FilterUnit& unit,
                             int ch,
                             int mode,
                             int drivePos,
                             double x,
                             double g,
                             double kSvf,
                             double fc,
                             double drive,
                             double res,
                             double maxFreq,
                             double effSr) noexcept;

    double evalLfoWave(int shape, double phase01, double& shHold, double prevPhase01, uint32_t& rng) noexcept;

    void processChunk(juce::AudioBuffer<float>& buffer,
                      int sampleOffset,
                      int numSamples,
                      const juce::AudioBuffer<float>* sidechainBuffer,
                      const juce::MidiBuffer& midiMessages,
                      const TransportInfo& transport,
                      double hostBpm,
                      bool powerOn,
                      int filterMode,
                      int filterRouting,
                      int filterBMode,
                      double tgtBMorph,
                      double tgtCutoff,
                      double tgtRes,
                      double tgtDrive,
                      int drivePos,
                      double tgtSpread,
                      double tgtMix,
                      double tgtOutGain,
                      int lfoShape,
                      bool lfoSync,
                      int lfoSyncDiv,
                      double lfoRateHz,
                      double lfoDepth,
                      double lfoStereo,
                      double envDepth,
                      double atkCoeff,
                      double relCoeff,
                      double stepDepth,
                      bool stepSync,
                      int stepSyncDiv,
                      double stepRateHz,
                      double stepSmoothPct,
                      int stepLen,
                      bool trigReset,
                      double trigThreshLin,
                      bool extSc,
                      double midiTrack,
                      double midiVel,
                      bool midiRetrig,
                      bool midiEnv,
                      const std::array<double, 8>& stepLevels,
                      double& inPeakL,
                      double& inPeakR,
                      double& outPeakL,
                      double& outPeakR,
                      double& lastFcL,
                      double& lastFcR,
                      double& lastFcBL,
                      double& lastFcBR,
                      double& lastLfo,
                      double& lastEnv,
                      double& lastStepV,
                      int& lastStepIdx) noexcept;

    double sr { 48000.0 };
    double srOs { 96000.0 };
    int preparedMaxBlockSize { 512 };
    int latencySamples { 0 };

    // Cached APVTS atomic parameter pointers (zero string lookup on the audio thread)
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    nbundle::dsp::CachedParam pPower, pFilterMode, pFilterRouting, pFilterBMode, pFilterBMorph;
    nbundle::dsp::CachedParam pCutoff, pResonance, pDrive, pDrivePos, pSpread, pMix, pOutput;
    nbundle::dsp::CachedParam pLfoShape, pLfoSync, pLfoRate, pLfoSyncDiv, pLfoDepth, pLfoStereo;
    nbundle::dsp::CachedParam pEnvDepth, pEnvAttack, pEnvRelease;
    nbundle::dsp::CachedParam pStepDepth, pStepSync, pStepRate, pStepSyncDiv, pStepSmooth, pStepLength;
    nbundle::dsp::CachedParam pTrigReset, pTrigThresh, pExtSc, pMidiTrack, pMidiVel, pMidiRetrig, pMidiEnv;
    std::array<nbundle::dsp::CachedParam, 8> pSteps;

    // 2x polyphase half-band IIR oversampler for alias-free drive & nonlinear filter core
    juce::dsp::Oversampling<double> oversampler {
        2, 1, juce::dsp::Oversampling<double>::filterHalfBandPolyphaseIIR, true, false
    };
    juce::AudioBuffer<double> osWorkBuffer;

    // Pre-allocated per-sample modulation buffers (1x rate)
    std::vector<double> modFcL;
    std::vector<double> modFcR;
    std::vector<double> modFcBL;
    std::vector<double> modFcBR;
    std::vector<double> modRes;
    std::vector<double> modDrive;
    std::vector<double> modMix;
    std::vector<double> modOutGain;
    std::vector<double> modPower;

    FilterUnit filterA;
    FilterUnit filterB;

    // Smoothed parameters
    double smCutoff  { 1200.0 };
    double smRes     { 0.25 };
    double smDrive   { 0.12 };
    double smSpread  { 0.0 };
    double smMix     { 1.0 };
    double smOutGain { 1.0 };
    double smStepVal { 0.5 };
    double smBMorph     { 0.0 };
    double smMidiOct    { 0.0 };
    double smMidiVelOct { 0.0 };
    double smPower      { 1.0 };

    // Modulation state
    double lfoPhase      { 0.0 };
    double prevLfoPhaseL { 0.0 };
    double prevLfoPhaseR { 0.0 };
    double shHoldL       { 0.0 };
    double shHoldR       { 0.0 };
    uint32_t rngStateL   { 0x12345678u };
    uint32_t rngStateR   { 0x87654321u };

    double envFollower   { 0.0 };
    double stepPhase     { 0.0 };
    double lfoPpqOffset  { 0.0 };
    double stepPpqOffset { 0.0 };
    bool   wasPlaying    { false };

    // MIDI state
    enum class MidiEnvStage { Idle, Attack, Decay, Release };
    double lastMidiNote { 60.0 };
    double lastMidiVel  { 0.0 };
    bool   hasMidiNote  { false };
    int    midiNotesHeld { 0 };
    MidiEnvStage midiEnvStage { MidiEnvStage::Idle };
    double midiEnvVal   { 0.0 };

    // Transient trigger state
    double trigEnv          { 0.0 };
    bool   trigWasAbove     { false };
    int    trigHoldoff      { 0 };
    int    trigFlashSamples { 0 };

    // Atomics for UI
    std::atomic<float> meterInL         { -90.0f };
    std::atomic<float> meterInR         { -90.0f };
    std::atomic<float> meterOutL        { -90.0f };
    std::atomic<float> meterOutR        { -90.0f };
    std::atomic<float> meterModCutoffL  { 1200.0f };
    std::atomic<float> meterModCutoffR  { 1200.0f };
    std::atomic<float> meterModCutoffBL { 1200.0f };
    std::atomic<float> meterModCutoffBR { 1200.0f };
    std::atomic<float> meterLfo         { 0.0f };
    std::atomic<float> meterEnv         { 0.0f };
    std::atomic<float> meterStepVal     { 0.0f };
    std::atomic<int>   meterStepIdx     { 0 };
    std::atomic<bool>  meterTrigActive  { false };
    std::atomic<bool>  meterPower       { true };

    // Stage 5 Pro DSP controls & state
    std::atomic<float> audioRateFmAmt { 0.0f };
    std::atomic<float> stepSwingPct   { 0.0f };
    std::atomic<float> analogDriftAmt { 0.0f };
    double driftStateL { 0.0 };
    double driftStateR { 0.0 };
    uint32_t driftRngL { 0x51a7f3c9u };
    uint32_t driftRngR { 0x9b3e17d5u };
};
} // namespace NFilter

#pragma once

#include <array>
#include <atomic>
#include <cassert>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include "Parameters.h"
#include "NBundleDsp.h"

namespace NComp
{
class NCompProcessor
{
public:
    static constexpr int kHistorySize = 128;

    void bindParameters(juce::AudioProcessorValueTreeState& state) noexcept;
    void prepare(const juce::dsp::ProcessSpec& spec);
    void reset() noexcept;
    int getLatencySamples() const noexcept { return currentLookaheadSamples + currentOversamplerLatencySamples; }
    void process(juce::AudioBuffer<float>& mainBuffer,
                 const juce::AudioBuffer<float>* sideChainBuffer,
                 juce::AudioProcessorValueTreeState& state,
                 std::atomic<float>& meterL,
                 std::atomic<float>& meterR,
                 std::atomic<float>& transferInputDb,
                 std::atomic<float>& transferOutputDb,
                 std::atomic<float>& transferReductionDb);

    // Additional UI telemetry (lock-free, audio-thread written, UI-thread read)
    float getInputLevelL() const noexcept { return uiInputLevelL.load(std::memory_order_relaxed); }
    float getInputLevelR() const noexcept { return uiInputLevelR.load(std::memory_order_relaxed); }
    float getOutputLevelL() const noexcept { return uiOutputLevelL.load(std::memory_order_relaxed); }
    float getOutputLevelR() const noexcept { return uiOutputLevelR.load(std::memory_order_relaxed); }
    float getGrLevelL() const noexcept { return uiGrLevelL.load(std::memory_order_relaxed); }
    float getGrLevelR() const noexcept { return uiGrLevelR.load(std::memory_order_relaxed); }
    void copyHistory(std::array<float, kHistorySize>& grOut,
                     std::array<float, kHistorySize>& inOut,
                     int& writePosOut) const noexcept;

    // Static curve evaluation helper for UI OLED Transfer Curve display
    static double evaluateStaticReductionDb(double inputDb,
                                            double threshDb,
                                            double ratio,
                                            double kneeDb,
                                            double rangeDb,
                                            int characterMode,
                                            bool tubeMu = false,
                                            double tubeTran = 0.0) noexcept;

private:
    using SmoothedValue = juce::SmoothedValue<double, juce::ValueSmoothingTypes::Linear>;

    static double dbToLin(double db) noexcept;
    static double linToDb(double lin) noexcept;
    static double getParamValue(juce::AudioProcessorValueTreeState& state, const char* id, double fallback = 0.0) noexcept;
    void prepareLookahead(double sr);
    void resetLookahead() noexcept;
    void setActiveLookaheadSamples(int samples) noexcept;
    void rebuildLookaheadWindow(int windowLen) noexcept;
    void processLookaheadGainWindow(double inDbL, double inDbR, double& outDbL, double& outDbR) noexcept;
    void prepareParallelDelay(int maxLatencySamples);
    void setActiveParallelDelaySamples(int latencySamples) noexcept;
    void resetParallelDelay() noexcept;
    void processParallelDelaySample(double inL, double inR, double& outL, double& outR) noexcept;
    void processRawBypassDelaySample(double inL, double inR, double& outL, double& outR) noexcept;
    void ensureScratchCapacity(int numSamples);
    void processChunk(float* outL,
                      float* outR,
                      const float* inLRead,
                      const float* inRRead,
                      const float* scL,
                      const float* scR,
                      int numSamples,
                      bool isMono,
                      std::atomic<float>& meterL,
                      std::atomic<float>& meterR,
                      std::atomic<float>& transferInputDb,
                      std::atomic<float>& transferOutputDb,
                      std::atomic<float>& transferReductionDb);
    void resetParameterSmoothers() noexcept;
    void prepareSidechainListenMonitor(double sr) noexcept;
    void resetSidechainListenMonitor() noexcept;
    double applySidechainListenSafetyGain(double left, double right) noexcept;
    void prepareAutoGainTracking(double sr) noexcept;
    void updateAutoGainTiming(double attackL, double attackR, double releaseL, double releaseR, double mix, bool transparentMode) noexcept;
    void resetAutoGainTracking() noexcept;
    double updateAutoGainCompensation(double referenceL,
                                      double referenceR,
                                      double processedL,
                                      double processedR,
                                      double guideCompensationLin) noexcept;

    class EnvelopeDetector
    {
    public:
        EnvelopeDetector(double ms = 1.0, double sr = 44100.0);
        void setTc(double ms);
        void setSampleRate(double sr);
        double getTc() const noexcept { return ms; }
        double getSampleRate() const noexcept { return sampleRate; }
        void run(double in, double& state) const noexcept;

    private:
        void updateCoef() noexcept;
        struct ParamCache
    {
        nbundle::dsp::CachedParam link, input1, input2, output1, output2;
        nbundle::dsp::CachedParam threshold1, threshold2, ratio1, ratio2;
        nbundle::dsp::CachedParam attack1, attack2, release1, release2;
        nbundle::dsp::CachedParam mix, character, linkAmount;
        nbundle::dsp::CachedParam sidechainHpf, sidechainLpf, sidechainTilt, sidechainFocus, sidechainFocusFreq;
        nbundle::dsp::CachedParam knee, range, drive, lookahead, oversampling;
        nbundle::dsp::CachedParam mslr, sidechain, sidechainListen, power;
        nbundle::dsp::CachedParam autoGain, autoRelease, delta, softClip, meterMode;
    };

    ParamCache paramsCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    int preparedMaxBlockSize { 512 };

    double sampleRate { 44100.0 };
        double ms { 1.0 };
        double coef { 0.0 };
    };

    class KWeightFilter
    {
    public:
        void setSampleRate(double sr) noexcept;
        void reset() noexcept;
        double processSample(double in) noexcept;

    private:
        struct ParamCache
    {
        nbundle::dsp::CachedParam link, input1, input2, output1, output2;
        nbundle::dsp::CachedParam threshold1, threshold2, ratio1, ratio2;
        nbundle::dsp::CachedParam attack1, attack2, release1, release2;
        nbundle::dsp::CachedParam mix, character, linkAmount;
        nbundle::dsp::CachedParam sidechainHpf, sidechainLpf, sidechainTilt, sidechainFocus, sidechainFocusFreq;
        nbundle::dsp::CachedParam knee, range, drive, lookahead, oversampling;
        nbundle::dsp::CachedParam mslr, sidechain, sidechainListen, power;
        nbundle::dsp::CachedParam autoGain, autoRelease, delta, softClip, meterMode;
    };

    ParamCache paramsCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    int preparedMaxBlockSize { 512 };

    double sampleRate { 44100.0 };
        // Stage 1: High-shelf (+4 dB @ 1681 Hz)
        double b0s { 1.0 }, b1s { 0.0 }, b2s { 0.0 }, a1s { 0.0 }, a2s { 0.0 };
        double s1z1 { 0.0 }, s1z2 { 0.0 };
        // Stage 2: High-pass (38 Hz, Butterworth-like)
        double b0h { 1.0 }, b1h { 0.0 }, b2h { 0.0 }, a1h { 0.0 }, a2h { 0.0 };
        double s2z1 { 0.0 }, s2z2 { 0.0 };
    };

    class DetectorEq
    {
    public:
        void setSampleRate(double sr) noexcept;
        void setHighPass(double hz) noexcept;
        void setLowPass(double hz) noexcept;
        void setTilt(double db) noexcept;
        void setFocus(double db) noexcept;
        void setFocusFreq(double hz) noexcept;
        void reset() noexcept;
        double processSample(double in) noexcept;

    private:
        void updateCoefficients() noexcept;

        static constexpr double tiltPivotHz = 1200.0;
        struct ParamCache
    {
        nbundle::dsp::CachedParam link, input1, input2, output1, output2;
        nbundle::dsp::CachedParam threshold1, threshold2, ratio1, ratio2;
        nbundle::dsp::CachedParam attack1, attack2, release1, release2;
        nbundle::dsp::CachedParam mix, character, linkAmount;
        nbundle::dsp::CachedParam sidechainHpf, sidechainLpf, sidechainTilt, sidechainFocus, sidechainFocusFreq;
        nbundle::dsp::CachedParam knee, range, drive, lookahead, oversampling;
        nbundle::dsp::CachedParam mslr, sidechain, sidechainListen, power;
        nbundle::dsp::CachedParam autoGain, autoRelease, delta, softClip, meterMode;
    };

    ParamCache paramsCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    int preparedMaxBlockSize { 512 };

    double sampleRate { 44100.0 };
        double highPassHz { 80.0 };
        double lowPassHz { 20000.0 };
        double tiltDb { 0.0 };
        double focusDb { 0.0 };
        double focusCenterHz { 2500.0 };
        bool hpfBypassed { false };
        bool lpfBypassed { true };
        bool focusBypassed { true };

        // 2nd-order SVF HPF (12 dB/oct Butterworth)
        double hpfG { 0.0 };
        double hpfK { 1.4142135623730951 };
        double hpfA1 { 0.0 }, hpfA2 { 0.0 }, hpfA3 { 0.0 };
        double hpfIc1 { 0.0 }, hpfIc2 { 0.0 };

        // 2nd-order SVF LPF (12 dB/oct Butterworth)
        double lpfG { 0.0 };
        double lpfK { 1.4142135623730951 };
        double lpfA1 { 0.0 }, lpfA2 { 0.0 }, lpfA3 { 0.0 };
        double lpfIc1 { 0.0 }, lpfIc2 { 0.0 };

        // 1st-order Tilt crossover
        double tiltCoef { 0.0 };
        double tiltState { 0.0 };
        double lowBandGain { 1.0 };
        double highBandGain { 1.0 };

        // 2nd-order Bell Focus filter (sweepable 200 Hz - 10 kHz)
        double fB0 { 1.0 }, fB1 { 0.0 }, fB2 { 0.0 }, fA1 { 0.0 }, fA2 { 0.0 };
        double fZ1 { 0.0 }, fZ2 { 0.0 };
    };

    class AttRelEnvelope
    {
    public:
        AttRelEnvelope(double attackMs = 10.0, double releaseMs = 100.0, double sr = 44100.0);
        void setAttack(double ms);
        void setRelease(double ms);
        void setSampleRate(double sr);
        double getAttack() const noexcept { return attack.getTc(); }
        double getRelease() const noexcept { return release.getTc(); }
        void run(double in, double& state) const noexcept;

    private:
        EnvelopeDetector attack;
        EnvelopeDetector release;
    };

    class SimpleComp
    {
    public:
        SimpleComp();
        void setCharacterMode(int modeIndex);
        void setTubeMu(bool enabled, double tranPct = 0.0) noexcept
        {
            if (!enabled) recovery.charge = 0;
            tubeMu = enabled;
            tubeTran = enabled ? tranPct : 0.0;
        }
        int getCharacterMode() const noexcept { return characterMode; }
        void setSampleRate(double sr);
        void setAttack(double ms);
        void setRelease(double ms);
        void setThresh(double db);
        void setRatio(double ratioIn);
        void setKnee(double kneeDbIn);
        void setRange(double rangeDbIn);
        void setDetectorHighPass(double hz);
        void setDetectorLowPass(double hz);
        void setDetectorTilt(double db);
        void setDetectorFocus(double db);
        void setDetectorFocusFreq(double hz);
        void setAutoRelease(bool enabled) noexcept;
        void initRuntime() noexcept;
        double detectKeyLevel(double sideIn, bool allowFeedback) noexcept;
        double applyGainFromKeyLevel(double& in, double keyLin) noexcept;
        double sidechain(double& in, double sideIn, bool allowFeedback);
        double getCurrentGainLin() const noexcept { return gainLin; }

    private:
        void updateTimingCoefficients() noexcept;
        double coefFromMs(double ms) const noexcept;

        static constexpr double dcOffset = 1.0E-25;
        static constexpr double rmsWindowMs = 6.5;
        static constexpr double releaseHoldMinMs = 0.4;
        static constexpr double releaseHoldMaxMs = 5.0;

        double sampleRateHz { 44100.0 };
        double threshDb { 0.0 };
        double ratio { 2.0 };
        double kneeWidthDb { 6.0 };
        double rangeDb { 36.0 };
        double attackMs { 30.0 };
        double releaseMs { 200.0 };
        int characterMode { 0 };

        // Per-topology parameters
        double detectorPeakWeight { 0.25 };
        double detectorRmsWeight { 0.75 };
        double feedbackBlend { 0.0 };       // 0.0 = pure FF, 0.85-0.90 = classic FB
        double holdScale { 0.02 };
        double releaseFastScale { 0.28 };
        double releaseSlowScale { 1.35 };
        double fastRecoveryPortionBase { 0.65 };
        double optoMemoryWeight { 0.0 };    // T4B photo-cell memory strength (OPTO mode)

        EnvelopeDetector rmsAverage { rmsWindowMs, 44100.0 };
        EnvelopeDetector longRmsAverage { 85.0, 44100.0 };
        DetectorEq detectorEq;
        KWeightFilter detectorKWeight;

        double rmsState { dcOffset };
        double longRmsState { dcOffset };
        double peakCatcherKeyLin { dcOffset };
        double previousKeyLin { dcOffset };
        double lfLpfCoef { 0.0 };
        double lfLpfState { 0.0 };
        double lfEnergyState { dcOffset };
        double bbEnergyState { dcOffset };
        double lfEnergySmoothCoef { 0.0 };
        double releaseProgramState { 0.5 };
        double optoMemoryState { 0.0 };
        double optoMemoryAttackCoef { 0.0 };
        double optoMemoryReleaseCoef { 0.0 };

        bool tubeMu = false;
        double tubeTran = 0.0;
        nbundle::tube::Recovery recovery;
        double envDb { 0.0 };
        double levelerEnvDb { 0.0 };
        double peakEnvDb { 0.0 };
        double sCurveStage1Db { 0.0 };
        double sCurveStage2Db { 0.0 };
        double sCurveCoef { 0.0 };
        double gainLin { 1.0 };
        double attackCoef { 0.0 };
        double releaseManualCoef { 0.0 };
        double releaseFastMs { 20.0 };
        double releaseSlowMs { 200.0 };
        bool autoReleaseEnabled { true };
        double antiZipperCoef { 0.0 };
        int releaseHoldSamples { 0 };
        int releaseHoldCounter { 0 };
        int dynamicHoldMaxSamples { 0 };
        bool releasePhasePending { false };
        double releaseBoundaryDb { 0.0 };
        bool usePerceptualKWeight { false };
        bool dualStageLeveler { false };
        double sCurveMs { 0.0 };
    };

    class AnalogStage
    {
    public:
        void setSampleRate(double sr) noexcept;
        void reset() noexcept;
        double processSample(double in, int channel, double amount, int modeIndex) noexcept;

    private:
        static double adaaTanh(double x, double& prevX, double& prevF1) noexcept;
        double processBand(double in, int band, int channel, double amount, int modeIndex) noexcept;

        double oversampledSampleRate { 44100.0 * 2.0 };
        double splitCoef { 1.0 };
        double dcCoef { 0.0001 };
        double toneCoefLow[6] {};
        double toneCoefHigh[6] {};
        double slewCoefLow[6] {};
        double slewCoefHigh[6] {};

        double splitState[2] { 0.0, 0.0 };
        double slewState[2][2] { { 0.0, 0.0 }, { 0.0, 0.0 } };
        double toneState[2][2] { { 0.0, 0.0 }, { 0.0, 0.0 } };
        double dcState[2][2] { { 0.0, 0.0 }, { 0.0, 0.0 } };
        double adaaPrevX[2][2][2] {};
        double adaaPrevF1[2][2][2] {};
    };

    class SoftClipper
    {
    public:
        void reset() noexcept;
        double processSample(double in, int channel) noexcept;

    private:
        static constexpr double ceilingLin = 0.9660508789898134; // -0.3 dBFS
        double prevX[2] { 0.0, 0.0 };
        double prevF1[2] { 0.0, 0.0 };
    };

    class MultiRateOversampler
    {
    public:
        MultiRateOversampler();
        void prepare(int maxBlockSize);
        void reset();
        int getLatencySamples(int modeIndex) const noexcept;
        int getMaxLatencySamples() const noexcept;
        int getOversamplingFactor(int modeIndex) const noexcept;
        void processBlock(double* outputL,
                          double* outputR,
                          const double* inputL,
                          const double* inputR,
                          const double* compGainL,
                          const double* compGainR,
                          const double* driveEnvelope,
                          const double* mixEnvelope,
                          const double* postGainL,
                          const double* postGainR,
                          int numSamples,
                          bool isMono,
                          bool msMode,
                          bool softClipActive,
                          AnalogStage& saturator,
                          nbundle::tube::Stage& tube,
                          SoftClipper& clipper,
                          int characterMode,
                          int osModeIndex);

    private:
        int maxBlockSize { 0 };
        juce::dsp::Oversampling<double> os2x { 2, 1, juce::dsp::Oversampling<double>::filterHalfBandPolyphaseIIR, true, true };
        juce::dsp::Oversampling<double> os4x { 2, 2, juce::dsp::Oversampling<double>::filterHalfBandPolyphaseIIR, true, true };
        juce::dsp::Oversampling<double> os8x { 2, 3, juce::dsp::Oversampling<double>::filterHalfBandPolyphaseIIR, true, true };
    };

    struct ParamCache
    {
        nbundle::dsp::CachedParam link, input1, input2, output1, output2;
        nbundle::dsp::CachedParam threshold1, threshold2, ratio1, ratio2;
        nbundle::dsp::CachedParam attack1, attack2, release1, release2;
        nbundle::dsp::CachedParam mix, character, linkAmount;
        nbundle::dsp::CachedParam sidechainHpf, sidechainLpf, sidechainTilt, sidechainFocus, sidechainFocusFreq;
        nbundle::dsp::CachedParam knee, range, drive, lookahead, oversampling;
        nbundle::dsp::CachedParam mslr, sidechain, sidechainListen, power;
        nbundle::dsp::CachedParam autoGain, autoRelease, delta, softClip, meterMode;
    };

    ParamCache paramsCache;
    const juce::AudioProcessorValueTreeState* boundState { nullptr };
    int preparedMaxBlockSize { 512 };

    double sampleRate { 44100.0 };
    static constexpr double maxLookaheadMs = 5.0;
    static constexpr double automationSmoothingSeconds = 0.012;
    static constexpr double modeCrossfadeSeconds = 0.015;
    static constexpr double stereoLinkPeakBlend = 0.30;
    static constexpr double sidechainListenOutputTrimDb = -6.0;
    static constexpr double sidechainListenHeadroomLin = 0.89;
    static constexpr double sidechainListenAttackMs = 0.12;
    static constexpr double sidechainListenReleaseMs = 45.0;
    static constexpr double autoGainNeutralAttackMs = 24.0;
    static constexpr double autoGainNeutralReleaseMs = 180.0;
    static constexpr double autoGainMinTrackerAttackMs = 8.0;
    static constexpr double autoGainMaxTrackerAttackMs = 180.0;
    static constexpr double autoGainMinTrackerReleaseMs = 55.0;
    static constexpr double autoGainMaxTrackerReleaseMs = 1800.0;
    static constexpr double autoGainMinFollowAttackMs = 12.0;
    static constexpr double autoGainMaxFollowAttackMs = 260.0;
    static constexpr double autoGainMinFollowReleaseMs = 80.0;
    static constexpr double autoGainMaxFollowReleaseMs = 2600.0;
    static constexpr double autoGainMinCompensationDb = -24.0;
    static constexpr double autoGainMaxCompensationDb = 24.0;
    static constexpr double autoGainMinResidualCompensationDb = -6.0;
    static constexpr double autoGainMaxResidualCompensationDb = 6.0;
    static constexpr double autoGainFloorPower = 1.0e-12;
    static constexpr double autoGainSilencePower = 1.0e-10;

    int maxLookaheadSamples { 1 };
    int currentLookaheadSamples { 1 };
    int prevLookaheadSamples { 1 };
    int lookaheadCrossfadeRemaining { 0 };
    int lookaheadCrossfadeTotal { 1 };
    int lookaheadWritePos { 0 };
    std::vector<double> lookaheadL;
    std::vector<double> lookaheadR;
    std::vector<double> laGainHistL;
    std::vector<double> laGainHistR;
    std::vector<double> laWindow;
    int laGainWritePos { 0 };
    int laWindowLen { 1 };

    int maxParallelDelaySamples { 0 };
    int currentOversamplerLatencySamples { 0 };
    int parallelDelayWritePos { 0 };
    int rawBypassDelayWritePos { 0 };
    std::vector<double> parallelDelayL;
    std::vector<double> parallelDelayR;
    std::vector<double> rawBypassDelayL;
    std::vector<double> rawBypassDelayR;

    std::vector<double> delayedBlockL;
    std::vector<double> delayedBlockR;
    std::vector<double> dryBlendBlockL;
    std::vector<double> dryBlendBlockR;
    std::vector<double> alignedDryBlockL;
    std::vector<double> alignedDryBlockR;
    std::vector<double> alignedRawBypassBlockL;
    std::vector<double> alignedRawBypassBlockR;
    std::vector<double> wetInputBlockL;
    std::vector<double> wetInputBlockR;
    std::vector<double> saturatedBlockL;
    std::vector<double> saturatedBlockR;
    std::vector<double> driveAmountBlock;
    std::vector<double> mixBlock;
    std::vector<double> outputGainBlockL;
    std::vector<double> outputGainBlockR;
    std::vector<double> postGainBlockL;
    std::vector<double> postGainBlockR;
    std::vector<double> autoGainBlendBlock;
    std::vector<double> compGainBlockL;
    std::vector<double> compGainBlockR;

    SimpleComp comp1;
    SimpleComp comp2;
    AnalogStage analogStage;
    nbundle::tube::Controls tubeParams;
    nbundle::tube::Stage tubeStage;
    SmoothedValue dynamicsMix;
    SoftClipper softClipper;
    MultiRateOversampler overSampler;
    DetectorEq detectorMonitorL;
    DetectorEq detectorMonitorR;
    KWeightFilter kWeightRefL;
    KWeightFilter kWeightRefR;
    KWeightFilter kWeightProcL;
    KWeightFilter kWeightProcR;

    SmoothedValue inputDbSmoothedL;
    SmoothedValue inputDbSmoothedR;
    SmoothedValue outputDbSmoothedL;
    SmoothedValue outputDbSmoothedR;
    SmoothedValue thresholdDbSmoothedL;
    SmoothedValue thresholdDbSmoothedR;
    SmoothedValue mixSmoothed;
    SmoothedValue autoGainBlendSmoothed;
    SmoothedValue linkAmountSmoothed;
    SmoothedValue bypassBlendSmoothed;
    SmoothedValue deltaBlendSmoothed;
    SmoothedValue driveSmoothed;

    bool parameterSmoothersReady { false };
    bool modeStateInitialised { false };
    bool wasMsMode { false };
    bool wasSidechainListening { false };
    bool wasSoftClipActive { false };
    int activeOsMode { 1 };
    int msCrossfadeSamplesRemaining { 0 };
    int msCrossfadeTotalSamples { 1 };

    double sidechainListenTrimLin { 1.0 };
    double sidechainListenGainLin { 1.0 };
    double sidechainListenAttackCoef { 0.0 };
    double sidechainListenReleaseCoef { 0.0 };

    AttRelEnvelope autoGainReferenceAverage { autoGainNeutralAttackMs, autoGainNeutralReleaseMs, 44100.0 };
    AttRelEnvelope autoGainProcessedAverage { autoGainNeutralAttackMs, autoGainNeutralReleaseMs, 44100.0 };
    double autoGainReferencePowerState { 0.0 };
    double autoGainProcessedPowerState { 0.0 };
    double autoGainCompensationLin { 1.0 };
    double autoGainResidualCompensationLin { 1.0 };
    double autoGainAttackCoef { 0.0 };
    double autoGainReleaseCoef { 0.0 };
    double autoGainMinCompensationLin { 1.0 };
    double autoGainMaxCompensationLin { 1.0 };
    double autoGainMinResidualCompensationLin { 1.0 };
    double autoGainMaxResidualCompensationLin { 1.0 };

    // Sample-rate independent meter ballistics
    double vuAttackCoef { 0.0 };
    double vuReleaseCoef { 0.0 };
    double vuGrStateL { 0.0 };
    double vuGrStateR { 0.0 };
    double vuInStateL { 0.0 };
    double vuInStateR { 0.0 };
    double vuOutStateL { 0.0 };
    double vuOutStateR { 0.0 };

    std::atomic<float> uiInputLevelL { 0.0f };
    std::atomic<float> uiInputLevelR { 0.0f };
    std::atomic<float> uiOutputLevelL { 0.0f };
    std::atomic<float> uiOutputLevelR { 0.0f };
    std::atomic<float> uiGrLevelL { 0.0f };
    std::atomic<float> uiGrLevelR { 0.0f };

    // Lock-free GR & Input history ring buffer for OLED graph (~60 Hz)
    std::array<std::atomic<float>, kHistorySize> historyGrDb {};
    std::array<std::atomic<float>, kHistorySize> historyInDb {};
    std::atomic<int> historyWriteIndex { 0 };
    int historySampleCounter { 0 };
    int historySamplesPerPoint { 735 };
    double historyAccumGrDb { 0.0 };
    double historyAccumInLin { 0.0 };
};
} // namespace NComp

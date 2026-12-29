#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"
#include "Parameters.h"

namespace NTune
{
struct MeterSnapshot
{
    float inLDb { -60.0f };
    float inRDb { -60.0f };
    float outLDb { -60.0f };
    float outRDb { -60.0f };
    float detectedHz { 0.0f };
    float targetHz { 0.0f };
    float detectedMidi { 0.0f };
    float targetMidi { 0.0f };
    float centsError { 0.0f };
    float corrCents { 0.0f };
    float confidence { 0.0f };
    bool voiced { false };
    bool unvoiced { false };
    bool midiActive { false };
    int midiNote { -1 };
    bool liveMode { false };
    int latencySamples { 3072 };
    float cpuLoadPct { 0.0f };
    bool graphModeActive { false };
    int activeGraphBlobIndex { -1 };
};

struct GraphPitchPoint
{
    double timeSec { 0.0 };
    float midi { 0.0f };
    float confidence { 0.0f };
};

struct GraphNoteBlob
{
    double startSec { 0.0 };
    double endSec { 0.0 };
    float detectedMidi { 69.0f };
    float targetMidi { 69.0f };
    float pitchDriftScale { 0.0f };   // 0=flat pitch center, 1=preserve original drift
    float vibratoScale { 1.0f };      // 0=flat, 1=natural vibrato, up to 2=exaggerated
    float formantShiftSt { 0.0f };    // per-note formant shift (-12..+12 st)
    float gainDb { 0.0f };            // per-note amplitude trim (-24..+12 dB)
    bool muted { false };
};

class Processor
{
public:
    static constexpr int kHistorySize = 160;
    static constexpr int kMaxGraphBlobs = 256;
    static constexpr int kMaxCapturePoints = 16384;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept;
    void process(juce::AudioBuffer<float>& buffer,
                 const juce::MidiBuffer& midi,
                 juce::AudioProcessorValueTreeState& apvts,
                 double playheadTimeSec = -1.0);
    void process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts)
    {
        const juce::MidiBuffer emptyMidi;
        process(buffer, emptyMidi, apvts, -1.0);
    }

    int getLatencySamples() const noexcept { return totalLatencySamples; }
    bool detectKeyAndScale(int& outKey, int& outScale) const noexcept;
    void clearKeyHistogram() noexcept;

    // Graph Mode (Melodyne / Auto-Tune Pro Note-Blob Capture, Segmentation, Editing & Playback)
    void setGraphMode(bool enabled) noexcept { graphModeOverride.store(enabled ? 1 : 0, std::memory_order_relaxed); }
    void setGraphCapture(bool enabled) noexcept
    {
        if (enabled && graphCaptureOverride.load(std::memory_order_relaxed) == 0)
            clearGraphCapture();
        graphCaptureOverride.store(enabled ? 1 : 0, std::memory_order_relaxed);
    }
    void clearGraphCapture() noexcept { captureWriteCount.store(0, std::memory_order_release); }
    int  getCapturedPointCount() const noexcept { return std::min(kMaxCapturePoints, captureWriteCount.load(std::memory_order_acquire)); }
    int  segmentCapturedPitchToBlobs(float minNoteSec = 0.055f, float splitSemiThreshold = 0.65f);
    std::vector<GraphNoteBlob> getGraphBlobs() const;
    void setGraphBlobs(const std::vector<GraphNoteBlob>& blobs);
    void clearGraphBlobs();
    bool editGraphBlob(int index,
                       float newTargetMidi,
                       float pitchDriftScale = 0.0f,
                       float vibratoScale = 1.0f,
                       float formantShiftSt = 0.0f,
                       float gainDb = 0.0f,
                       bool muted = false);
    bool splitGraphBlob(int index, double splitTimeSec);
    bool joinGraphBlobs(int indexA, int indexB);

    // 4-Voice Polyphonic Harmony Player (0=Off, 1=Fixed Intervals, 2=Polyphonic MIDI Chord)
    static constexpr int kMaxHarmonyVoices = 4;
    void setHarmonyMode(int mode) noexcept { harmMode.store(std::clamp(mode, 0, 2), std::memory_order_relaxed); }
    int  getHarmonyMode() const noexcept { return harmMode.load(std::memory_order_relaxed); }
    void setHarmonyMix(float mix01) noexcept { harmMix.store(std::clamp(mix01, 0.0f, 1.0f), std::memory_order_relaxed); }
    void setHarmonySpread(float spread01) noexcept { harmSpread.store(std::clamp(spread01, 0.0f, 1.0f), std::memory_order_relaxed); }
    void setHarmonyVoiceInterval(int voiceIdx, float semitones, float gain01 = 0.75f) noexcept
    {
        if (voiceIdx >= 0 && voiceIdx < kMaxHarmonyVoices)
        {
            harmIntervalSt[static_cast<size_t>(voiceIdx)].store(std::clamp(semitones, -12.0f, 12.0f), std::memory_order_relaxed);
            harmVoiceGain[static_cast<size_t>(voiceIdx)].store(std::clamp(gain01, 0.0f, 1.0f), std::memory_order_relaxed);
        }
    }

    // Per-Pitch-Class Microtonal / Just Intonation Fine Cents Offset (-50..+50 ct)
    void setPitchClassFineCents(int pitchClass, float cents) noexcept
    {
        const int pc = ((pitchClass % 12) + 12) % 12;
        pitchClassFineCents[static_cast<size_t>(pc)].store(std::clamp(cents, -50.0f, 50.0f), std::memory_order_relaxed);
    }
    float getPitchClassFineCents(int pitchClass) const noexcept
    {
        const int pc = ((pitchClass % 12) + 12) % 12;
        return pitchClassFineCents[static_cast<size_t>(pc)].load(std::memory_order_relaxed);
    }
    void applyJustIntonationForKey(int rootKey) noexcept;
    void clearPitchClassFineCents() noexcept;

    MeterSnapshot getMeterSnapshot() const noexcept
    {
        MeterSnapshot m;
        m.inLDb          = meterInLDb.load(std::memory_order_relaxed);
        m.inRDb          = meterInRDb.load(std::memory_order_relaxed);
        m.outLDb         = meterOutLDb.load(std::memory_order_relaxed);
        m.outRDb         = meterOutRDb.load(std::memory_order_relaxed);
        m.detectedHz     = meterDetectedHz.load(std::memory_order_relaxed);
        m.targetHz       = meterTargetHz.load(std::memory_order_relaxed);
        m.detectedMidi   = meterDetectedMidi.load(std::memory_order_relaxed);
        m.targetMidi     = meterTargetMidi.load(std::memory_order_relaxed);
        m.centsError     = meterCentsError.load(std::memory_order_relaxed);
        m.corrCents      = meterCorrCents.load(std::memory_order_relaxed);
        m.confidence     = meterConfidence.load(std::memory_order_relaxed);
        m.voiced         = meterVoiced.load(std::memory_order_relaxed);
        m.unvoiced       = meterUnvoiced.load(std::memory_order_relaxed);
        m.midiActive     = meterMidiActive.load(std::memory_order_relaxed);
        m.midiNote       = meterMidiNote.load(std::memory_order_relaxed);
        m.liveMode       = meterLiveMode.load(std::memory_order_relaxed);
        m.latencySamples = meterLatencySamples.load(std::memory_order_relaxed);
        m.graphModeActive = meterGraphModeActive.load(std::memory_order_relaxed);
        m.activeGraphBlobIndex = meterActiveGraphBlob.load(std::memory_order_relaxed);
        return m;
    }

    std::array<float, kHistorySize> getPitchHistory() const noexcept
    {
        std::array<float, kHistorySize> out {};
        const uint32_t wp = historyWritePos.load(std::memory_order_acquire);
        for (int i = 0; i < kHistorySize; ++i)
        {
            const uint32_t idx = (wp + static_cast<uint32_t>(i)) % static_cast<uint32_t>(kHistorySize);
            out[static_cast<size_t>(i)] = pitchHistory[idx].load(std::memory_order_relaxed);
        }
        return out;
    }

    std::array<float, kHistorySize> getTargetHistory() const noexcept
    {
        std::array<float, kHistorySize> out {};
        const uint32_t wp = historyWritePos.load(std::memory_order_acquire);
        for (int i = 0; i < kHistorySize; ++i)
        {
            const uint32_t idx = (wp + static_cast<uint32_t>(i)) % static_cast<uint32_t>(kHistorySize);
            out[static_cast<size_t>(i)] = targetHistory[idx].load(std::memory_order_relaxed);
        }
        return out;
    }

    static double quantizeMidiNote(double midiFloat, int key, int scale, int customMask = 0xFFF) noexcept;
    static uint16_t getActiveNoteMask(int key, int scale, int customMask = 0xFFF) noexcept;
    static double midiToHz(double midi, double refA4 = 440.0) noexcept;
    static double hzToMidi(double hz, double refA4 = 440.0) noexcept;
    static juce::String midiToNoteName(int midiNote) noexcept;

private:
    void runYinDetection();
    void updateLatencyMode(bool wantLiveMode) noexcept;
    void updateVoiceRange(int rangeIdx) noexcept;
    double refineGciOffset(double candidateCenter, double pIn, double maxShift) noexcept;
    float readCubic(int ch, double pos) const noexcept;

    double sr { 48000.0 };

    // Cached atomic parameter pointers (zero string map lookups in processBlock)
    struct CachedParams
    {
        nbundle::dsp::CachedParam power, key, scale, scaleMask, unvoicedBypass, liveMode, voiceRange, midiTarget;
        nbundle::dsp::CachedParam refPitch, retuneSpeed, humanize, vibrato, amount, tolerance, noteTransition;
        nbundle::dsp::CachedParam formant, detune, mix, output;
        nbundle::dsp::CachedParam graphMode, graphCapture, justIntonation;
        nbundle::dsp::CachedParam harmonyMode, harmonyMix, harmonySpread, harmonyVoice1, harmonyVoice2;
    } cachedParams;
    bool paramsBound { false };

    // Sync trackers so APVTS changes drive Harmony/JI without clobbering direct programmatic calls
    int lastApvtsHarmMode { 0 };
    float lastApvtsHarmMix { 0.0f };
    float lastApvtsHarmSpread { 75.0f };
    float lastApvtsHarmV1 { 4.0f };
    float lastApvtsHarmV2 { 7.0f };
    bool lastApvtsJi { false };
    int lastApvtsJiKey { -1 };
    bool lastApvtsGraphCapture { false };

    // Lock-free Double-Buffered Graph Mode Note-Blob Playback + Capture Buffer
    struct GraphBlobSnapshot
    {
        int count { 0 };
        std::array<GraphNoteBlob, kMaxGraphBlobs> blobs {};
    };
    std::array<GraphBlobSnapshot, 2> graphSlots {};
    std::atomic<int> activeGraphSlot { 0 };
    std::atomic<int> graphModeOverride { -1 };    // -1 = follow APVTS, 0/1 = explicit override
    std::atomic<int> graphCaptureOverride { -1 }; // -1 = follow APVTS, 0/1 = explicit override
    mutable juce::SpinLock graphEditLock;
    std::vector<GraphNoteBlob> editableGraphBlobs;
    std::vector<GraphPitchPoint> capturePoints;
    std::atomic<int> captureWriteCount { 0 };
    double smoothedBlobGain { 1.0 };
    void publishGraphBlobsLocked() noexcept;
    int findGraphBlobAtTime(const GraphBlobSnapshot& snap, double timeSec) const noexcept;

    // YIN pitch detector state (2x decimated with anti-aliasing LPF + HPF pre-filter)
    static constexpr int kYinRingSize = 4096;
    static constexpr int kYinRingMask = kYinRingSize - 1;
    std::vector<float> yinInputBuf;
    std::vector<float> yinWorkBuf;
    std::vector<float> yinDiffBuf;
    std::vector<float> yinCmndfBuf;
    nbundle::dsp::Biquad64 yinPreHpf;
    nbundle::dsp::Biquad64 yinPreLpf;
    int yinWritePos { 0 };
    int yinHopSize { 256 };
    int yinHopCounter { 0 };
    int yinWindowSize { 384 };
    int yinMinTau { 20 };
    int yinMaxTau { 480 };
    int activeVoiceRange { -1 };
    int activeYinMinTau { 20 };
    int activeYinMaxTau { 400 };
    double rangeMinHz { 55.0 };
    double rangeMaxHz { 1250.0 };
    double refPitchHz { 440.0 };
    double yinSr { 24000.0 };
    double yinFrameRate { 125.0 };
    double yinHopSec { 0.008 };
    int yinDecimPhase { 0 };

    // Pitch tracking, sustain-aware humanize, 30 ms voicing hangover, octave-jump guard & frame-rate vibrato
    double detectedHz { 0.0 };
    double detectedMidi { 69.0 };
    double slowMidi { 69.0 };
    double targetMidi { 69.0 };
    double correctedMidi { 69.0 };
    double lastQuantizedMidi { 69.0 };
    double slewedQuantizedMidi { 69.0 };
    double lastNoteTarget { 69.0 };
    bool slewInitialized { false };
    double noteSustainSec { 0.0 };
    nbundle::dsp::Biquad64 vibratoBp;
    double vibBandTarget { 0.0 };
    double smoothedVibBand { 0.0 };
    double vibSmoothAlpha { 0.003 };
    double pitchConfidence { 0.0 };
    bool isVoiced { false };
    double voicingHangoverSec { 0.0 };
    double prevYinTau { 0.0 };
    double pendingJumpMidi { 69.0 };
    int octaveJumpConfirmCount { 0 };
    double currentPitchRatio { 1.0 };
    double cachedTargetRatio { 1.0 };
    double cachedRetuneAlpha { 1.0 };
    double lastEffRetuneMs { -1.0 };
    double cachedFormantRatio { 1.0 };
    double cachedFormantSt { 0.0 };
    int controlCounter { 0 };
    double ratioSmoothAlpha { 0.017 };
    double totalSamples { 0.0 };
    double lastEpochSample { 0.0 };
    float gciPolarity { 1.0f };

    // MIDI target (monophonic last-note priority + Pitch Bend & CC1 ModWheel vibrato)
    static constexpr int kMaxHeldNotes = 16;
    std::array<int, kMaxHeldNotes> heldMidiNotes {};
    int heldMidiCount { 0 };
    int activeMidiNote { -1 };
    double midiPitchBendSemis { 0.0 };
    double smoothedMidiPitchBend { 0.0 };
    double midiModWheelNorm { 0.0 };
    double smoothedMidiModWheel { 0.0 };
    double midiVibCos { 1.0 };
    double midiVibSin { 0.0 };

    // Pitch-class histogram for 1-click Auto Key Detect
    std::array<double, 12> pitchClassHist {};
    std::array<std::atomic<float>, 12> pitchClassHistAtomic {};

    // TD-PSOLA ring buffers (stereo-linked) + STUDIO HPR breath residual buffers + dry allpass alignment
    static constexpr int kRingSize = 16384;
    static constexpr int kRingMask = kRingSize - 1;
    static constexpr int kHpHistSize = 2048;
    static constexpr int kHpHistMask = kHpHistSize - 1;
    std::array<std::vector<float>, 2> inRing;
    std::array<std::vector<float>, 2> dryApRing;
    std::array<std::vector<float>, 2> psolaRing;
    std::array<std::vector<float>, 2> resRing;
    std::array<std::vector<float>, 2> outRing;
    std::vector<float> winRing;
    std::vector<float> hpHistRing;
    int hpHistWritePos { 0 };
    std::array<nbundle::dsp::Biquad64, 2> hprLp1;
    std::array<nbundle::dsp::Biquad64, 2> hprLp2;
    std::array<nbundle::dsp::Biquad64, 2> hprHp1;
    std::array<nbundle::dsp::Biquad64, 2> hprHp2;
    double hprGain { 0.0 };
    double hprTargetGain { 0.0 };
    double hprSmoothAlpha { 0.002 };
    double hprLfEnergySum { 0.0 };
    double hprHfEnergySum { 0.0 };
    double hprHfAutoSum { 0.0 };
    int ringWritePos { 0 };
    int inLookback { 2048 };
    int outLookback { 1024 };
    int totalLatencySamples { 3072 };
    bool liveModeActive { false };
    bool latencyModeInitialized { false };
    std::array<std::vector<float>, 2> modeFadeBuf;
    int modeFadeLen { 480 };
    int modeFadeActiveLen { 0 };
    int modeFadePos { 0 };
    double synthCountdown { 0.0 };

    // 4-Voice Polyphonic Harmony TD-PSOLA Engine (zero extra YIN or PDC overhead)
    std::atomic<int>   harmMode { 0 }; // 0=Off, 1=Intervals, 2=PolyMIDI
    std::atomic<float> harmMix { 0.5f };
    std::atomic<float> harmSpread { 0.75f };
    std::array<std::atomic<float>, kMaxHarmonyVoices> harmIntervalSt {};
    std::array<std::atomic<float>, kMaxHarmonyVoices> harmVoiceGain {};
    std::array<std::vector<float>, kMaxHarmonyVoices> harmOutRing;
    std::array<std::vector<float>, kMaxHarmonyVoices> harmWinRing;
    std::array<double, kMaxHarmonyVoices> harmCountdown {};
    std::array<double, kMaxHarmonyVoices> harmRatio {};
    double smoothedHarmMix { 0.0 };

    // Per-Pitch-Class Microtonal / Just Intonation Fine Cents (-50..+50 ct)
    std::array<std::atomic<float>, 12> pitchClassFineCents {};

    // Bypass crossfade & DC blockers
    std::array<nbundle::dsp::DcBlocker, 2> dcBlockers;
    double powerGain { 1.0 };
    double smoothedMix { 1.0 };
    double smoothedOutGain { 1.0 };
    double smoothedFormantSt { 0.0 };

    // Unvoiced / consonant detection & bypass crossfade
    float framePrevMono { 0.0f };
    float frameLpState { 0.0f };
    float frameLpAlpha { 0.2f };
    double frameEnergySum { 0.0 };
    double frameLfEnergySum { 0.0 };
    double frameHfEnergySum { 0.0 };
    int frameZeroCrossings { 0 };
    int frameSampleCount { 0 };
    bool isUnvoiced { false };
    double unvoicedShiftGain { 1.0 };
    double unvoicedAtkAlpha { 0.01 };
    double unvoicedRelAlpha { 0.003 };

    // Metering & history
    float envInL { 0.0f }, envInR { 0.0f }, envOutL { 0.0f }, envOutR { 0.0f };
    int historyHopSamples { 512 };
    int historyHopCounter { 0 };

    std::atomic<float> meterInLDb { -60.0f };
    std::atomic<float> meterInRDb { -60.0f };
    std::atomic<float> meterOutLDb { -60.0f };
    std::atomic<float> meterOutRDb { -60.0f };
    std::atomic<float> meterDetectedHz { 0.0f };
    std::atomic<float> meterTargetHz { 0.0f };
    std::atomic<float> meterDetectedMidi { 0.0f };
    std::atomic<float> meterTargetMidi { 0.0f };
    std::atomic<float> meterCentsError { 0.0f };
    std::atomic<float> meterCorrCents { 0.0f };
    std::atomic<float> meterConfidence { 0.0f };
    std::atomic<bool>  meterVoiced { false };
    std::atomic<bool>  meterUnvoiced { false };
    std::atomic<bool>  meterMidiActive { false };
    std::atomic<int>   meterMidiNote { -1 };
    std::atomic<bool>  meterLiveMode { false };
    std::atomic<int>   meterLatencySamples { 3072 };
    std::atomic<bool>  meterGraphModeActive { false };
    std::atomic<int>   meterActiveGraphBlob { -1 };

    std::array<std::atomic<float>, kHistorySize> pitchHistory {};
    std::array<std::atomic<float>, kHistorySize> targetHistory {};
    std::atomic<uint32_t> historyWritePos { 0 };
};
} // namespace NTune

#pragma once

#include "FactoryPresets.h"
#include "JV1080Effects.h"
#include "JV1080Model.h"
#include "NBundleDsp.h"
#include "SampleBankLoader.h"
#include "WaveRom.h"
#include "XPChipDsp.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

namespace n1080
{

// Authentic JV-1080 7-curve velocity mapper (vel01 in 0..1)
inline float mapJvVelocityCurve(float vel01, int curve1To7) noexcept
{
    const float v = std::clamp(vel01, 0.0f, 1.0f);
    switch (std::clamp(curve1To7, 1, 7))
    {
        case 1: return v;                                                  // Linear
        case 2: return std::pow(v, 0.65f);                                 // Soft convex (easy loud)
        case 3: return std::pow(v, 0.42f);                                 // Very soft convex
        case 4: return v * v;                                              // Hard concave (wide dynamic)
        case 5: return v * v * v;                                          // Very hard concave
        case 6: return 0.5f - 0.5f * std::cos(3.14159265f * v);            // S-curve expressive
        case 7: return std::clamp(0.25f + v * 0.75f, 0.0f, 1.0f);          // Compressed high-floor
        default: return v;
    }
}

// 4-stage JV-1080 Envelope runtime with authentic hardware exponential time table & natural RC curves
class EnvRuntime
{
public:
    enum class Stage { Idle, Attack, Decay1, Decay2, Sustain, Release };

    void trigger(const JVEnvelope& e, double sr, bool bipolar,
                 float timeScale = 1.0f, float releaseScale = 1.0f, float kfScale = 1.0f) noexcept
    {
        bipolar_ = bipolar;
        sr_ = std::max(8000.0, sr);
        auto mapLvl = [&](int v) noexcept -> float {
            return bipolar ? (static_cast<float>(v) / 63.0f) : (static_cast<float>(v) / 127.0f);
        };
        l1_ = mapLvl(e.l1);
        l2_ = mapLvl(e.l2);
        l3_ = mapLvl(e.l3);
        l4_ = bipolar ? mapLvl(e.l4) : 0.0f;

        const float kf = std::clamp(kfScale, 0.25f, 4.0f);
        t1Sec_ = std::max(bipolar ? 0.001f : 0.0018f, jvTimeFromParam(e.t1) * std::clamp(timeScale, 0.1f, 8.0f) * kf);
        t2Sec_ = std::max(0.004f, jvTimeFromParam(e.t2) * kf);
        t3Sec_ = std::max(0.004f, jvTimeFromParam(e.t3) * kf);
        t4Sec_ = std::max(0.004f, jvTimeFromParam(e.t4) * std::clamp(releaseScale, 0.1f, 8.0f) * kf);

        oneShot_ = false;
        value_ = 0.0f;
        stage_ = Stage::Attack;
        setupStep(value_, l1_, t1Sec_, false);
    }

    // Clean one-shot drum envelope: 0.6 ms anti-click attack -> smooth exponential decay to 0
    void triggerOneShot(int decayParam, double sr, float releaseScale = 1.0f) noexcept
    {
        bipolar_ = false;
        oneShot_ = true;
        sr_ = std::max(8000.0, sr);
        l1_ = 1.0f; l2_ = 0.0f; l3_ = 0.0f; l4_ = 0.0f;
        t1Sec_ = 0.0006f;
        t4Sec_ = std::max(0.03f, jvTimeFromParam(decayParam) * std::clamp(releaseScale, 0.2f, 4.0f));
        value_ = 0.0f;
        stage_ = Stage::Attack;
        setupStep(0.0f, 1.0f, t1Sec_, false);
    }

    void release() noexcept
    {
        if (stage_ != Stage::Idle && stage_ != Stage::Release)
        {
            stage_ = Stage::Release;
            setupStep(value_, l4_, t4Sec_, true);
        }
    }

    void kill() noexcept
    {
        stage_ = Stage::Idle;
        value_ = 0.0f;
    }

    inline float next() noexcept
    {
        if (stage_ == Stage::Idle || stage_ == Stage::Sustain)
            return value_;

        if (useExpCurve_)
            value_ += (target_ - value_) * expCoeff_;
        else
            value_ += inc_;

        if (--samplesLeft_ <= 0)
        {
            switch (stage_)
            {
                case Stage::Attack:
                    value_ = l1_;
                    if (oneShot_)
                    {
                        stage_ = Stage::Release;
                        setupStep(value_, 0.0f, t4Sec_, true);
                    }
                    else
                    {
                        stage_ = Stage::Decay1;
                        setupStep(value_, l2_, t2Sec_, true);
                    }
                    break;
                case Stage::Decay1:
                    stage_ = Stage::Decay2;
                    setupStep(value_, l3_, t3Sec_, true);
                    break;
                case Stage::Decay2:
                    if (l3_ <= 0.001f && !bipolar_)
                    {
                        value_ = 0.0f;
                        stage_ = Stage::Idle;
                    }
                    else
                    {
                        stage_ = Stage::Sustain;
                    }
                    break;
                case Stage::Release:
                    value_ = l4_;
                    stage_ = Stage::Idle;
                    break;
                default:
                    break;
            }
        }
        return value_;
    }

    inline bool isActive() const noexcept { return stage_ != Stage::Idle; }
    inline bool isReleasing() const noexcept { return stage_ == Stage::Release; }
    inline float current() const noexcept { return value_; }

private:
    // Authentic Roland JV-1080 128-entry hardware time LUT (0.5 ms .. 18.0 s)
    static inline float jvTimeFromParam(int p) noexcept
    {
        return XPChipLuts::instance().envTimeSec[static_cast<size_t>(std::clamp(p, 0, 127))];
    }

    void setupStep(float from, float to, float sec, bool expCurve) noexcept
    {
        samplesLeft_ = std::max(1, static_cast<int>(sec * sr_));
        target_ = to;
        useExpCurve_ = expCurve && !bipolar_ && (samplesLeft_ > 8);
        if (useExpCurve_)
        {
            // Reach ~99% of target over samplesLeft_ with natural RC exponential decay
            expCoeff_ = 1.0f - std::exp(-4.6f / static_cast<float>(samplesLeft_));
            inc_ = 0.0f;
        }
        else
        {
            inc_ = (to - from) / static_cast<float>(samplesLeft_);
            expCoeff_ = 1.0f;
        }
    }

    double sr_ { 44100.0 };
    bool bipolar_ { false };
    bool oneShot_ { false };
    bool useExpCurve_ { false };
    Stage stage_ { Stage::Idle };
    float value_ { 0.0f };
    float target_ { 0.0f };
    float inc_ { 0.0f };
    float expCoeff_ { 1.0f };
    int samplesLeft_ { 0 };
    float l1_ { 1.0f }, l2_ { 0.8f }, l3_ { 0.6f }, l4_ { 0.0f };
    float t1Sec_ { 0.01f }, t2Sec_ { 0.1f }, t3Sec_ { 0.2f }, t4Sec_ { 0.2f };
};

// JV-1080 LFO runtime (8 waveforms + delay + fade-in)
class LfoRuntime
{
public:
    void trigger(const LfoParams& p, double sr, uint32_t seed) noexcept
    {
        sr_ = std::max(8000.0, sr);
        phase_ = p.keySync ? 0.0 : (static_cast<double>(seed & 0x3FFu) / 1024.0);
        rng_ = seed | 1u;
        shVal_ = 0.0f;
        prevPhase_ = phase_;
        const float delaySec = (p.delay / 127.0f) * (p.delay / 127.0f) * 3.0f;
        const float fadeSec  = (p.fade / 127.0f) * (p.fade / 127.0f) * 3.0f;
        delaySamples_ = static_cast<int>(delaySec * sr_);
        fadeInc_ = fadeSec > 0.002f ? (1.0f / static_cast<float>(fadeSec * sr_)) : 1.0f;
        fadeEnv_ = (fadeSec > 0.002f) ? 0.0f : 1.0f;
    }

    inline float next(const LfoParams& p, float rateMod) noexcept
    {
        if (delaySamples_ > 0)
        {
            --delaySamples_;
            return 0.0f;
        }
        fadeEnv_ = std::min(1.0f, fadeEnv_ + fadeInc_);

        const int rateIdx = std::clamp(static_cast<int>(std::lround(static_cast<float>(p.rate) + rateMod * 40.0f)), 0, 127);
        const double hz = XPChipLuts::instance().lfoRateHz[static_cast<size_t>(rateIdx)];
        prevPhase_ = phase_;
        phase_ += hz / sr_;
        bool wrapped = false;
        if (phase_ >= 1.0)
        {
            phase_ -= 1.0;
            wrapped = true;
        }

        const float ph = static_cast<float>(phase_);
        float y = 0.0f;
        switch (p.wave)
        {
            case LfoWave::Tri: y = (ph < 0.25f) ? (4.0f * ph) : (ph < 0.75f ? (2.0f - 4.0f * ph) : (4.0f * ph - 4.0f)); break;
            case LfoWave::Sin: y = std::sin(static_cast<float>(nbundle::dsp::kTwoPi) * ph); break;
            case LfoWave::Saw: y = 2.0f * ph - 1.0f; break;
            case LfoWave::Sqr: y = ph < 0.5f ? 1.0f : -1.0f; break;
            case LfoWave::Trp: y = std::clamp(2.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi) * ph), -1.0f, 1.0f); break;
            case LfoWave::SH:
                if (wrapped) shVal_ = nextRand();
                y = shVal_;
                break;
            case LfoWave::Rnd:
                if (wrapped) targetRnd_ = nextRand();
                shVal_ += 0.004f * (targetRnd_ - shVal_);
                y = shVal_;
                break;
            case LfoWave::Chs:
            default:
                y = std::sin(static_cast<float>(nbundle::dsp::kTwoPi) * ph) * 0.7f
                  + std::sin(static_cast<float>(nbundle::dsp::kTwoPi) * ph * 2.31f) * 0.3f;
                break;
        }
        return y * fadeEnv_;
    }

private:
    inline float nextRand() noexcept
    {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return static_cast<float>(static_cast<int32_t>(rng_)) * (1.0f / 2147483648.0f);
    }

    double sr_ { 44100.0 };
    double phase_ { 0.0 }, prevPhase_ { 0.0 };
    int delaySamples_ { 0 };
    float fadeEnv_ { 1.0f }, fadeInc_ { 1.0f };
    float shVal_ { 0.0f }, targetRnd_ { 0.0f };
    uint32_t rng_ { 0x9E3779B9u };
};

// Runtime state for a single Tone inside a Voice
struct ToneRuntime
{
    bool active { false };
    double phase { 0.0 };
    bool waveFinished { false };
    int romZoneIdx { -1 };
    std::shared_ptr<const SampleBank> userBank;
    const SampleZone* userZone { nullptr };
    EnvRuntime pitchEnv;
    EnvRuntime tvfEnv;
    EnvRuntime tvaEnv;
    LfoRuntime lfo1;
    LfoRuntime lfo2;
    float prevLfo1RateMod { 0.0f };
    float prevLfo2RateMod { 0.0f };
    FixedPoint24Tvf tvf;
    float velGain { 1.0f };
    float biasGain { 1.0f };
    float tvfVelNorm { 0.5f };
    float randPitchSemi { 0.0f };
    float panNorm { 0.0f }; // -1..+1
    double fxmPhase { 0.0 };
};

// Single polyphonic voice (holds either a 4-Tone Patch with exact 10-Structure routing OR a Rhythm key)
struct SynthVoice
{
    bool active { false };
    bool sustained { false };
    bool isRhythm { false };
    int partIndex { 0 };       // 0..15
    int midiChannel { 0 };     // 0..15
    int midiNote { 60 };
    int velocity { 100 };
    int muteGroup { 0 };
    uint64_t age { 0 };

    float currentNote { 60.0f };
    float targetNote { 60.0f };
    float portaCoeff { 1.0f };
    float analogDrift { 0.0f };
    float lastLevel { 0.0f };

    // Snapshot of the active patch or rhythm key so editing never glitches voices mid-flight
    PatchData patch;
    RhythmKeyParams rhythmKey;

    std::array<ToneRuntime, kNumTones> tones;
};

struct ChannelMidiState
{
    float pitchBend { 0.0f };   // -1..+1
    float modWheel { 0.0f };    // 0..1
    float aftertouch { 0.0f };  // 0..1
    float expression { 1.0f };  // 0..1
    float ccVolume { 1.0f };    // 0..1
    float ccPan { 0.0f };       // -1..+1
    float ccCutoff { 0.0f };    // -1..+1 (CC74)
    float ccReso { 0.0f };      // -1..+1 (CC71)
    float ccRev { -1.0f };      // -1 = use patch/part default
    float ccCho { -1.0f };
    float sysCtrl1 { 0.0f };    // CC16
    bool sustain { false };
    int bankMsb { 0 };
    int bankLsb { 0 };
    float lastNote { 60.0f };
};

// Macro offsets exposed to DAW automation
struct MacroOffsets
{
    float masterVolume { 0.85f };
    float cutoffOffset { 0.0f };   // -64..+64
    float resoOffset { 0.0f };     // -64..+64
    float attackScale { 1.0f };    // 0.2..4.0
    float releaseScale { 1.0f };   // 0.2..4.0
    float efxMixScale { 1.0f };    // 0..1.5
    float chorusScale { 1.0f };    // 0..1.5
    float reverbScale { 1.0f };    // 0..1.5
    float analogFeelAdd { 0.0f };  // 0..64
};

// Complete 64-Voice Super JV-1080 Synthesizer Engine
class JV1080Engine
{
public:
    JV1080Engine()
    {
        for (int i = 0; i < kNumUserPatches; ++i)
            userPatches_[static_cast<size_t>(i)] = FactoryBank::instance().getPatch(BankGroup::PrA, i);
        currentPatch_ = FactoryBank::instance().getPatch(BankGroup::PrA, 0);
        currentPerf_  = FactoryBank::instance().getPerformance(0);
        currentRhythm_ = FactoryBank::instance().getRhythmSet(0);
    }

    void prepare(double sampleRate, int /*maxBlockSize*/)
    {
        hostSr_ = std::max(8000.0, sampleRate);
        chipResampler_.prepare(hostSr_);
        configureClockDomain(system_.vintageDac);
        allNotesOff();
        // Force WaveRom & XPChipLuts initialization off the hot audio loop
        (void) WaveRom::instance();
        (void) XPChipLuts::instance();
    }

    void reset()
    {
        allNotesOff();
        efx_.reset();
        chorus_.reset();
        reverb_.reset();
        chipResampler_.reset();
        stopPreview();
        stopRomPlay();
    }

    // ---- State Accessors ----
    void setPlayMode(PlayMode m)
    {
        if (playMode_ != m)
        {
            allNotesOff();
            playMode_ = m;
        }
    }
    PlayMode getPlayMode() const noexcept { return playMode_; }

    void setPower(bool on)
    {
        powered_ = on;
        if (!on) allNotesOff();
    }
    bool isPowered() const noexcept { return powered_; }

    void setPatch(const PatchData& p) { currentPatch_ = p; }
    PatchData& getCurrentPatch() noexcept { return currentPatch_; }
    const PatchData& getCurrentPatch() const noexcept { return currentPatch_; }

    void setPerformance(const PerformanceData& p) { currentPerf_ = p; }
    PerformanceData& getCurrentPerformance() noexcept { return currentPerf_; }
    const PerformanceData& getCurrentPerformance() const noexcept { return currentPerf_; }

    void setRhythmSet(const RhythmSetData& r) { currentRhythm_ = r; }
    RhythmSetData& getCurrentRhythmSet() noexcept { return currentRhythm_; }
    const RhythmSetData& getCurrentRhythmSet() const noexcept { return currentRhythm_; }

    SystemSettings& getSystem() noexcept { return system_; }
    const SystemSettings& getSystem() const noexcept { return system_; }

    PatchData& getUserPatch(int idx) noexcept { return userPatches_[static_cast<size_t>(std::clamp(idx, 0, kNumUserPatches - 1))]; }
    const PatchData& getUserPatch(int idx) const noexcept { return userPatches_[static_cast<size_t>(std::clamp(idx, 0, kNumUserPatches - 1))]; }

    // User Sample Banks (.sf2 / .wav multi-samples) mounted into PCM (0) and EXP A..D (1..4)
    void mountSampleBank(int slot, std::shared_ptr<const SampleBank> bank)
    {
        const int s = std::clamp(slot, 0, kNumSampleSlots - 1);
        sampleSlots_[static_cast<size_t>(s)] = std::move(bank);
    }

    std::shared_ptr<const SampleBank> getSampleBank(int slot) const noexcept
    {
        return sampleSlots_[static_cast<size_t>(std::clamp(slot, 0, kNumSampleSlots - 1))];
    }

    const PatchData& resolvePatch(BankGroup bank, int num) const noexcept
    {
        if (bank == BankGroup::User)
            return getUserPatch(num);
        return FactoryBank::instance().getPatch(bank, num);
    }

    void setMacros(const MacroOffsets& m) noexcept { macros_ = m; }

    int getActiveVoiceCount() const noexcept { return activeVoiceCount_.load(std::memory_order_relaxed); }
    int getLastMidiNote() const noexcept { return lastMidiNote_.load(std::memory_order_relaxed); }
    bool consumeMidiActivity() noexcept { return midiActivityFlag_.exchange(false, std::memory_order_relaxed); }
    float getPeakL() const noexcept { return peakL_.load(std::memory_order_relaxed); }
    float getPeakR() const noexcept { return peakR_.load(std::memory_order_relaxed); }

    // ---- Preview (VOLUME PUSH: PREVIEW) & ROM PLAY ----
    void triggerPreview()
    {
        previewActive_ = true;
        previewStep_ = 0;
        previewCounter_ = 0;
        stopRomPlay();
    }

    void stopPreview()
    {
        if (previewActive_)
        {
            previewActive_ = false;
            for (int n : previewHeldNotes_)
                if (n >= 0) noteOff(0, n);
            previewHeldNotes_.fill(-1);
        }
    }

    void toggleRomPlay()
    {
        if (romPlayActive_)
            stopRomPlay();
        else
        {
            stopPreview();
            romPlayActive_ = true;
            romPlayStep_ = 0;
            romPlayCounter_ = 0;
        }
    }

    void stopRomPlay()
    {
        if (romPlayActive_)
        {
            romPlayActive_ = false;
            allNotesOff();
        }
    }

    bool isRomPlaying() const noexcept { return romPlayActive_; }
    bool isPreviewing() const noexcept { return previewActive_; }

    // ---- MIDI Handling ----
    void allNotesOff() noexcept
    {
        for (auto& v : voices_)
        {
            v.active = false;
            v.sustained = false;
            for (auto& t : v.tones) t.active = false;
        }
        for (auto& ch : channels_) ch.sustain = false;
        activeVoiceCount_.store(0, std::memory_order_relaxed);
    }

    void noteOn(int channel0, int note, int velocity) noexcept
    {
        if (!powered_) return;
        channel0 = std::clamp(channel0, 0, 15);
        note = std::clamp(note, 0, 127);
        if (velocity <= 0)
        {
            noteOff(channel0, note);
            return;
        }

        midiActivityFlag_.store(true, std::memory_order_relaxed);
        lastMidiNote_.store(note, std::memory_order_relaxed);

        if (playMode_ == PlayMode::Patch)
        {
            if (system_.patchMidiCh > 0 && (channel0 + 1) != system_.patchMidiCh)
                return;
            spawnPatchVoice(currentPatch_, 0, channel0, note, velocity, 1.0f, 0.0f, 0);
        }
        else if (playMode_ == PlayMode::Rhythm)
        {
            spawnRhythmVoice(currentRhythm_, 0, channel0, note, velocity, 1.0f, 0.0f);
        }
        else if (playMode_ == PlayMode::GM)
        {
            if (channel0 == 9) // Ch 10 GM Drums
            {
                spawnRhythmVoice(FactoryBank::instance().getRhythmSet(0), 9, channel0, note, velocity, 1.0f, 0.0f);
            }
            else
            {
                const int pgm = gmPrograms_[static_cast<size_t>(channel0)];
                spawnPatchVoice(FactoryBank::instance().getPatch(BankGroup::GM, pgm), channel0, channel0, note, velocity, 1.0f, 0.0f, 0);
            }
        }
        else // Perform (16-part multitimbral!)
        {
            bool anySolo = false;
            for (const auto& pt : currentPerf_.parts)
                if (pt.soloed) { anySolo = true; break; }

            for (int p = 0; p < kNumParts; ++p)
            {
                const auto& pt = currentPerf_.parts[static_cast<size_t>(p)];
                if (!pt.enabled || pt.muted) continue;
                if (anySolo && !pt.soloed) continue;
                if (pt.midiChannel != channel0) continue;
                if (note < pt.keyLow || note > pt.keyHigh) continue;

                const float pGain = pt.level / 127.0f;
                const float pPan = pt.pan / 64.0f;
                if (pt.isRhythm)
                {
                    spawnRhythmVoice(FactoryBank::instance().getRhythmSet(pt.rhythmSet), p, channel0, note, velocity, pGain, pPan);
                }
                else
                {
                    const auto& patch = resolvePatch(pt.bank, pt.patchNumber);
                    spawnPatchVoice(patch, p, channel0, note, velocity, pGain, pPan, pt.coarseTune);
                }
            }
        }
        channels_[static_cast<size_t>(channel0)].lastNote = static_cast<float>(note);
    }

    void noteOff(int channel0, int note) noexcept
    {
        channel0 = std::clamp(channel0, 0, 15);
        const bool hold = channels_[static_cast<size_t>(channel0)].sustain;
        for (auto& v : voices_)
        {
            if (v.active && v.midiChannel == channel0 && v.midiNote == note)
            {
                if (hold)
                    v.sustained = true;
                else
                    releaseVoice(v);
            }
        }
    }

    void setPitchBend(int channel0, float bendMinus1To1) noexcept
    {
        channels_[static_cast<size_t>(std::clamp(channel0, 0, 15))].pitchBend = std::clamp(bendMinus1To1, -1.0f, 1.0f);
    }

    void setChannelPressure(int channel0, float val01) noexcept
    {
        channels_[static_cast<size_t>(std::clamp(channel0, 0, 15))].aftertouch = std::clamp(val01, 0.0f, 1.0f);
    }

    void setController(int channel0, int cc, int value) noexcept
    {
        auto& ch = channels_[static_cast<size_t>(std::clamp(channel0, 0, 15))];
        const float norm = std::clamp(value, 0, 127) / 127.0f;
        switch (cc)
        {
            case 0:  ch.bankMsb = value; break;
            case 32: ch.bankLsb = value; break;
            case 1:  ch.modWheel = norm; break;
            case 7:  ch.ccVolume = norm; break;
            case 10: ch.ccPan = (value - 64) / 64.0f; break;
            case 11: ch.expression = norm; break;
            case 16: ch.sysCtrl1 = norm; break;
            case 64:
                ch.sustain = (value >= 64);
                if (!ch.sustain)
                {
                    for (auto& v : voices_)
                        if (v.active && v.midiChannel == channel0 && v.sustained)
                        {
                            v.sustained = false;
                            releaseVoice(v);
                        }
                }
                break;
            case 71: ch.ccReso = (norm - 0.5f) * 2.0f; break;
            case 74: ch.ccCutoff = (norm - 0.5f) * 2.0f; break;
            case 91: ch.ccRev = norm; break;
            case 93: ch.ccCho = norm; break;
            case 120:
            case 123:
                allNotesOff();
                break;
            default: break;
        }
    }

    void setProgramChange(int channel0, int program) noexcept
    {
        channel0 = std::clamp(channel0, 0, 15);
        program = std::clamp(program, 0, 127);
        if (playMode_ == PlayMode::GM)
        {
            gmPrograms_[static_cast<size_t>(channel0)] = program;
        }
        else if (playMode_ == PlayMode::Perform)
        {
            currentPerf_.parts[static_cast<size_t>(channel0)].patchNumber = program;
        }
    }

    // ---- Main Audio Render ----
    void renderBlock(float* outL, float* outR, int numSamples) noexcept
    {
        if (!powered_)
        {
            std::fill(outL, outL + numSamples, 0.0f);
            std::fill(outR, outR + numSamples, 0.0f);
            peakL_.store(0.0f, std::memory_order_relaxed);
            peakR_.store(0.0f, std::memory_order_relaxed);
            return;
        }

        // Seamless switch between authentic 32 kHz XP-Silicon clock & native Hi-Res 64-bit host SR
        if (lastClockWasChip_ != system_.vintageDac)
            configureClockDomain(system_.vintageDac);

        const auto& rom = WaveRom::instance();
        const EfxParams& activeEfx = (playMode_ == PlayMode::Perform) ? currentPerf_.efx : currentPatch_.efx;
        const ChorusParams& activeCho = (playMode_ == PlayMode::Perform) ? currentPerf_.chorus : currentPatch_.chorus;
        const ReverbParams& activeRev = (playMode_ == PlayMode::Perform) ? currentPerf_.reverb
                                      : (playMode_ == PlayMode::Rhythm ? currentRhythm_.reverb : currentPatch_.reverb);

        EfxParams scaledEfx = activeEfx;
        scaledEfx.mix = std::clamp(static_cast<int>(activeEfx.mix * macros_.efxMixScale), 0, 127);
        ChorusParams scaledCho = activeCho;
        scaledCho.level = std::clamp(static_cast<int>(activeCho.level * macros_.chorusScale), 0, 127);
        ReverbParams scaledRev = activeRev;
        scaledRev.level = std::clamp(static_cast<int>(activeRev.level * macros_.reverbScale), 0, 127);

        // Proper polyphonic studio headroom: even 24-oscillator fortissimo chords stay cleanly below 0 dBFS!
        const float masterGain = macros_.masterVolume * 0.22f;
        const float tuneRatio = system_.masterTuneHz / 440.0f;

        auto produceOneSample = [&](float& sampleL, float& sampleR) noexcept
        {
            stepInternalSequencers();

            float efxInL = 0.0f, efxInR = 0.0f;
            float dryL = 0.0f, dryR = 0.0f;
            float choSendL = 0.0f, choSendR = 0.0f;
            float revSendL = 0.0f, revSendR = 0.0f;

            for (auto& v : voices_)
            {
                if (!v.active) continue;

                const auto& ch = channels_[static_cast<size_t>(v.midiChannel)];
                const float chGain = ch.ccVolume * ch.expression;

                if (v.isRhythm)
                {
                    auto& tr = v.tones[0];
                    const float env = tr.tvaEnv.next();
                    if (!tr.tvaEnv.isActive() || tr.waveFinished)
                    {
                        v.active = false;
                        continue;
                    }
                    const auto& w = rom.getWave(v.rhythmKey.waveIndex);
                    const double semi = static_cast<double>(v.rhythmKey.coarseTune);
                    const double inc = (w.sampleRate / sr_) * std::pow(2.0, semi / 12.0);
                    float s = rom.readSample(v.rhythmKey.waveIndex, tr.phase, inc, tr.waveFinished);
                    const double fc = cutoffToHz(static_cast<float>(v.rhythmKey.cutoff) + macros_.cutoffOffset);
                    const double reso = std::clamp((v.rhythmKey.resonance + macros_.resoOffset) / 127.0, 0.0, 0.96);
                    s = tr.tvf.process(s, FilterType::Lpf, sr_, fc, reso, system_.vintageDac);
                    s *= env * tr.velGain * (v.rhythmKey.level / 127.0f) * (currentRhythm_.level / 127.0f) * chGain;
                    v.lastLevel = std::abs(s);

                    const float pan = std::clamp(tr.panNorm + ch.ccPan, -1.0f, 1.0f);
                    const float gL = std::cos((pan + 1.0f) * 0.78539816f);
                    const float gR = std::sin((pan + 1.0f) * 0.78539816f);
                    const float l = s * gL, r = s * gR;
                    dryL += l; dryR += r;
                    choSendL += l * (v.rhythmKey.chorusSend / 127.0f);
                    choSendR += r * (v.rhythmKey.chorusSend / 127.0f);
                    revSendL += l * (v.rhythmKey.reverbSend / 127.0f);
                    revSendR += r * (v.rhythmKey.reverbSend / 127.0f);
                    continue;
                }

                // Patch Voice: smooth portamento + 2 Tone Pairs with exact JV-1080 Structures 1..10!
                v.currentNote += (v.targetNote - v.currentNote) * v.portaCoeff;
                const float patchGain = (v.patch.patchLevel / 127.0f) * chGain;
                const float patchPan  = (v.patch.patchPan / 64.0f) + ch.ccPan;

                bool anyToneAlive = false;
                float voiceLevel = 0.0f;

                for (int pair = 0; pair < 2; ++pair)
                {
                    const int iA = pair * 2;
                    const int iB = pair * 2 + 1;
                    auto& tA = v.tones[static_cast<size_t>(iA)];
                    auto& tB = v.tones[static_cast<size_t>(iB)];
                    if (!tA.active && !tB.active) continue;

                    const int structure = (pair == 0) ? v.patch.structure12 : v.patch.structure34;
                    const int booster   = (pair == 0) ? v.patch.booster12   : v.patch.booster34;
                    const float boostGain = std::pow(2.0f, static_cast<float>(std::clamp(booster, 0, 3)));

                    float pL = 0.0f, pR = 0.0f;
                    float pChoL = 0.0f, pChoR = 0.0f, pRevL = 0.0f, pRevR = 0.0f;
                    bool toEfx = true;

                    processTonePair(v, iA, iB, structure, boostGain, ch, tuneRatio, rom,
                                    pL, pR, pChoL, pChoR, pRevL, pRevR, toEfx, anyToneAlive);

                    pL *= patchGain; pR *= patchGain;
                    voiceLevel = std::max(voiceLevel, std::max(std::abs(pL), std::abs(pR)));

                    if (std::abs(patchPan) > 0.01f)
                    {
                        const float p = std::clamp(patchPan, -1.0f, 1.0f);
                        pL *= std::min(1.0f, 1.0f - p);
                        pR *= std::min(1.0f, 1.0f + p);
                    }

                    if (toEfx && system_.efxSwitch)
                    {
                        efxInL += pL; efxInR += pR;
                    }
                    else
                    {
                        dryL += pL; dryR += pR;
                    }
                    choSendL += pChoL * patchGain; choSendR += pChoR * patchGain;
                    revSendL += pRevL * patchGain; revSendR += pRevR * patchGain;
                }

                v.lastLevel = voiceLevel;
                if (!anyToneAlive)
                    v.active = false;
            }

            // 1. Insert EFX
            float efxOutL = efxInL, efxOutR = efxInR;
            if (system_.efxSwitch)
                efx_.processSample(efxInL, efxInR, scaledEfx, efxOutL, efxOutR);

            choSendL += efxOutL * (scaledEfx.chorusSend / 127.0f);
            choSendR += efxOutR * (scaledEfx.chorusSend / 127.0f);
            revSendL += efxOutL * (scaledEfx.reverbSend / 127.0f);
            revSendR += efxOutR * (scaledEfx.reverbSend / 127.0f);

            // 2. System Chorus
            float choOutL = 0.0f, choOutR = 0.0f;
            if (system_.chorusSwitch)
            {
                chorus_.processSample(choSendL, choSendR, scaledCho, choOutL, choOutR);
                if (scaledCho.output >= 1)
                {
                    revSendL += choOutL * 0.45f;
                    revSendR += choOutR * 0.45f;
                }
                if (scaledCho.output == 1)
                {
                    choOutL = 0.0f;
                    choOutR = 0.0f;
                }
            }

            // 3. System Reverb
            float revOutL = 0.0f, revOutR = 0.0f;
            if (system_.reverbSwitch)
                reverb_.processSample(revSendL, revSendR, scaledRev, revOutL, revOutR);

            float sumL = (dryL + efxOutL + choOutL + revOutL) * masterGain;
            float sumR = (dryR + efxOutR + choOutR + revOutR) * masterGain;

            if (!std::isfinite(sumL)) sumL = 0.0f;
            if (!std::isfinite(sumR)) sumR = 0.0f;
            // Transparent soft-knee studio bus ceiling: 100% linear below 0.85 (-1.4 dBFS), smooth catch above!
            auto softKneeLimit = [](float x) noexcept -> float {
                const float ax = std::abs(x);
                if (ax <= 0.85f) return x;
                const float excess = ax - 0.85f;
                const float limited = 0.85f + 0.13f * std::tanh(excess / 0.13f);
                return x >= 0.0f ? limited : -limited;
            };
            sampleL = softKneeLimit(sumL);
            sampleR = softKneeLimit(sumR);
        };

        if (system_.vintageDac)
        {
            // Authentic 32.0 kHz internal XP-Silicon clock + 18-bit DAC + analog reconstruction!
            chipResampler_.render(outL, outR, numSamples, produceOneSample);
        }
        else
        {
            for (int n = 0; n < numSamples; ++n)
                produceOneSample(outL[n], outR[n]);
        }

        float blockPeakL = 0.0f, blockPeakR = 0.0f;
        for (int n = 0; n < numSamples; ++n)
        {
            blockPeakL = std::max(blockPeakL, std::abs(outL[n]));
            blockPeakR = std::max(blockPeakR, std::abs(outR[n]));
        }

        int activeCnt = 0;
        for (const auto& v : voices_) if (v.active) ++activeCnt;
        activeVoiceCount_.store(activeCnt, std::memory_order_relaxed);
        peakL_.store(blockPeakL, std::memory_order_relaxed);
        peakR_.store(blockPeakR, std::memory_order_relaxed);
    }

private:
    double hostSr_ { 44100.0 };
    double sr_ { 32000.0 };
    bool lastClockWasChip_ { true };
    bool powered_ { true };

    void configureClockDomain(bool useChip32k)
    {
        lastClockWasChip_ = useChip32k;
        sr_ = useChip32k ? XPChipLuts::kChipSampleRate : hostSr_;
        efx_.prepare(sr_);
        chorus_.prepare(sr_);
        reverb_.prepare(sr_);
        chipResampler_.reset();
    }
    PlayMode playMode_ { PlayMode::Patch };
    PatchData currentPatch_;
    PerformanceData currentPerf_;
    RhythmSetData currentRhythm_;
    SystemSettings system_;
    std::array<PatchData, kNumUserPatches> userPatches_;
    std::array<std::shared_ptr<const SampleBank>, kNumSampleSlots> sampleSlots_;
    std::array<int, kNumParts> gmPrograms_ { 0, 4, 33, 48, 52, 61, 80, 88, 16, 0, 24, 56, 73, 11, 29, 89 };
    std::array<ChannelMidiState, kNumParts> channels_;
    std::array<SynthVoice, kMaxVoices> voices_;
    MacroOffsets macros_;

    EfxProcessor efx_;
    SystemChorus chorus_;
    SystemReverb reverb_;
    ChipClockResampler32k chipResampler_;

    uint64_t voiceAgeCounter_ { 1 };
    uint32_t rngState_ { 0x51A01080u };
    int altPanToggle_ { 1 };

    // Preview & ROM Play internal sequencer
    bool previewActive_ { false };
    int previewStep_ { 0 };
    int previewCounter_ { 0 };
    std::array<int, 4> previewHeldNotes_ { -1, -1, -1, -1 };

    bool romPlayActive_ { false };
    int romPlayStep_ { 0 };
    int romPlayCounter_ { 0 };

    std::atomic<int> activeVoiceCount_ { 0 };
    std::atomic<int> lastMidiNote_ { 60 };
    std::atomic<bool> midiActivityFlag_ { false };
    std::atomic<float> peakL_ { 0.0f }, peakR_ { 0.0f };

    inline float nextRandBi() noexcept
    {
        rngState_ ^= rngState_ << 13;
        rngState_ ^= rngState_ >> 17;
        rngState_ ^= rngState_ << 5;
        return static_cast<float>(static_cast<int32_t>(rngState_)) * (1.0f / 2147483648.0f);
    }

    static inline double cutoffToHz(float cutoff0To127) noexcept
    {
        const float c = std::clamp(cutoff0To127, 0.0f, 127.0f);
        const int i0 = static_cast<int>(c);
        const int i1 = std::min(127, i0 + 1);
        const float frac = c - static_cast<float>(i0);
        const auto& lut = XPChipLuts::instance().tvfCutoffHz;
        return lut[static_cast<size_t>(i0)] + frac * (lut[static_cast<size_t>(i1)] - lut[static_cast<size_t>(i0)]);
    }

    static inline float softBoost(float x, float boostGain) noexcept
    {
        if (boostGain <= 1.01f) return x;
        return std::tanh(x * boostGain) * (1.0f / std::sqrt(boostGain * 0.65f));
    }

    SynthVoice* allocateVoice(int partIdx, int midiCh, int note, bool monoMode) noexcept
    {
        if (monoMode)
        {
            for (auto& v : voices_)
                if (v.active && !v.isRhythm && v.partIndex == partIdx && v.midiChannel == midiCh)
                    return &v;
        }
        // 1. Free slot
        for (auto& v : voices_)
            if (!v.active) return &v;
        // 2. Oldest releasing voice
        SynthVoice* victim = nullptr;
        for (auto& v : voices_)
        {
            bool rel = v.isRhythm ? v.tones[0].tvaEnv.isReleasing()
                                  : (!v.tones[0].active || v.tones[0].tvaEnv.isReleasing());
            if (rel && (victim == nullptr || v.age < victim->age))
                victim = &v;
        }
        if (victim != nullptr) return victim;
        // 3. Quietest oldest voice
        victim = &voices_[0];
        for (auto& v : voices_)
            if (v.lastLevel < victim->lastLevel * 0.75f || (v.lastLevel <= victim->lastLevel && v.age < victim->age))
                victim = &v;
        return victim;
    }

    void releaseVoice(SynthVoice& v) noexcept
    {
        for (auto& t : v.tones)
        {
            if (t.active)
            {
                t.pitchEnv.release();
                t.tvfEnv.release();
                t.tvaEnv.release();
            }
        }
    }

    void spawnPatchVoice(const PatchData& patch, int partIdx, int channel0, int note, int vel,
                         float partGain, float partPan, int partCoarse) noexcept
    {
        auto* v = allocateVoice(partIdx, channel0, note, patch.monoMode);
        if (v == nullptr) return;

        const bool wasActiveMono = (patch.monoMode && v->active);
        const float startNote = (patch.portaOn && (wasActiveMono || !patch.legato))
                                ? channels_[static_cast<size_t>(channel0)].lastNote
                                : static_cast<float>(note);

        v->active = true;
        v->sustained = false;
        v->isRhythm = false;
        v->partIndex = partIdx;
        v->midiChannel = channel0;
        v->midiNote = note;
        v->velocity = vel;
        v->muteGroup = 0;
        v->age = ++voiceAgeCounter_;
        v->patch = patch;
        v->patch.patchLevel = std::clamp(static_cast<int>(patch.patchLevel * partGain), 0, 127);
        v->patch.patchPan   = std::clamp(patch.patchPan + static_cast<int>(partPan * 64.0f), -64, 63);
        v->targetNote = static_cast<float>(note + system_.keyShift + partCoarse + patch.octaveShift * 12);
        v->currentNote = patch.portaOn ? (startNote + static_cast<float>(system_.keyShift + partCoarse + patch.octaveShift * 12))
                                       : v->targetNote;
        const float portaSec = patch.portaOn ? (0.005f + std::pow(patch.portaTime / 127.0f, 2.0f) * 1.4f) : 0.0f;
        v->portaCoeff = portaSec > 0.001f ? (1.0f - std::exp(-1.0f / static_cast<float>(portaSec * sr_))) : 1.0f;
        const float af = std::clamp(static_cast<float>(patch.analogFeel) + macros_.analogFeelAdd, 0.0f, 127.0f);
        v->analogDrift = nextRandBi() * (af / 127.0f) * 0.22f; // subtle organic detune

        altPanToggle_ = -altPanToggle_;
        const float velNorm = std::clamp(vel / 127.0f, 0.01f, 1.0f);

        bool anyEnabled = false;
        for (int t = 0; t < kNumTones; ++t)
        {
            const auto& tp = patch.tones[static_cast<size_t>(t)];
            auto& tr = v->tones[static_cast<size_t>(t)];
            if (!tp.enabled || note < tp.keyLow || note > tp.keyHigh || vel < tp.velLow || vel > tp.velHigh)
            {
                tr.active = false;
                continue;
            }
            anyEnabled = true;
            tr.active = true;
            if (!wasActiveMono || !patch.legato)
            {
                tr.phase = 0.0;
                tr.waveFinished = false;
                tr.prevLfo1RateMod = 0.0f;
                tr.prevLfo2RateMod = 0.0f;
                tr.romZoneIdx = WaveRom::instance().selectZone(tp.waveIndex, note);
                tr.userBank.reset();
                tr.userZone = nullptr;
                if (tp.userSampleSlot >= 0 && tp.userSampleSlot < kNumSampleSlots)
                {
                    auto b = sampleSlots_[static_cast<size_t>(tp.userSampleSlot)];
                    if (b && !b->programs.empty())
                    {
                        const int pi = std::clamp(tp.userSampleProgram, 0, static_cast<int>(b->programs.size()) - 1);
                        tr.userZone = b->programs[static_cast<size_t>(pi)].findZone(note, vel);
                        if (tr.userZone != nullptr)
                            tr.userBank = std::move(b);
                    }
                }
                tr.tvf.reset();
                const float tvfKf = std::pow(2.0f, -((note - 60) / 36.0f) * (tp.tvfEnvTimeKf / 100.0f));
                const float tvaKf = std::pow(2.0f, -((note - 60) / 36.0f) * (tp.tvaEnvTimeKf / 100.0f));
                tr.pitchEnv.trigger(tp.pitchEnv, sr_, true, 1.0f, 1.0f, 1.0f);
                tr.tvfEnv.trigger(tp.tvfEnv, sr_, false, macros_.attackScale, macros_.releaseScale, tvfKf);
                tr.tvaEnv.trigger(tp.tvaEnv, sr_, false, macros_.attackScale, macros_.releaseScale, tvaKf);
                tr.lfo1.trigger(tp.lfo1, sr_, rngState_ + static_cast<uint32_t>(t * 97));
                tr.lfo2.trigger(tp.lfo2, sr_, rngState_ + static_cast<uint32_t>(t * 193));
            }
            const float tvaVelCurved = mapJvVelocityCurve(velNorm, tp.tvaVelCurve);
            const float tvfVelCurved = mapJvVelocityCurve(velNorm, tp.tvfVelCurve);
            tr.tvfVelNorm = tvfVelCurved;
            const float sens = tp.tvaVelSens / 63.0f;
            tr.velGain = std::clamp(1.0f - sens * (1.0f - tvaVelCurved), 0.10f, 1.45f);
            // Authentic TVA Bias Point / Bias Level keyboard scaling
            const float biasOct = (note - tp.tvaBiasPoint) / 12.0f;
            const float biasDb  = biasOct * (tp.tvaBiasLevel / 100.0f) * 3.0f;
            tr.biasGain = std::clamp(std::pow(10.0f, biasDb * 0.05f), 0.15f, 2.0f);
            tr.randPitchSemi = nextRandBi() * (tp.randomPitch / 100.0f);
            const float rndPan = nextRandBi() * (tp.randomPan / 64.0f);
            const float altP   = altPanToggle_ * (tp.altPan / 64.0f);
            tr.panNorm = std::clamp((tp.pan / 64.0f) + rndPan + altP, -1.0f, 1.0f);
            tr.fxmPhase = 0.0;
        }
        if (!anyEnabled) v->active = false;
    }

    void spawnRhythmVoice(const RhythmSetData& set, int partIdx, int channel0, int note, int vel,
                          float partGain, float partPan) noexcept
    {
        const int keyIdx = std::clamp(note - kRhythmBaseNote, 0, kNumRhythmKeys - 1);
        const auto& kp = set.keys[static_cast<size_t>(keyIdx)];

        // Choke same mute group (e.g., Closed Hi-Hat chokes Open Hi-Hat!)
        if (kp.muteGroup > 0)
        {
            for (auto& ov : voices_)
                if (ov.active && ov.isRhythm && ov.partIndex == partIdx && ov.muteGroup == kp.muteGroup)
                    ov.active = false;
        }

        auto* v = allocateVoice(partIdx, channel0, note, false);
        if (v == nullptr) return;
        v->active = true;
        v->sustained = false;
        v->isRhythm = true;
        v->partIndex = partIdx;
        v->midiChannel = channel0;
        v->midiNote = note;
        v->velocity = vel;
        v->muteGroup = kp.muteGroup;
        v->age = ++voiceAgeCounter_;
        v->rhythmKey = kp;
        v->rhythmKey.level = std::clamp(static_cast<int>(kp.level * partGain), 0, 127);

        auto& tr = v->tones[0];
        tr.active = true;
        tr.phase = 0.0;
        tr.waveFinished = false;
        tr.tvf.reset();
        tr.velGain = std::clamp(vel / 127.0f, 0.1f, 1.0f);
        tr.panNorm = std::clamp((kp.pan / 64.0f) + partPan, -1.0f, 1.0f);
        tr.tvaEnv.triggerOneShot(kp.decay, sr_, macros_.releaseScale);
    }

    // Evaluates a single Tone's Wave Generator + FXM + Mod Matrix + LFOs
    inline void evalToneCore(SynthVoice& v, int toneIdx, const ChannelMidiState& ch, float tuneRatio,
                             const WaveRom& rom, float& wgOut, double& cutoffHz, double& reso01,
                             float& ampGain, float& panNorm, bool& alive) noexcept
    {
        auto& tr = v.tones[static_cast<size_t>(toneIdx)];
        const auto& tp = v.patch.tones[static_cast<size_t>(toneIdx)];
        if (!tr.active)
        {
            wgOut = 0.0f;
            ampGain = 0.0f;
            return;
        }

        const float tvaEnv = tr.tvaEnv.next();
        if (!tr.tvaEnv.isActive() || tr.waveFinished)
        {
            tr.active = false;
            wgOut = 0.0f;
            ampGain = 0.0f;
            return;
        }
        alive = true;

        const float pEnv = tr.pitchEnv.next();
        const float fEnv = tr.tvfEnv.next();

        // Per-Tone 4-Slot Matrix Control (authentic JV-1080!) + working LFO1/LFO2 rate feedback
        float modPitch = 0.0f, modCut = 0.0f, modReso = 0.0f, modLvl = 0.0f, modPan = 0.0f;
        float modLfo1R = 0.0f, modLfo2R = 0.0f, modFxm = 0.0f;

        const float lfo1 = tr.lfo1.next(tp.lfo1, tr.prevLfo1RateMod);
        const float lfo2 = tr.lfo2.next(tp.lfo2, tr.prevLfo2RateMod);

        for (const auto& slot : tp.ctrl)
        {
            if (slot.src == ModSource::Off || slot.dest == ModDest::Off || slot.depth == 0)
                continue;
            float srcVal = 0.0f;
            switch (slot.src)
            {
                case ModSource::ModWheel:   srcVal = ch.modWheel; break;
                case ModSource::PitchBend:  srcVal = ch.pitchBend; break;
                case ModSource::Aftertouch: srcVal = ch.aftertouch; break;
                case ModSource::Velocity:   srcVal = (v.velocity / 127.0f) - 0.5f; break;
                case ModSource::KeyFollow:  srcVal = (v.midiNote - 60) / 60.0f; break;
                case ModSource::Lfo1:       srcVal = lfo1; break;
                case ModSource::Lfo2:       srcVal = lfo2; break;
                case ModSource::SysCtrl1:   srcVal = ch.sysCtrl1; break;
                default: break;
            }
            const float amt = srcVal * (slot.depth / 63.0f);
            switch (slot.dest)
            {
                case ModDest::Pitch:    modPitch += amt * 2.0f; break;
                case ModDest::Cutoff:   modCut   += amt * 48.0f; break;
                case ModDest::Reso:     modReso  += amt * 36.0f; break;
                case ModDest::Level:    modLvl   += amt * 0.5f; break;
                case ModDest::Pan:      modPan   += amt * 0.8f; break;
                case ModDest::Lfo1Rate: modLfo1R += amt; break;
                case ModDest::Lfo2Rate: modLfo2R += amt; break;
                case ModDest::FxmDepth: modFxm   += amt * 12.0f; break;
                default: break;
            }
        }
        tr.prevLfo1RateMod = modLfo1R;
        tr.prevLfo2RateMod = modLfo2R;

        // Pitch calculation
        const float bendSemi = (ch.pitchBend >= 0.0f) ? (ch.pitchBend * v.patch.bendUp)
                                                      : (ch.pitchBend * v.patch.bendDown);
        const float lfoPitch = (lfo1 * tp.lfo1.pitchDepth + lfo2 * tp.lfo2.pitchDepth) * (1.0f / 32.0f);
        const float kfNote = 60.0f + (v.currentNote - 60.0f) * (tp.pitchKeyFollow * 0.01f);
        const float totalSemi = (kfNote - 60.0f) + tp.coarseTune + (tp.fineTune * 0.01f)
                              + tr.randPitchSemi + v.analogDrift + bendSemi
                              + pEnv * static_cast<float>(tp.pitchEnvDepth) + lfoPitch + modPitch;

        float wg = 0.0f;
        if (tr.userZone != nullptr)
        {
            // Play real loaded SF2 / WAV multi-sample zone through the full JV-1080 DSP chain!
            const double zoneSemi = totalSemi + (60.0 - static_cast<double>(tr.userZone->rootNote))
                                  + static_cast<double>(tr.userZone->coarseTune)
                                  + static_cast<double>(tr.userZone->fineTuneCents) * 0.01;
            double ratio = std::pow(2.0, zoneSemi / 12.0) * static_cast<double>(tuneRatio);
            if (tp.fxmOn && (tp.fxmDepth > 0 || modFxm > 0.5f))
            {
                const float effDepth = std::clamp(static_cast<float>(tp.fxmDepth) + modFxm, 0.0f, 16.0f);
                static constexpr double kFxmMult[4] = { 1.414, 2.756, 4.18, 7.31 };
                const double fmHz = 261.625565 * ratio * kFxmMult[static_cast<size_t>(std::clamp(tp.fxmColor - 1, 0, 3))];
                tr.fxmPhase += fmHz / sr_;
                if (tr.fxmPhase >= 1.0) tr.fxmPhase -= 1.0;
                ratio = std::max(0.05, ratio * (1.0 + std::sin(nbundle::dsp::kTwoPi * tr.fxmPhase) * (effDepth * 0.16)));
            }
            const double inc = (tr.userZone->sampleRate / sr_) * ratio;
            wg = SampleBank::readZoneSample(*tr.userZone, tr.phase, inc, tr.waveFinished);
        }
        else
        {
            const auto& w = rom.getWave(tp.waveIndex);
            const double rootHz = rom.getZoneRootFreq(tp.waveIndex, tr.romZoneIdx);
            double freqHz = w.unpitched ? rootHz
                                        : (261.625565 * static_cast<double>(tuneRatio) * std::pow(2.0, totalSemi / 12.0));

            // Authentic JV-1080 FXM (Frequency Cross-Modulation) — metallic/bell/gritty FM!
            if (tp.fxmOn && (tp.fxmDepth > 0 || modFxm > 0.5f))
            {
                const float effDepth = std::clamp(static_cast<float>(tp.fxmDepth) + modFxm, 0.0f, 16.0f);
                static constexpr double kFxmMult[4] = { 1.414, 2.756, 4.18, 7.31 };
                const double fmHz = freqHz * kFxmMult[static_cast<size_t>(std::clamp(tp.fxmColor - 1, 0, 3))];
                tr.fxmPhase += fmHz / sr_;
                if (tr.fxmPhase >= 1.0) tr.fxmPhase -= 1.0;
                const double fm = std::sin(nbundle::dsp::kTwoPi * tr.fxmPhase) * (effDepth * 0.16);
                freqHz = std::max(20.0, freqHz * (1.0 + fm));
            }

            const double phaseInc = (w.sampleRate / sr_) * (freqHz / rootHz);
            wg = rom.readSample(tp.waveIndex, tr.phase, phaseInc, tr.waveFinished, tr.romZoneIdx);
        }
        const float waveGain = std::pow(10.0f, static_cast<float>(tp.waveGainDb) * 0.05f);
        wgOut = wg * waveGain;

        // TVF Cutoff & Resonance (with curved velocity & keyfollow)
        const float velCut = (tr.tvfVelNorm - 0.5f) * (tp.tvfVelSens / 63.0f) * 44.0f;
        const float kfCut  = ((v.midiNote - 60) / 12.0f) * (tp.cutoffKeyFollow / 100.0f) * 12.0f;
        const float lfoCut = (lfo1 * tp.lfo1.tvfDepth + lfo2 * tp.lfo2.tvfDepth) * 0.5f;
        const float effCut = static_cast<float>(tp.cutoff) + fEnv * static_cast<float>(tp.tvfEnvDepth)
                           + velCut + kfCut + lfoCut + modCut + ch.ccCutoff * 48.0f + macros_.cutoffOffset;
        cutoffHz = cutoffToHz(effCut);
        reso01 = std::clamp((static_cast<float>(tp.resonance) + modReso + ch.ccReso * 48.0f + macros_.resoOffset) / 127.0, 0.0, 0.96);

        // TVA Level & Pan (with hardware log-taper LUT + Bias Point/Level keyboard scaling)
        const float lfoAmp = 1.0f + (lfo1 * tp.lfo1.tvaDepth + lfo2 * tp.lfo2.tvaDepth) * (0.45f / 63.0f);
        const float lvlGain = system_.vintageDac
            ? XPChipLuts::instance().tvaGainLin[static_cast<size_t>(std::clamp(tp.level, 0, 127))]
            : (tp.level / 127.0f);
        ampGain = std::max(0.0f, tvaEnv * tr.velGain * tr.biasGain * lvlGain * lfoAmp * (1.0f + modLvl));
        const float lfoPan = (lfo1 * tp.lfo1.panDepth + lfo2 * tp.lfo2.panDepth) * (1.0f / 63.0f);
        panNorm = std::clamp(tr.panNorm + lfoPan + modPan, -1.0f, 1.0f);
    }

    // Exact 10 JV-1080 Structures for Tone Pair (A=1/3, B=2/4)
    inline void processTonePair(SynthVoice& v, int iA, int iB, int structure, float boostGain,
                                const ChannelMidiState& ch, float tuneRatio, const WaveRom& rom,
                                float& outL, float& outR, float& choL, float& choR,
                                float& revL, float& revR, bool& toEfx, bool& anyAlive) noexcept
    {
        float wg1 = 0.0f, wg2 = 0.0f;
        double fc1 = 10000.0, fc2 = 10000.0, r1 = 0.0, r2 = 0.0;
        float a1 = 0.0f, a2 = 0.0f, p1 = 0.0f, p2 = 0.0f;

        evalToneCore(v, iA, ch, tuneRatio, rom, wg1, fc1, r1, a1, p1, anyAlive);
        evalToneCore(v, iB, ch, tuneRatio, rom, wg2, fc2, r2, a2, p2, anyAlive);

        auto& tr1 = v.tones[static_cast<size_t>(iA)];
        auto& tr2 = v.tones[static_cast<size_t>(iB)];
        const auto& tp1 = v.patch.tones[static_cast<size_t>(iA)];
        const auto& tp2 = v.patch.tones[static_cast<size_t>(iB)];

        auto panMix = [&](float sig, float pan, const ToneParams& tp) noexcept {
            const float gL = std::cos((pan + 1.0f) * 0.78539816f);
            const float gR = std::sin((pan + 1.0f) * 0.78539816f);
            const float l = sig * gL;
            const float r = sig * gR;
            outL += l; outR += r;
            choL += l * (tp.chorusSend / 127.0f);
            choR += r * (tp.chorusSend / 127.0f);
            revL += l * (tp.reverbSend / 127.0f);
            revR += r * (tp.reverbSend / 127.0f);
        };

        toEfx = (tp1.outputMode == 0 || tp2.outputMode == 0);

        const bool xpMode = system_.vintageDac;
        switch (std::clamp(structure, 1, 10))
        {
            case 1: // Parallel: (WG1>TVF1>TVA1) + (WG2>TVF2>TVA2)
            {
                if (a1 > 0.0f) panMix(tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode) * a1, p1, tp1);
                if (a2 > 0.0f) panMix(tr2.tvf.process(wg2, tp2.filterType, sr_, fc2, r2, xpMode) * a2, p2, tp2);
                break;
            }
            case 2: // (WG1 + WG2) > Boost > TVF1 > TVA1
            {
                const float x = softBoost(wg1 + wg2, boostGain);
                const float y = tr1.tvf.process(x, tp1.filterType, sr_, fc1, r1, xpMode) * std::max(a1, a2 * 0.7f);
                panMix(y, p1, tp1);
                break;
            }
            case 3: // (WG1>TVF1 + WG2) > Boost > TVF2 > TVA2
            {
                const float f1 = tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode);
                const float x = softBoost(f1 + wg2, boostGain);
                const float y = tr2.tvf.process(x, tp2.filterType, sr_, fc2, r2, xpMode) * std::max(a2, a1 * 0.7f);
                panMix(y, p2, tp2);
                break;
            }
            case 4: // (WG1>TVF1 + WG2>TVF2) > Boost > TVA2
            {
                const float f1 = tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode);
                const float f2 = tr2.tvf.process(wg2, tp2.filterType, sr_, fc2, r2, xpMode);
                const float y = softBoost(f1 + f2, boostGain) * std::max(a2, a1 * 0.7f);
                panMix(y, p2, tp2);
                break;
            }
            case 5: // (WG1 x WG2) > TVF1 > TVA1  +  WG2 > TVF2 > TVA2
            {
                const float rm = wg1 * wg2 * 1.6f;
                if (a1 > 0.0f) panMix(tr1.tvf.process(rm, tp1.filterType, sr_, fc1, r1, xpMode) * a1, p1, tp1);
                if (a2 > 0.0f) panMix(tr2.tvf.process(wg2, tp2.filterType, sr_, fc2, r2, xpMode) * a2, p2, tp2);
                break;
            }
            case 6: // (WG1 x WG2) > Boost > TVF1 > TVA1
            {
                const float rm = softBoost(wg1 * wg2 * 1.8f, boostGain);
                panMix(tr1.tvf.process(rm, tp1.filterType, sr_, fc1, r1, xpMode) * std::max(a1, a2 * 0.5f), p1, tp1);
                break;
            }
            case 7: // (WG1 > TVF1) x WG2 > TVF2 > TVA2
            {
                const float f1 = tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode);
                const float rm = softBoost(f1 * wg2 * 1.8f, boostGain);
                panMix(tr2.tvf.process(rm, tp2.filterType, sr_, fc2, r2, xpMode) * std::max(a2, a1 * 0.5f), p2, tp2);
                break;
            }
            case 8: // (WG1 > TVF1) x (WG2 > TVF2) > Boost > TVA2
            {
                const float f1 = tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode);
                const float f2 = tr2.tvf.process(wg2, tp2.filterType, sr_, fc2, r2, xpMode);
                const float rm = softBoost(f1 * f2 * 2.0f, boostGain);
                panMix(rm * std::max(a2, a1 * 0.5f), p2, tp2);
                break;
            }
            case 9: // Post-TVA Ring Mod + Parallel Dry Mix
            {
                const float y1 = tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode) * a1;
                const float y2 = tr2.tvf.process(wg2, tp2.filterType, sr_, fc2, r2, xpMode) * a2;
                panMix(y1 * y2 * 2.2f + y1 * 0.5f, p1, tp1);
                panMix(y2 * 0.5f, p2, tp2);
                break;
            }
            case 10: // Pure Post-TVA Ring Mod with Boost
            default:
            {
                const float y1 = tr1.tvf.process(wg1, tp1.filterType, sr_, fc1, r1, xpMode) * a1;
                const float y2 = tr2.tvf.process(wg2, tp2.filterType, sr_, fc2, r2, xpMode) * a2;
                panMix(softBoost(y1 * y2 * 2.6f, boostGain), p1, tp1);
                break;
            }
        }
    }

    // Internal Preview & ROM Play Sequencers (runs sample-accurately inside audio loop!)
    void stepInternalSequencers() noexcept
    {
        if (previewActive_)
        {
            if (previewCounter_ <= 0)
            {
                for (int n : previewHeldNotes_)
                    if (n >= 0) noteOff(0, n);
                previewHeldNotes_.fill(-1);

                const int root = std::clamp(system_.previewKey, 36, 84);
                if (playMode_ == PlayMode::Rhythm)
                {
                    static constexpr int kDrumSeq[8] = { 36, 42, 38, 42, 36, 36, 38, 46 };
                    if (previewStep_ < 8)
                    {
                        const int dn = kDrumSeq[previewStep_];
                        noteOn(0, dn, 110);
                        previewHeldNotes_[0] = dn;
                        previewCounter_ = static_cast<int>(sr_ * 0.19);
                        ++previewStep_;
                    }
                    else
                    {
                        previewActive_ = false;
                    }
                }
                else if (system_.previewMode == 0) // Single note
                {
                    if (previewStep_ == 0)
                    {
                        noteOn(0, root, 108);
                        previewHeldNotes_[0] = root;
                        previewCounter_ = static_cast<int>(sr_ * 0.9);
                        ++previewStep_;
                    }
                    else
                    {
                        previewActive_ = false;
                    }
                }
                else // Chord / Iconic JV-1080 Preview Phrase!
                {
                    static constexpr int kChords[4][4] = {
                        { 0, 4, 7, 11 }, // Maj7
                        { 2, 5, 9, 12 }, // Min7
                        { -3, 0, 4, 7 }, // Min7
                        { 0, 4, 7, 14 }  // Add9
                    };
                    const int maxSteps = (system_.previewMode == 1) ? 1 : 4;
                    if (previewStep_ < maxSteps)
                    {
                        for (int k = 0; k < 4; ++k)
                        {
                            const int n = std::clamp(root + kChords[previewStep_][k], 24, 108);
                            noteOn(0, n, 102);
                            previewHeldNotes_[static_cast<size_t>(k)] = n;
                        }
                        previewCounter_ = static_cast<int>(sr_ * 0.65);
                        ++previewStep_;
                    }
                    else
                    {
                        previewActive_ = false;
                    }
                }
            }
            else
            {
                --previewCounter_;
            }
        }

        if (romPlayActive_)
        {
            if (romPlayCounter_ <= 0)
            {
                // Nostalgic 16-step 90s JV-1080 ROM Play demo phrase!
                static constexpr int kMelody[16] = { 60, 64, 67, 71, 72, 71, 67, 64, 62, 65, 69, 72, 74, 72, 69, 67 };
                static constexpr int kBass[16]   = { 36, -1, 36, -1, 41, -1, 41, -1, 38, -1, 38, -1, 43, -1, 43, -1 };
                const int s = romPlayStep_ % 16;
                const int prev = (romPlayStep_ + 15) % 16;
                noteOff(0, kMelody[prev]);
                if (kBass[prev] >= 0) noteOff(0, kBass[prev]);

                noteOn(0, kMelody[s], 96);
                if (kBass[s] >= 0) noteOn(0, kBass[s], 104);
                if (playMode_ == PlayMode::Perform || playMode_ == PlayMode::GM)
                {
                    if ((s % 4) == 0) noteOn(9, 36, 112);
                    if ((s % 4) == 2) noteOn(9, 38, 104);
                    noteOn(9, (s % 2 == 0) ? 42 : 46, 78);
                }

                ++romPlayStep_;
                romPlayCounter_ = static_cast<int>(sr_ * 0.185);
            }
            else
            {
                --romPlayCounter_;
            }
        }
    }
};

} // namespace n1080

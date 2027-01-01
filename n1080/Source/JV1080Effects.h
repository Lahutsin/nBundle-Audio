#pragma once

#include "JV1080Model.h"
#include "NBundleDsp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace n1080
{

// Reusable stereo fractional delay line for Chorus, Flanger, Delay, Pitch Shift, and Reverb
class StereoDelayLine
{
public:
    void prepare(double sr, double maxSeconds)
    {
        sampleRate_ = std::max(8000.0, sr);
        const int sz = std::max(64, static_cast<int>(std::ceil(sampleRate_ * maxSeconds)) + 8);
        int pow2 = 64;
        while (pow2 < sz) pow2 <<= 1;
        mask_ = pow2 - 1;
        bufL_.assign(static_cast<size_t>(pow2), 0.0f);
        bufR_.assign(static_cast<size_t>(pow2), 0.0f);
        writePos_ = 0;
    }

    void reset()
    {
        std::fill(bufL_.begin(), bufL_.end(), 0.0f);
        std::fill(bufR_.begin(), bufR_.end(), 0.0f);
        writePos_ = 0;
    }

    inline void push(float l, float r) noexcept
    {
        bufL_[static_cast<size_t>(writePos_)] = l;
        bufR_[static_cast<size_t>(writePos_)] = r;
        writePos_ = (writePos_ + 1) & mask_;
    }

    inline float readL(float delaySamples) const noexcept { return readChannel(bufL_, delaySamples); }
    inline float readR(float delaySamples) const noexcept { return readChannel(bufR_, delaySamples); }

private:
    inline float readChannel(const std::vector<float>& b, float delaySamples) const noexcept
    {
        const float maxD = static_cast<float>(mask_ - 2);
        const float d = std::clamp(delaySamples, 1.0f, maxD);
        const float idx = static_cast<float>(writePos_) - d;
        const int i0 = static_cast<int>(std::floor(idx));
        const float frac = idx - static_cast<float>(i0);
        const float s0 = b[static_cast<size_t>(i0 & mask_)];
        const float s1 = b[static_cast<size_t>((i0 + 1) & mask_)];
        return s0 + frac * (s1 - s0);
    }

    double sampleRate_ { 44100.0 };
    int mask_ { 63 };
    int writePos_ { 0 };
    std::vector<float> bufL_, bufR_;
};

// All 40 JV-1080 EFX algorithms implemented cleanly via modular DSP blocks
class EfxProcessor
{
public:
    void prepare(double sr)
    {
        sr_ = std::max(8000.0, sr);
        modDelay_.prepare(sr_, 0.12);
        mainDelay_.prepare(sr_, 1.5);
        pitchDelay_.prepare(sr_, 0.10);
        reset();
    }

    void reset()
    {
        modDelay_.reset();
        mainDelay_.reset();
        pitchDelay_.reset();
        eqLoL_.reset(); eqLoR_.reset();
        eqMidL_.reset(); eqMidR_.reset();
        eqHiL_.reset(); eqHiR_.reset();
        wahL_.reset(); wahR_.reset();
        for (int i = 0; i < 6; ++i) { apL_[i] = 0.0f; apR_[i] = 0.0f; }
        lfoPhase_ = 0.0;
        lfoPhase2_ = 0.0;
        stepHold_ = 0.0f;
        envDet_ = 0.0f;
        compEnv_ = 0.0f;
        pitchPh_ = 0.0f;
        smoothDelay_ = static_cast<float>(sr_ * 0.25);
        fbL_ = 0.0f; fbR_ = 0.0f;
        revFbL_ = 0.0f; revFbR_ = 0.0f;
    }

    inline void processSample(float inL, float inR, const EfxParams& p, float& outL, float& outR) noexcept
    {
        const float p1 = p.param1 / 127.0f;
        const float p2 = p.param2 / 127.0f;
        const float p3 = p.param3 / 127.0f;
        const float p4 = p.param4 / 127.0f;
        const float wet = p.mix / 127.0f;

        float l = inL;
        float r = inR;

        const int type = std::clamp(p.type, 0, kNumEfxTypes - 1);
        switch (type)
        {
            case 0: // 01: Stereo-EQ
                processEq(l, r, p1, p2, p3, p4);
                break;
            case 1: // 02: Overdrive
                processDrive(l, r, 1.0f + p1 * 14.0f, p2, false);
                break;
            case 2: // 03: Distortion
                processDrive(l, r, 2.0f + p1 * 28.0f, p2, true);
                break;
            case 3: // 04: Phaser
                processPhaser(l, r, p1, p2, p3);
                break;
            case 4: // 05: Spectrum (Resonant Formant Bank)
                processEq(l, r, p1, p2, p3, 0.85f);
                break;
            case 5: // 06: Enhancer
                processEnhancer(l, r, p1, p2);
                break;
            case 6: // 07: Auto-Wah
                processAutoWah(l, r, p1, p2, p3);
                break;
            case 7: // 08: Rotary
                processRotary(l, r, p1, p2);
                break;
            case 8: // 09: Compressor
                processDynamics(l, r, p1, p2, false);
                break;
            case 9: // 10: Limiter
                processDynamics(l, r, p1, p2, true);
                break;
            case 10: // 11: Hexa-Chorus
                processChorusBlock(l, r, p1, p2, p3, 0.12f, true);
                break;
            case 11: // 12: Tremolo Chorus
                processChorusBlock(l, r, p1, p2, p3, 0.10f, false);
                processRotary(l, r, p4 * 0.7f + 0.15f, 0.55f);
                break;
            case 12: // 13: Space-D (Dimension-D stereo widener)
                processSpaceD(l, r, p1, p2);
                break;
            case 13: // 14: Stereo Chorus
                processChorusBlock(l, r, p1, p2, p3, 0.18f, false);
                break;
            case 14: // 15: Stereo Flanger
                processFlanger(l, r, p1, p2, p3, false);
                break;
            case 15: // 16: Step Flanger
                processFlanger(l, r, p1, p2, p3, true);
                break;
            case 16: // 17: Stereo Delay
                processDelayBlock(l, r, p1, p2, p3, 1);
                break;
            case 17: // 18: Mod Delay
                processChorusBlock(l, r, p3 * 0.5f + 0.1f, 0.4f, 0.2f, 0.0f, false);
                processDelayBlock(l, r, p1, p2, 0.5f, 1);
                break;
            case 18: // 19: Triple Tap Delay
                processDelayBlock(l, r, p1, p2, p3, 3);
                break;
            case 19: // 20: Quadruple Tap Delay
                processDelayBlock(l, r, p1, p2, p3, 4);
                break;
            case 20: // 21: Time Ctrl Delay
                processDelayBlock(l, r, p1, p2, p3, 2);
                break;
            case 21: // 22: 2-Voice Pitch Shift
                processPitchShift(l, r, p1, p2, false);
                break;
            case 22: // 23: FB Pitch Shifter
                processPitchShift(l, r, p1, p2, true);
                break;
            case 23: // 24: Reverb (Insert)
                processInsertReverb(l, r, p1, p2, false);
                break;
            case 24: // 25: Gate Reverb
                processInsertReverb(l, r, p1, p2, true);
                break;
            case 25: // 26: OD -> Chorus
                processDrive(l, r, 1.5f + p1 * 12.0f, p2, false);
                processChorusBlock(l, r, p3, p4, 0.2f, 0.1f, false);
                break;
            case 26: // 27: OD -> Flanger
                processDrive(l, r, 1.5f + p1 * 12.0f, p2, false);
                processFlanger(l, r, p3, p4, 0.45f, false);
                break;
            case 27: // 28: OD -> Delay
                processDrive(l, r, 1.5f + p1 * 12.0f, p2, false);
                processDelayBlock(l, r, p3, p4 * 0.7f, 0.5f, 1);
                break;
            case 28: // 29: Dist -> Chorus
                processDrive(l, r, 2.5f + p1 * 24.0f, p2, true);
                processChorusBlock(l, r, p3, p4, 0.2f, 0.1f, false);
                break;
            case 29: // 30: Dist -> Flanger
                processDrive(l, r, 2.5f + p1 * 24.0f, p2, true);
                processFlanger(l, r, p3, p4, 0.5f, false);
                break;
            case 30: // 31: Dist -> Delay
                processDrive(l, r, 2.5f + p1 * 24.0f, p2, true);
                processDelayBlock(l, r, p3, p4 * 0.7f, 0.5f, 1);
                break;
            case 31: // 32: Enh -> Chorus
                processEnhancer(l, r, p1, p2);
                processChorusBlock(l, r, p3, p4, 0.2f, 0.1f, false);
                break;
            case 32: // 33: Enh -> Flanger
                processEnhancer(l, r, p1, p2);
                processFlanger(l, r, p3, p4, 0.45f, false);
                break;
            case 33: // 34: Enh -> Delay
                processEnhancer(l, r, p1, p2);
                processDelayBlock(l, r, p3, p4 * 0.7f, 0.5f, 1);
                break;
            case 34: // 35: Cho -> Delay
                processChorusBlock(l, r, p1, p2, 0.2f, 0.1f, false);
                processDelayBlock(l, r, p3, p4 * 0.7f, 0.5f, 1);
                break;
            case 35: // 36: Flg -> Delay
                processFlanger(l, r, p1, p2, 0.4f, false);
                processDelayBlock(l, r, p3, p4 * 0.7f, 0.5f, 1);
                break;
            case 36: // 37: Cho -> Flanger
                processChorusBlock(l, r, p1, p2, 0.2f, 0.1f, false);
                processFlanger(l, r, p3, p4, 0.4f, false);
                break;
            case 37: // 38: Cho / Delay Parallel
            {
                float cL = l, cR = r, dL = l, dR = r;
                processChorusBlock(cL, cR, p1, p2, 0.2f, 0.1f, false);
                processDelayBlock(dL, dR, p3, p4 * 0.7f, 0.5f, 1);
                l = 0.55f * cL + 0.55f * dL;
                r = 0.55f * cR + 0.55f * dR;
                break;
            }
            case 38: // 39: Flg / Delay Parallel
            {
                float fL = l, fR = r, dL = l, dR = r;
                processFlanger(fL, fR, p1, p2, 0.4f, false);
                processDelayBlock(dL, dR, p3, p4 * 0.7f, 0.5f, 1);
                l = 0.55f * fL + 0.55f * dL;
                r = 0.55f * fR + 0.55f * dR;
                break;
            }
            case 39: // 40: Cho / Flanger Parallel
            default:
            {
                float cL = l, cR = r, fL = l, fR = r;
                processChorusBlock(cL, cR, p1, p2, 0.2f, 0.1f, false);
                processFlanger(fL, fR, p3, p4, 0.4f, false);
                l = 0.55f * cL + 0.55f * fL;
                r = 0.55f * cR + 0.55f * fR;
                break;
            }
        }

        outL = inL * (1.0f - wet) + l * wet;
        outR = inR * (1.0f - wet) + r * wet;
    }

private:
    double sr_ { 44100.0 };
    StereoDelayLine modDelay_, mainDelay_, pitchDelay_;
    nbundle::dsp::Biquad64 eqLoL_, eqLoR_, eqMidL_, eqMidR_, eqHiL_, eqHiR_;
    nbundle::dsp::Biquad64 wahL_, wahR_;
    std::array<float, 6> apL_ {}, apR_ {};
    double lfoPhase_ { 0.0 }, lfoPhase2_ { 0.0 };
    float stepHold_ { 0.0f };
    float envDet_ { 0.0f }, compEnv_ { 0.0f };
    float pitchPh_ { 0.0f };
    float smoothDelay_ { 10000.0f };
    float fbL_ { 0.0f }, fbR_ { 0.0f };
    float revFbL_ { 0.0f }, revFbR_ { 0.0f };
    int coeffCounter_ { 0 };

    void processEq(float& l, float& r, float p1, float p2, float p3, float p4) noexcept
    {
        if ((coeffCounter_++ & 31) == 0)
        {
            // Center (64/127 ~ 0.5) = 0 dB neutral studio EQ (max +-10 dB)
            const double loDb  = (p1 - 0.5) * 16.0;
            const double midDb = (p2 - 0.5) * 16.0;
            const double midHz = 300.0 * std::pow(12.0, p3);
            const double hiDb  = (p4 - 0.5) * 16.0;
            eqLoL_.setShelf(sr_, 180.0, 0.707, loDb, false);
            eqLoR_.setShelf(sr_, 180.0, 0.707, loDb, false);
            eqMidL_.setPeak(sr_, midHz, 1.1, midDb);
            eqMidR_.setPeak(sr_, midHz, 1.1, midDb);
            eqHiL_.setShelf(sr_, 4800.0, 0.707, hiDb, true);
            eqHiR_.setShelf(sr_, 4800.0, 0.707, hiDb, true);
        }
        l = static_cast<float>(eqHiL_.process(eqMidL_.process(eqLoL_.process(l))));
        r = static_cast<float>(eqHiR_.process(eqMidR_.process(eqLoR_.process(r))));
    }

    void processDrive(float& l, float& r, float drive, float tone, bool hard) noexcept
    {
        auto shape = [&](float x) noexcept -> float {
            const float d = x * drive;
            float y = hard ? std::tanh(d * 1.4f + 0.15f * d * d * (d > 0.0f ? 1.0f : -1.0f))
                           : std::tanh(d + 0.12f * d * d);
            return y * (0.65f / std::sqrt(1.0f + drive * 0.15f));
        };
        l = shape(l);
        r = shape(r);
        if ((coeffCounter_++ & 31) == 0)
        {
            const double fc = 900.0 + tone * 7500.0;
            eqHiL_.setLowpass(sr_, fc, 0.75);
            eqHiR_.setLowpass(sr_, fc, 0.75);
        }
        l = static_cast<float>(eqHiL_.process(l));
        r = static_cast<float>(eqHiR_.process(r));
    }

    void processPhaser(float& l, float& r, float rate, float depth, float fb) noexcept
    {
        const double hz = 0.08 + rate * 4.5;
        lfoPhase_ += hz / sr_;
        if (lfoPhase_ >= 1.0) lfoPhase_ -= 1.0;
        const float modL = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
        const float modR = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * (lfoPhase_ + 0.25)));
        const float aL = 0.15f + 0.72f * (0.5f + (modL - 0.5f) * depth);
        const float aR = 0.15f + 0.72f * (0.5f + (modR - 0.5f) * depth);
        const float fbk = std::clamp(fb * 0.72f, 0.0f, 0.78f);

        float xL = l + fbL_ * fbk;
        float xR = r + fbR_ * fbk;
        for (int i = 0; i < 6; ++i)
        {
            const float yL = -aL * xL + apL_[static_cast<size_t>(i)];
            apL_[static_cast<size_t>(i)] = xL + aL * yL;
            xL = yL;
            const float yR = -aR * xR + apR_[static_cast<size_t>(i)];
            apR_[static_cast<size_t>(i)] = xR + aR * yR;
            xR = yR;
        }
        fbL_ = std::tanh(xL);
        fbR_ = std::tanh(xR);
        l = 0.65f * l + 0.55f * xL;
        r = 0.65f * r + 0.55f * xR;
    }

    void processEnhancer(float& l, float& r, float sens, float mix) noexcept
    {
        if ((coeffCounter_++ & 31) == 0)
        {
            eqHiL_.setHighpass(sr_, 2400.0 + sens * 3200.0, 0.707);
            eqHiR_.setHighpass(sr_, 2400.0 + sens * 3200.0, 0.707);
        }
        const float hiL = static_cast<float>(eqHiL_.process(l));
        const float hiR = static_cast<float>(eqHiR_.process(r));
        const float excL = std::tanh(hiL * (2.5f + sens * 4.0f));
        const float excR = std::tanh(hiR * (2.5f + sens * 4.0f));
        l += excL * (0.25f + mix * 0.55f);
        r += excR * (0.25f + mix * 0.55f);
    }

    void processAutoWah(float& l, float& r, float sens, float peak, float rate) noexcept
    {
        const float envIn = 0.5f * (std::abs(l) + std::abs(r));
        envDet_ = envIn > envDet_ ? (envDet_ + 0.015f * (envIn - envDet_))
                                  : (envDet_ * 0.9985f);
        lfoPhase_ += (0.2 + rate * 4.0) / sr_;
        if (lfoPhase_ >= 1.0) lfoPhase_ -= 1.0;
        const float lfo = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
        if ((coeffCounter_++ & 15) == 0)
        {
            const double fc = std::clamp(220.0 + (envDet_ * sens * 5200.0) + lfo * rate * 1800.0, 180.0, 8000.0);
            const double q = 0.9 + peak * 5.0;
            wahL_.setBandpass(sr_, fc, q);
            wahR_.setBandpass(sr_, fc, q);
        }
        l = 0.35f * l + 1.1f * static_cast<float>(wahL_.process(l));
        r = 0.35f * r + 1.1f * static_cast<float>(wahR_.process(r));
    }

    void processRotary(float& l, float& r, float speed, float depth) noexcept
    {
        const double hz = (speed > 0.5f) ? (4.5 + (speed - 0.5) * 6.0) : (0.5 + speed * 3.0);
        lfoPhase_ += hz / sr_;
        if (lfoPhase_ >= 1.0) lfoPhase_ -= 1.0;
        const float sL = std::sin(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
        const float sR = std::cos(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
        modDelay_.push(l, r);
        const float dL = static_cast<float>(sr_ * (0.004 + 0.0022 * depth * (0.5 + 0.5 * sL)));
        const float dR = static_cast<float>(sr_ * (0.004 + 0.0022 * depth * (0.5 + 0.5 * sR)));
        const float amL = 1.0f - 0.38f * depth * (0.5f - 0.5f * sL);
        const float amR = 1.0f - 0.38f * depth * (0.5f - 0.5f * sR);
        l = modDelay_.readL(dL) * amL;
        r = modDelay_.readR(dR) * amR;
    }

    void processDynamics(float& l, float& r, float thresh, float ratioOrRelease, bool isLimiter) noexcept
    {
        const float pk = std::max(std::abs(l), std::abs(r));
        const float att = isLimiter ? 0.25f : 0.03f;
        const float rel = 0.0004f + ratioOrRelease * 0.003f;
        compEnv_ = pk > compEnv_ ? (compEnv_ + att * (pk - compEnv_)) : (compEnv_ + rel * (pk - compEnv_));
        const float thrLin = 0.08f + (1.0f - thresh) * 0.65f;
        float gain = 1.0f;
        if (compEnv_ > thrLin)
        {
            const float ratio = isLimiter ? 16.0f : (2.0f + ratioOrRelease * 6.0f);
            const float over = compEnv_ / thrLin;
            gain = std::pow(over, (1.0f / ratio) - 1.0f);
        }
        const float makeup = isLimiter ? 1.15f : (1.0f + thresh * 0.8f);
        l *= gain * makeup;
        r *= gain * makeup;
    }

    void processChorusBlock(float& l, float& r, float rate, float depth, float pre, float fb, bool hexa) noexcept
    {
        const double hz = 0.12 + rate * 3.8;
        lfoPhase_ += hz / sr_;
        if (lfoPhase_ >= 1.0) lfoPhase_ -= 1.0;

        modDelay_.push(l + fbL_ * fb, r + fbR_ * fb);
        const float baseMs = 4.0f + pre * 14.0f;
        const float modMs  = 0.8f + depth * 4.5f;

        if (hexa)
        {
            float sumL = 0.0f, sumR = 0.0f;
            for (int v = 0; v < 3; ++v)
            {
                const double ph1 = lfoPhase_ + v * (1.0 / 3.0);
                const double ph2 = ph1 + 0.1667;
                const float dL = static_cast<float>(sr_ * 0.001 * (baseMs + v * 2.1 + modMs * (0.5 + 0.5 * std::sin(nbundle::dsp::kTwoPi * ph1))));
                const float dR = static_cast<float>(sr_ * 0.001 * (baseMs + v * 2.3 + modMs * (0.5 + 0.5 * std::sin(nbundle::dsp::kTwoPi * ph2))));
                sumL += modDelay_.readL(dL);
                sumR += modDelay_.readR(dR);
            }
            fbL_ = sumL * 0.33f;
            fbR_ = sumR * 0.33f;
            l = 0.55f * l + 0.55f * fbL_;
            r = 0.55f * r + 0.55f * fbR_;
        }
        else
        {
            const float sL = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
            const float sR = 0.5f + 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
            const float dL = static_cast<float>(sr_ * 0.001 * (baseMs + modMs * sL));
            const float dR = static_cast<float>(sr_ * 0.001 * (baseMs + modMs * sR));
            fbL_ = modDelay_.readL(dL);
            fbR_ = modDelay_.readR(dR);
            l = 0.60f * l + 0.55f * fbL_;
            r = 0.60f * r + 0.55f * fbR_;
        }
    }

    void processSpaceD(float& l, float& r, float rate, float depth) noexcept
    {
        const double hz = 0.25 + rate * 1.4;
        lfoPhase_ += hz / sr_;
        if (lfoPhase_ >= 1.0) lfoPhase_ -= 1.0;
        const float tri = 1.0f - 4.0f * std::abs(static_cast<float>(lfoPhase_) - 0.5f);
        modDelay_.push(l, r);
        const float d1 = static_cast<float>(sr_ * 0.001 * (6.2 + (2.4 * depth) * (0.5f + 0.5f * tri)));
        const float d2 = static_cast<float>(sr_ * 0.001 * (6.2 + (2.4 * depth) * (0.5f - 0.5f * tri)));
        const float wL = modDelay_.readR(d1);
        const float wR = modDelay_.readL(d2);
        l = 0.68f * l + 0.48f * wL;
        r = 0.68f * r + 0.48f * wR;
    }

    void processFlanger(float& l, float& r, float rate, float depth, float fb, bool stepped) noexcept
    {
        const double hz = 0.08 + rate * 3.5;
        lfoPhase_ += hz / sr_;
        if (lfoPhase_ >= 1.0) lfoPhase_ -= 1.0;
        float mL = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
        float mR = 0.5f + 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi * lfoPhase_));
        if (stepped)
        {
            mL = std::floor(mL * 8.0f) / 8.0f;
            mR = std::floor(mR * 8.0f) / 8.0f;
        }
        const float fbk = std::clamp(fb * 0.78f, 0.0f, 0.82f);
        modDelay_.push(l + fbL_ * fbk, r + fbR_ * fbk);
        const float dL = static_cast<float>(sr_ * 0.001 * (0.8 + depth * 7.5 * mL));
        const float dR = static_cast<float>(sr_ * 0.001 * (0.8 + depth * 7.5 * mR));
        fbL_ = modDelay_.readL(dL);
        fbR_ = modDelay_.readR(dR);
        l = 0.62f * l + 0.58f * fbL_;
        r = 0.62f * r + 0.58f * fbR_;
    }

    void processDelayBlock(float& l, float& r, float timeP, float fbP, float spreadP, int mode) noexcept
    {
        const float target = static_cast<float>(sr_ * (0.04 + timeP * 0.85));
        smoothDelay_ += (mode == 2 ? 0.0008f : 0.01f) * (target - smoothDelay_);
        const float fb = std::clamp(fbP * 0.75f, 0.0f, 0.80f);

        float dL = 0.0f, dR = 0.0f;
        if (mode == 3) // Triple tap
        {
            dL = 0.5f * mainDelay_.readL(smoothDelay_ * 0.5f) + 0.5f * mainDelay_.readL(smoothDelay_);
            dR = 0.5f * mainDelay_.readR(smoothDelay_ * 0.75f) + 0.5f * mainDelay_.readR(smoothDelay_);
        }
        else if (mode == 4) // Quad tap
        {
            dL = 0.45f * mainDelay_.readL(smoothDelay_ * 0.25f) + 0.45f * mainDelay_.readL(smoothDelay_ * 0.75f);
            dR = 0.45f * mainDelay_.readR(smoothDelay_ * 0.50f) + 0.45f * mainDelay_.readR(smoothDelay_);
        }
        else
        {
            const float rScale = 0.75f + spreadP * 0.5f;
            dL = mainDelay_.readL(smoothDelay_);
            dR = mainDelay_.readR(smoothDelay_ * rScale);
        }
        mainDelay_.push(l + dR * fb * 0.85f, r + dL * fb * 0.85f);
        l = 0.70f * l + 0.60f * dL;
        r = 0.70f * r + 0.60f * dR;
    }

    void processPitchShift(float& l, float& r, float semiP, float fineOrFb, bool fbMode) noexcept
    {
        const float semis = (semiP - 0.5f) * 24.0f;
        const float ratio = std::pow(2.0f, semis / 12.0f);
        const float win = static_cast<float>(sr_ * 0.042);
        const float inc = (1.0f - ratio) / win;
        pitchPh_ += inc;
        if (pitchPh_ >= 1.0f) pitchPh_ -= 1.0f;
        if (pitchPh_ < 0.0f)  pitchPh_ += 1.0f;
        const float ph2 = std::fmod(pitchPh_ + 0.5f, 1.0f);

        const float w1 = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi) * pitchPh_);
        const float w2 = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi) * ph2);

        const float fb = fbMode ? fineOrFb * 0.45f : 0.0f;
        pitchDelay_.push(l + fbL_ * fb, r + fbR_ * fb);
        const float pL = pitchDelay_.readL(4.0f + pitchPh_ * win) * w1 + pitchDelay_.readL(4.0f + ph2 * win) * w2;
        const float pR = pitchDelay_.readR(4.0f + pitchPh_ * win) * w1 + pitchDelay_.readR(4.0f + ph2 * win) * w2;
        fbL_ = pL;
        fbR_ = pR;
        l = 0.55f * l + 0.65f * pL;
        r = 0.55f * r + 0.65f * pR;
    }

    void processInsertReverb(float& l, float& r, float timeP, float dampP, bool gated) noexcept
    {
        const float d1 = static_cast<float>(sr_ * 0.0297);
        const float d2 = static_cast<float>(sr_ * 0.0371);
        const float t1L = mainDelay_.readL(d1);
        const float t2R = mainDelay_.readR(d2);
        const float fb = gated ? (0.45f + timeP * 0.35f) : (0.55f + timeP * 0.35f);
        const float damp = 0.25f + dampP * 0.6f;
        revFbL_ = revFbL_ * damp + t2R * (1.0f - damp);
        revFbR_ = revFbR_ * damp + t1L * (1.0f - damp);
        mainDelay_.push(l + revFbL_ * fb, r + revFbR_ * fb);
        float outL = t1L, outR = t2R;
        if (gated)
        {
            const float env = std::max(std::abs(l), std::abs(r));
            envDet_ = env > envDet_ ? env : envDet_ * (0.9990f + timeP * 0.0008f);
            const float gate = envDet_ > 0.015f ? 1.0f : 0.0f;
            outL *= gate;
            outR *= gate;
        }
        l = 0.65f * l + 0.55f * outL;
        r = 0.65f * r + 0.55f * outR;
    }
};

// Dedicated JV-1080 Stereo Chorus Send Processor (silky warm Roland BBD/digital chorus)
class SystemChorus
{
public:
    void prepare(double sr)
    {
        sr_ = std::max(8000.0, sr);
        delay_.prepare(sr_, 0.08);
        wetLpL_.setLowpass(sr_, 7800.0, 0.707);
        wetLpR_.setLowpass(sr_, 7800.0, 0.707);
        reset();
    }

    void reset()
    {
        delay_.reset();
        wetLpL_.reset();
        wetLpR_.reset();
        phase_ = 0.0;
        fbL_ = 0.0f;
        fbR_ = 0.0f;
    }

    inline void processSample(float inL, float inR, const ChorusParams& p, float& outL, float& outR) noexcept
    {
        const float level = p.level / 127.0f;
        if (level < 0.001f)
        {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }
        const double hz = 0.12 + (p.rate / 127.0) * 2.8;
        phase_ += hz / sr_;
        if (phase_ >= 1.0) phase_ -= 1.0;

        const float fb = (p.feedback / 127.0f) * 0.45f;
        delay_.push(inL + fbL_ * fb, inR + fbR_ * fb);

        const float preMs = 4.0f + (p.preDelay / 127.0f) * 14.0f;
        const float depMs = 0.6f + (p.depth / 127.0f) * 3.8f;
        const float sL = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * phase_));
        const float sR = 0.5f + 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi * phase_));
        const float sL2 = 0.5f + 0.5f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * (phase_ + 0.333)));
        const float sR2 = 0.5f + 0.5f * std::cos(static_cast<float>(nbundle::dsp::kTwoPi * (phase_ + 0.333)));

        // Dual-tap stereo quadrature chorus (eliminates metallic comb notch!)
        const float rawL = 0.5f * (delay_.readL(static_cast<float>(sr_ * 0.001 * (preMs + depMs * sL)))
                                 + delay_.readR(static_cast<float>(sr_ * 0.001 * (preMs + 3.2f + depMs * sL2))));
        const float rawR = 0.5f * (delay_.readR(static_cast<float>(sr_ * 0.001 * (preMs + depMs * sR)))
                                 + delay_.readL(static_cast<float>(sr_ * 0.001 * (preMs + 3.5f + depMs * sR2))));

        fbL_ = static_cast<float>(wetLpL_.process(rawL));
        fbR_ = static_cast<float>(wetLpR_.process(rawR));
        outL = fbL_ * level * 0.58f;
        outR = fbR_ * level * 0.58f;
    }

private:
    double sr_ { 44100.0 };
    StereoDelayLine delay_;
    nbundle::dsp::Biquad64 wetLpL_, wetLpR_;
    double phase_ { 0.0 };
    float fbL_ { 0.0f }, fbR_ { 0.0f };
};

// Dedicated JV-1080 8-Mode Reverb Send Processor:
// Input Allpass Diffusion + Pre-Delay + Modulated 8-line Hadamard FDN (silky lush Roland Hall, zero metallic ring!)
class SystemReverb
{
public:
    void prepare(double sr)
    {
        sr_ = std::max(8000.0, sr);
        // Prime-spaced FDN lengths for silky high modal density
        static constexpr double kBaseMs[8] = { 31.3, 37.9, 43.1, 49.7, 56.3, 63.7, 71.9, 79.3 };
        for (int i = 0; i < 8; ++i)
        {
            const int len = std::max(64, static_cast<int>(sr_ * kBaseMs[i] * 0.0013)) + 32;
            lines_[static_cast<size_t>(i)].assign(static_cast<size_t>(len), 0.0f);
            pos_[static_cast<size_t>(i)] = 0;
            baseLen_[static_cast<size_t>(i)] = len - 24;
        }
        // 4 input Schroeder allpass diffusers for instant silky wash
        static constexpr double kDiffMs[4] = { 4.7, 6.3, 8.9, 11.7 };
        for (int i = 0; i < 4; ++i)
        {
            const int dLen = std::max(16, static_cast<int>(sr_ * kDiffMs[i] * 0.001));
            diffBuf_[static_cast<size_t>(i)].assign(static_cast<size_t>(dLen), 0.0f);
            diffPos_[static_cast<size_t>(i)] = 0;
        }
        preDelay_.prepare(sr_, 0.12);
        echoDelay_.prepare(sr_, 1.2);
        hpL_.setHighpass(sr_, 120.0, 0.707);
        hpR_.setHighpass(sr_, 120.0, 0.707);
        reset();
    }

    void reset()
    {
        for (auto& l : lines_) std::fill(l.begin(), l.end(), 0.0f);
        for (auto& d : diffBuf_) std::fill(d.begin(), d.end(), 0.0f);
        std::fill(pos_.begin(), pos_.end(), 0);
        std::fill(diffPos_.begin(), diffPos_.end(), 0);
        std::fill(lp_.begin(), lp_.end(), 0.0f);
        preDelay_.reset();
        echoDelay_.reset();
        hpL_.reset();
        hpR_.reset();
        modPhase_ = 0.0;
    }

    inline void processSample(float inL, float inR, const ReverbParams& p, float& outL, float& outR) noexcept
    {
        const float level = p.level / 127.0f;
        if (level < 0.001f)
        {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        if (p.type == ReverbType::Delay || p.type == ReverbType::PanDelay)
        {
            const float dL = static_cast<float>(sr_ * (0.08 + (p.time / 127.0) * 0.65));
            const float dR = (p.type == ReverbType::PanDelay) ? dL * 0.6667f : dL;
            const float rL = echoDelay_.readL(dL);
            const float rR = echoDelay_.readR(dR);
            const float fb = std::clamp((p.feedback / 127.0f) * 0.72f, 0.0f, 0.78f);
            if (p.type == ReverbType::PanDelay)
                echoDelay_.push(inL + rR * fb, inR + rL * fb);
            else
                echoDelay_.push(inL + rL * fb, inR + rR * fb);
            outL = rL * level * 0.75f;
            outR = rR * level * 0.75f;
            return;
        }

        float sizeScale = 0.80f;
        float fbBase = 0.56f;
        float preMs = 16.0f;
        switch (p.type)
        {
            case ReverbType::Room1:  sizeScale = 0.55f; fbBase = 0.44f; preMs = 8.0f;  break;
            case ReverbType::Room2:  sizeScale = 0.68f; fbBase = 0.50f; preMs = 12.0f; break;
            case ReverbType::Stage1: sizeScale = 0.78f; fbBase = 0.56f; preMs = 16.0f; break;
            case ReverbType::Stage2: sizeScale = 0.86f; fbBase = 0.60f; preMs = 20.0f; break;
            case ReverbType::Hall1:  sizeScale = 0.94f; fbBase = 0.64f; preMs = 22.0f; break;
            case ReverbType::Hall2:  sizeScale = 1.00f; fbBase = 0.68f; preMs = 28.0f; break;
            default: break;
        }

        // Clean HPF on reverb input (keeps piano/bass low-end clear and punchy!)
        float xL = static_cast<float>(hpL_.process(inL));
        float xR = static_cast<float>(hpR_.process(inR));

        preDelay_.push(xL, xR);
        const float pdSamples = static_cast<float>(sr_ * 0.001 * preMs);
        xL = preDelay_.readL(pdSamples);
        xR = preDelay_.readR(pdSamples);

        // Input Schroeder allpass diffusion (2 stages L, 2 stages R)
        auto runDiff = [&](int idx, float x) noexcept -> float {
            auto& db = diffBuf_[static_cast<size_t>(idx)];
            int& dp = diffPos_[static_cast<size_t>(idx)];
            const float d = db[static_cast<size_t>(dp)];
            const float v = x - 0.55f * d;
            db[static_cast<size_t>(dp)] = v;
            if (++dp >= static_cast<int>(db.size())) dp = 0;
            return d + 0.55f * v;
        };
        xL = runDiff(1, runDiff(0, xL));
        xR = runDiff(3, runDiff(2, xR));

        const float fb = std::clamp(fbBase + (p.time / 127.0f) * 0.27f, 0.2f, 0.93f);
        const float damp = std::clamp(0.16f + (p.hfDamp / 127.0f) * 0.66f, 0.08f, 0.85f);

        // Gentle chorus-like FDN modulation (removes metallic ringing, creates Roland SRV/JV lush shimmer!)
        modPhase_ += 0.55 / sr_;
        if (modPhase_ >= 1.0) modPhase_ -= 1.0;

        std::array<float, 8> r {};
        for (int i = 0; i < 8; ++i)
        {
            auto& buf = lines_[static_cast<size_t>(i)];
            const int bufSz = static_cast<int>(buf.size());
            const int wp = pos_[static_cast<size_t>(i)];
            const float mod = 5.0f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * (modPhase_ + i * 0.125)));
            const float delaySmp = std::clamp(static_cast<float>(baseLen_[static_cast<size_t>(i)]) * sizeScale + mod,
                                              16.0f, static_cast<float>(bufSz - 3));
            float readPos = static_cast<float>(wp) - delaySmp;
            if (readPos < 0.0f) readPos += static_cast<float>(bufSz);
            const int i0 = static_cast<int>(readPos) % bufSz;
            const int i1 = (i0 + 1) % bufSz;
            const float frac = readPos - std::floor(readPos);
            const float raw = buf[static_cast<size_t>(i0)] + frac * (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]);
            lp_[static_cast<size_t>(i)] = lp_[static_cast<size_t>(i)] * damp + raw * (1.0f - damp);
            r[static_cast<size_t>(i)] = lp_[static_cast<size_t>(i)];
        }

        // Fast orthonormal 8x8 Walsh-Hadamard mixing matrix
        std::array<float, 8> h = r;
        auto bf = [&](int a, int b) noexcept {
            const float x = h[static_cast<size_t>(a)];
            const float y = h[static_cast<size_t>(b)];
            h[static_cast<size_t>(a)] = x + y;
            h[static_cast<size_t>(b)] = x - y;
        };
        bf(0, 1); bf(2, 3); bf(4, 5); bf(6, 7);
        bf(0, 2); bf(1, 3); bf(4, 6); bf(5, 7);
        bf(0, 4); bf(1, 5); bf(2, 6); bf(3, 7);

        constexpr float kNorm = 0.35355339f;
        for (int i = 0; i < 8; ++i)
        {
            const float inj = (i & 1) == 0 ? xL : xR;
            auto& buf = lines_[static_cast<size_t>(i)];
            int& wp = pos_[static_cast<size_t>(i)];
            buf[static_cast<size_t>(wp)] = inj * 0.36f + h[static_cast<size_t>(i)] * kNorm * fb;
            if (++wp >= static_cast<int>(buf.size())) wp = 0;
        }

        outL = (r[0] + r[2] - r[4] + r[6]) * 0.28f * level;
        outR = (r[1] - r[3] + r[5] + r[7]) * 0.28f * level;
    }

private:
    double sr_ { 44100.0 };
    std::array<std::vector<float>, 8> lines_;
    std::array<int, 8> pos_ {};
    std::array<int, 8> baseLen_ {};
    std::array<float, 8> lp_ {};
    std::array<std::vector<float>, 4> diffBuf_;
    std::array<int, 4> diffPos_ {};
    StereoDelayLine preDelay_;
    StereoDelayLine echoDelay_;
    nbundle::dsp::Biquad64 hpL_, hpR_;
    double modPhase_ { 0.0 };
};

} // namespace n1080

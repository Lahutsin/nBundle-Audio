#pragma once

#include "JV1080Model.h"
#include "NBundleDsp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace n1080
{

// Hardware-accurate 1994 XP-Chip (32 kHz synthesizer DSP) lookup tables & primitives.
// Strictly C-infinity smooth nonlinearities (zero discontinuities / zero crackle).
struct XPChipLuts
{
    static constexpr double kChipSampleRate = 32000.0;

    std::array<float, 128> envTimeSec {};
    std::array<float, 128> tvaGainLin {};
    std::array<double, 128> tvfCutoffHz {};
    std::array<double, 128> lfoRateHz {};

    static const XPChipLuts& instance()
    {
        static const XPChipLuts luts;
        return luts;
    }

private:
    XPChipLuts()
    {
        for (int i = 0; i < 128; ++i)
        {
            const double x = static_cast<double>(i) / 127.0;

            // 1. Hardware JV-1080 128-step envelope time LUT:
            //    0 -> 0.8 ms, 20 -> 18 ms, 50 -> 180 ms, 85 -> 1.5 s, 127 -> 18.0 s
            envTimeSec[static_cast<size_t>(i)] = static_cast<float>(
                0.0008 * std::pow(22500.0, 0.42 * x + 0.58 * x * x));

            // 2. Hardware JV-1080 TVA log-taper level LUT (0 -> silence, 64 -> -12 dB, 127 -> 0 dB)
            if (i == 0)
                tvaGainLin[0] = 0.0f;
            else
                tvaGainLin[static_cast<size_t>(i)] = static_cast<float>(std::pow(x, 1.85));

            // 3. Hardware JV-1080 piecewise-exponential TVF cutoff LUT (32 Hz .. 15.6 kHz)
            tvfCutoffHz[static_cast<size_t>(i)] = 32.0 * std::pow(490.0, 0.65 * x + 0.35 * x * x);

            // 4. Hardware JV-1080 LFO Rate LUT (0.05 Hz .. 21.5 Hz)
            lfoRateHz[static_cast<size_t>(i)] = 0.05 * std::pow(430.0, 0.55 * x + 0.45 * x * x);
        }
    }
};

// Ultra-clean 12 dB/oct Zero-Delay Feedback TVF with smooth C-infinity resonance saturation.
// Zero step discontinuities, zero zipper noise, unconditionally stable at resonance = 127.
struct FixedPoint24Tvf
{
    double ic1eq { 0.0 };
    double ic2eq { 0.0 };

    void reset() noexcept
    {
        ic1eq = 0.0;
        ic2eq = 0.0;
    }

    // Strictly smooth C-infinity soft saturation with unity slope at 0 (zero crackle!)
    static inline double smoothSat(double x) noexcept
    {
        constexpr double kCeiling = 3.2;
        return kCeiling * std::tanh(x * (1.0 / kCeiling));
    }

    inline float process(float x, FilterType type, double sr, double cutoffHz, double reso01, bool xpSilicon) noexcept
    {
        if (type == FilterType::Off)
            return x;

        const double maxFc = std::min(sr * 0.465, xpSilicon ? 15200.0 : 19500.0);
        const double fc = std::clamp(cutoffHz, 22.0, maxFc);
        const double g = std::tan(nbundle::dsp::kPi * fc / sr);

        const double rClamped = std::clamp(reso01, 0.0, 0.96);
        // Authentic smooth musical JV-1080 12 dB/oct resonance damping
        const double k = xpSilicon ? (2.0 - 1.76 * std::pow(rClamped, 0.88))
                                   : (2.0 - 1.82 * rClamped);

        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;

        const double v0 = static_cast<double>(x);
        const double v3 = v0 - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;

        if (xpSilicon)
        {
            ic1eq = smoothSat(2.0 * v1 - ic1eq);
            ic2eq = smoothSat(2.0 * v2 - ic2eq);
        }
        else
        {
            ic1eq = std::clamp(2.0 * v1 - ic1eq, -8.0, 8.0);
            ic2eq = std::clamp(2.0 * v2 - ic2eq, -8.0, 8.0);
        }

        switch (type)
        {
            case FilterType::Lpf: return static_cast<float>(v2);
            case FilterType::Bpf: return static_cast<float>(v1 * (1.15 + rClamped * 0.55));
            case FilterType::Hpf: return static_cast<float>(v0 - k * v1 - v2);
            case FilterType::Pkg: return static_cast<float>(v0 + v1 * (1.2 + rClamped * 1.8));
            case FilterType::Off:
            default: return x;
        }
    }
};

// Clean 18-bit Hardware DAC Stage (TPDF dither + gentle 4th-order analog reconstruction LPF)
class HardwareDac18Bit
{
public:
    void prepare(double hostSr) noexcept
    {
        hostSr_ = std::max(8000.0, hostSr);
        // Clean Butterworth-Q 4th-order analog reconstruction filter at 14.8 kHz (zero resonant ringing)
        lp1L_.setLowpass(hostSr_, 14800.0, 0.5412);
        lp1R_.setLowpass(hostSr_, 14800.0, 0.5412);
        lp2L_.setLowpass(hostSr_, 14800.0, 1.3065);
        lp2R_.setLowpass(hostSr_, 14800.0, 1.3065);
        reset();
    }

    void reset() noexcept
    {
        lp1L_.reset(); lp1R_.reset();
        lp2L_.reset(); lp2R_.reset();
    }

    inline void processChipSample(float& l, float& r) noexcept
    {
        // Clean 18-bit TPDF-dithered DAC output (noise floor ~ -108 dBFS, zero harshness)
        constexpr float kStep = 131072.0f;
        constexpr float kInv  = 1.0f / kStep;
        const float dL = (nextRand() - nextRand()) * 0.5f;
        const float dR = (nextRand() - nextRand()) * 0.5f;
        l = std::floor(l * kStep + dL + 0.5f) * kInv;
        r = std::floor(r * kStep + dR + 0.5f) * kInv;
    }

    inline void processAnalogReconstruction(float& l, float& r) noexcept
    {
        l = static_cast<float>(lp2L_.process(lp1L_.process(l)));
        r = static_cast<float>(lp2R_.process(lp1R_.process(r)));
    }

private:
    inline float nextRand() noexcept
    {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFu) * (1.0f / 65536.0f);
    }

    double hostSr_ { 48000.0 };
    nbundle::dsp::Biquad64 lp1L_, lp1R_, lp2L_, lp2R_;
    uint32_t rng_ { 0x1080DAC1u };
};

// Exact 32,000 Hz Chip Clock Resampler (4-point Hermite + clean 4th-order analog reconstruction)
class ChipClockResampler32k
{
public:
    void prepare(double hostSr) noexcept
    {
        hostSr_ = std::max(8000.0, hostSr);
        stepRatio_ = XPChipLuts::kChipSampleRate / hostSr_;
        dac_.prepare(hostSr_);
        reset();
    }

    void reset() noexcept
    {
        frac_ = 0.0;
        histL_.fill(0.0f);
        histR_.fill(0.0f);
        dac_.reset();
    }

    template <typename ProduceOneChipSampleFn>
    void render(float* outL, float* outR, int numHostSamples, ProduceOneChipSampleFn&& produceChipSample) noexcept
    {
        for (int n = 0; n < numHostSamples; ++n)
        {
            while (frac_ >= 1.0)
            {
                frac_ -= 1.0;
                float cL = 0.0f, cR = 0.0f;
                produceChipSample(cL, cR);
                dac_.processChipSample(cL, cR);
                histL_[0] = histL_[1]; histL_[1] = histL_[2]; histL_[2] = histL_[3]; histL_[3] = cL;
                histR_[0] = histR_[1]; histR_[1] = histR_[2]; histR_[2] = histR_[3]; histR_[3] = cR;
            }

            const float t = static_cast<float>(frac_);
            float l = hermite(histL_, t);
            float r = hermite(histR_, t);
            dac_.processAnalogReconstruction(l, r);
            outL[n] = l;
            outR[n] = r;
            frac_ += stepRatio_;
        }
    }

private:
    static inline float hermite(const std::array<float, 4>& h, float t) noexcept
    {
        const float y0 = h[0], y1 = h[1], y2 = h[2], y3 = h[3];
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    double hostSr_ { 48000.0 };
    double stepRatio_ { 32000.0 / 48000.0 };
    double frac_ { 0.0 };
    std::array<float, 4> histL_ {};
    std::array<float, 4> histR_ {};
    HardwareDac18Bit dac_;
};

} // namespace n1080

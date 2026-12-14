#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

namespace nbundle::dsp
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;

inline double dbToLin(double db) noexcept { return std::pow(10.0, db * 0.05); }
inline double linToDb(double lin) noexcept { return 20.0 * std::log10(std::max(1.0e-7, std::abs(lin))); }

inline float loadFloat(juce::AudioProcessorValueTreeState& state, const char* id, float defVal = 0.0f) noexcept
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return defVal;
}

inline bool loadBool(juce::AudioProcessorValueTreeState& state, const char* id, bool defVal = false) noexcept
{
    return loadFloat(state, id, defVal ? 1.0f : 0.0f) >= 0.5f;
}

inline int loadInt(juce::AudioProcessorValueTreeState& state, const char* id, int defVal = 0) noexcept
{
    return static_cast<int>(std::lround(loadFloat(state, id, static_cast<float>(defVal))));
}

inline void setParamPlain(juce::AudioProcessorValueTreeState& state, const char* id, float plainVal)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

// 64-bit Transposed Direct Form II Biquad
struct Biquad64
{
    double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 };
    double a1 { 0.0 }, a2 { 0.0 };
    double z1 { 0.0 }, z2 { 0.0 };

    void reset() noexcept { z1 = 0.0; z2 = 0.0; }
    void setUnity() noexcept { b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0; }

    inline double process(double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void setLowpass(double sr, double freqHz, double q = 0.70710678) noexcept
    {
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 10.0, fs * 0.48);
        const double w0 = kTwoPi * fc / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
        const double inv = 1.0 / (1.0 + alpha);
        b0 = 0.5 * (1.0 - cw) * inv;
        b1 = (1.0 - cw) * inv;
        b2 = 0.5 * (1.0 - cw) * inv;
        a1 = -2.0 * cw * inv;
        a2 = (1.0 - alpha) * inv;
    }

    void setHighpass(double sr, double freqHz, double q = 0.70710678) noexcept
    {
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 5.0, fs * 0.45);
        const double w0 = kTwoPi * fc / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
        const double inv = 1.0 / (1.0 + alpha);
        b0 = 0.5 * (1.0 + cw) * inv;
        b1 = -(1.0 + cw) * inv;
        b2 = 0.5 * (1.0 + cw) * inv;
        a1 = -2.0 * cw * inv;
        a2 = (1.0 - alpha) * inv;
    }

    void setBandpass(double sr, double freqHz, double q = 1.0) noexcept
    {
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 20.0, fs * 0.45);
        const double w0 = kTwoPi * fc / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::clamp(q, 0.3, 12.0));
        const double inv = 1.0 / (1.0 + alpha);
        b0 = alpha * inv;
        b1 = 0.0;
        b2 = -alpha * inv;
        a1 = -2.0 * cw * inv;
        a2 = (1.0 - alpha) * inv;
    }

    void setPeak(double sr, double freqHz, double q, double gainDb) noexcept
    {
        if (std::abs(gainDb) < 1.0e-4) { setUnity(); return; }
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 20.0, fs * 0.47);
        const double A = std::pow(10.0, gainDb * 0.025);
        const double w0 = kTwoPi * fc / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::clamp(q, 0.25, 16.0));
        const double inv = 1.0 / (1.0 + alpha / A);
        b0 = (1.0 + alpha * A) * inv;
        b1 = (-2.0 * cw) * inv;
        b2 = (1.0 - alpha * A) * inv;
        a1 = (-2.0 * cw) * inv;
        a2 = (1.0 - alpha / A) * inv;
    }

    void setShelf(double sr, double freqHz, double q, double gainDb, bool isHigh) noexcept
    {
        if (std::abs(gainDb) < 1.0e-4) { setUnity(); return; }
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 20.0, fs * 0.47);
        const double A = std::pow(10.0, gainDb * 0.025);
        const double w0 = kTwoPi * fc / fs;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::max(0.3, q));
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

        if (!isHigh)
        {
            const double inv = 1.0 / ((A + 1.0) + (A - 1.0) * cw + twoSqrtAAlpha);
            b0 = A * ((A + 1.0) - (A - 1.0) * cw + twoSqrtAAlpha) * inv;
            b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw) * inv;
            b2 = A * ((A + 1.0) - (A - 1.0) * cw - twoSqrtAAlpha) * inv;
            a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw) * inv;
            a2 = ((A + 1.0) + (A - 1.0) * cw - twoSqrtAAlpha) * inv;
        }
        else
        {
            const double inv = 1.0 / ((A + 1.0) - (A - 1.0) * cw + twoSqrtAAlpha);
            b0 = A * ((A + 1.0) + (A - 1.0) * cw + twoSqrtAAlpha) * inv;
            b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw) * inv;
            b2 = A * ((A + 1.0) + (A - 1.0) * cw - twoSqrtAAlpha) * inv;
            a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw) * inv;
            a2 = ((A + 1.0) - (A - 1.0) * cw - twoSqrtAAlpha) * inv;
        }
    }

    double magnitudeAt(double freqHz, double sr) const noexcept
    {
        const double w = kTwoPi * std::clamp(freqHz, 1.0, sr * 0.499) / std::max(8000.0, sr);
        const double c1 = std::cos(w), s1 = std::sin(w);
        const double c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
        const double nr = b0 + b1 * c1 + b2 * c2;
        const double ni = -(b1 * s1 + b2 * s2);
        const double dr = 1.0 + a1 * c1 + a2 * c2;
        const double di = -(a1 * s1 + a2 * s2);
        return std::sqrt((nr * nr + ni * ni) / std::max(1.0e-18, dr * dr + di * di));
    }
};

// 4th-order Linkwitz-Riley 3-band phase-coherent crossover (LR4: Low + Mid + High sums flat)
struct LinkwitzRiley3Band
{
    Biquad64 lp1a, lp1b, hp1a, hp1b;
    Biquad64 lp2a, lp2b, hp2a, hp2b;
    Biquad64 apLowA; // Allpass phase-match for Low band at fHigh

    void reset() noexcept
    {
        lp1a.reset(); lp1b.reset(); hp1a.reset(); hp1b.reset();
        lp2a.reset(); lp2b.reset(); hp2a.reset(); hp2b.reset();
        apLowA.reset();
    }

    void setCrossovers(double sr, double lowHz, double highHz) noexcept
    {
        const double f1 = std::clamp(lowHz, 40.0, std::min(1500.0, sr * 0.35));
        const double f2 = std::clamp(highHz, f1 * 1.6, std::min(14000.0, sr * 0.42));
        lp1a.setLowpass(sr, f1, 0.70710678);
        lp1b.setLowpass(sr, f1, 0.70710678);
        hp1a.setHighpass(sr, f1, 0.70710678);
        hp1b.setHighpass(sr, f1, 0.70710678);

        lp2a.setLowpass(sr, f2, 0.70710678);
        lp2b.setLowpass(sr, f2, 0.70710678);
        hp2a.setHighpass(sr, f2, 0.70710678);
        hp2b.setHighpass(sr, f2, 0.70710678);

        // Second-order allpass at f2 so Low matches Mid+High phase
        const double w0 = kTwoPi * f2 / std::max(8000.0, sr);
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * 0.70710678);
        const double inv = 1.0 / (1.0 + alpha);
        apLowA.b0 = (1.0 - alpha) * inv;
        apLowA.b1 = (-2.0 * cw) * inv;
        apLowA.b2 = (1.0 + alpha) * inv;
        apLowA.a1 = apLowA.b1;
        apLowA.a2 = apLowA.b0;
    }

    inline void process(double x, double& low, double& mid, double& high) noexcept
    {
        low = lp1b.process(lp1a.process(x));
        low = apLowA.process(low);
        const double rest = hp1b.process(hp1a.process(x));
        mid  = lp2b.process(lp2a.process(rest));
        high = hp2b.process(hp2a.process(rest));
    }
};

// First-order Antiderivative Antialiasing (ADAA1) tanh saturator
struct AdaaTanh
{
    double xPrev { 0.0 };
    bool initialized { false };

    void reset() noexcept { xPrev = 0.0; initialized = false; }

    static inline double logCoshSafe(double u) noexcept
    {
        const double au = std::abs(u);
        return au + std::log1p(std::exp(-2.0 * au)) - 0.693147180559945309417;
    }

    inline double process(double x, double bias = 0.0) noexcept
    {
        const double tb = (bias == 0.0) ? 0.0 : std::tanh(bias);
        if (!initialized)
        {
            initialized = true;
            xPrev = x;
            return std::tanh(x + bias) - tb;
        }
        const double dx = x - xPrev;
        double y = 0.0;
        if (std::abs(dx) < 1.0e-4)
        {
            const double xm = 0.5 * (x + xPrev);
            y = std::tanh(xm + bias) - tb;
        }
        else
        {
            const double F  = logCoshSafe(x + bias) - x * tb;
            const double Fp = logCoshSafe(xPrev + bias) - xPrev * tb;
            y = (F - Fp) / dx;
        }
        xPrev = x;
        return y;
    }
};

// 5 Hz DC blocker
struct DcBlocker
{
    double x1 { 0.0 }, y1 { 0.0 }, r { 0.9992 };
    void prepare(double sr, double cutoffHz = 5.0) noexcept
    {
        r = std::exp(-kTwoPi * cutoffHz / std::max(8000.0, sr));
    }
    void reset() noexcept { x1 = 0.0; y1 = 0.0; }
    inline double process(double x) noexcept
    {
        const double y = x - x1 + r * y1;
        x1 = x; y1 = y;
        return y;
    }
};

// Exact ITU-R BS.1770-4 K-Weighting filter for LUFS & perceptual 1:1 Auto-Gain
struct KWeightFilter
{
    Biquad64 highShelf;
    Biquad64 highPass;

    void prepare(double sr) noexcept
    {
        highShelf.setShelf(sr, 1681.974450955533, 0.7071067811865476, 4.0, true);
        highPass.setHighpass(sr, 38.13547087602444, 0.5003270373238773);
        reset();
    }
    void reset() noexcept { highShelf.reset(); highPass.reset(); }
    inline double process(double x) noexcept { return highPass.process(highShelf.process(x)); }
};

// Tempo-synced division helper (1/64 .. 1/1 + dotted + triplet)
inline constexpr std::array<const char*, 12> kSyncDivNames {
    "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/1"
};
inline constexpr std::array<double, 12> kSyncDivBeats {
    0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0
};

inline double syncDivisionToMs(int divIndex, double bpm) noexcept
{
    const int idx = std::clamp(divIndex, 0, static_cast<int>(kSyncDivBeats.size()) - 1);
    const double safeBpm = std::clamp(bpm, 30.0, 300.0);
    return (60000.0 / safeBpm) * kSyncDivBeats[static_cast<size_t>(idx)];
}

// Speaker & ear protection guard placed at the very end of processBlock().
// Bit-identical passthrough for all finite audio <= +12 dBFS (4.0 linear).
// Immediately catches NaN/Inf, catastrophic blowups (> +30 dBFS / 32.0), and runaway peaks (> +12 dBFS).
class OutputSafetyGuard
{
public:
    static constexpr float kSoftCeilingLin = 4.0f;   // +12.04 dBFS
    static constexpr float kPanicLin       = 32.0f;  // +30.10 dBFS

    void prepare(double sampleRate) noexcept
    {
        sr = std::max(8000.0, sampleRate);
        relCoeff = 1.0f - static_cast<float>(std::exp(-1.0 / (sr * 0.045))); // 45 ms smooth recovery
        reset();
    }

    void reset() noexcept
    {
        gain = 1.0f;
        holdSamples = 0;
    }

    void process(juce::AudioBuffer<float>& buffer) noexcept
    {
        const int numCh = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        if (numCh <= 0 || numSamples <= 0)
            return;

        for (int i = 0; i < numSamples; ++i)
        {
            float maxAbs = 0.0f;
            bool badSample = false;

            for (int ch = 0; ch < numCh; ++ch)
            {
                const float x = buffer.getSample(ch, i);
                if (!std::isfinite(x))
                {
                    badSample = true;
                    break;
                }
                const float ax = std::abs(x);
                if (ax > maxAbs)
                    maxAbs = ax;
            }

            if (badSample || maxAbs > kPanicLin)
            {
                gain = 0.0f;
                holdSamples = static_cast<int>(sr * 0.010); // 10 ms protective mute
                trippedCount.fetch_add(1, std::memory_order_relaxed);
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample(ch, i, 0.0f);
                continue;
            }

            if (holdSamples > 0)
            {
                --holdSamples;
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample(ch, i, 0.0f);
                continue;
            }

            if (maxAbs * gain > kSoftCeilingLin)
            {
                const float req = kSoftCeilingLin / std::max(1.0e-6f, maxAbs);
                if (req < gain)
                {
                    gain = req;
                    trippedCount.fetch_add(1, std::memory_order_relaxed);
                }
            }
            else if (gain < 0.9999f)
            {
                gain += relCoeff * (1.0f - gain);
                if (gain > 0.9999f)
                    gain = 1.0f;
            }

            if (gain < 1.0f)
            {
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample(ch, i, buffer.getSample(ch, i) * gain);
            }
        }
    }

    uint64_t getTrippedCount() const noexcept { return trippedCount.load(std::memory_order_relaxed); }

private:
    double sr { 48000.0 };
    float relCoeff { 0.00046f };
    float gain { 1.0f };
    int holdSamples { 0 };
    std::atomic<uint64_t> trippedCount { 0 };
};

// Lock-free async latency reporter: call report(samples) from processBlock() safely.
// Dispatches setLatencySamples() on the JUCE message thread only when latency changes.
class AsyncLatencyReporter : private juce::AsyncUpdater
{
public:
    explicit AsyncLatencyReporter(juce::AudioProcessor& ownerIn) noexcept
        : owner(ownerIn) {}

    ~AsyncLatencyReporter() override { cancelPendingUpdate(); }

    void report(int samples) noexcept
    {
        const int clamped = std::max(0, samples);
        const int prev = pendingLatency.exchange(clamped, std::memory_order_acq_rel);
        if (prev != clamped)
            triggerAsyncUpdate();
    }

    void reportImmediate(int samples)
    {
        const int clamped = std::max(0, samples);
        pendingLatency.store(clamped, std::memory_order_release);
        reportedLatency = clamped;
        owner.setLatencySamples(clamped);
    }

private:
    void handleAsyncUpdate() override
    {
        const int target = pendingLatency.load(std::memory_order_acquire);
        if (target >= 0 && target != reportedLatency)
        {
            reportedLatency = target;
            owner.setLatencySamples(target);
        }
    }

    juce::AudioProcessor& owner;
    std::atomic<int> pendingLatency { -1 };
    int reportedLatency { -1 };
};

// 64-bit Zero-Delay Feedback (TPT) State Variable Filter for artifact-free audio-rate modulation.
struct TptSvf64
{
    double ic1eq { 0.0 }, ic2eq { 0.0 };
    double g { 0.0 }, k { 1.41421356 }, a1 { 0.0 }, a2 { 0.0 }, a3 { 0.0 };
    double m0 { 1.0 }, m1 { 0.0 }, m2 { 0.0 };

    void reset() noexcept { ic1eq = 0.0; ic2eq = 0.0; }

    void setUnity() noexcept
    {
        m0 = 1.0; m1 = 0.0; m2 = 0.0;
    }

    void setPeak(double sr, double freqHz, double q, double gainDb) noexcept
    {
        if (std::abs(gainDb) < 1.0e-4) { setUnity(); return; }
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 15.0, fs * 0.47);
        const double A = std::pow(10.0, gainDb * 0.025);
        g = std::tan(kPi * fc / fs);
        k = 1.0 / (std::clamp(q, 0.25, 16.0) * A);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = 1.0;
        m1 = k * (A * A - 1.0);
        m2 = 0.0;
    }

    void setShelf(double sr, double freqHz, double q, double gainDb, bool isHigh) noexcept
    {
        if (std::abs(gainDb) < 1.0e-4) { setUnity(); return; }
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 15.0, fs * 0.47);
        const double A = std::pow(10.0, gainDb * 0.025);
        const double gBase = std::tan(kPi * fc / fs);
        k = 1.0 / std::clamp(q, 0.3, 12.0);
        if (!isHigh)
        {
            g = gBase / std::sqrt(A);
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            m0 = 1.0;
            m1 = k * (A - 1.0);
            m2 = A * A - 1.0;
        }
        else
        {
            g = gBase * std::sqrt(A);
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            m0 = A * A;
            m1 = k * (1.0 - A) * A;
            m2 = 1.0 - A * A;
        }
    }

    void setLowpass(double sr, double freqHz, double q = 0.70710678) noexcept
    {
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 10.0, fs * 0.47);
        g = std::tan(kPi * fc / fs);
        k = 1.0 / std::max(0.2, q);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = 0.0; m1 = 0.0; m2 = 1.0;
    }

    void setHighpass(double sr, double freqHz, double q = 0.70710678) noexcept
    {
        const double fs = std::max(8000.0, sr);
        const double fc = std::clamp(freqHz, 10.0, fs * 0.47);
        g = std::tan(kPi * fc / fs);
        k = 1.0 / std::max(0.2, q);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = 1.0; m1 = -k; m2 = -1.0;
    }

    inline double process(double v0) noexcept
    {
        const double v3 = v0 - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }
};

// ITU-R BS.1770-4 compliant 48-tap 4x polyphase Kaiser-sinc True Peak detector.
struct TruePeak4xFir
{
    static constexpr int kTapsPerPhase = 12;
    std::array<double, kTapsPerPhase> hist {};
    int writeIdx { 0 };

    // 3 fractional polyphase branches (0.25, 0.50, 0.75 sample), exact unity DC gain per branch
    static constexpr double kCoeffs[3][kTapsPerPhase] = {
        { -0.001080650588,  0.006400370919, -0.021625123437,  0.057746434066,
          -0.150654100012,  0.889746490163,  0.289680368340, -0.100073661456,
           0.041548952948, -0.015340150743,  0.004188653754, -0.000537583953 },
        { -0.000794791870,  0.006252555020, -0.023243140904,  0.064633062316,
          -0.165108162372,  0.614486416969,  0.629126895832, -0.177542231286,
           0.073497005473, -0.028397223270,  0.008548374179, -0.001458760087 },
        { -0.000232527645,  0.002935167345, -0.012277150314,  0.035964198590,
          -0.091863200555,  0.279612455567,  0.900341722485, -0.159973344094,
           0.064695017638, -0.025892573436,  0.008450661158, -0.001760426738 }
    };

    void reset() noexcept
    {
        hist.fill(0.0);
        writeIdx = 0;
    }

    inline double processSample(double x) noexcept
    {
        hist[static_cast<size_t>(writeIdx)] = x;
        double maxAbs = std::abs(x);

        for (int p = 0; p < 3; ++p)
        {
            double acc = 0.0;
            int idx = writeIdx;
            for (int k = 0; k < kTapsPerPhase; ++k)
            {
                acc += kCoeffs[p][k] * hist[static_cast<size_t>(idx)];
                if (--idx < 0) idx = kTapsPerPhase - 1;
            }
            const double a = std::abs(acc);
            if (a > maxAbs) maxAbs = a;
        }

        if (++writeIdx >= kTapsPerPhase) writeIdx = 0;
        return maxAbs;
    }
};
} // namespace nbundle::dsp

#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <juce_core/juce_core.h>

namespace NDuck::dsp
{
/** 64-bit RBJ biquad, transposed direct form II. */
struct Biquad
{
    double b0 { 1.0 }, b1 { 0.0 }, b2 { 0.0 }, a1 { 0.0 }, a2 { 0.0 };
    double z1 { 0.0 }, z2 { 0.0 };

    enum class Type { lowPass, highPass, bandPass };

    void reset() noexcept { z1 = z2 = 0.0; }

    void design(Type type, double sampleRate, double frequency, double q) noexcept
    {
        const double fs = juce::jmax(8000.0, sampleRate);
        frequency = juce::jlimit(5.0, fs * 0.49, frequency);
        q = juce::jmax(0.05, q);
        const double w0 = juce::MathConstants<double>::twoPi * frequency / fs;
        const double cosw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double invA0 = 1.0 / (1.0 + alpha);
        double nb0 = 0.0, nb1 = 0.0, nb2 = 0.0;

        switch (type)
        {
            case Type::lowPass:  nb0 = (1.0 - cosw) * 0.5; nb1 = 1.0 - cosw;    nb2 = nb0; break;
            case Type::highPass: nb0 = (1.0 + cosw) * 0.5; nb1 = -(1.0 + cosw); nb2 = nb0; break;
            case Type::bandPass: nb0 = alpha;              nb1 = 0.0;           nb2 = -alpha; break;
        }

        b0 = nb0 * invA0;
        b1 = nb1 * invA0;
        b2 = nb2 * invA0;
        a1 = -2.0 * cosw * invA0;
        a2 = (1.0 - alpha) * invA0;
    }

    double process(double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

/** 64-bit 4th-order Linkwitz-Riley crossover. lowPass + highPass sums to an allpass. */
struct LinkwitzRiley
{
    Biquad lp1, lp2, hp1, hp2;
    double frequency { -1.0 };
    double cachedSampleRate { -1.0 };

    void setFrequency(double sampleRate, double newFrequency) noexcept
    {
        if (std::abs(newFrequency - frequency) < 1.0e-3 && std::abs(sampleRate - cachedSampleRate) < 1.0e-3)
            return;

        frequency = newFrequency;
        cachedSampleRate = sampleRate;
        constexpr double butterworthQ = 0.70710678118654752;
        // design() keeps the filter state, so a frequency change does not click.
        for (auto* lp : { &lp1, &lp2 })
            lp->design(Biquad::Type::lowPass, sampleRate, frequency, butterworthQ);
        for (auto* hp : { &hp1, &hp2 })
            hp->design(Biquad::Type::highPass, sampleRate, frequency, butterworthQ);
    }

    void reset() noexcept
    {
        lp1.reset(); lp2.reset(); hp1.reset(); hp2.reset();
        frequency = -1.0; // force a redesign (sample rate may have changed)
        cachedSampleRate = -1.0;
    }

    void split(double x, double& low, double& high) noexcept
    {
        low = lp2.process(lp1.process(x));
        high = hp2.process(hp1.process(x));
    }

    void split(float x, float& low, float& high) noexcept
    {
        double l = 0.0, h = 0.0;
        split(static_cast<double>(x), l, h);
        low = static_cast<float>(l);
        high = static_cast<float>(h);
    }

    double allpass(double x) noexcept
    {
        double low = 0.0, high = 0.0;
        split(x, low, high);
        return low + high;
    }
};

/** 64-bit 12th-order Orchard-Bedrosian bilinear elliptic IIR Hilbert pair (6 first-order allpass
    sections per branch). Exact bilinear design for any sample rate (44.1-192 kHz) maintains
    90 deg +/- 0.7 deg quadrature accuracy from 20 Hz to 20 kHz, with identical group delay across
    real (branchA, 0 deg) and imag (branchB, +90 deg) so cos(t)*real + sin(t)*imag rotates cleanly. */
struct HilbertPair
{
    static constexpr size_t kSectionsPerBranch = 6;

    struct Section
    {
        double r { 0.0 };
        double x1 { 0.0 }, y1 { 0.0 };

        double process(double x) noexcept
        {
            // H(z) = (r - z^-1) / (1 - r * z^-1)
            const double y = r * (x + y1) - x1;
            x1 = x;
            y1 = y;
            return y;
        }
    };

    std::array<Section, kSectionsPerBranch> chainA {}, chainB {};

    HilbertPair() { prepare(48000.0); }

    void prepare(double sampleRate) noexcept
    {
        const double sr = juce::jmax(8000.0, sampleRate);
        constexpr double kPi = juce::MathConstants<double>::pi;
        const double wLo = std::tan(kPi * 15.0 / sr);
        const double wHi = std::tan(kPi * juce::jmin(20000.0, 0.46 * sr) / sr);
        const double k = juce::jlimit(1.0e-7, 0.999999, wLo / wHi);
        const double kp = std::sqrt(juce::jmax(1.0e-18, 1.0 - k * k));

        // Arithmetic-geometric mean sequence for K(kp) and Jacobi cn/sn via descending Landen transform.
        constexpr int kMaxAgm = 24;
        std::array<double, kMaxAgm> a {}, b {}, c {};
        a[0] = 1.0;
        b[0] = k;
        c[0] = kp;
        int n = 0;
        while (n + 1 < kMaxAgm && c[static_cast<size_t>(n)] > 1.0e-15)
        {
            const auto idx = static_cast<size_t>(n);
            a[idx + 1] = 0.5 * (a[idx] + b[idx]);
            b[idx + 1] = std::sqrt(a[idx] * b[idx]);
            c[idx + 1] = 0.5 * (a[idx] - b[idx]);
            ++n;
        }
        const double K = kPi / (2.0 * a[static_cast<size_t>(n)]);
        const double twoPowN = std::ldexp(1.0, n);

        constexpr int kTotalPoles = static_cast<int>(kSectionsPerBranch * 2);
        for (int m = 1; m <= kTotalPoles; ++m)
        {
            const double u = static_cast<double>(2 * m - 1) / static_cast<double>(2 * kTotalPoles) * K;
            double phi = twoPowN * a[static_cast<size_t>(n)] * u;
            for (int i = n; i >= 1; --i)
            {
                const double ratio = juce::jlimit(-1.0, 1.0, (c[static_cast<size_t>(i)] / a[static_cast<size_t>(i)]) * std::sin(phi));
                phi = 0.5 * (phi + std::asin(ratio));
            }
            const double s = std::sin(phi);
            const double pole = wHi * (std::cos(phi) / (std::abs(s) > 1.0e-15 ? s : 1.0e-15));
            const double r = juce::jlimit(-0.9999999, 0.9999999, (1.0 - pole) / (1.0 + pole));

            // Even m -> branchA (real, 0 deg); odd m -> branchB (imag, +90 deg relative to branchA).
            const size_t secIdx = static_cast<size_t>((m - 1) / 2);
            if ((m & 1) == 0)
                chainA[secIdx].r = r;
            else
                chainB[secIdx].r = r;
        }

        reset();
    }

    void reset() noexcept
    {
        for (auto* chain : { &chainA, &chainB })
            for (auto& s : *chain)
                s.x1 = s.y1 = 0.0;
    }

    void process(double x, double& real, double& imag) noexcept
    {
        double a = x;
        for (auto& s : chainA)
            a = s.process(a);

        double b = x;
        for (auto& s : chainB)
            b = s.process(b);

        real = a;
        imag = b;
    }

    void process(float x, float& real, float& imag) noexcept
    {
        double re = 0.0, im = 0.0;
        process(static_cast<double>(x), re, im);
        real = static_cast<float>(re);
        imag = static_cast<float>(im);
    }
};

/** Min/max waveform bins written by the audio thread and read by the UI.
    Bin index comes from a phase in [0, 1). */
template <int NumSignals, int NumBins>
class ScopeBank
{
public:
    static constexpr int kSignals = NumSignals;
    static constexpr int kBins = NumBins;

    void reset() noexcept
    {
        for (auto& s : lo) for (auto& v : s) v.store(0.0f, std::memory_order_relaxed);
        for (auto& s : hi) for (auto& v : s) v.store(0.0f, std::memory_order_relaxed);
        currentBin = -1;
    }

    void push(float phase, const std::array<float, NumSignals>& values) noexcept
    {
        const int bin = juce::jlimit(0, NumBins - 1, static_cast<int>(phase * static_cast<float>(NumBins)));

        if (bin != currentBin)
        {
            if (currentBin >= 0)
            {
                // Fill skipped bins (fast rates) so the trace has no holes.
                int distance = (bin - currentBin + NumBins) % NumBins;
                if (distance > NumBins / 8)
                    distance = 1;

                for (int step = 0; step < distance; ++step)
                    flush((currentBin + step) % NumBins);
            }

            currentBin = bin;
            runningLo = values;
            runningHi = values;
            return;
        }

        for (int s = 0; s < NumSignals; ++s)
        {
            runningLo[static_cast<size_t>(s)] = juce::jmin(runningLo[static_cast<size_t>(s)], values[static_cast<size_t>(s)]);
            runningHi[static_cast<size_t>(s)] = juce::jmax(runningHi[static_cast<size_t>(s)], values[static_cast<size_t>(s)]);
        }
    }

    float getLo(int signal, int bin) const noexcept { return lo[static_cast<size_t>(signal)][static_cast<size_t>(bin)].load(std::memory_order_relaxed); }
    float getHi(int signal, int bin) const noexcept { return hi[static_cast<size_t>(signal)][static_cast<size_t>(bin)].load(std::memory_order_relaxed); }

private:
    void flush(int bin) noexcept
    {
        for (int s = 0; s < NumSignals; ++s)
        {
            lo[static_cast<size_t>(s)][static_cast<size_t>(bin)].store(runningLo[static_cast<size_t>(s)], std::memory_order_relaxed);
            hi[static_cast<size_t>(s)][static_cast<size_t>(bin)].store(runningHi[static_cast<size_t>(s)], std::memory_order_relaxed);
        }
    }

    std::array<std::array<std::atomic<float>, NumBins>, NumSignals> lo {}, hi {};
    std::array<float, NumSignals> runningLo {}, runningHi {};
    int currentBin { -1 };
};
/** Waveform of one cycle, averaged over many cycles.

    The audio thread fills a back frame (mean value per bin) while the phase runs 0 -> 1. When the
    phase wraps, the whole frame is blended into the front frame (exponential average), so the UI
    sees a steady picture: one-off differences between hits and pixel-grid jitter average out,
    and what stays is the repeating kick/bass relation. If the bass phase really changes from hit
    to hit, its average shrinks - which is exactly what matters for phase alignment. */
template <int NumSignals, int NumBins>
class FrameScope
{
public:
    static constexpr int kSignals = NumSignals;
    static constexpr int kBins = NumBins;
    static constexpr float kAverage = 0.12f; // weight of the newest cycle (~8 cycles memory)

    void reset() noexcept
    {
        for (auto& s : front) for (auto& v : s) v.store(0.0f, std::memory_order_relaxed);
        hasFront = false;
        clearBack();
        lastPhase = 0.0f;
    }

    void push(float phase, const std::array<float, NumSignals>& values) noexcept
    {
        if (phase + 0.5f < lastPhase)
            publish(); // the cycle restarted
        lastPhase = phase;

        const auto bin = static_cast<size_t>(juce::jlimit(0, NumBins - 1, static_cast<int>(phase * static_cast<float>(NumBins))));
        for (size_t s = 0; s < static_cast<size_t>(NumSignals); ++s)
            sum[s][bin] += values[s];
        ++count[bin];
    }

    float getValue(int signal, int bin) const noexcept { return front[static_cast<size_t>(signal)][static_cast<size_t>(bin)].load(std::memory_order_relaxed); }
    uint32_t getFrameCount() const noexcept { return frames.load(std::memory_order_acquire); }

private:
    void publish() noexcept
    {
        int filled = 0;
        for (const auto c : count) filled += c > 0 ? 1 : 0;

        // Only whole cycles (skips the partial first one and stopped transport).
        if (filled > NumBins * 3 / 4)
        {
            const float weight = hasFront ? kAverage : 1.0f;
            for (size_t s = 0; s < static_cast<size_t>(NumSignals); ++s)
            {
                float previousMean = 0.0f;
                for (size_t b = 0; b < static_cast<size_t>(NumBins); ++b)
                {
                    // Bins the phase skipped (very fast rates) repeat the previous value.
                    const float mean = count[b] > 0 ? sum[s][b] / static_cast<float>(count[b]) : previousMean;
                    previousMean = mean;
                    const float old = front[s][b].load(std::memory_order_relaxed);
                    front[s][b].store(old + weight * (mean - old), std::memory_order_relaxed);
                }
            }
            hasFront = true;
            frames.fetch_add(1, std::memory_order_release);
        }

        clearBack();
    }

    void clearBack() noexcept
    {
        for (auto& s : sum) s.fill(0.0f);
        count.fill(0);
    }

    std::array<std::array<std::atomic<float>, NumBins>, NumSignals> front {};
    std::array<std::array<float, NumBins>, NumSignals> sum {};
    std::array<int, NumBins> count {};
    std::atomic<uint32_t> frames { 0 };
    bool hasFront { false };
    float lastPhase { 0.0f };
};
} // namespace NDuck::dsp

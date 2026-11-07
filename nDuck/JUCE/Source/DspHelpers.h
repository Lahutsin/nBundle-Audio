#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <juce_core/juce_core.h>

namespace NDuck::dsp
{
/** RBJ biquad, transposed direct form II. */
struct Biquad
{
    float b0 { 1.0f }, b1 { 0.0f }, b2 { 0.0f }, a1 { 0.0f }, a2 { 0.0f };
    float z1 { 0.0f }, z2 { 0.0f };

    enum class Type { lowPass, highPass, bandPass };

    void reset() noexcept { z1 = z2 = 0.0f; }

    void design(Type type, double sampleRate, double frequency, double q) noexcept
    {
        frequency = juce::jlimit(5.0, sampleRate * 0.49, frequency);
        q = juce::jmax(0.05, q);
        const double w0 = juce::MathConstants<double>::twoPi * frequency / sampleRate;
        const double cosw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        double nb0 = 0.0, nb1 = 0.0, nb2 = 0.0;

        switch (type)
        {
            case Type::lowPass:  nb0 = (1.0 - cosw) * 0.5; nb1 = 1.0 - cosw;    nb2 = nb0; break;
            case Type::highPass: nb0 = (1.0 + cosw) * 0.5; nb1 = -(1.0 + cosw); nb2 = nb0; break;
            case Type::bandPass: nb0 = alpha;              nb1 = 0.0;           nb2 = -alpha; break;
        }

        b0 = static_cast<float>(nb0 / a0);
        b1 = static_cast<float>(nb1 / a0);
        b2 = static_cast<float>(nb2 / a0);
        a1 = static_cast<float>(-2.0 * cosw / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    float process(float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

/** 4th-order Linkwitz-Riley crossover. lowPass + highPass sums to an allpass. */
struct LinkwitzRiley
{
    Biquad lp1, lp2, hp1, hp2;
    double frequency { -1.0 };

    void setFrequency(double sampleRate, double newFrequency) noexcept
    {
        if (std::abs(newFrequency - frequency) < 1.0e-3)
            return;

        frequency = newFrequency;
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
    }

    void split(float x, float& low, float& high) noexcept
    {
        low = lp2.process(lp1.process(x));
        high = hp2.process(hp1.process(x));
    }

    float allpass(float x) noexcept
    {
        float low, high;
        split(x, low, high);
        return low + high;
    }
};

/** Pair of allpass chains whose outputs are 90 degrees apart over ~15 Hz .. 0.45 fs
    (Olli Niemitalo's 8th-order IIR Hilbert design). real and imag share the same
    group delay, so cos(t) * real + sin(t) * imag rotates the phase by t at every frequency. */
struct HilbertPair
{
    struct Section
    {
        float c { 0.0f };
        float x1 { 0.0f }, x2 { 0.0f }, y1 { 0.0f }, y2 { 0.0f };

        float process(float x) noexcept
        {
            const float y = c * (x + y2) - x2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };

    std::array<Section, 4> chainA, chainB;
    float delayedReal { 0.0f };

    HilbertPair()
    {
        constexpr std::array<double, 4> a { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        constexpr std::array<double, 4> b { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        for (size_t i = 0; i < 4; ++i)
        {
            chainA[i].c = static_cast<float>(a[i] * a[i]);
            chainB[i].c = static_cast<float>(b[i] * b[i]);
        }
    }

    void reset() noexcept
    {
        for (auto* chain : { &chainA, &chainB })
            for (auto& s : *chain)
                s.x1 = s.x2 = s.y1 = s.y2 = 0.0f;
        delayedReal = 0.0f;
    }

    void process(float x, float& real, float& imag) noexcept
    {
        // The one-sample delay belongs to chain A: A(x) z^-1 and B(x) are 90 degrees apart
        // within +-1.7 degrees from 20 Hz to 20 kHz at 48 kHz.
        float a = x;
        for (auto& s : chainA)
            a = s.process(a);

        imag = x;
        for (auto& s : chainB)
            imag = s.process(imag);

        real = delayedReal;
        delayedReal = a;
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

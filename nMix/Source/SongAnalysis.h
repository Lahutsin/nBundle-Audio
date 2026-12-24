#pragma once

#include "GenreTargets.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace NMix
{
using BandPower = std::array<double, kSpecBands>;
inline constexpr int zoneBounds[] { 1, 8, 15, 23, 29 };

struct StereoFrame
{
    BandPower spectrum {};
    double power {}, sidePower {}, leftPower {};
    float peak {};
    int samples {};
};

// The scan, reference reader and feed-forward EQ share one band definition.
// Average channel powers, so side-only material contributes at its actual level.
class StereoAnalyser
{
public:
    void prepare(double sr, bool live = false)
    {
        int order = live ? 11 : 13;
        while (sr / (1 << order) > (live ? 25.0 : 6.25) && order < 15) ++order;
        size = 1 << order;
        hop = size / 4;
        fft = std::make_unique<juce::dsp::FFT>(order);
        for (auto& ch : ring) ch.resize(size);
        work.resize(2 * size);
        window.resize(size);
        double sumSq = 0;
        for (int i = 0; i < size; ++i)
        {
            const auto w = static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / size));
            window[i] = w;
            sumSq += w * w;
        }
        // The factor 2 for positive frequencies cancels the stereo average.
        norm = 1.0 / (size * sumSq);
        // A live bin spans about 23 Hz. Several bass bands share one bin.
        // Integrate the part of each bin inside the band, conserving its power.
        // Bin k covers [k, k+1) in these half-bin-shifted coordinates.
        binWeights.clear();
        binWeights.reserve(size / 2 + kSpecBands);
        auto boundary = [&](double hz) { return std::clamp(hz * size / sr + 0.5, 1.0, size * 0.5); };
        double lower = boundary(20);
        for (int b = 0; b < kSpecBands; ++b)
        {
            const double upper = boundary(b + 1 == kSpecBands ? 20000.0
                : std::sqrt(kBandCentersHz[b] * kBandCentersHz[b + 1]));
            firstBin[b] = static_cast<int>(lower);
            for (int k = firstBin[b]; k < upper; ++k)
                binWeights.push_back(std::min(k + 1.0, upper) - std::max(double(k), lower));
            weightEnd[b] = static_cast<int>(binWeights.size());
            lower = upper;
        }
        reset();
    }

    void reset() noexcept
    {
        pos = count = available = 0;
        current = {};
    }

    bool push(float l, float r, StereoFrame& frame) noexcept
    {
        ring[0][pos] = l;
        ring[1][pos] = r;
        pos = (pos + 1) & (size - 1);
        available = std::min(size, available + 1);
        const double a = l, b = r;
        current.leftPower += a * a;
        current.power += 0.5 * (a * a + b * b);
        current.sidePower += 0.25 * (a - b) * (a - b);
        current.peak = std::max({ current.peak, std::abs(l), std::abs(r) });
        if (++count < hop) return false;
        current.samples = hop;
        current.power /= hop;
        current.leftPower /= hop;
        current.sidePower /= hop;
        // The beginning of a new scan is zero-padded. Never read the previous song.
        for (const auto& ch : ring)
        {
            std::fill_n(work.begin(), size - available, 0.0f);
            for (int i = size - available; i < size; ++i)
                work[i] = ch[(pos + i) & (size - 1)] * window[i];
            fft->performRealOnlyForwardTransform(work.data(), true);
            int weight = 0;
            for (int band = 0; band < kSpecBands; ++band)
            {
                double p = 0;
                for (int k = firstBin[band]; weight < weightEnd[band]; ++k, ++weight)
                {
                    const double re = work[k * 2], im = work[k * 2 + 1];
                    p += binWeights[weight] * (re * re + im * im);
                }
                current.spectrum[band] += p * norm;
            }
        }
        frame = current;
        count = 0;
        current = {};
        return true;
    }

    int hopSize() const noexcept { return hop; }

private:
    int size {}, hop {}, pos {}, count {}, available {};
    double norm {};
    std::array<int, kSpecBands> firstBin {}, weightEnd {};
    std::vector<double> binWeights;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::array<std::vector<float>, 2> ring;
    std::vector<float> work, window;
    StereoFrame current {};
};

inline float powerDb(double p) noexcept
{
    return static_cast<float>(10.0 * std::log10(std::max(1.0e-12, p)));
}

struct SongScan
{
    // Global totals cover the whole pass. A bounded history retains the timing
    // of simultaneous peaks and parts, including the gaps between phrases.
    struct Section
    {
        int64_t key {};
        float peak {};
        float power {};
        std::array<float, 4> zones {};
    };
    static constexpr size_t capacity = 2048;
    std::array<Section, capacity> sections {};
    BandPower spectrum {};
    std::array<uint64_t, 81> levelCounts {};
    uint64_t frames {}, activeSamples {}, spectralFrames {};
    double energy {}, sideEnergy {}, leftEnergy {};
    float peak {};

    void add(const StereoFrame& f, int64_t endSample, double sr) noexcept
    {
        constexpr double gate = 3.16227766e-6; // -55 dBFS
        double sum = 0;
        for (double p : f.spectrum) sum += p;
        // The Hann window lags the hop meter. Keep its tail for short drum hits.
        if (sum > gate)
        {
            for (size_t b = 0; b < spectrum.size(); ++b) spectrum[b] += f.spectrum[b];
            ++spectralFrames;
        }
        if (f.power <= gate) return;
        ++frames;
        activeSamples += f.samples;
        peak = std::max(peak, f.peak);
        energy += f.power;
        sideEnergy += f.sidePower;
        leftEnergy += f.leftPower;
        ++levelCounts[std::clamp(static_cast<int>(std::round(powerDb(f.power))) + 60, 0, 80)];

        const auto key = static_cast<int64_t>(std::floor((endSample - f.samples * 0.5) / (0.4 * sr)));
        auto& part = sections[static_cast<size_t>(key) % capacity];
        if (part.key != key) part = { key };
        part.peak = std::max(part.peak, f.peak);
        part.power += static_cast<float>(f.power);
        for (int z = 0; z < 4; ++z)
            for (int b = zoneBounds[z]; b < zoneBounds[z + 1]; ++b)
                part.zones[z] += static_cast<float>(f.spectrum[b]);
    }

    float levelAt(double quantile) const noexcept
    {
        const auto rank = static_cast<uint64_t>(quantile * (frames ? frames - 1 : 0));
        uint64_t n = 0;
        for (size_t i = 0; i < levelCounts.size(); ++i)
            if ((n += levelCounts[i]) > rank) return static_cast<float>(i) - 60.0f;
        return -60.0f;
    }
    float rmsDb() const noexcept { return frames ? powerDb(energy / frames) : -60.0f; }
    float peakDb() const noexcept { return powerDb(static_cast<double>(peak) * peak); }
    float sideFraction() const noexcept { return static_cast<float>(sideEnergy / std::max(energy, 1.0e-12)); }
};
} // namespace NMix

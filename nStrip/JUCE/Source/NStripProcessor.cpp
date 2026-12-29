#include "NStripProcessor.h"
#include <algorithm>
#include <cstring>

namespace NStrip
{
namespace
{
inline double dbToLin(double db) noexcept
{
    return std::pow(10.0, db * 0.05);
}

inline double linToDb(double lin) noexcept
{
    return 20.0 * std::log10(std::max(1.0e-9, lin));
}

inline float loadFloat(juce::AudioProcessorValueTreeState& state, const char* id, float defVal = 0.0f) noexcept
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return defVal;
}

inline bool loadBool(juce::AudioProcessorValueTreeState& state, const char* id, bool defVal = false) noexcept
{
    return loadFloat(state, id, defVal ? 1.0f : 0.0f) > 0.5f;
}

inline int loadInt(juce::AudioProcessorValueTreeState& state, const char* id, int defVal = 0) noexcept
{
    return static_cast<int>(std::lround(loadFloat(state, id, static_cast<float>(defVal))));
}

inline bool bandAppliesToChannel(int placement, int ch, int numChannels) noexcept
{
    if (numChannels <= 1)
        return placement != params::eqPlaceSide;
    if (placement == params::eqPlaceMid)
        return ch == 0;
    if (placement == params::eqPlaceSide)
        return ch == 1;
    return true;
}
} // namespace

// ============================================================================
// Biquad64 Magnitude & Filter Designers (64-bit Vicanek Analog-Matched)
// ============================================================================
double Processor::Biquad64::magnitudeAt(double freqHz, double sr) const noexcept
{
    const double w = 2.0 * juce::MathConstants<double>::pi * std::clamp(freqHz, 1.0, sr * 0.499) / sr;
    const double cw = std::cos(w);
    const double sw = std::sin(w);
    const double c2w = std::cos(2.0 * w);
    const double s2w = std::sin(2.0 * w);

    const double numRe = b0 + b1 * cw + b2 * c2w;
    const double numIm = -(b1 * sw + b2 * s2w);
    const double denRe = 1.0 + a1 * cw + a2 * c2w;
    const double denIm = -(a1 * sw + a2 * s2w);

    const double numMag2 = numRe * numRe + numIm * numIm;
    const double denMag2 = std::max(1.0e-24, denRe * denRe + denIm * denIm);
    return std::sqrt(numMag2 / denMag2);
}

void Processor::designFirstOrderHpf(Biquad64& bq, double sr, double freqHz) noexcept
{
    const double fc = std::clamp(freqHz, 5.0, sr * 0.45);
    const double k = std::tan(juce::MathConstants<double>::pi * fc / sr);
    const double inv = 1.0 / (1.0 + k);
    bq.b0 = inv;
    bq.b1 = -inv;
    bq.b2 = 0.0;
    bq.a1 = (k - 1.0) * inv;
    bq.a2 = 0.0;
}

void Processor::designFirstOrderLpf(Biquad64& bq, double sr, double freqHz) noexcept
{
    const double fc = std::clamp(freqHz, 20.0, sr * 0.48);
    const double k = std::tan(juce::MathConstants<double>::pi * fc / sr);
    const double inv = 1.0 / (1.0 + k);
    bq.b0 = k * inv;
    bq.b1 = k * inv;
    bq.b2 = 0.0;
    bq.a1 = (k - 1.0) * inv;
    bq.a2 = 0.0;
}

void Processor::designButterworthHpf(std::array<Biquad64, 2>& stages, double sr, double freqHz, int slopeIdx) noexcept
{
    const double fc = std::clamp(freqHz, 10.0, sr * 0.45);
    auto make2nd = [&](Biquad64& bq, double q) {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double inv = 1.0 / (1.0 + alpha);
        bq.b0 = (1.0 + cw) * 0.5 * inv;
        bq.b1 = -(1.0 + cw) * inv;
        bq.b2 = (1.0 + cw) * 0.5 * inv;
        bq.a1 = (-2.0 * cw) * inv;
        bq.a2 = (1.0 - alpha) * inv;
    };

    if (slopeIdx == 0) // 6 dB/oct
    {
        designFirstOrderHpf(stages[0], sr, fc);
        stages[1].setUnity();
    }
    else if (slopeIdx == 1) // 12 dB/oct
    {
        make2nd(stages[0], 0.7071067811865476);
        stages[1].setUnity();
    }
    else if (slopeIdx == 2) // 18 dB/oct (classic console)
    {
        make2nd(stages[0], 1.0);
        designFirstOrderHpf(stages[1], sr, fc);
    }
    else // 24 dB/oct
    {
        make2nd(stages[0], 0.541196100146197);
        make2nd(stages[1], 1.3065629648763766);
    }
}

void Processor::designButterworthLpf(std::array<Biquad64, 2>& stages, double sr, double freqHz, int slopeIdx) noexcept
{
    const double fc = std::clamp(freqHz, 200.0, sr * 0.47);
    auto make2nd = [&](Biquad64& bq, double q) {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double inv = 1.0 / (1.0 + alpha);
        bq.b0 = (1.0 - cw) * 0.5 * inv;
        bq.b1 = (1.0 - cw) * inv;
        bq.b2 = (1.0 - cw) * 0.5 * inv;
        bq.a1 = (-2.0 * cw) * inv;
        bq.a2 = (1.0 - alpha) * inv;
    };

    if (slopeIdx == 0)
    {
        designFirstOrderLpf(stages[0], sr, fc);
        stages[1].setUnity();
    }
    else if (slopeIdx == 1)
    {
        make2nd(stages[0], 0.7071067811865476);
        stages[1].setUnity();
    }
    else if (slopeIdx == 2)
    {
        make2nd(stages[0], 1.0);
        designFirstOrderLpf(stages[1], sr, fc);
    }
    else
    {
        make2nd(stages[0], 0.541196100146197);
        make2nd(stages[1], 1.3065629648763766);
    }
}

void Processor::designVicanekPeak(Biquad64& bq, double sr, double freqHz, double q, double gainDb) noexcept
{
    if (std::abs(gainDb) < 0.005)
    {
        bq.setUnity();
        return;
    }

    const double fc = std::clamp(freqHz, 15.0, sr * 0.47);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double G = dbToLin(gainDb);
    const double sqrtG = std::sqrt(G);
    const double qSafe = std::clamp(q, 0.25, 12.0);

    // Martin Vicanek matched peaking filter (zero Nyquist cramping)
    const double bw = w0 / (qSafe * sqrtG);
    const double a1 = -2.0 * std::exp(-0.5 * bw) * std::cos(std::sqrt(std::max(0.0, 1.0 - 1.0 / (4.0 * qSafe * qSafe * G))) * w0);
    const double a2 = std::exp(-bw);

    const double phi0 = 1.0 - std::sin(0.5 * w0) * std::sin(0.5 * w0);
    const double phi1 = std::sin(0.5 * w0) * std::sin(0.5 * w0);
    const double phi2 = 4.0 * phi0 * phi1;

    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
    const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double A2 = -4.0 * a2;

    const double B0 = A0;
    const double R1 = (A0 * phi0 + A1 * phi1 + A2 * phi2) * G * G;
    const double R2 = (-A0 + A1 + 4.0 * (phi0 - phi1) * A2) * G * G;

    // Match Nyquist gain to analog prototype at pi
    const double fNyqRatio = (sr * 0.5) / fc;
    const double xNyq = fNyqRatio - 1.0 / fNyqRatio;
    const double numNyq = xNyq * xNyq + (G / (qSafe * qSafe));
    const double denNyq = xNyq * xNyq + (1.0 / (G * qSafe * qSafe));
    const double gNyq2 = numNyq / std::max(1.0e-12, denNyq);
    const double B1 = A1 * gNyq2;

    const double B2 = (R1 - B0 * phi0 - B1 * phi1) / std::max(1.0e-12, phi2);
    (void) R2;

    const double sB0 = std::sqrt(std::max(0.0, B0));
    const double sB1 = std::sqrt(std::max(0.0, B1));
    const double W = 0.5 * (sB0 + sB1);
    const double disc = std::max(0.0, W * W + B2);
    const double b0 = 0.5 * (W + std::sqrt(disc));
    const double b1 = 0.5 * (sB0 - sB1);
    const double b2 = W - b0;

    bq.b0 = b0;
    bq.b1 = b1;
    bq.b2 = b2;
    bq.a1 = a1;
    bq.a2 = a2;
}

void Processor::designVicanekHighShelf(Biquad64& bq, double sr, double freqHz, double slopeQ, double gainDb) noexcept
{
    if (std::abs(gainDb) < 0.005)
    {
        bq.setUnity();
        return;
    }

    const double fs = std::max(8000.0, sr);
    const double fc = std::clamp(freqHz, 15.0, fs * 0.47);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / fs;
    const double G  = dbToLin(gainDb);
    const double A  = std::sqrt(G);
    const double qSafe = std::clamp(slopeQ, 0.35, 2.5);

    // Analog high-shelf squared magnitude at Nyquist (eliminates bilinear Nyquist cramping at 1x OS)
    const double fNyqRatio = (fs * 0.5) / fc;
    const double u = fNyqRatio * fNyqRatio;
    const double numNyq = (A * u - 1.0 / A) * (A * u - 1.0 / A) + (u / (qSafe * qSafe));
    const double denNyq = (u / A - A) * (u / A - A) + (u / (qSafe * qSafe));
    const double gNyq2  = G * (numNyq / std::max(1.0e-12, denNyq));

    // Matched-z stable poles
    const double wp = std::min(w0 * (G >= 1.0 ? A : (1.0 / A)), juce::MathConstants<double>::pi * 0.94);
    const double rp = std::exp(-wp / (2.0 * qSafe));
    double a1 = 0.0;
    const double a2 = rp * rp;
    const double inv4Q2 = 1.0 / (4.0 * qSafe * qSafe);
    if (inv4Q2 < 1.0)
        a1 = -2.0 * rp * std::cos(wp * std::sqrt(1.0 - inv4Q2));
    else
        a1 = -2.0 * rp * std::cosh(wp * std::sqrt(inv4Q2 - 1.0));

    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
    const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double A2 = -4.0 * a2;

    const double sHalf = std::sin(0.5 * w0);
    const double phi1  = sHalf * sHalf;
    const double phi0  = 1.0 - phi1;
    const double phi2  = 4.0 * phi0 * phi1;

    // Match DC = 1.0, Nyquist = gNyq2, and corner w0 = G (half-dB gain)
    const double B0 = A0;
    const double B1 = A1 * gNyq2;
    const double R1 = (A0 * phi0 + A1 * phi1 + A2 * phi2) * G;
    const double B2 = (R1 - B0 * phi0 - B1 * phi1) / std::max(1.0e-12, phi2);

    const double sB0  = std::sqrt(std::max(0.0, B0));
    const double sB1  = std::sqrt(std::max(0.0, B1));
    const double W    = 0.5 * (sB0 + sB1);
    const double disc = std::max(0.0, W * W + B2);
    const double b0   = 0.5 * (W + std::sqrt(disc));
    const double b1   = 0.5 * (sB0 - sB1);
    const double b2   = W - b0;

    bq.b0 = b0;
    bq.b1 = b1;
    bq.b2 = b2;
    bq.a1 = a1;
    bq.a2 = a2;
}

void Processor::designAnalogShelf(Biquad64& bq, double sr, double freqHz, double slopeQ, double gainDb, bool isHighShelf) noexcept
{
    if (std::abs(gainDb) < 0.005)
    {
        bq.setUnity();
        return;
    }

    const double fc = std::clamp(freqHz, 15.0, sr * 0.47);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double qSafe = std::clamp(slopeQ, 0.35, 2.5);
    const double alpha = sw / (2.0 * qSafe);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    if (!isHighShelf)
    {
        const double a0 = (A + 1.0) + (A - 1.0) * cw + twoSqrtAAlpha;
        const double inv = 1.0 / a0;
        bq.b0 = A * ((A + 1.0) - (A - 1.0) * cw + twoSqrtAAlpha) * inv;
        bq.b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw) * inv;
        bq.b2 = A * ((A + 1.0) - (A - 1.0) * cw - twoSqrtAAlpha) * inv;
        bq.a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw) * inv;
        bq.a2 = ((A + 1.0) + (A - 1.0) * cw - twoSqrtAAlpha) * inv;
    }
    else
    {
        const double a0 = (A + 1.0) - (A - 1.0) * cw + twoSqrtAAlpha;
        const double inv = 1.0 / a0;
        bq.b0 = A * ((A + 1.0) + (A - 1.0) * cw + twoSqrtAAlpha) * inv;
        bq.b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw) * inv;
        bq.b2 = A * ((A + 1.0) + (A - 1.0) * cw - twoSqrtAAlpha) * inv;
        bq.a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw) * inv;
        bq.a2 = ((A + 1.0) - (A - 1.0) * cw - twoSqrtAAlpha) * inv;
    }
}

void Processor::designDetectorBandpass(Biquad64& bq, double sr, double freqHz, double q) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double fc = std::clamp(freqHz, 20.0, fs * 0.45);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / fs;
    const double cw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::clamp(q, 0.4, 8.0));
    const double inv = 1.0 / (1.0 + alpha);
    bq.b0 = alpha * inv;
    bq.b1 = 0.0;
    bq.b2 = -alpha * inv;
    bq.a1 = -2.0 * cw * inv;
    bq.a2 = (1.0 - alpha) * inv;
}

void Processor::designSecondOrderLpf(Biquad64& bq, double sr, double freqHz, double q) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double fc = std::clamp(freqHz, 20.0, fs * 0.48);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / fs;
    const double cw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
    const double inv = 1.0 / (1.0 + alpha);
    bq.b0 = 0.5 * (1.0 - cw) * inv;
    bq.b1 = (1.0 - cw) * inv;
    bq.b2 = 0.5 * (1.0 - cw) * inv;
    bq.a1 = -2.0 * cw * inv;
    bq.a2 = (1.0 - alpha) * inv;
}

void Processor::designSecondOrderHpf(Biquad64& bq, double sr, double freqHz, double q) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double fc = std::clamp(freqHz, 20.0, fs * 0.45);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / fs;
    const double cw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
    const double inv = 1.0 / (1.0 + alpha);
    bq.b0 = 0.5 * (1.0 + cw) * inv;
    bq.b1 = -(1.0 + cw) * inv;
    bq.b2 = 0.5 * (1.0 + cw) * inv;
    bq.a1 = -2.0 * cw * inv;
    bq.a2 = (1.0 - alpha) * inv;
}

void Processor::designEqBandForChannel(int ch, int bandIdx, double osRate, int voicing, bool analogTol,
                                       bool enabled, bool bell, double freqHz, double q, double totalGainDb) noexcept
{
    auto& fc = filterCh[static_cast<size_t>(ch)];
    const double fTol = (analogTol && ch == 1) ? 1.014 : 1.0;
    const double gTol = (analogTol && ch == 1) ? 0.985 : 1.0;
    const double effGain = enabled ? (totalGainDb * gTol) : 0.0;

    // TPT SVF stays continuous across 0 dB (zero state clicks during audio-rate Dynamic EQ modulation)
    if (bandIdx == 0)
    {
        if (bell)
        {
            double qEff = 1.0;
            if (voicing == params::eqVint76)      qEff = 0.85;
            else if (voicing == params::eqWide90) qEff = 0.75;
            else if (voicing == params::eqClassA) qEff = 0.65;
            else if (voicing == params::eqUsaPq)  qEff = 0.70 + 0.065 * std::abs(effGain);
            fc.eqBands[0].setPeak(osRate, freqHz * fTol, qEff, effGain);
            fc.lfShoulderDip.setUnity();
        }
        else
        {
            double shelfQ = 0.7071;
            if (voicing == params::eqVint76)      shelfQ = 0.78;
            else if (voicing == params::eqWide90) shelfQ = 0.65;
            else if (voicing == params::eqClassA) shelfQ = 0.58;
            else if (voicing == params::eqUsaPq)  shelfQ = 0.85;
            fc.eqBands[0].setShelf(osRate, freqHz * fTol, shelfQ, effGain, false);
            if (voicing == params::eqVint76 && std::abs(effGain) > 0.005)
                fc.lfShoulderDip.setPeak(osRate, std::min(freqHz * 2.15 * fTol, osRate * 0.42), 1.35, -effGain * 0.14);
            else
                fc.lfShoulderDip.setUnity();
        }
    }
    else if (bandIdx == 1 || bandIdx == 2)
    {
        double qEff = q;
        if (voicing == params::eqVint76)      qEff = q * ((bandIdx == 1 ? 0.78 : 0.80) + 0.032 * std::abs(effGain));
        else if (voicing == params::eqWide90) qEff = q * 0.92;
        else if (voicing == params::eqClassA) qEff = q * 0.72;
        else if (voicing == params::eqUsaPq)  qEff = q * (0.65 + 0.095 * std::abs(effGain));
        fc.eqBands[static_cast<size_t>(bandIdx)].setPeak(osRate, freqHz * fTol, qEff, effGain);
    }
    else // bandIdx == 3 (HF)
    {
        if (bell)
        {
            double qEff = 1.0;
            if (voicing == params::eqVint76)      qEff = 0.85;
            else if (voicing == params::eqWide90) qEff = 0.75;
            else if (voicing == params::eqClassA) qEff = 0.65;
            else if (voicing == params::eqUsaPq)  qEff = 0.70 + 0.065 * std::abs(effGain);
            fc.eqBands[3].setPeak(osRate, freqHz * fTol, qEff, effGain);
            fc.hfShoulderDip.setUnity();
        }
        else
        {
            double shelfQ = 0.7071;
            if (voicing == params::eqVint76)      shelfQ = 0.78;
            else if (voicing == params::eqWide90) shelfQ = 0.64;
            else if (voicing == params::eqClassA) shelfQ = 0.56;
            else if (voicing == params::eqUsaPq)  shelfQ = 0.85;
            fc.eqBands[3].setShelf(osRate, freqHz * fTol, shelfQ, effGain, true);
            if (voicing == params::eqVint76 && std::abs(effGain) > 0.005)
                fc.hfShoulderDip.setPeak(osRate, std::max(400.0, freqHz * 0.46 * fTol), 1.35, -effGain * 0.13);
            else
                fc.hfShoulderDip.setUnity();
        }
    }
}

void Processor::KWeightFilter::prepare(double sr) noexcept
{
    // Exact ITU-R BS.1770-4 K-weighting (matches nComp)
    // Stage 1: +4 dB High-Shelf at 1681.97445 Hz, Q = 0.70710678
    designAnalogShelf(highShelf, sr, 1681.974450955533, 0.7071067811865476, 4.0, true);

    // Stage 2: 2nd-order High-Pass at 38.13547 Hz, Q = 0.50032704
    const double fc = std::min(38.13547087602444, sr * 0.45);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * 0.5003270373238773);
    const double inv = 1.0 / (1.0 + alpha);
    highPass.b0 = (1.0 + cw) * 0.5 * inv;
    highPass.b1 = -(1.0 + cw) * inv;
    highPass.b2 = (1.0 + cw) * 0.5 * inv;
    highPass.a1 = (-2.0 * cw) * inv;
    highPass.a2 = (1.0 - alpha) * inv;

    reset();
}

// ============================================================================
// Processor Lifecycle
// ============================================================================
Processor::Processor()
{
    for (int i = 0; i < 4; ++i)
    {
        if (i > 0)
        {
            oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>>(
                2, i, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
            scOversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>>(
                2, i, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
        }
    }
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& state) noexcept
{
    pCache.stripIn.bind(state, params::stripIn, 1.0f);
    pCache.oversampling.bind(state, params::oversampling, 1.0f);
    pCache.autoGain.bind(state, params::autoGain, 0.0f);
    pCache.delta.bind(state, params::delta, 0.0f);
    pCache.scListen.bind(state, params::scListen, 0.0f);
    pCache.globalMix.bind(state, params::globalMix, 100.0f);
    pCache.outputGain.bind(state, params::outputGain, 0.0f);
    pCache.outDrive.bind(state, params::outDrive, 12.0f);
    pCache.softClip.bind(state, params::softClip, 0.0f);

    pCache.extSc.bind(state, params::extSc, 0.0f);
    pCache.eqPreDyn.bind(state, params::eqPreDyn, 0.0f);
    pCache.filtToSc.bind(state, params::filtToSc, 0.0f);
    pCache.eqToSc.bind(state, params::eqToSc, 0.0f);
    pCache.msMode.bind(state, params::msMode, 0.0f);
    pCache.analogMode.bind(state, params::analogMode, 0.0f);
    pCache.stereoWidth.bind(state, params::stereoWidth, 100.0f);

    pCache.preIn.bind(state, params::preIn, 1.0f);
    pCache.preMicLine.bind(state, params::preMicLine, 0.0f);
    pCache.preModel.bind(state, params::preModel, 0.0f);
    pCache.preGain.bind(state, params::preGain, 12.0f);
    pCache.preDrive.bind(state, params::preDrive, 25.0f);
    pCache.preHarmMorph.bind(state, params::preHarmMorph, 0.0f);
    pCache.preImpedance.bind(state, params::preImpedance, 1.0f);
    pCache.preAutoTrim.bind(state, params::preAutoTrim, 1.0f);
    pCache.prePad.bind(state, params::prePad, 0.0f);
    pCache.prePhase.bind(state, params::prePhase, 0.0f);

    pCache.hpfEnable.bind(state, params::hpfEnable, 0.0f);
    pCache.hpfFreq.bind(state, params::hpfFreq, 30.0f);
    pCache.hpfSlope.bind(state, params::hpfSlope, 2.0f);
    pCache.lpfEnable.bind(state, params::lpfEnable, 0.0f);
    pCache.lpfFreq.bind(state, params::lpfFreq, 20000.0f);
    pCache.lpfSlope.bind(state, params::lpfSlope, 1.0f);

    pCache.compIn.bind(state, params::compIn, 0.0f);
    pCache.compMode.bind(state, params::compMode, 0.0f);
    pCache.compDetRms.bind(state, params::compDetRms, 0.0f);
    pCache.compThresh.bind(state, params::compThresh, -14.0f);
    pCache.compRatio.bind(state, params::compRatio, 4.0f);
    pCache.compAttack.bind(state, params::compAttack, 10.0f);
    pCache.compFastAtk.bind(state, params::compFastAtk, 0.0f);
    pCache.compRelease.bind(state, params::compRelease, 200.0f);
    pCache.compAutoRel.bind(state, params::compAutoRel, 0.0f);
    pCache.compKnee.bind(state, params::compKnee, 3.0f);
    pCache.compMakeup.bind(state, params::compMakeup, 0.0f);
    pCache.compScHpf.bind(state, params::compScHpf, 20.0f);
    pCache.compScTilt.bind(state, params::compScTilt, 0.0f);
    pCache.compMix.bind(state, params::compMix, 100.0f);

    pCache.gateIn.bind(state, params::gateIn, 0.0f);
    pCache.gateExpMode.bind(state, params::gateExpMode, 1.0f);
    pCache.gateExpRatio.bind(state, params::gateExpRatio, 0.0f);
    pCache.gateInvert.bind(state, params::gateInvert, 0.0f);
    pCache.gateThresh.bind(state, params::gateThresh, -42.0f);
    pCache.gateRange.bind(state, params::gateRange, 20.0f);
    pCache.gateAttack.bind(state, params::gateAttack, 0.5f);
    pCache.gateLookahead.bind(state, params::gateLookahead, 0.0f);
    pCache.gateHold.bind(state, params::gateHold, 40.0f);
    pCache.gateRelease.bind(state, params::gateRelease, 250.0f);
    pCache.gateHysteresis.bind(state, params::gateHysteresis, 3.0f);

    pCache.eqIn.bind(state, params::eqIn, 1.0f);
    pCache.eqVoicing.bind(state, params::eqVoicing, 0.0f);
    pCache.eqScale.bind(state, params::eqScale, 100.0f);
    pCache.eqAir.bind(state, params::eqAir, 0.0f);

    pCache.lfEnable.bind(state, params::lfEnable, 1.0f);
    pCache.lfBell.bind(state, params::lfBell, 0.0f);
    pCache.lfPlacement.bind(state, params::lfPlacement, 0.0f);
    pCache.lfGain.bind(state, params::lfGain, 0.0f);
    pCache.lfFreq.bind(state, params::lfFreq, 80.0f);
    pCache.lfDynThresh.bind(state, params::lfDynThresh, -18.0f);
    pCache.lfDynRange.bind(state, params::lfDynRange, 0.0f);

    pCache.lmfEnable.bind(state, params::lmfEnable, 1.0f);
    pCache.lmfPlacement.bind(state, params::lmfPlacement, 0.0f);
    pCache.lmfGain.bind(state, params::lmfGain, 0.0f);
    pCache.lmfFreq.bind(state, params::lmfFreq, 500.0f);
    pCache.lmfQ.bind(state, params::lmfQ, 1.0f);
    pCache.lmfDynThresh.bind(state, params::lmfDynThresh, -18.0f);
    pCache.lmfDynRange.bind(state, params::lmfDynRange, 0.0f);

    pCache.hmfEnable.bind(state, params::hmfEnable, 1.0f);
    pCache.hmfPlacement.bind(state, params::hmfPlacement, 0.0f);
    pCache.hmfGain.bind(state, params::hmfGain, 0.0f);
    pCache.hmfFreq.bind(state, params::hmfFreq, 2500.0f);
    pCache.hmfQ.bind(state, params::hmfQ, 1.0f);
    pCache.hmfDynThresh.bind(state, params::hmfDynThresh, -18.0f);
    pCache.hmfDynRange.bind(state, params::hmfDynRange, 0.0f);

    pCache.hfEnable.bind(state, params::hfEnable, 1.0f);
    pCache.hfBell.bind(state, params::hfBell, 0.0f);
    pCache.hfPlacement.bind(state, params::hfPlacement, 0.0f);
    pCache.hfGain.bind(state, params::hfGain, 0.0f);
    pCache.hfFreq.bind(state, params::hfFreq, 8000.0f);
    pCache.hfDynThresh.bind(state, params::hfDynThresh, -18.0f);
    pCache.hfDynRange.bind(state, params::hfDynRange, 0.0f);

    boundState = &state;
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = std::max(8000.0, spec.sampleRate);
    maxBlockSize = static_cast<int>(std::max<juce::uint32>(64, spec.maximumBlockSize));

    for (int i = 1; i < 4; ++i)
    {
        oversamplers[i]->initProcessing(static_cast<size_t>(maxBlockSize));
        scOversamplers[i]->initProcessing(static_cast<size_t>(maxBlockSize));
    }

    dryDelayCapacity = std::max(8192, maxBlockSize * 4 + static_cast<int>(std::ceil(sampleRate * 0.006)) + 512);
    scratchCapacity  = std::max(4096, maxBlockSize * 2);
    dryDelayBuf.setSize(2, dryDelayCapacity, false, true, false);
    dryScratch.setSize(2, scratchCapacity, false, true, false);
    scScratch.setSize(2, scratchCapacity, false, true, false);

    const int maxLookaheadOs = static_cast<int>(std::ceil(sampleRate * 0.006 * 8.0)) + 256;
    gateDelayCapacity = std::max(16384, maxLookaheadOs);
    gateDelayBuf.setSize(4, gateDelayCapacity, false, true, false);

    for (int ch = 0; ch < 2; ++ch)
    {
        kWeightIn[ch].prepare(sampleRate);
        kWeightOut[ch].prepare(sampleRate);
    }

    // ITU-R BS.1770-4 sample-by-sample Auto-Gain ballistics (matches nComp)
    autoPwrAtkCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.030)); // 30 ms power attack
    autoPwrRelCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.220)); // 220 ms power release
    autoFolAtkCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.045)); // 45 ms gain rise
    autoFolRelCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.065)); // 65 ms gain fall

    reset();
}

void Processor::reset()
{
    for (int i = 1; i < 4; ++i)
    {
        if (oversamplers[i]) oversamplers[i]->reset();
        if (scOversamplers[i]) scOversamplers[i]->reset();
    }

    dryDelayBuf.clear();
    dryDelayWritePos = 0;
    gateDelayBuf.clear();
    gateDelayWritePos = 0;
    wasGateLookaheadActive = false;
    prevGateLookaheadOs = 0;
    lastPreVoicing.valid = false;
    lastFilterEq.valid = false;
    moduleSmoothersInit = false;

    for (int ch = 0; ch < 2; ++ch)
    {
        preampCh[ch].reset();
        filterCh[ch].reset();
        diodeCompAdaa[ch].reset();
        outDriveAdaa[ch].reset();
        softClipAdaa[ch].reset();
        outDcBlocker[ch].reset();
        kWeightIn[ch].reset();
        kWeightOut[ch].reset();
    }

    compEnvFast.fill(0.0);
    compEnvSlow.fill(0.0);
    compRmsPower.fill(0.0);
    compGainSmooth.fill(1.0);
    compFbGain.fill(1.0);
    gateEnv.fill(0.0);
    gateGainSmooth.fill(1.0);
    gateHoldCounter.fill(0);
    gateIsOpen.fill(false);
    eqDynEnv.fill(0.0);
    eqDynGainSmooth.fill(0.0);
    for (auto& m : meterEqDynGain)
        m.store(0.0f, std::memory_order_relaxed);

    autoInPower = 0.0;
    autoOutPower = 0.0;
    autoGainLin = 1.0;
    autoGainBlend = 0.0;

    rtaPreRing.fill(0.0f);
    rtaPostRing.fill(0.0f);
    rtaWriteIndex.store(0, std::memory_order_relaxed);
    histCompGr.fill(0.0f);
    histGateGr.fill(0.0f);
    histWriteIndex.store(0, std::memory_order_relaxed);
    histSampleAccum = 0;
    histPeakComp = 0.0f;
    histPeakGate = 0.0f;
}

// ============================================================================
// 1-to-1 Preamp Voicing & Nonlinear Circuit Model
// ============================================================================
void Processor::updatePreampVoicing(double osRate, int model, bool isLine, int impIdx, bool analogTol) noexcept
{
    if (lastPreVoicing.valid
        && std::abs(lastPreVoicing.osRate - osRate) < 1.0e-3
        && lastPreVoicing.model == model
        && lastPreVoicing.isLine == isLine
        && lastPreVoicing.impIdx == impIdx
        && lastPreVoicing.analogTol == analogTol)
    {
        return;
    }

    lastPreVoicing = { true, osRate, model, isLine, impIdx, analogTol };

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& p = preampCh[ch];
        p.dcBlocker.prepare(osRate, 5.0);

        // Slight L/R analog tolerance when ANALOG mode is engaged
        const double chTol = (analogTol && ch == 1) ? 1.018 : 1.0;

        if (model == params::preClean)
        {
            p.xfmrSubHpf.setUnity();
            p.xfmrLfBody.setUnity();
            p.xfmrHfSheen.setUnity();
            p.xfmrUltrasonic.setUnity();
            p.lfFluxIntegrator.setLowpass(90.0, osRate);
            continue;
        }

        // Impedance loading effect (300R, 1.2k, 5k, 10k)
        // Lower impedance damps transformer HF resonance & tightens LF;
        // Higher impedance opens up airy transformer secondary resonance.
        static constexpr std::array<double, 4> kImpHfDb  { -0.45, +0.25, +0.65, +0.95 };
        static constexpr std::array<double, 4> kImpLfDb  { +0.55, +0.35, +0.15, +0.05 };
        const int ii = std::clamp(impIdx, 0, 3);

        if (model == params::preVint76)
        {
            // Flagship 1-to-1 Late-70s British Nickel-Laminated Mic Transformer + Discrete Stage
            if (!isLine)
            {
                designFirstOrderHpf(p.xfmrSubHpf, osRate, 15.0 * chTol);
                designVicanekPeak(p.xfmrLfBody, osRate, 62.0 * chTol, 0.85, 0.40 + kImpLfDb[ii]);
                designVicanekPeak(p.xfmrHfSheen, osRate, 13800.0 * chTol, 0.90, 0.35 + kImpHfDb[ii]);
                designFirstOrderLpf(p.xfmrUltrasonic, osRate, std::min(26500.0, osRate * 0.45));
                p.lfFluxIntegrator.setLowpass(115.0, osRate);
            }
            else
            {
                // Balanced Line Amplifier: cleaner, wider bandwidth, gentle console sheen
                designFirstOrderHpf(p.xfmrSubHpf, osRate, 10.0 * chTol);
                designVicanekPeak(p.xfmrLfBody, osRate, 55.0 * chTol, 0.75, 0.18);
                designVicanekPeak(p.xfmrHfSheen, osRate, 15500.0 * chTol, 0.85, 0.15);
                designFirstOrderLpf(p.xfmrUltrasonic, osRate, std::min(34000.0, osRate * 0.46));
                p.lfFluxIntegrator.setLowpass(90.0, osRate);
            }
        }
        else if (model == params::preWide90)
        {
            // 1990s Wideband DC-Coupled Console Stage: ultra-flat extended bandwidth, zero transformer droop
            p.xfmrSubHpf.setUnity();
            p.xfmrLfBody.setUnity();
            designVicanekPeak(p.xfmrHfSheen, osRate, 18000.0 * chTol, 0.70, isLine ? 0.10 : (0.20 + kImpHfDb[ii] * 0.25));
            p.xfmrUltrasonic.setUnity();
            p.lfFluxIntegrator.setLowpass(65.0, osRate);
        }
        else if (model == params::preClassA)
        {
            // Classic British Single-Ended Class-A + Heavy Iron-Core Transformer
            designFirstOrderHpf(p.xfmrSubHpf, osRate, 19.0 * chTol);
            designVicanekPeak(p.xfmrLfBody, osRate, 72.0 * chTol, 0.68, (isLine ? 0.50 : 1.05) + kImpLfDb[ii] * 0.75);
            designVicanekPeak(p.xfmrHfSheen, osRate, 10500.0 * chTol, 0.75, (isLine ? -0.15 : -0.35) + kImpHfDb[ii] * 0.45);
            designFirstOrderLpf(p.xfmrUltrasonic, osRate, std::min(21500.0, osRate * 0.44));
            p.lfFluxIntegrator.setLowpass(155.0, osRate);
        }
        else // preUsaOp (American Discrete Op-Amp + Steel Output Transformer)
        {
            designFirstOrderHpf(p.xfmrSubHpf, osRate, 12.0 * chTol);
            designVicanekPeak(p.xfmrLfBody, osRate, 105.0 * chTol, 0.90, (isLine ? 0.25 : 0.55) + kImpLfDb[ii] * 0.35);
            designVicanekPeak(p.xfmrHfSheen, osRate, 2800.0 * chTol, 0.72, (isLine ? 0.25 : 0.55) + kImpHfDb[ii] * 0.30);
            designFirstOrderLpf(p.xfmrUltrasonic, osRate, std::min(29000.0, osRate * 0.46));
            p.lfFluxIntegrator.setLowpass(125.0, osRate);
        }
    }
}

double Processor::processPreampSample(int ch, double x, int model, bool isLine,
                                      double driveLinear, double biasAmount,
                                      double fluxAmount, double stage2Drive,
                                      double harmMorphNorm, double trimScale) noexcept
{
    auto& p = preampCh[ch];

    // 1. Input transformer / line amp frequency contour
    double y = p.xfmrSubHpf.process(x);
    y = p.xfmrLfBody.process(y);
    y = p.xfmrHfSheen.process(y);

    if (model == params::preClean)
    {
        return y * driveLinear * trimScale;
    }

    // 2. Drive into transformer primary & discrete stage
    const double driven = y * driveLinear;

    // Variable Harmonic Morph (-1.0 = pure even/H2 warmth, 0.0 = natural circuit, +1.0 = pure odd/H3 grit)
    const double evenWeight = std::clamp(1.0 - harmMorphNorm, 0.0, 2.0); // 2.0 at -1, 1.0 at 0, 0.0 at +1
    const double oddWeight  = std::clamp(1.0 + harmMorphNorm, 0.0, 2.0); // 0.0 at -1, 1.0 at 0, 2.0 at +1

    const double effBias = std::clamp(biasAmount * evenWeight, 0.0, 0.65);
    const double s1Gain = (model == params::preWide90)
                              ? (isLine ? 0.30 : 0.44)
                              : (isLine ? 0.36 : 0.52);

    // 3. Primary discrete stage (ADAA1 asymmetric tanh)
    const double s1In = driven * s1Gain;
    double s1Out = p.stage1Adaa.process(s1In, effBias) / s1Gain;

    // Extra quadratic H2 warmth via closed-form ADAA1 when morphed toward -100% (or in CLASS-A even mode)
    if (harmMorphNorm < -0.05 || model == params::preClassA)
    {
        const double h2Push = (model == params::preClassA ? 0.09 : 0.0)
                            + std::max(0.0, -harmMorphNorm) * 0.16;
        const double clamped = std::clamp(s1Out, -2.0, 2.0);
        s1Out += h2Push * p.h2QuadAdaa.process(clamped);
    }
    else
    {
        p.h2QuadAdaa.process(std::clamp(s1Out, -2.0, 2.0));
    }

    // 4. Secondary symmetric odd-harmonic stage (scaled by oddWeight for H3 grit)
    double s2Out = s1Out;
    const double effStage2 = stage2Drive * (0.45 + 0.55 * oddWeight);
    if (effStage2 > 1.0e-4)
    {
        const double k2 = 0.25 + effStage2 * 0.50;
        s2Out = p.stage2Adaa.process(s1Out * k2, 0.0) / k2;
    }

    // 5. Frequency-dependent magnetic core flux saturation (B ~ V / f), phase-aligned 0.5-sample ADAA residual
    double afterFlux = s2Out;
    if (fluxAmount > 1.0e-5)
    {
        const double lf = p.lfFluxIntegrator.process(driven);
        const double lfAligned = p.lfFluxDelay.process(lf);
        const double kFlux = 1.15 + fluxAmount * 2.2;
        const double lfSat = p.lfFluxAdaa.process(lf * kFlux, 0.0) / kFlux;
        afterFlux = s2Out + (lfSat - lfAligned) * (fluxAmount * 0.55);
    }

    // 6. Ultrasonic transformer winding roll-off + precision DC blocker
    double out = p.xfmrUltrasonic.process(afterFlux);
    out = p.dcBlocker.process(out);

    return out * trimScale;
}

double Processor::evaluatePreampTransfer(double inputSample,
                                         int preModel,
                                         bool isLine,
                                         double preGainDb,
                                         double preDrivePct,
                                         double harmMorphPct,
                                         bool autoTrim) noexcept
{
    if (preModel == params::preClean)
    {
        const double g = dbToLin(preGainDb);
        return autoTrim ? inputSample : (inputSample * g);
    }

    const double driveNorm = std::clamp(preDrivePct, 0.0, 100.0) * 0.01;
    const double harmNorm  = std::clamp(harmMorphPct, -100.0, 100.0) * 0.01;
    const double effectiveGainDb = preGainDb * (isLine ? 0.50 : 0.65) + driveNorm * (isLine ? 12.0 : 20.0);
    const double driveLin = dbToLin(effectiveGainDb - 12.0);

    double bias = 0.0;
    double stage2 = 0.0;
    if (preModel == params::preVint76)
    {
        bias = (isLine ? 0.06 : 0.14) + driveNorm * (isLine ? 0.08 : 0.16);
        stage2 = (isLine ? 0.15 : 0.35) + driveNorm * 0.55;
    }
    else if (preModel == params::preWide90)
    {
        bias = 0.12 + driveNorm * 0.22;
        stage2 = 0.20 + driveNorm * 0.65;
    }
    else if (preModel == params::preClassA)
    {
        bias = (isLine ? 0.12 : 0.24) + driveNorm * 0.20;
        stage2 = 0.35 + driveNorm * 0.50;
    }
    else // preUsaOp
    {
        bias = 0.09 + driveNorm * 0.14;
        stage2 = 0.42 + driveNorm * 0.68;
    }

    const double evenW = std::clamp(1.0 - harmNorm, 0.0, 2.0);
    const double oddW  = std::clamp(1.0 + harmNorm, 0.0, 2.0);
    const double effBias = std::clamp(bias * evenW, 0.0, 0.65);

    const double s1Gain = (preModel == params::preWide90) ? (isLine ? 0.30 : 0.44) : (isLine ? 0.36 : 0.52);
    const double tb1 = std::tanh(effBias);
    double y = (std::tanh(inputSample * driveLin * s1Gain + effBias) - tb1) / s1Gain;

    if (harmNorm < -0.05 || preModel == params::preClassA)
    {
        const double h2Push = (preModel == params::preClassA ? 0.09 : 0.0) + std::max(0.0, -harmNorm) * 0.16;
        const double cl = std::clamp(y, -2.0, 2.0);
        y += h2Push * (cl * cl);
    }

    const double k2 = 0.25 + stage2 * (0.45 + 0.55 * oddW) * 0.50;
    y = std::tanh(y * k2) / k2;

    const double trim = autoTrim ? (1.0 / std::max(0.15, driveLin)) : (dbToLin(preGainDb) / std::max(0.15, driveLin));
    return y * trim;
}

// ============================================================================
// Filters & 4-Band Console EQ Design
// ============================================================================
void Processor::updateFiltersAndEq(double osRate, bool analogTol, int numChannels) noexcept
{
    const bool hpfOn   = pCache.hpfEnable.loadBool();
    const double hpfF  = pCache.hpfFreq.load();
    const int hpfSl    = pCache.hpfSlope.loadInt();

    const bool lpfOn   = pCache.lpfEnable.loadBool();
    const double lpfF  = pCache.lpfFreq.load();
    const int lpfSl    = pCache.lpfSlope.loadInt();

    const double scHpfF = pCache.compScHpf.load();
    const int scTiltIdx = pCache.compScTilt.loadInt();

    const int voicing  = pCache.eqVoicing.loadInt();
    const double scale = pCache.eqScale.load() * 0.01;
    const double airDb = pCache.eqAir.load() * scale;

    const std::array<bool, 4> bandEn {
        pCache.lfEnable.loadBool(),
        pCache.lmfEnable.loadBool(),
        pCache.hmfEnable.loadBool(),
        pCache.hfEnable.loadBool()
    };
    const std::array<bool, 4> bandBell {
        pCache.lfBell.loadBool(), true, true, pCache.hfBell.loadBool()
    };
    const std::array<int, 4> bandPlace {
        std::clamp(pCache.lfPlacement.loadInt(), 0, 2),
        std::clamp(pCache.lmfPlacement.loadInt(), 0, 2),
        std::clamp(pCache.hmfPlacement.loadInt(), 0, 2),
        std::clamp(pCache.hfPlacement.loadInt(), 0, 2)
    };
    const std::array<double, 4> bandFreq {
        pCache.lfFreq.load(), pCache.lmfFreq.load(), pCache.hmfFreq.load(), pCache.hfFreq.load()
    };
    const std::array<double, 4> bandQ {
        1.0, pCache.lmfQ.load(), pCache.hmfQ.load(), 1.0
    };
    const std::array<double, 4> bandTotalG {
        pCache.lfGain.load()  * scale + eqDynGainSmooth[0],
        pCache.lmfGain.load() * scale + eqDynGainSmooth[1],
        pCache.hmfGain.load() * scale + eqDynGainSmooth[2],
        pCache.hfGain.load()  * scale + eqDynGainSmooth[3]
    };

    const bool sameBase = lastFilterEq.valid
        && std::abs(lastFilterEq.osRate - osRate) < 1.0e-3
        && lastFilterEq.analogTol == analogTol
        && lastFilterEq.numChannels == numChannels;

    const bool hpfChanged = !sameBase || lastFilterEq.hpfOn != hpfOn || std::abs(lastFilterEq.hpfF - hpfF) > 1.0e-4 || lastFilterEq.hpfSl != hpfSl;
    const bool lpfChanged = !sameBase || lastFilterEq.lpfOn != lpfOn || std::abs(lastFilterEq.lpfF - lpfF) > 1.0e-4 || lastFilterEq.lpfSl != lpfSl;
    const bool scChanged  = !sameBase || std::abs(lastFilterEq.scHpfF - scHpfF) > 1.0e-4 || lastFilterEq.scTiltIdx != scTiltIdx;
    const bool airChanged = !sameBase || std::abs(lastFilterEq.airDb - airDb) > 1.0e-4;
    const bool voicChg    = !sameBase || lastFilterEq.voicing != voicing;

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& fc = filterCh[ch];
        const double fTol = (analogTol && ch == 1) ? 1.014 : 1.0;
        const double gTol = (analogTol && ch == 1) ? 0.985 : 1.0;

        if (hpfChanged)
        {
            if (hpfOn)
                designButterworthHpf(fc.hpfStages, osRate, hpfF * fTol, hpfSl);
            else
            {
                fc.hpfStages[0].setUnity();
                fc.hpfStages[1].setUnity();
            }
        }

        if (lpfChanged)
        {
            if (lpfOn)
                designButterworthLpf(fc.lpfStages, osRate, lpfF * fTol, lpfSl);
            else
            {
                fc.lpfStages[0].setUnity();
                fc.lpfStages[1].setUnity();
            }
        }

        if (scChanged)
        {
            if (scHpfF > 21.0)
                designFirstOrderHpf(fc.scHpf, osRate, scHpfF);
            else
                fc.scHpf.setUnity();

            // LF-weighted sidechain tilt (protects low-end punch from excessive pumping)
            if (scTiltIdx == 1) // MED (-4.5 dB low shelf below 220 Hz)
                designAnalogShelf(fc.scTilt, osRate, 220.0, 0.55, -4.5, false);
            else if (scTiltIdx == 2) // LOW (-9.0 dB low shelf below 260 Hz)
                designAnalogShelf(fc.scTilt, osRate, 260.0, 0.55, -9.0, false);
            else
                fc.scTilt.setUnity();
        }

        // Vicanek analog-matched 18 kHz Air Shelf (zero Nyquist cramping even at 1x OS!)
        if (airChanged)
        {
            if (airDb > 0.01)
                designVicanekHighShelf(fc.airShelf, osRate, 18000.0 * fTol, 0.55, airDb * gTol);
            else
                fc.airShelf.setUnity();
        }

        // Only recompute changed EQ bands & their Dynamic EQ detector filters
        for (int b = 0; b < 4; ++b)
        {
            const size_t bi = static_cast<size_t>(b);
            const bool detChanged = !sameBase
                || lastFilterEq.bandBell[bi] != bandBell[bi]
                || std::abs(lastFilterEq.bandFreq[bi] - bandFreq[bi]) > 1.0e-4
                || std::abs(lastFilterEq.bandQ[bi] - bandQ[bi]) > 1.0e-4;
            if (detChanged)
            {
                if (b == 0)
                {
                    if (!bandBell[0]) designSecondOrderLpf(fc.eqDynDet[0], osRate, bandFreq[0], 0.7071);
                    else              designDetectorBandpass(fc.eqDynDet[0], osRate, bandFreq[0], 1.0);
                }
                else if (b == 1 || b == 2)
                {
                    designDetectorBandpass(fc.eqDynDet[bi], osRate, bandFreq[bi], std::clamp(bandQ[bi], 0.6, 4.0));
                }
                else
                {
                    if (!bandBell[3]) designSecondOrderHpf(fc.eqDynDet[3], osRate, bandFreq[3], 0.7071);
                    else              designDetectorBandpass(fc.eqDynDet[3], osRate, bandFreq[3], 1.0);
                }
            }

            const bool bandChanged = voicChg || detChanged
                || lastFilterEq.bandEn[bi] != bandEn[bi]
                || lastFilterEq.bandPlace[bi] != bandPlace[bi]
                || std::abs(lastFilterEq.bandTotalG[bi] - bandTotalG[bi]) > 1.0e-4;
            if (bandChanged)
            {
                designEqBandForChannel(ch, b, osRate, voicing, analogTol,
                                       bandEn[bi] && bandAppliesToChannel(bandPlace[bi], ch, numChannels),
                                       bandBell[bi], bandFreq[bi], bandQ[bi], bandTotalG[bi]);
            }
        }
    }

    lastFilterEq.valid       = true;
    lastFilterEq.osRate      = osRate;
    lastFilterEq.analogTol   = analogTol;
    lastFilterEq.numChannels = numChannels;
    lastFilterEq.hpfOn       = hpfOn;
    lastFilterEq.lpfOn       = lpfOn;
    lastFilterEq.hpfF        = hpfF;
    lastFilterEq.lpfF        = lpfF;
    lastFilterEq.hpfSl       = hpfSl;
    lastFilterEq.lpfSl       = lpfSl;
    lastFilterEq.scHpfF      = scHpfF;
    lastFilterEq.scTiltIdx   = scTiltIdx;
    lastFilterEq.voicing     = voicing;
    lastFilterEq.airDb       = airDb;
    lastFilterEq.bandEn      = bandEn;
    lastFilterEq.bandBell    = bandBell;
    lastFilterEq.bandPlace   = bandPlace;
    lastFilterEq.bandFreq    = bandFreq;
    lastFilterEq.bandQ       = bandQ;
    lastFilterEq.bandTotalG  = bandTotalG;
}

double Processor::evaluateEqAndFilterMagnitudeDb(double freqHz,
                                                 juce::AudioProcessorValueTreeState& state,
                                                 double sr,
                                                 const std::array<float, 4>* dynOffsetsDb) const noexcept
{
    double mag = 1.0;

    const bool hpfOn = loadBool(state, params::hpfEnable, false);
    const bool lpfOn = loadBool(state, params::lpfEnable, false);
    const bool filtSc = loadBool(state, params::filtToSc, false);
    const bool eqOn  = loadBool(state, params::eqIn, true);
    const bool eqSc  = loadBool(state, params::eqToSc, false);

    if (hpfOn && !filtSc)
    {
        std::array<Biquad64, 2> st;
        designButterworthHpf(st, sr, loadFloat(state, params::hpfFreq, 30.0f), loadInt(state, params::hpfSlope, 2));
        mag *= st[0].magnitudeAt(freqHz, sr) * st[1].magnitudeAt(freqHz, sr);
    }

    if (lpfOn && !filtSc)
    {
        std::array<Biquad64, 2> st;
        designButterworthLpf(st, sr, loadFloat(state, params::lpfFreq, 20000.0f), loadInt(state, params::lpfSlope, 1));
        mag *= st[0].magnitudeAt(freqHz, sr) * st[1].magnitudeAt(freqHz, sr);
    }

    if (eqOn && !eqSc)
    {
        const int voicing  = loadInt(state, params::eqVoicing, 0);
        const double scale = loadFloat(state, params::eqScale, 100.0f) * 0.01;
        const double airDb = loadFloat(state, params::eqAir, 0.0f) * scale;

        Biquad64 bq, dip;

        if (airDb > 0.01)
        {
            designVicanekHighShelf(bq, sr, 18000.0, 0.55, airDb);
            mag *= bq.magnitudeAt(freqHz, sr);
        }

        if (loadBool(state, params::lfEnable, true))
        {
            const double dOff = dynOffsetsDb ? static_cast<double>((*dynOffsetsDb)[0]) : 0.0;
            const double g = loadFloat(state, params::lfGain, 0.0f) * scale + dOff;
            const double f = loadFloat(state, params::lfFreq, 80.0f);
            if (std::abs(g) > 0.005)
            {
                if (loadBool(state, params::lfBell, false))
                {
                    double q = 1.0;
                    if (voicing == params::eqVint76)      q = 0.85;
                    else if (voicing == params::eqWide90) q = 0.75;
                    else if (voicing == params::eqClassA) q = 0.65;
                    else if (voicing == params::eqUsaPq)  q = 0.70 + 0.065 * std::abs(g);
                    designVicanekPeak(bq, sr, f, q, g);
                    mag *= bq.magnitudeAt(freqHz, sr);
                }
                else
                {
                    double q = 0.7071;
                    if (voicing == params::eqVint76)      q = 0.78;
                    else if (voicing == params::eqWide90) q = 0.65;
                    else if (voicing == params::eqClassA) q = 0.58;
                    else if (voicing == params::eqUsaPq)  q = 0.85;
                    designAnalogShelf(bq, sr, f, q, g, false);
                    mag *= bq.magnitudeAt(freqHz, sr);
                    if (voicing == params::eqVint76)
                    {
                        designVicanekPeak(dip, sr, std::min(f * 2.15, sr * 0.42), 1.35, -g * 0.14);
                        mag *= dip.magnitudeAt(freqHz, sr);
                    }
                }
            }
        }

        if (loadBool(state, params::lmfEnable, true))
        {
            const double dOff = dynOffsetsDb ? static_cast<double>((*dynOffsetsDb)[1]) : 0.0;
            const double g = loadFloat(state, params::lmfGain, 0.0f) * scale + dOff;
            const double f = loadFloat(state, params::lmfFreq, 500.0f);
            double q = loadFloat(state, params::lmfQ, 1.0f);
            if (std::abs(g) > 0.005)
            {
                if (voicing == params::eqVint76)      q *= (0.78 + 0.032 * std::abs(g));
                else if (voicing == params::eqWide90) q *= 0.92;
                else if (voicing == params::eqClassA) q *= 0.72;
                else if (voicing == params::eqUsaPq)  q *= (0.65 + 0.095 * std::abs(g));
                designVicanekPeak(bq, sr, f, q, g);
                mag *= bq.magnitudeAt(freqHz, sr);
            }
        }

        if (loadBool(state, params::hmfEnable, true))
        {
            const double dOff = dynOffsetsDb ? static_cast<double>((*dynOffsetsDb)[2]) : 0.0;
            const double g = loadFloat(state, params::hmfGain, 0.0f) * scale + dOff;
            const double f = loadFloat(state, params::hmfFreq, 2500.0f);
            double q = loadFloat(state, params::hmfQ, 1.0f);
            if (std::abs(g) > 0.005)
            {
                if (voicing == params::eqVint76)      q *= (0.80 + 0.032 * std::abs(g));
                else if (voicing == params::eqWide90) q *= 0.92;
                else if (voicing == params::eqClassA) q *= 0.72;
                else if (voicing == params::eqUsaPq)  q *= (0.65 + 0.095 * std::abs(g));
                designVicanekPeak(bq, sr, f, q, g);
                mag *= bq.magnitudeAt(freqHz, sr);
            }
        }

        if (loadBool(state, params::hfEnable, true))
        {
            const double dOff = dynOffsetsDb ? static_cast<double>((*dynOffsetsDb)[3]) : 0.0;
            const double g = loadFloat(state, params::hfGain, 0.0f) * scale + dOff;
            const double f = loadFloat(state, params::hfFreq, 8000.0f);
            if (std::abs(g) > 0.005)
            {
                if (loadBool(state, params::hfBell, false))
                {
                    double q = 1.0;
                    if (voicing == params::eqVint76)      q = 0.85;
                    else if (voicing == params::eqWide90) q = 0.75;
                    else if (voicing == params::eqClassA) q = 0.65;
                    else if (voicing == params::eqUsaPq)  q = 0.70 + 0.065 * std::abs(g);
                    designVicanekPeak(bq, sr, f, q, g);
                    mag *= bq.magnitudeAt(freqHz, sr);
                }
                else
                {
                    double q = 0.7071;
                    if (voicing == params::eqVint76)      q = 0.78;
                    else if (voicing == params::eqWide90) q = 0.64;
                    else if (voicing == params::eqClassA) q = 0.56;
                    else if (voicing == params::eqUsaPq)  q = 0.85;
                    designAnalogShelf(bq, sr, f, q, g, true);
                    mag *= bq.magnitudeAt(freqHz, sr);
                    if (voicing == params::eqVint76)
                    {
                        designVicanekPeak(dip, sr, std::max(400.0, f * 0.46), 1.35, -g * 0.13);
                        mag *= dip.magnitudeAt(freqHz, sr);
                    }
                }
            }
        }
    }

    return 20.0 * std::log10(std::max(1.0e-6, mag));
}

// ============================================================================
// Main Process Entrypoint (Base Rate + Oversampling Wrapper)
// ============================================================================
void Processor::process(juce::AudioBuffer<float>& buffer,
                        const juce::AudioBuffer<float>* externalSidechain,
                        juce::AudioProcessorValueTreeState& state)
{
    juce::ScopedNoDenormals noDenormals;

    const int numChannels = std::min(2, buffer.getNumChannels());
    const int totalSamples = buffer.getNumSamples();
    if (numChannels <= 0 || totalSamples <= 0)
        return;

    if (boundState != &state)
        bindParameters(state);

    const int maxChunk = std::max(1, std::min(maxBlockSize, scratchCapacity));
    for (int offset = 0; offset < totalSamples; offset += maxChunk)
    {
        const int chunkLen = std::min(maxChunk, totalSamples - offset);
        processChunk(buffer, externalSidechain, offset, chunkLen, numChannels, state);
    }
}

void Processor::processChunk(juce::AudioBuffer<float>& buffer,
                             const juce::AudioBuffer<float>* externalSidechain,
                             int startSample,
                             int numSamples,
                             int numChannels,
                             juce::AudioProcessorValueTreeState& state)
{
    const int osIdx = std::clamp(pCache.oversampling.loadInt(), 0, 3);
    if (osIdx != currentOsIndex)
    {
        currentOsIndex = osIdx;
        if (osIdx > 0 && oversamplers[osIdx])
        {
            oversamplers[osIdx]->reset();
            scOversamplers[osIdx]->reset();
        }
        gateDelayBuf.clear();
        gateDelayWritePos = 0;
        wasGateLookaheadActive = false;
        prevGateLookaheadOs = 0;
        lastPreVoicing.valid = false;
        lastFilterEq.valid = false;
    }

    const int osLatency = (osIdx > 0 && oversamplers[osIdx])
                              ? static_cast<int>(std::lround(oversamplers[osIdx]->getLatencyInSamples()))
                              : 0;
    const bool gateInNow = pCache.gateIn.loadBool();
    const double gateLookMs = gateInNow
                                  ? std::clamp(static_cast<double>(pCache.gateLookahead.load()), 0.0, 5.0)
                                  : 0.0;
    const int gateLookBase = (gateLookMs > 0.01)
                                 ? static_cast<int>(std::lround(gateLookMs * 0.001 * sampleRate))
                                 : 0;
    const int osFactor = 1 << osIdx;
    const int gateLookOs = std::min(gateLookBase * osFactor, std::max(0, gateDelayCapacity - 1));

    // Flush Gate Lookahead delay line on enable / delay-length change so stale audio never bursts
    const bool gateLookActiveNow = (gateInNow && gateLookOs > 0);
    if ((gateLookActiveNow && !wasGateLookaheadActive) || (gateLookActiveNow && gateLookOs != prevGateLookaheadOs))
    {
        gateDelayBuf.clear();
        gateDelayWritePos = 0;
    }
    wasGateLookaheadActive = gateLookActiveNow;
    prevGateLookaheadOs = gateLookOs;
    const int latency = std::min(osLatency + gateLookBase, std::max(0, dryDelayCapacity - 1));
    reportedLatencySamples.store(latency, std::memory_order_relaxed);

    // Measure input peaks, feed Pre-RTA, and push to latency-aligned dry delay buffer
    float peakInL = 0.0f, peakInR = 0.0f;
    int rtaIdx = rtaWriteIndex.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const int srcIdx = startSample + i;
        const float inL = buffer.getSample(0, srcIdx);
        const float inR = (numChannels > 1) ? buffer.getSample(1, srcIdx) : inL;

        peakInL = std::max(peakInL, std::abs(inL));
        peakInR = std::max(peakInR, std::abs(inR));

        rtaPreRing[static_cast<size_t>((rtaIdx + i) & (kRtaFftSize - 1))] = 0.5f * (inL + inR);

        // Write into dry delay ring and read latency-aligned dry sample
        dryDelayBuf.setSample(0, dryDelayWritePos, inL);
        dryDelayBuf.setSample(1, dryDelayWritePos, inR);
        int readPos = dryDelayWritePos - latency;
        if (readPos < 0) readPos += dryDelayCapacity;
        dryScratch.setSample(0, i, dryDelayBuf.getSample(0, readPos));
        dryScratch.setSample(1, i, dryDelayBuf.getSample(1, readPos));
        if (++dryDelayWritePos >= dryDelayCapacity) dryDelayWritePos = 0;
    }

    // Prepare external sidechain scratch if used (pre-allocated in prepare(), zero audio-thread alloc)
    const bool useExtSc = pCache.extSc.loadBool()
                          && externalSidechain != nullptr
                          && externalSidechain->getNumChannels() > 0
                          && externalSidechain->getNumSamples() >= (startSample + numSamples);
    if (useExtSc)
    {
        const int scChs = externalSidechain->getNumChannels();
        for (int i = 0; i < numSamples; ++i)
        {
            const int srcIdx = startSample + i;
            const float sL = externalSidechain->getSample(0, srcIdx);
            const float sR = (scChs > 1) ? externalSidechain->getSample(1, srcIdx) : sL;
            scScratch.setSample(0, i, sL);
            scScratch.setSample(1, i, sR);
        }
    }

    // Run oversampled DSP chain
    float* mainPtrs[2] = { buffer.getWritePointer(0, startSample),
                           numChannels > 1 ? buffer.getWritePointer(1, startSample) : buffer.getWritePointer(0, startSample) };
    if (osIdx == 0)
    {
        const float* scPtrs[2] = { useExtSc ? scScratch.getReadPointer(0) : nullptr,
                                   useExtSc ? scScratch.getReadPointer(1) : nullptr };
        processOversampledBlock(mainPtrs, useExtSc ? scPtrs : nullptr, numChannels, numSamples, sampleRate, osIdx, gateLookOs, state);
    }
    else
    {
        auto& os = *oversamplers[osIdx];
        juce::dsp::AudioBlock<float> mainBlock(mainPtrs,
                                               static_cast<size_t>(numChannels),
                                               static_cast<size_t>(numSamples));
        auto osBlock = os.processSamplesUp(mainBlock);

        const int osSamples = static_cast<int>(osBlock.getNumSamples());
        const double osRate = sampleRate * static_cast<double>(osFactor);
        float* ptrs[2] = { osBlock.getChannelPointer(0),
                           numChannels > 1 ? osBlock.getChannelPointer(1) : osBlock.getChannelPointer(0) };

        if (useExtSc)
        {
            auto& scOs = *scOversamplers[osIdx];
            juce::dsp::AudioBlock<float> scBlock(scScratch.getArrayOfWritePointers(), 2, static_cast<size_t>(numSamples));
            auto scOsBlock = scOs.processSamplesUp(scBlock);
            const float* scPtrs[2] = { scOsBlock.getChannelPointer(0), scOsBlock.getChannelPointer(1) };
            processOversampledBlock(ptrs, scPtrs, numChannels, osSamples, osRate, osIdx, gateLookOs, state);
        }
        else
        {
            processOversampledBlock(ptrs, nullptr, numChannels, osSamples, osRate, osIdx, gateLookOs, state);
        }

        os.processSamplesDown(mainBlock);
    }

    // Base-rate post-processing: ITU-R BS.1770-4 1:1 Auto-Gain, Output Trim, Global Mix, Bypass, Delta, SC Listen
    const bool active       = pCache.stripIn.loadBool();
    const bool autoG        = pCache.autoGain.loadBool();
    const bool deltaOn      = pCache.delta.loadBool();
    const bool scListenOn   = pCache.scListen.loadBool();
    const double mixTgt     = pCache.globalMix.load() * 0.01;
    const double outFaderTg = dbToLin(pCache.outputGain.load());
    const double bypTgt     = active ? 1.0 : 0.0;
    const double autoBlendT = autoG ? 1.0 : 0.0;

    const double smoothCoeff = 1.0 - std::exp(-1.0 / (sampleRate * 0.015));
    constexpr double kSilencePower = 1.0e-7; // ~ -70 dBFS
    constexpr double kFloorPower   = 1.0e-9;
    constexpr double kMinAutoLin   = 0.0625; // -24 dB
    constexpr double kMaxAutoLin   = 16.0;   // +24 dB

    float peakOutL = 0.0f, peakOutR = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const int dstIdx = startSample + i;
        smoothGlobalMix += smoothCoeff * (mixTgt - smoothGlobalMix);
        smoothBypassMix += smoothCoeff * (bypTgt - smoothBypassMix);
        smoothOutGain   += smoothCoeff * (outFaderTg - smoothOutGain);
        autoGainBlend   += smoothCoeff * (autoBlendT - autoGainBlend);

        const double dryL = dryScratch.getSample(0, i);
        const double dryR = dryScratch.getSample(1, i);
        const double rawWetL = static_cast<double>(buffer.getSample(0, dstIdx));
        const double rawWetR = static_cast<double>((numChannels > 1) ? buffer.getSample(1, dstIdx) : buffer.getSample(0, dstIdx));

        double outL = rawWetL;
        double outR = rawWetR;

        if (!scListenOn)
        {
            // Sample-by-sample K-weighted perceptual loudness tracking on latency-aligned dry vs wet
            const double kRefL = kWeightIn[0].process(dryL);
            const double kRefR = kWeightIn[1].process(dryR);
            const double kWetL = kWeightOut[0].process(rawWetL);
            const double kWetR = kWeightOut[1].process(rawWetR);

            const double refP = 0.5 * (kRefL * kRefL + kRefR * kRefR);
            const double wetP = 0.5 * (kWetL * kWetL + kWetR * kWetR);

            autoInPower  += ((refP > autoInPower)  ? autoPwrAtkCoeff : autoPwrRelCoeff) * (refP - autoInPower);
            autoOutPower += ((wetP > autoOutPower) ? autoPwrAtkCoeff : autoPwrRelCoeff) * (wetP - autoOutPower);

            double targetAutoLin = autoGainLin;
            if (autoInPower > kSilencePower && autoOutPower > kSilencePower)
            {
                targetAutoLin = std::clamp(std::sqrt((autoInPower + kFloorPower) / std::max(autoOutPower, kFloorPower)),
                                           kMinAutoLin, kMaxAutoLin);
            }
            else if (autoInPower <= kSilencePower && autoOutPower <= kSilencePower)
            {
                targetAutoLin = 1.0;
            }

            const double folC = (targetAutoLin > autoGainLin) ? autoFolAtkCoeff : autoFolRelCoeff;
            autoGainLin += folC * (targetAutoLin - autoGainLin);

            // Click-free blend between unity (AUTO off) and full 1:1 K-weighted match (AUTO on)
            const double effAutoG = 1.0 + autoGainBlend * (autoGainLin - 1.0);
            const double wetL = rawWetL * effAutoG * smoothOutGain;
            const double wetR = rawWetR * effAutoG * smoothOutGain;

            outL = dryL + (wetL - dryL) * smoothGlobalMix;
            outR = dryR + (wetR - dryR) * smoothGlobalMix;

            if (deltaOn)
            {
                outL = outL - dryL;
                outR = outR - dryR;
            }
            else
            {
                outL = dryL + (outL - dryL) * smoothBypassMix;
                outR = dryR + (outR - dryR) * smoothBypassMix;
            }
        }

        buffer.setSample(0, dstIdx, static_cast<float>(outL));
        if (numChannels > 1)
            buffer.setSample(1, dstIdx, static_cast<float>(outR));

        peakOutL = std::max(peakOutL, static_cast<float>(std::abs(outL)));
        peakOutR = std::max(peakOutR, static_cast<float>(std::abs(outR)));
        rtaPostRing[static_cast<size_t>((rtaIdx + i) & (kRtaFftSize - 1))] = 0.5f * static_cast<float>(outL + outR);
    }

    rtaWriteIndex.store((rtaIdx + numSamples) & (kRtaFftSize - 1), std::memory_order_relaxed);

    // Update atomic meter snapshots (smooth ballistics)
    auto updateMeter = [](std::atomic<float>& m, float newDb) {
        const float prev = m.load(std::memory_order_relaxed);
        const float next = (newDb > prev) ? newDb : (prev * 0.86f + newDb * 0.14f);
        m.store(std::clamp(next, -60.0f, 12.0f), std::memory_order_relaxed);
    };

    updateMeter(meterInL,  static_cast<float>(linToDb(peakInL)));
    updateMeter(meterInR,  static_cast<float>(linToDb(peakInR)));
    updateMeter(meterOutL, static_cast<float>(linToDb(peakOutL)));
    updateMeter(meterOutR, static_cast<float>(linToDb(peakOutR)));
    const double shownAutoG = 1.0 + autoGainBlend * (autoGainLin - 1.0);
    meterAutoGain.store(static_cast<float>(linToDb(shownAutoG)), std::memory_order_relaxed);
}

// ============================================================================
// Oversampled Core Channel Strip DSP Pipeline
// ============================================================================
void Processor::processOversampledBlock(float* const* data,
                                        const float* const* scData,
                                        int numChannels,
                                        int numSamples,
                                        double osRate,
                                        int osIdx,
                                        int gateLookaheadOsSamples,
                                        juce::AudioProcessorValueTreeState& state)
{
    // Load parameters once per block via zero-lookup cached atomic pointers
    juce::ignoreUnused(state);
    const bool isPreIn      = pCache.preIn.loadBool();
    const bool isLine       = pCache.preMicLine.loadBool();
    const int pModel        = pCache.preModel.loadInt();
    const double pGainDb    = pCache.preGain.load();
    const double pDrivePct  = pCache.preDrive.load();
    const double pHarmNorm  = std::clamp(static_cast<double>(pCache.preHarmMorph.load()), -100.0, 100.0) * 0.01;
    const int pImp          = pCache.preImpedance.loadInt();
    const bool pAutoTrim    = pCache.preAutoTrim.loadBool();
    const bool pPad         = pCache.prePad.loadBool();
    const bool pPhase       = pCache.prePhase.loadBool();

    const bool isEqPreDyn   = pCache.eqPreDyn.loadBool();
    const bool isFiltToSc   = pCache.filtToSc.loadBool();
    const bool isEqToSc     = pCache.eqToSc.loadBool();
    const bool isScListen   = pCache.scListen.loadBool();
    const bool isEqIn       = pCache.eqIn.loadBool();
    const bool isMsMode     = pCache.msMode.loadBool();
    const bool isAnalog     = pCache.analogMode.loadBool();
    const double widthTgt   = pCache.stereoWidth.load() * 0.01;

    const bool isCompIn     = pCache.compIn.loadBool();
    const int cMode         = pCache.compMode.loadInt();
    const bool cDetRms      = pCache.compDetRms.loadBool();
    const double cThresh    = pCache.compThresh.load();
    const double cRatio     = pCache.compRatio.load();
    const double cAtkMs     = pCache.compFastAtk.loadBool()
                                  ? 0.35
                                  : static_cast<double>(pCache.compAttack.load());
    const double cRelMs     = pCache.compRelease.load();
    const bool cAutoRel     = pCache.compAutoRel.loadBool();
    const double cKnee      = pCache.compKnee.load();
    const double cMakeupLin = dbToLin(pCache.compMakeup.load());
    const double cMixTgt    = pCache.compMix.load() * 0.01;

    const bool isGateIn     = pCache.gateIn.loadBool();
    const bool isExpander   = pCache.gateExpMode.loadBool();
    const int gExpRatioIdx  = std::clamp(pCache.gateExpRatio.loadInt(), 0, 1);
    const double gExpSlope  = (gExpRatioIdx == 1) ? 3.0 : 1.0; // 4:1 -> 3 dB/dB, 2:1 -> 1 dB/dB
    const bool isGateInv    = pCache.gateInvert.loadBool();
    const double gThresh    = pCache.gateThresh.load();
    const double gRange     = pCache.gateRange.load();
    const double gAtkMs     = pCache.gateAttack.load();
    const double gHoldMs    = pCache.gateHold.load();
    const double gRelMs     = pCache.gateRelease.load();
    const double gHystDb    = std::clamp(static_cast<double>(pCache.gateHysteresis.load()), 0.0, 12.0);

    const double outDrvNorm = pCache.outDrive.load() * 0.01;
    const bool isSoftClip   = pCache.softClip.loadBool();

    if (!moduleSmoothersInit)
    {
        smoothPreIn  = isPreIn ? 1.0 : 0.0;
        smoothEqIn   = isEqIn ? 1.0 : 0.0;
        smoothCompIn = isCompIn ? 1.0 : 0.0;
        smoothGateIn = isGateIn ? 1.0 : 0.0;
        smoothClipIn = isSoftClip ? 1.0 : 0.0;
        moduleSmoothersInit = true;
    }

    // Update filter & preamp voicing coefficients (cached: skips trig recompute when unchanged)
    updatePreampVoicing(osRate, pModel, isLine, pImp, isAnalog);
    updateFiltersAndEq(osRate, isAnalog, numChannels);
    outDcBlocker[0].prepare(osRate, 5.0);
    outDcBlocker[1].prepare(osRate, 5.0);

    // Preamp nonlinear calibration
    const double driveNorm = std::clamp(pDrivePct, 0.0, 100.0) * 0.01;
    const double padScale  = pPad ? 0.1 : 1.0; // -20 dB pad
    const double phaseSign = pPhase ? -1.0 : 1.0;

    // Effective drive into transformer & discrete stage
    const double effDriveDb = (pModel == params::preClean)
                                  ? pGainDb
                                  : (pGainDb * (isLine ? 0.50 : 0.65) + driveNorm * (isLine ? 12.0 : 20.0) - 12.0);
    const double preDriveLinTgt = dbToLin(effDriveDb);
    const double preTrimTgt = (pModel == params::preClean)
                                  ? (pAutoTrim ? (1.0 / std::max(0.05, preDriveLinTgt)) : 1.0)
                                  : (pAutoTrim ? (1.0 / std::max(0.15, preDriveLinTgt))
                                               : (dbToLin(pGainDb) / std::max(0.15, preDriveLinTgt)));

    double biasAmount = 0.0;
    double fluxAmount = 0.0;
    double stage2Drive = 0.0;
    if (pModel == params::preVint76)
    {
        biasAmount  = (isLine ? 0.06 : 0.14) + driveNorm * (isLine ? 0.08 : 0.16);
        fluxAmount  = (isLine ? 0.08 : 0.34) + driveNorm * (isLine ? 0.10 : 0.42);
        stage2Drive = (isLine ? 0.15 : 0.35) + driveNorm * 0.55;
    }
    else if (pModel == params::preWide90)
    {
        biasAmount  = 0.12 + driveNorm * 0.22;
        fluxAmount  = 0.0; // Pure DC-coupled transformerless wideband clarity
        stage2Drive = 0.20 + driveNorm * 0.65;
    }
    else if (pModel == params::preClassA)
    {
        biasAmount  = (isLine ? 0.12 : 0.24) + driveNorm * 0.20;
        fluxAmount  = (isLine ? 0.22 : 0.58) + driveNorm * 0.52;
        stage2Drive = 0.35 + driveNorm * 0.50;
    }
    else if (pModel == params::preUsaOp)
    {
        biasAmount  = 0.09 + driveNorm * 0.14;
        fluxAmount  = (isLine ? 0.10 : 0.28) + driveNorm * 0.30;
        stage2Drive = 0.42 + driveNorm * 0.68;
    }

    // Dynamics ballistics
    const double cAtkCoeff = 1.0 - std::exp(-1.0 / (osRate * std::max(0.00005, cAtkMs * 0.001)));
    const double cRelFastC = 1.0 - std::exp(-1.0 / (osRate * std::max(0.010, (cAutoRel ? 95.0 : cRelMs) * 0.001)));
    const double cRelSlowC = 1.0 - std::exp(-1.0 / (osRate * std::max(0.080, (cAutoRel ? 900.0 : cRelMs * 2.5) * 0.001)));
    const double cSmoothC  = 1.0 - std::exp(-1.0 / (osRate * (cMode == params::compOptSm ? 0.004 : 0.0005)));

    const double gAtkCoeff = 1.0 - std::exp(-1.0 / (osRate * std::max(0.00005, gAtkMs * 0.001)));
    const double gRelCoeff = 1.0 - std::exp(-1.0 / (osRate * std::max(0.005, gRelMs * 0.001)));
    const int gHoldSamples = static_cast<int>(osRate * gHoldMs * 0.001);

    const double paramSmooth = 1.0 - std::exp(-1.0 / (osRate * 0.015));

    // Inline helpers for filters & EQ on a stereo pair
    auto applyFilters = [&](double& sL, double& sR) {
        sL = filterCh[0].hpfStages[1].process(filterCh[0].hpfStages[0].process(sL));
        sL = filterCh[0].lpfStages[1].process(filterCh[0].lpfStages[0].process(sL));
        sR = filterCh[1].hpfStages[1].process(filterCh[1].hpfStages[0].process(sR));
        sR = filterCh[1].lpfStages[1].process(filterCh[1].lpfStages[0].process(sR));
    };

    // Per-band Dynamic EQ parameters & frequency-tailored ballistics (matching nEQ)
    const int eqVoicingVal   = pCache.eqVoicing.loadInt();
    const double eqScaleVal  = pCache.eqScale.load() * 0.01;
    const std::array<bool, 4> bandEn {
        pCache.lfEnable.loadBool(),
        pCache.lmfEnable.loadBool(),
        pCache.hmfEnable.loadBool(),
        pCache.hfEnable.loadBool()
    };
    const std::array<bool, 4> bandBell {
        pCache.lfBell.loadBool(),
        true,
        true,
        pCache.hfBell.loadBool()
    };
    const std::array<double, 4> bandStaticG {
        pCache.lfGain.load() * eqScaleVal,
        pCache.lmfGain.load() * eqScaleVal,
        pCache.hmfGain.load() * eqScaleVal,
        pCache.hfGain.load() * eqScaleVal
    };
    const std::array<double, 4> bandFreq {
        pCache.lfFreq.load(),
        pCache.lmfFreq.load(),
        pCache.hmfFreq.load(),
        pCache.hfFreq.load()
    };
    const std::array<double, 4> bandQ {
        1.0,
        pCache.lmfQ.load(),
        pCache.hmfQ.load(),
        1.0
    };
    const std::array<double, 4> bandDynThr {
        pCache.lfDynThresh.load(),
        pCache.lmfDynThresh.load(),
        pCache.hmfDynThresh.load(),
        pCache.hfDynThresh.load()
    };
    const std::array<double, 4> bandDynRng {
        pCache.lfDynRange.load(),
        pCache.lmfDynRange.load(),
        pCache.hmfDynRange.load(),
        pCache.hfDynRange.load()
    };
    const std::array<int, 4> bandPlace {
        std::clamp(pCache.lfPlacement.loadInt(), 0, 2),
        std::clamp(pCache.lmfPlacement.loadInt(), 0, 2),
        std::clamp(pCache.hmfPlacement.loadInt(), 0, 2),
        std::clamp(pCache.hfPlacement.loadInt(), 0, 2)
    };
    const bool anyBandMsPlacement = (numChannels > 1)
        && (bandPlace[0] != params::eqPlaceStereo
            || bandPlace[1] != params::eqPlaceStereo
            || bandPlace[2] != params::eqPlaceStereo
            || bandPlace[3] != params::eqPlaceStereo);

    static constexpr std::array<double, 4> kDynAtkMs { 22.0, 14.0, 8.0, 5.0 };
    static constexpr std::array<double, 4> kDynRelMs { 180.0, 130.0, 95.0, 70.0 };
    std::array<double, 4> dynAtkCoeff {}, dynRelCoeff {};
    bool anyDynEqActive = false;
    for (int b = 0; b < 4; ++b)
    {
        dynAtkCoeff[static_cast<size_t>(b)] = std::exp(-1.0 / (kDynAtkMs[static_cast<size_t>(b)] * 0.001 * osRate));
        dynRelCoeff[static_cast<size_t>(b)] = std::exp(-1.0 / (kDynRelMs[static_cast<size_t>(b)] * 0.001 * osRate));
        if (bandEn[static_cast<size_t>(b)] && std::abs(bandDynRng[static_cast<size_t>(b)]) >= 0.05)
            anyDynEqActive = true;
    }

    // Sample-rate-invariant Dynamic EQ smoothing & update cadence across 1x/2x/4x/8x OS
    const double dynGainSmoothCoeff = 1.0 - std::exp(-1.0 / (osRate * 0.0015)); // 1.5 ms
    const double dynEnvIdleDecay    = std::exp(-1.0 / (osRate * 0.010));        // 10 ms
    const double dynGainIdleDecay   = std::exp(-1.0 / (osRate * 0.005));        // 5 ms
    const int eqUpdateMask          = (16 << std::clamp(osIdx, 0, 3)) - 1;      // ~0.33 ms cadence

    const double modFadeCoeff = 1.0 - std::exp(-1.0 / (osRate * 0.008)); // 8 ms click-free module crossfade
    const double preInTgt  = isPreIn ? 1.0 : 0.0;
    const double eqInTgt   = isEqIn ? 1.0 : 0.0;
    const double compInTgt = isCompIn ? 1.0 : 0.0;
    const double gateInTgt = isGateIn ? 1.0 : 0.0;
    const double clipInTgt = isSoftClip ? 1.0 : 0.0;

    auto applyEq = [&](double& sL, double& sR, int sampleIdx) {
        if (!isEqIn && smoothEqIn <= 1.0e-4) return;
        const double eqDryL = sL;
        const double eqDryR = sR;

        // If any band uses M or S placement while global M/S is off, encode to M/S for EQ stage
        const bool localMsWrap = (!isMsMode && anyBandMsPlacement && numChannels > 1);
        if (localMsWrap)
        {
            const double m = 0.7071067811865475 * (sL + sR);
            const double s = 0.7071067811865475 * (sL - sR);
            sL = m;
            sR = s;
        }

        if (anyDynEqActive)
        {
            const bool updateCoeffsNow = ((sampleIdx & eqUpdateMask) == 0);
            for (int b = 0; b < 4; ++b)
            {
                const size_t bi = static_cast<size_t>(b);
                double targetDynDb = 0.0;
                if (bandEn[bi] && std::abs(bandDynRng[bi]) >= 0.05)
                {
                    double det = 0.0;
                    if (bandPlace[bi] == params::eqPlaceMid)
                    {
                        det = std::abs(filterCh[0].eqDynDet[bi].process(sL));
                    }
                    else if (bandPlace[bi] == params::eqPlaceSide && numChannels > 1)
                    {
                        det = std::abs(filterCh[1].eqDynDet[bi].process(sR));
                    }
                    else
                    {
                        const double dL = std::abs(filterCh[0].eqDynDet[bi].process(sL));
                        const double dR = std::abs(filterCh[1].eqDynDet[bi].process(sR));
                        det = std::max(dL, dR);
                    }

                    const double coeff = (det > eqDynEnv[bi]) ? dynAtkCoeff[bi] : dynRelCoeff[bi];
                    eqDynEnv[bi] = coeff * eqDynEnv[bi] + (1.0 - coeff) * det;

                    const double envDb = linToDb(eqDynEnv[bi] + 1.0e-9);
                    constexpr double kneeDb = 6.0;
                    const double diff = envDb - bandDynThr[bi];
                    double overshoot = 0.0;
                    if (diff >= kneeDb * 0.5)
                        overshoot = diff;
                    else if (diff > -kneeDb * 0.5)
                    {
                        const double t = diff + kneeDb * 0.5;
                        overshoot = (t * t) / (2.0 * kneeDb);
                    }
                    const double amount = 1.0 - std::exp(-overshoot / 10.0);
                    targetDynDb = amount * bandDynRng[bi];
                }
                else
                {
                    eqDynEnv[bi] *= dynEnvIdleDecay;
                }

                eqDynGainSmooth[bi] += dynGainSmoothCoeff * (targetDynDb - eqDynGainSmooth[bi]);

                if (updateCoeffsNow)
                {
                    const double totalG = bandStaticG[bi] + eqDynGainSmooth[bi];
                    designEqBandForChannel(0, b, osRate, eqVoicingVal, isAnalog,
                                           bandEn[bi] && bandAppliesToChannel(bandPlace[bi], 0, numChannels),
                                           bandBell[bi], bandFreq[bi], bandQ[bi], totalG);
                    designEqBandForChannel(1, b, osRate, eqVoicingVal, isAnalog,
                                           bandEn[bi] && bandAppliesToChannel(bandPlace[bi], 1, numChannels),
                                           bandBell[bi], bandFreq[bi], bandQ[bi], totalG);
                }
            }
        }
        else
        {
            for (int b = 0; b < 4; ++b)
            {
                eqDynEnv[static_cast<size_t>(b)] *= dynEnvIdleDecay;
                eqDynGainSmooth[static_cast<size_t>(b)] *= dynGainIdleDecay;
            }
        }

        sL = filterCh[0].eqBands[0].process(sL);
        sL = filterCh[0].lfShoulderDip.process(sL);
        sL = filterCh[0].eqBands[1].process(sL);
        sL = filterCh[0].eqBands[2].process(sL);
        sL = filterCh[0].eqBands[3].process(sL);
        sL = filterCh[0].hfShoulderDip.process(sL);
        sL = filterCh[0].airShelf.process(sL);

        sR = filterCh[1].eqBands[0].process(sR);
        sR = filterCh[1].lfShoulderDip.process(sR);
        sR = filterCh[1].eqBands[1].process(sR);
        sR = filterCh[1].eqBands[2].process(sR);
        sR = filterCh[1].eqBands[3].process(sR);
        sR = filterCh[1].hfShoulderDip.process(sR);
        sR = filterCh[1].airShelf.process(sR);

        if (localMsWrap)
        {
            const double m = sL;
            const double s = sR;
            sL = 0.7071067811865475 * (m + s);
            sR = 0.7071067811865475 * (m - s);
        }

        if (smoothEqIn < 0.9999)
        {
            sL = eqDryL + (sL - eqDryL) * smoothEqIn;
            sR = eqDryR + (sR - eqDryR) * smoothEqIn;
        }
    };

    double blockMaxCompGr = 0.0;
    double blockMaxGateGr = 0.0;
    double blockMaxPreSat = 0.0;
    double blockMaxPreLvl = 0.0;
    double blockMaxCompIn = 0.0;
    double blockMaxCompOut = 0.0;

    const int histStride = std::max(1, static_cast<int>(osRate / 32.0));

    for (int i = 0; i < numSamples; ++i)
    {
        smoothPreGain  += paramSmooth * (preDriveLinTgt - smoothPreGain);
        smoothPreTrim  += paramSmooth * (preTrimTgt - smoothPreTrim);
        smoothBias     += paramSmooth * (biasAmount - smoothBias);
        smoothFlux     += paramSmooth * (fluxAmount - smoothFlux);
        smoothStage2   += paramSmooth * (stage2Drive - smoothStage2);
        smoothHarmNorm += paramSmooth * (pHarmNorm - smoothHarmNorm);
        smoothOutDrive += paramSmooth * (outDrvNorm - smoothOutDrive);
        smoothCompMix  += paramSmooth * (cMixTgt - smoothCompMix);
        smoothWidth    += paramSmooth * (widthTgt - smoothWidth);
        smoothPreIn    += modFadeCoeff * (preInTgt - smoothPreIn);
        smoothEqIn     += modFadeCoeff * (eqInTgt - smoothEqIn);
        smoothCompIn   += modFadeCoeff * (compInTgt - smoothCompIn);
        smoothGateIn   += modFadeCoeff * (gateInTgt - smoothGateIn);
        smoothClipIn   += modFadeCoeff * (clipInTgt - smoothClipIn);

        double sL = static_cast<double>(data[0][i]);
        double sR = (numChannels > 1) ? static_cast<double>(data[1][i]) : sL;

        // --------------------------------------------------------------------
        // STAGE 1: 1-to-1 Console Preamp (Pad, Phase, Transformer, Discrete)
        // --------------------------------------------------------------------
        sL *= padScale * phaseSign;
        sR *= padScale * phaseSign;

        if (isPreIn || smoothPreIn > 1.0e-4)
        {
            const double preDryL = sL;
            const double preDryR = sR;
            const double inAbsL = std::abs(sL);
            const double inAbsR = std::abs(sR);

            const double wetPreL = processPreampSample(0, sL, pModel, isLine, smoothPreGain, smoothBias, smoothFlux, smoothStage2, smoothHarmNorm, smoothPreTrim);
            const double wetPreR = processPreampSample(1, sR, pModel, isLine, smoothPreGain, smoothBias, smoothFlux, smoothStage2, smoothHarmNorm, smoothPreTrim);
            sL = preDryL + (wetPreL - preDryL) * smoothPreIn;
            sR = preDryR + (wetPreR - preDryR) * smoothPreIn;

            // True nonlinear saturation activity indicator (0..100%)
            const double peakIn = std::max(inAbsL, inAbsR);
            const double driveEff = (pModel == params::preClean) ? 0.0 : (peakIn * smoothPreGain * (isLine ? 0.45 : 0.72));
            const double satMetric = (driveEff > 1.0e-5) ? std::clamp(1.0 - (std::tanh(driveEff) / driveEff), 0.0, 1.0) : 0.0;
            blockMaxPreSat = std::max(blockMaxPreSat, std::min(1.0, std::sqrt(satMetric) * 1.45) * smoothPreIn);
            blockMaxPreLvl = std::max(blockMaxPreLvl, std::max(std::abs(sL), std::abs(sR)));
        }

        // Optional M/S encoding before Filters / EQ / Dynamics
        if (isMsMode && numChannels > 1)
        {
            const double m = 0.7071067811865475 * (sL + sR);
            const double s = 0.7071067811865475 * (sL - sR);
            sL = m;
            sR = s;
        }

        // Sidechain tap (External SC or Internal)
        double scL = (scData != nullptr) ? static_cast<double>(scData[0][i]) : sL;
        double scR = (scData != nullptr) ? static_cast<double>(scData[1][i]) : sR;
        if (scData != nullptr && isMsMode && numChannels > 1)
        {
            const double m = 0.7071067811865475 * (scL + scR);
            const double s = 0.7071067811865475 * (scL - scR);
            scL = m;
            scR = s;
        }

        // --------------------------------------------------------------------
        // STAGE 2: Input Filters (Audio Path or Sidechain Path)
        // --------------------------------------------------------------------
        if (isFiltToSc)
            applyFilters(scL, scR);
        else
            applyFilters(sL, sR);

        // --------------------------------------------------------------------
        // STAGE 3A: EQ Pre-Dynamics (if enabled) or EQ-to-SC
        // --------------------------------------------------------------------
        if (isEqToSc)
        {
            applyEq(scL, scR, i);
        }
        else if (isEqPreDyn)
        {
            applyEq(sL, sR, i);
            if (scData == nullptr && !isFiltToSc)
            {
                scL = sL;
                scR = sR;
            }
        }

        // --------------------------------------------------------------------
        // STAGE 4: Dynamics (Gate/Expander + Classic Feedback-VCA Compressor)
        // --------------------------------------------------------------------
        // Apply internal compressor SC HPF + LF-weighted SC Tilt to detector signal
        const double detScL = filterCh[0].scTilt.process(filterCh[0].scHpf.process(scL));
        const double detScR = filterCh[1].scTilt.process(filterCh[1].scHpf.process(scR));

        // Optional Gate Lookahead delay line (delays audio & comp key together so gate looks ahead
        // without misaligning compressor detection)
        double compScL = detScL;
        double compScR = detScR;
        if (isGateIn && gateLookaheadOsSamples > 0)
        {
            gateDelayBuf.setSample(0, gateDelayWritePos, static_cast<float>(sL));
            gateDelayBuf.setSample(1, gateDelayWritePos, static_cast<float>(sR));
            gateDelayBuf.setSample(2, gateDelayWritePos, static_cast<float>(detScL));
            gateDelayBuf.setSample(3, gateDelayWritePos, static_cast<float>(detScR));
            int readPos = gateDelayWritePos - gateLookaheadOsSamples;
            if (readPos < 0) readPos += gateDelayCapacity;
            sL      = static_cast<double>(gateDelayBuf.getSample(0, readPos));
            sR      = static_cast<double>(gateDelayBuf.getSample(1, readPos));
            compScL = static_cast<double>(gateDelayBuf.getSample(2, readPos));
            compScR = static_cast<double>(gateDelayBuf.getSample(3, readPos));
            if (++gateDelayWritePos >= gateDelayCapacity) gateDelayWritePos = 0;
        }

        const bool unlinkedMsDyn = (isMsMode && numChannels > 1);

        // 4a. Gate / Expander (unlinked Mid & Side in M/S mode, stereo-linked in Stereo mode)
        if (isGateIn || smoothGateIn > 1.0e-4)
        {
            auto processGateCh = [&](int ch, double gateDet) {
                const size_t ci = static_cast<size_t>(ch);
                const double gEnvCoeff = (gateDet > gateEnv[ci]) ? gAtkCoeff : gRelCoeff;
                gateEnv[ci] += gEnvCoeff * (gateDet - gateEnv[ci]);
                const double gateDb = linToDb(gateEnv[ci]);

                // Configurable hysteresis (0..12 dB, default 3 dB) to eliminate chatter
                if (!gateIsOpen[ci] && gateDb >= gThresh)
                {
                    gateIsOpen[ci] = true;
                    gateHoldCounter[ci] = gHoldSamples;
                }
                else if (gateIsOpen[ci])
                {
                    if (gateDb >= (gThresh - gHystDb))
                        gateHoldCounter[ci] = gHoldSamples;
                    else if (gateHoldCounter[ci] > 0)
                        --gateHoldCounter[ci];
                    else
                        gateIsOpen[ci] = false;
                }

                double targetGateGrDb = 0.0;
                if (isExpander)
                {
                    // Smooth downward expander (2:1 or 4:1)
                    if (gateDb < gThresh)
                        targetGateGrDb = std::min(gRange, (gThresh - gateDb) * gExpSlope);
                }
                else
                {
                    targetGateGrDb = gateIsOpen[ci] ? 0.0 : gRange;
                }

                if (isGateInv)
                    targetGateGrDb = gRange - targetGateGrDb; // Inverse / Duck mode

                const double targetGateLin = dbToLin(-targetGateGrDb);
                const double gSmCoeff = (targetGateLin > gateGainSmooth[ci]) ? gAtkCoeff : gRelCoeff;
                gateGainSmooth[ci] += gSmCoeff * (targetGateLin - gateGainSmooth[ci]);
            };

            if (unlinkedMsDyn)
            {
                processGateCh(0, std::abs(detScL));
                processGateCh(1, std::abs(detScR));
            }
            else
            {
                processGateCh(0, std::max(std::abs(detScL), std::abs(detScR)));
                gateEnv[1]         = gateEnv[0];
                gateIsOpen[1]      = gateIsOpen[0];
                gateHoldCounter[1] = gateHoldCounter[0];
                gateGainSmooth[1]  = gateGainSmooth[0];
            }

            const double gEffL = 1.0 + smoothGateIn * (gateGainSmooth[0] - 1.0);
            const double gEffR = 1.0 + smoothGateIn * (gateGainSmooth[1] - 1.0);
            sL *= gEffL;
            sR *= gEffR;
            const double gateGrNow = std::max(-linToDb(gEffL), -linToDb(gEffR));
            blockMaxGateGr = std::max(blockMaxGateGr, gateGrNow);
        }
        else
        {
            gateGainSmooth[0] = 1.0;
            gateGainSmooth[1] = 1.0;
        }

        // 4b. Compressor (FB-VCA / FF-BUS / DIODE / OPT-SM; unlinked Mid & Side in M/S mode)
        if (isCompIn || smoothCompIn > 1.0e-4)
        {
            const double preCompL = sL;
            const double preCompR = sR;
            blockMaxCompIn = std::max(blockMaxCompIn, std::max(std::abs(preCompL), std::abs(preCompR)));

            const bool isFeedback = (cMode == params::compVintFb || cMode == params::compDiode);
            const double rmsCoeff = 1.0 - std::exp(-1.0 / (osRate * 0.012));
            const double effKnee  = (cMode == params::compDiode) ? std::max(cKnee, 6.0) : cKnee;

            auto processCompCh = [&](int ch, double peakDet, double instPwr) -> double {
                const size_t ci = static_cast<size_t>(ch);
                compRmsPower[ci] += rmsCoeff * (instPwr - compRmsPower[ci]);

                const double cDet = (cDetRms || cMode == params::compOptSm)
                                        ? std::sqrt(std::max(1.0e-18, compRmsPower[ci]))
                                        : peakDet;

                compEnvFast[ci] += ((cDet > compEnvFast[ci]) ? cAtkCoeff : cRelFastC) * (cDet - compEnvFast[ci]);
                compEnvSlow[ci] += ((cDet > compEnvSlow[ci]) ? (cAtkCoeff * 0.25) : cRelSlowC) * (cDet - compEnvSlow[ci]);

                const double envLevel = cAutoRel ? std::max(compEnvFast[ci], compEnvSlow[ci]) : compEnvFast[ci];
                const double envDb = linToDb(envLevel);

                const double over = envDb - cThresh;
                double grDb = 0.0;
                if (effKnee > 0.05 && over > -0.5 * effKnee && over < 0.5 * effKnee)
                {
                    const double xk = over + 0.5 * effKnee;
                    grDb = ((1.0 - 1.0 / cRatio) * xk * xk) / (2.0 * effKnee);
                }
                else if (over >= 0.5 * effKnee)
                {
                    grDb = over * (1.0 - 1.0 / cRatio);
                }

                if (cMode == params::compVintFb)
                    grDb = std::min(32.0, grDb * 1.08);
                else if (cMode == params::compDiode)
                    grDb = std::min(32.0, grDb * 1.04);

                const double targetCompLin = dbToLin(-grDb);
                compGainSmooth[ci] += cSmoothC * (targetCompLin - compGainSmooth[ci]);
                compFbGain[ci] = compGainSmooth[ci];
                return grDb;
            };

            double grDbL = 0.0;
            double grDbR = 0.0;
            if (unlinkedMsDyn)
            {
                const double cDetL = compScL * (isFeedback ? compFbGain[0] : 1.0);
                const double cDetR = compScR * (isFeedback ? compFbGain[1] : 1.0);
                grDbL = processCompCh(0, std::abs(cDetL), cDetL * cDetL);
                grDbR = processCompCh(1, std::abs(cDetR), cDetR * cDetR);
            }
            else
            {
                const double fbScale = isFeedback ? compFbGain[0] : 1.0;
                const double cDetL = compScL * fbScale;
                const double cDetR = compScR * fbScale;
                grDbL = processCompCh(0, std::max(std::abs(cDetL), std::abs(cDetR)), 0.5 * (cDetL * cDetL + cDetR * cDetR));
                grDbR = grDbL;
                compRmsPower[1]   = compRmsPower[0];
                compEnvFast[1]    = compEnvFast[0];
                compEnvSlow[1]    = compEnvSlow[0];
                compGainSmooth[1] = compGainSmooth[0];
                compFbGain[1]     = compFbGain[0];
            }

            double wetCompL = preCompL * compGainSmooth[0] * cMakeupLin;
            double wetCompR = preCompR * compGainSmooth[1] * cMakeupLin;

            // Diode-Bridge topology adds subtle warm Class-A diode harmonic glue proportional to GR
            if (cMode == params::compDiode)
            {
                const double grNormL = std::clamp(grDbL / 18.0, 0.0, 1.0);
                const double kDiodeL = 0.55 + grNormL * 0.85;
                wetCompL = diodeCompAdaa[0].process(wetCompL * kDiodeL, 0.06 * grNormL) / kDiodeL;

                const double grNormR = std::clamp(grDbR / 18.0, 0.0, 1.0);
                const double kDiodeR = 0.55 + grNormR * 0.85;
                wetCompR = diodeCompAdaa[1].process(wetCompR * kDiodeR, 0.06 * grNormR) / kDiodeR;
            }

            // Parallel compression mix + click-free bypass crossfade right inside the channel strip
            const double effCompMix = smoothCompMix * smoothCompIn;
            sL = preCompL + (wetCompL - preCompL) * effCompMix;
            sR = preCompR + (wetCompR - preCompR) * effCompMix;

            const double compGrNow = std::max(-linToDb(compGainSmooth[0]), -linToDb(compGainSmooth[1])) * smoothCompIn;
            blockMaxCompGr  = std::max(blockMaxCompGr, compGrNow);
            blockMaxCompOut = std::max(blockMaxCompOut, std::max(std::abs(sL), std::abs(sR)));
        }
        else
        {
            compGainSmooth[0] = 1.0;
            compGainSmooth[1] = 1.0;
            compFbGain[0] = 1.0;
            compFbGain[1] = 1.0;
        }

        // --------------------------------------------------------------------
        // STAGE 3B: EQ Post-Dynamics (Classic Console Default)
        // --------------------------------------------------------------------
        if (!isEqPreDyn && !isEqToSc)
        {
            applyEq(sL, sR, i);
        }

        // Decode M/S if active, and apply Stereo Width
        if (isMsMode && numChannels > 1)
        {
            const double m = sL;
            const double s = sR * smoothWidth;
            sL = 0.7071067811865475 * (m + s);
            sR = 0.7071067811865475 * (m - s);
        }
        else if (numChannels > 1 && std::abs(smoothWidth - 1.0) > 1.0e-4)
        {
            const double m = 0.5 * (sL + sR);
            const double s = 0.5 * (sL - sR) * smoothWidth;
            sL = m + s;
            sR = m - s;
        }

        // Subtle Console Crosstalk when ANALOG mode is engaged (-62 dB L<->R bleed)
        if (isAnalog && numChannels > 1)
        {
            const double xtalk = 0.00079; // ~-62 dB
            const double nl = sL + sR * xtalk;
            const double nr = sR + sL * xtalk;
            sL = nl;
            sR = nr;
        }

        // --------------------------------------------------------------------
        // STAGE 5: Console Output Bus Drive + Soft Clip (Output Fader applied post-AUTO)
        // --------------------------------------------------------------------
        if (smoothOutDrive > 0.005)
        {
            const double kOut = 0.45 + smoothOutDrive * 1.65;
            sL = outDriveAdaa[0].process(sL * kOut, 0.03 * smoothOutDrive) / kOut;
            sR = outDriveAdaa[1].process(sR * kOut, 0.03 * smoothOutDrive) / kOut;
            sL = outDcBlocker[0].process(sL);
            sR = outDcBlocker[1].process(sR);
        }

        if (isSoftClip || smoothClipIn > 1.0e-4)
        {
            // -0.3 dBFS ceiling (~0.966) using ADAA1 tanh with click-free crossfade
            constexpr double ceilLin = 0.9660508789898134;
            const double clL = softClipAdaa[0].process(sL / ceilLin, 0.0) * ceilLin;
            const double clR = softClipAdaa[1].process(sR / ceilLin, 0.0) * ceilLin;
            sL = sL + (clL - sL) * smoothClipIn;
            sR = sR + (clR - sR) * smoothClipIn;
        }

        if (isScListen)
        {
            double scOutL = detScL;
            double scOutR = detScR;
            if (isMsMode && numChannels > 1)
            {
                scOutL = 0.7071067811865475 * (detScL + detScR);
                scOutR = 0.7071067811865475 * (detScL - detScR);
            }
            // Safety soft-limit sidechain audition cleanly at -0.45 dBFS
            constexpr double scCeil = 0.95;
            sL = std::tanh(scOutL / scCeil) * scCeil;
            sR = std::tanh(scOutR / scCeil) * scCeil;
        }

        data[0][i] = static_cast<float>(sL);
        if (numChannels > 1)
            data[1][i] = static_cast<float>(sR);

        // Dynamics scrolling history ring buffer (~32 Hz)
        histPeakComp = std::max(histPeakComp, static_cast<float>(std::max(-linToDb(compGainSmooth[0]), -linToDb(compGainSmooth[1]))));
        histPeakGate = std::max(histPeakGate, static_cast<float>(std::max(-linToDb(gateGainSmooth[0]), -linToDb(gateGainSmooth[1]))));
        if (++histSampleAccum >= histStride)
        {
            histSampleAccum = 0;
            const int hi = histWriteIndex.load(std::memory_order_relaxed);
            histCompGr[static_cast<size_t>(hi)] = histPeakComp;
            histGateGr[static_cast<size_t>(hi)] = histPeakGate;
            histWriteIndex.store((hi + 1) & (kHistorySize - 1), std::memory_order_relaxed);
            histPeakComp = 0.0f;
            histPeakGate = 0.0f;
        }
    }

    // Update dynamics & preamp atomic meters
    auto smoothUpDown = [](std::atomic<float>& m, float val, float decay = 0.85f) {
        const float prev = m.load(std::memory_order_relaxed);
        const float next = (val > prev) ? val : (prev * decay + val * (1.0f - decay));
        m.store(next, std::memory_order_relaxed);
    };

    smoothUpDown(meterCompGr, static_cast<float>(blockMaxCompGr), 0.82f);
    smoothUpDown(meterGateGr, static_cast<float>(blockMaxGateGr), 0.82f);
    smoothUpDown(meterPreSat, static_cast<float>(blockMaxPreSat * 100.0), 0.84f);
    smoothUpDown(meterPreHeadroom, static_cast<float>(linToDb(blockMaxPreLvl)), 0.84f);
    smoothUpDown(meterCompIn, static_cast<float>(linToDb(blockMaxCompIn)), 0.84f);
    smoothUpDown(meterCompOut, static_cast<float>(linToDb(blockMaxCompOut)), 0.84f);
    for (int b = 0; b < 4; ++b)
        meterEqDynGain[static_cast<size_t>(b)].store(
            isEqIn ? static_cast<float>(eqDynGainSmooth[static_cast<size_t>(b)]) : 0.0f,
            std::memory_order_relaxed);
}

// ============================================================================
// Thread-Safe UI Readouts
// ============================================================================
MeterSnapshot Processor::getMeters() const noexcept
{
    return {
        meterInL.load(std::memory_order_relaxed),
        meterInR.load(std::memory_order_relaxed),
        meterOutL.load(std::memory_order_relaxed),
        meterOutR.load(std::memory_order_relaxed),
        meterCompGr.load(std::memory_order_relaxed),
        meterGateGr.load(std::memory_order_relaxed),
        meterPreSat.load(std::memory_order_relaxed),
        meterPreHeadroom.load(std::memory_order_relaxed),
        meterAutoGain.load(std::memory_order_relaxed),
        meterCompIn.load(std::memory_order_relaxed),
        meterCompOut.load(std::memory_order_relaxed),
        {
            meterEqDynGain[0].load(std::memory_order_relaxed),
            meterEqDynGain[1].load(std::memory_order_relaxed),
            meterEqDynGain[2].load(std::memory_order_relaxed),
            meterEqDynGain[3].load(std::memory_order_relaxed)
        }
    };
}

void Processor::copyRtaBuffers(std::array<float, kRtaFftSize>& preOut,
                               std::array<float, kRtaFftSize>& postOut) const noexcept
{
    const int idx = rtaWriteIndex.load(std::memory_order_relaxed);
    for (int i = 0; i < kRtaFftSize; ++i)
    {
        const size_t src = static_cast<size_t>((idx + i) & (kRtaFftSize - 1));
        preOut[static_cast<size_t>(i)]  = rtaPreRing[src];
        postOut[static_cast<size_t>(i)] = rtaPostRing[src];
    }
}

void Processor::copyDynamicsHistory(std::array<float, kHistorySize>& compGrOut,
                                    std::array<float, kHistorySize>& gateGrOut) const noexcept
{
    const int idx = histWriteIndex.load(std::memory_order_relaxed);
    for (int i = 0; i < kHistorySize; ++i)
    {
        const size_t src = static_cast<size_t>((idx + i) & (kHistorySize - 1));
        compGrOut[static_cast<size_t>(i)] = histCompGr[src];
        gateGrOut[static_cast<size_t>(i)] = histGateGr[src];
    }
}
} // namespace NStrip

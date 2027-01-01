#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace n1080
{

constexpr int kNumRomWaves = 128;

struct RomWave
{
    std::string name;
    std::string group; // "INT-A", "INT-B", "XP-A ", "XP-B ", "XP-C ", "XP-D "
    double sampleRate { 32000.0 };
    double rootFreqHz { 261.625565 };
    bool looped { true };
    bool unpitched { false };
    int loopStart { 0 };
    int loopEnd { 0 };
    std::vector<float> samples;

    struct Zone
    {
        int keyLow { 0 };
        int keyHigh { 127 };
        double rootFreqHz { 261.625565 };
        bool looped { false };
        int loopStart { 0 };
        int loopEnd { 0 };
        std::vector<float> samples;
    };
    std::vector<Zone> zones;
};

// Studio-grade 32 kHz Clean-Room PCM Wave ROM:
// - Zero-seam integer-cycle periodic loops (0.000 dB loop discontinuity -> zero wobble/clicks!)
// - 5-zone natural full-decay Acoustic Pianos (C2..C6)
// - 3-zone glassy Roland SA / Rhodes / Crystal EPs (C3..C5)
// - Natural full-decay Plucked Guitars, Clavinet, Harpsichord, Harp, and Basses
// - Exact-bin detuned lush Strings, Choirs, Brass, Winds, Pads, and SuperSaws
class WaveRom
{
public:
    static const WaveRom& instance()
    {
        static const WaveRom rom;
        return rom;
    }

    const RomWave& getWave(int index) const noexcept
    {
        return waves_[static_cast<size_t>(std::clamp(index, 0, kNumRomWaves - 1))];
    }

    inline int selectZone(int waveIndex, int midiNote) const noexcept
    {
        const auto& w = getWave(waveIndex);
        for (size_t z = 0; z < w.zones.size(); ++z)
            if (midiNote >= w.zones[z].keyLow && midiNote <= w.zones[z].keyHigh)
                return static_cast<int>(z);
        return -1;
    }

    inline double getZoneRootFreq(int waveIndex, int zoneIdx) const noexcept
    {
        const auto& w = getWave(waveIndex);
        if (zoneIdx >= 0 && zoneIdx < static_cast<int>(w.zones.size()))
            return w.zones[static_cast<size_t>(zoneIdx)].rootFreqHz;
        return w.rootFreqHz;
    }

    // 4-point Hermite cubic interpolation with mathematically clean looping
    inline float readSample(int waveIndex, double& phaseSamples, double phaseInc, bool& finished, int zoneIdx = -1) const noexcept
    {
        const auto& w = getWave(waveIndex);
        const bool useZone = (zoneIdx >= 0 && zoneIdx < static_cast<int>(w.zones.size()));
        const auto& vec = useZone ? w.zones[static_cast<size_t>(zoneIdx)].samples : w.samples;
        const bool isLooped = useZone ? w.zones[static_cast<size_t>(zoneIdx)].looped : w.looped;
        const int loopStart = useZone ? w.zones[static_cast<size_t>(zoneIdx)].loopStart : w.loopStart;
        const int loopEnd   = useZone ? w.zones[static_cast<size_t>(zoneIdx)].loopEnd   : w.loopEnd;

        const int len = static_cast<int>(vec.size());
        if (len < 4)
        {
            finished = true;
            return 0.0f;
        }

        if (isLooped && loopEnd > loopStart + 4)
        {
            const double loopLenD = static_cast<double>(loopEnd - loopStart);
            while (phaseSamples >= static_cast<double>(loopEnd))
                phaseSamples -= loopLenD;
        }
        else if (phaseSamples >= static_cast<double>(len - 2))
        {
            finished = true;
            return 0.0f;
        }

        const int i0 = static_cast<int>(phaseSamples);
        const float frac = static_cast<float>(phaseSamples - static_cast<double>(i0));

        auto sampleAt = [&](int idx) noexcept -> float
        {
            if (isLooped && loopEnd > loopStart + 4)
            {
                const int ll = loopEnd - loopStart;
                if (idx >= loopEnd)
                    idx = loopStart + ((idx - loopStart) % ll);
                else if (idx < loopStart && i0 >= loopStart)
                    idx = loopEnd - 1 - ((loopStart - 1 - idx) % ll);
                else if (idx < 0)
                    idx = 0;
            }
            else
            {
                idx = std::clamp(idx, 0, len - 1);
            }
            return vec[static_cast<size_t>(idx)];
        };

        const float y0 = sampleAt(i0 - 1);
        const float y1 = sampleAt(i0);
        const float y2 = sampleAt(i0 + 1);
        const float y3 = sampleAt(i0 + 2);

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

        phaseSamples += phaseInc;
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

private:
    static constexpr double kTwoPi = 6.28318530717958647692;
    static constexpr double kRomSr = 32000.0;
    static constexpr double kC4    = 261.6255653005986;

    std::array<RomWave, kNumRomWaves> waves_;

    struct Rng
    {
        uint32_t s { 0x1080BEEFu };
        float nextFloat() noexcept
        {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            return static_cast<float>(static_cast<int32_t>(s)) * (1.0f / 2147483648.0f);
        }
    };

    static void normalize(std::vector<float>& buf, float targetPeak = 0.88f)
    {
        float peak = 1.0e-6f;
        for (float v : buf) peak = std::max(peak, std::abs(v));
        const float g = targetPeak / peak;
        for (float& v : buf) v *= g;
    }

    static void applyShortTailFade(std::vector<float>& buf, int fadeLen = 1024)
    {
        const int n = static_cast<int>(buf.size());
        const int fl = std::min(fadeLen, n / 4);
        for (int i = 0; i < fl; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(fl);
            buf[static_cast<size_t>(n - fl + i)] *= (1.0f - t);
        }
    }

    // ========================================================================
    // 1. Natural Full-Decay Acoustic Piano Zone Builder (ZERO loop wobble!)
    // ========================================================================
    static RomWave::Zone buildPianoZone(int keyLo, int keyHigh, double rootHz,
                                        float brightness, float hammerAmt, float inharm,
                                        float unisonSpread, float decayRate)
    {
        RomWave::Zone zn;
        zn.keyLow = keyLo;
        zn.keyHigh = keyHigh;
        zn.rootFreqHz = rootHz;
        zn.looped = false;

        const double durSec = std::clamp(3.2 - (rootHz / 1200.0) * 1.4, 1.4, 3.2);
        const int len = static_cast<int>(kRomSr * durSec);
        zn.samples.assign(static_cast<size_t>(len), 0.0f);

        Rng rng;
        float lp1 = 0.0f, lp2 = 0.0f;
        const int maxH = std::min(20, static_cast<int>((kRomSr * 0.43) / rootHz));

        // Precompute realistic piano partial weights & individual physical decay rates
        struct Partial { double f; double amp; double dec; double ph; };
        std::vector<Partial> partials;
        partials.reserve(static_cast<size_t>(maxH * 3));
        const int strings = (rootHz < 100.0) ? 2 : 3;

        // Crisp bright Roland JV-1080 acoustic piano brightness & full harmonic presence (2-6 kHz sparkle)
        for (int s = 0; s < strings; ++s)
        {
            const double detCents = (strings == 2) ? ((s == 0 ? -0.35 : 0.35) * unisonSpread)
                                                   : (static_cast<double>(s - 1) * 0.42 * unisonSpread);
            const double det = std::pow(2.0, detCents / 1200.0);
            for (int h = 1; h <= maxH; ++h)
            {
                const double k = static_cast<double>(h);
                const double stretch = std::sqrt(1.0 + static_cast<double>(inharm) * k * k);
                const double freq = rootHz * k * det * stretch;
                if (freq >= kRomSr * 0.44) break;
                const double strike = std::abs(std::sin(3.14159265 * k / 7.5));
                // Rich bright piano harmonic curve (brighter attack presence, warm singing fundamental)
                const double slope = std::pow(1.0 / k, 1.05 - 0.38 * brightness);
                const double amp = slope * (0.45 + 0.55 * strike) * (1.0 / strings);
                // Natural piano string decay: fundamental sings for ~3s, upper sparkle decays over 0.3-1.2s
                const double dec = static_cast<double>(decayRate) * (0.28 + 0.22 * std::pow(k, 1.20));
                partials.push_back({ freq, amp, dec, (s * 0.53 + h * 0.17) });
            }
        }

        // Fast incremental oscillator accumulation per partial
        for (const auto& p : partials)
        {
            const double w = kTwoPi * p.f / kRomSr;
            const double dMul = std::exp(-p.dec / kRomSr);
            const double c = std::cos(w), sn = std::sin(w);
            double re = std::cos(p.ph) * p.amp;
            double im = std::sin(p.ph) * p.amp;
            for (int n = 0; n < len; ++n)
            {
                zn.samples[static_cast<size_t>(n)] += static_cast<float>(im);
                const double nRe = (re * c - im * sn) * dMul;
                const double nIm = (re * sn + im * c) * dMul;
                re = nRe;
                im = nIm;
            }
        }

        // Crisp wooden felt hammer attack thump (first 16 ms) + smooth 1.5 ms onset ramp
        const int hammerLen = std::min(len, static_cast<int>(kRomSr * 0.025));
        for (int n = 0; n < hammerLen; ++n)
        {
            const double t = static_cast<double>(n) / kRomSr;
            const float raw = rng.nextFloat();
            lp1 += 0.28f * (raw - lp1);
            lp2 += 0.22f * (lp1 - lp2);
            const float thump = (lp1 - lp2 * 0.5f) * hammerAmt * static_cast<float>(std::exp(-t * 160.0));
            zn.samples[static_cast<size_t>(n)] += thump;
        }
        const int onset = std::min(len, 42); // ~1.3 ms natural hammer contact
        for (int n = 0; n < onset; ++n)
            zn.samples[static_cast<size_t>(n)] *= static_cast<float>(n) / static_cast<float>(onset);

        applyShortTailFade(zn.samples, 2048);
        normalize(zn.samples, 0.88f);
        return zn;
    }

    RomWave buildMultiZonePiano(const std::string& name, const std::string& group,
                                float brightness, float hammerAmt, float inharm,
                                float unisonSpread, float decayRate)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        w.rootFreqHz = kC4;
        w.looped = false;

        // 5 full-range acoustic zones: C2, C3, C4, C5, C6
        w.zones.push_back(buildPianoZone(0,  42, 65.40639,  brightness * 1.1f,  hammerAmt * 0.9f, inharm * 0.35f, unisonSpread, decayRate * 0.72f));
        w.zones.push_back(buildPianoZone(43, 54, 130.81278, brightness * 1.05f, hammerAmt,        inharm * 0.65f, unisonSpread, decayRate * 0.88f));
        w.zones.push_back(buildPianoZone(55, 66, 261.62556, brightness,         hammerAmt,        inharm,         unisonSpread, decayRate));
        w.zones.push_back(buildPianoZone(67, 78, 523.25113, brightness * 0.85f, hammerAmt * 0.85f, inharm * 1.4f, unisonSpread, decayRate * 1.25f));
        w.zones.push_back(buildPianoZone(79, 127, 1046.5023, brightness * 0.68f, hammerAmt * 0.7f, inharm * 1.8f, unisonSpread, decayRate * 1.65f));
        w.samples = w.zones[2].samples; // Mid C4 fallback
        return w;
    }

    // ========================================================================
    // 2. Authentic Roland SA / Rhodes / Crystal EP Builder (3-zone, silky!)
    // ========================================================================
    static RomWave::Zone buildEpZone(int keyLo, int keyHigh, double rootHz,
                                     double tineRatio1, double tineAmt1, double tineDec1,
                                     double tineRatio2, double tineAmt2, double bodyWarmth, double bodyDec)
    {
        RomWave::Zone zn;
        zn.keyLow = keyLo;
        zn.keyHigh = keyHigh;
        zn.rootFreqHz = rootHz;
        zn.looped = false;

        const int len = static_cast<int>(kRomSr * 2.8);
        zn.samples.assign(static_cast<size_t>(len), 0.0f);

        for (int n = 0; n < len; ++n)
        {
            const double t = static_cast<double>(n) / kRomSr;
            const double onset = std::min(1.0, t / 0.0022);
            const double bEnv = std::exp(-t * bodyDec);
            const double h2Env = std::exp(-t * (bodyDec * 1.85));
            const double h3Env = std::exp(-t * (bodyDec * 2.9));
            const double t1Env = std::exp(-t * tineDec1);
            const double t2Env = std::exp(-t * (tineDec1 * 1.9));

            // Liquid warm tine body + classic glassy SA bell transient
            const double fmMod = bodyWarmth * 0.45 * std::exp(-t * 5.2) * std::sin(kTwoPi * rootHz * 1.0 * t);
            double y = std::sin(kTwoPi * rootHz * t + fmMod) * bEnv
                     + 0.24 * bodyWarmth * std::sin(kTwoPi * rootHz * 2.0 * t) * h2Env
                     + 0.09 * bodyWarmth * std::sin(kTwoPi * rootHz * 3.0 * t) * h3Env;

            if (rootHz * tineRatio1 < kRomSr * 0.45)
                y += tineAmt1 * std::sin(kTwoPi * rootHz * tineRatio1 * t) * t1Env;
            if (rootHz * tineRatio2 < kRomSr * 0.45)
                y += tineAmt2 * std::sin(kTwoPi * rootHz * tineRatio2 * t) * t2Env;

            zn.samples[static_cast<size_t>(n)] = static_cast<float>(y * onset);
        }
        applyShortTailFade(zn.samples, 2048);
        normalize(zn.samples, 0.88f);
        return zn;
    }

    RomWave buildMultiZoneEp(const std::string& name, const std::string& group,
                             double tineRatio1, double tineAmt1, double tineDec1,
                             double tineRatio2, double tineAmt2, double bodyWarmth, double bodyDec)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        w.rootFreqHz = kC4;
        w.looped = false;
        w.zones.push_back(buildEpZone(0,  54, 130.81278, tineRatio1, tineAmt1 * 1.15, tineDec1 * 0.9, tineRatio2, tineAmt2 * 1.1, bodyWarmth, bodyDec * 0.85));
        w.zones.push_back(buildEpZone(55, 66, 261.62556, tineRatio1, tineAmt1,        tineDec1,       tineRatio2, tineAmt2,       bodyWarmth, bodyDec));
        w.zones.push_back(buildEpZone(67, 127, 523.25113, tineRatio1, tineAmt1 * 0.72, tineDec1 * 1.2, tineRatio2 * 0.5, tineAmt2 * 0.65, bodyWarmth * 0.85, bodyDec * 1.25));
        w.samples = w.zones[1].samples;
        return w;
    }

    // ========================================================================
    // 3. Mathematically Exact Zero-Seam Periodic Wave Builder (0.000 dB seam!)
    //    Every single frequency bin is an exact integer multiple of (sr / loopLen),
    //    so sample[loopEnd] == sample[loopStart] to floating-point precision!
    // ========================================================================
    static RomWave::Zone buildExactPeriodicFormantZone(int keyLo, int keyHigh, int baseCycles, int loopLen,
                                                       float f1, float f2, float f3,
                                                       float bw1, float bw2, float bw3,
                                                       int detuneBins, bool sawSource)
    {
        RomWave::Zone zn;
        zn.keyLow = keyLo;
        zn.keyHigh = keyHigh;
        zn.rootFreqHz = kRomSr * static_cast<double>(baseCycles) / static_cast<double>(loopLen);
        zn.looped = true;
        zn.loopStart = 0;
        zn.loopEnd = loopLen;
        zn.samples.assign(static_cast<size_t>(loopLen + 8), 0.0f);

        auto formantGain = [&](double freq) -> double
        {
            auto bell = [](double f, double fc, double bw) {
                const double d = (f - fc) / std::max(40.0, bw);
                return std::exp(-0.5 * d * d);
            };
            return 0.06 + 1.0 * bell(freq, f1, bw1) + 0.72 * bell(freq, f2, bw2) + 0.48 * bell(freq, f3, bw3);
        };

        const int nVoices = (detuneBins > 0) ? 3 : 1;
        for (int v = 0; v < nVoices; ++v)
        {
            const int binOffset = (nVoices == 1) ? 0 : (v - 1) * detuneBins;
            for (int h = 1; h <= 34; ++h)
            {
                if (!sawSource && (h % 2 == 0)) continue;
                const int bin = baseCycles * h + binOffset;
                if (bin <= 0) continue;
                const double freq = kRomSr * static_cast<double>(bin) / static_cast<double>(loopLen);
                if (freq >= kRomSr * 0.44) break;
                const double baseAmp = (1.0 / std::pow(static_cast<double>(h), sawSource ? 0.96 : 1.12)) * formantGain(freq);
                const double ph0 = v * 1.47 + h * 0.31;
                const double w = kTwoPi * static_cast<double>(bin) / static_cast<double>(loopLen);
                const double c = std::cos(w), s = std::sin(w);
                double re = std::cos(ph0) * baseAmp;
                double im = std::sin(ph0) * baseAmp;
                for (int n = 0; n < loopLen; ++n)
                {
                    zn.samples[static_cast<size_t>(n)] += static_cast<float>(im);
                    const double nRe = re * c - im * s;
                    const double nIm = re * s + im * c;
                    re = nRe;
                    im = nIm;
                }
            }
        }
        normalize(zn.samples, 0.86f);
        for (int i = 0; i < 8; ++i)
            zn.samples[static_cast<size_t>(loopLen + i)] = zn.samples[static_cast<size_t>(i)];
        return zn;
    }

    RomWave buildFormantWave(const std::string& name, const std::string& group,
                             float f1, float f2, float f3,
                             float bw1, float bw2, float bw3,
                             float /*breath*/, float chorusSpread, bool sawSource = true,
                             bool multiZone = false)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        w.looped = true;

        // Zero baked multi-Hz detune inside the ROM loop -> 100% rock-steady, silky, zero wobble!
        // Stereo ensemble richness comes cleanly from Tone 1 L (-3 ct) / Tone 2 R (+3 ct) + Chorus/Space-D!
        const int loopLen = 4096;
        const int detBins = 0;

        if (multiZone)
        {
            // C3 (~132.8 Hz = 17 cycles), C4 (~265.6 Hz = 34 cycles), C5 (~531.2 Hz = 68 cycles)
            w.zones.push_back(buildExactPeriodicFormantZone(0,  54, 17, loopLen, f1, f2, f3, bw1, bw2, bw3, detBins, sawSource));
            w.zones.push_back(buildExactPeriodicFormantZone(55, 66, 34, loopLen, f1, f2, f3, bw1, bw2, bw3, detBins, sawSource));
            w.zones.push_back(buildExactPeriodicFormantZone(67, 127, 68, loopLen, f1, f2, f3, bw1, bw2, bw3, detBins, sawSource));
            w.rootFreqHz = w.zones[1].rootFreqHz;
            w.loopStart = 0;
            w.loopEnd = loopLen;
            w.samples = w.zones[1].samples;
        }
        else
        {
            auto z = buildExactPeriodicFormantZone(0, 127, 34, loopLen, f1, f2, f3, bw1, bw2, bw3, detBins, sawSource);
            w.rootFreqHz = z.rootFreqHz;
            w.loopStart = 0;
            w.loopEnd = loopLen;
            w.samples = std::move(z.samples);
        }
        return w;
    }

    // Exact-periodic clean additive harmonic wave (Organs, Synth Basses, etc. — ZERO loop glitch!)
    RomWave buildHarmonicWave(const std::string& name, const std::string& group,
                              const std::vector<float>& harmonics, int detuneBins = 0)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        const int loopLen = (detuneBins > 0) ? 16384 : 2048;
        const int baseCycles = (detuneBins > 0) ? 134 : 17; // ~261.7 Hz or ~265.6 Hz
        w.rootFreqHz = kRomSr * static_cast<double>(baseCycles) / static_cast<double>(loopLen);
        w.looped = true;
        w.loopStart = 0;
        w.loopEnd = loopLen;
        w.samples.assign(static_cast<size_t>(loopLen + 8), 0.0f);

        const int voices = (detuneBins > 0) ? 3 : 1;
        for (int v = 0; v < voices; ++v)
        {
            const int bOff = (voices == 1) ? 0 : (v - 1) * detuneBins;
            for (size_t h = 0; h < harmonics.size(); ++h)
            {
                if (std::abs(harmonics[h]) < 1.0e-5f) continue;
                const int bin = baseCycles * static_cast<int>(h + 1) + bOff;
                if (bin <= 0) continue;
                if (kRomSr * bin / loopLen >= kRomSr * 0.44) break;
                const double ph0 = v * 1.13 + h * 0.29;
                const double wStep = kTwoPi * static_cast<double>(bin) / static_cast<double>(loopLen);
                const double c = std::cos(wStep), s = std::sin(wStep);
                double re = std::cos(ph0) * harmonics[h];
                double im = std::sin(ph0) * harmonics[h];
                for (int n = 0; n < loopLen; ++n)
                {
                    w.samples[static_cast<size_t>(n)] += static_cast<float>(im);
                    const double nRe = re * c - im * s;
                    const double nIm = re * s + im * c;
                    re = nRe;
                    im = nIm;
                }
            }
        }
        normalize(w.samples, 0.86f);
        for (int i = 0; i < 8; ++i)
            w.samples[static_cast<size_t>(loopLen + i)] = w.samples[static_cast<size_t>(i)];
        return w;
    }

    // Sparkling Glassy FM / Bell / Mallet Builder (Full natural decay — ZERO loop stutter!)
    RomWave buildBellFmWave(const std::string& name, const std::string& group,
                            double modRatio, double modIndex, double modDecay,
                            double modRatio2, double modIndex2, double ampDecay)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        w.rootFreqHz = kC4;
        w.looped = false;

        const int len = static_cast<int>(kRomSr * 2.5);
        w.samples.assign(static_cast<size_t>(len), 0.0f);
        for (int n = 0; n < len; ++n)
        {
            const double t = static_cast<double>(n) / kRomSr;
            const double onset = std::min(1.0, t / 0.0018);
            const double e1 = std::exp(-t * modDecay);
            const double e2 = std::exp(-t * modDecay * 1.65);
            const double m1 = modIndex * e1 * std::sin(kTwoPi * kC4 * modRatio * t);
            const double m2 = modIndex2 * e2 * std::sin(kTwoPi * kC4 * modRatio2 * t);
            const double y = std::sin(kTwoPi * kC4 * t + m1 + m2) * std::exp(-t * ampDecay);
            w.samples[static_cast<size_t>(n)] = static_cast<float>(y * onset);
        }
        applyShortTailFade(w.samples, 2048);
        normalize(w.samples, 0.86f);
        return w;
    }

    // Clean Full-Decay Plucked String (Guitars, Clavinet, Harpsichord, Harp, Basses — ZERO loop buzz!)
    RomWave buildPluckWave(const std::string& name, const std::string& group,
                           float brightness, float damping, float pickPos, float bodyDrive,
                           bool bassOctave = false)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        const int delayLen = bassOctave ? 244 : 122;
        w.rootFreqHz = kRomSr / static_cast<double>(delayLen);
        w.looped = false;

        const int totalLen = static_cast<int>(kRomSr * 2.2);
        w.samples.assign(static_cast<size_t>(totalLen), 0.0f);

        std::vector<float> dl(static_cast<size_t>(delayLen), 0.0f);
        Rng rng;
        float lp = 0.0f;
        float dcSum = 0.0f;
        for (int i = 0; i < delayLen; ++i)
        {
            const float x = rng.nextFloat();
            lp = lp + brightness * (x - lp);
            const float p = static_cast<float>(i) / static_cast<float>(delayLen);
            const float comb = std::sin(3.14159265f * p * (1.0f + pickPos * 3.5f));
            dl[static_cast<size_t>(i)] = lp * (0.45f + 0.55f * comb);
            dcSum += dl[static_cast<size_t>(i)];
        }
        // Remove DC offset from excitation so Karplus-Strong is crystal clean!
        const float dcMean = dcSum / static_cast<float>(delayLen);
        for (float& v : dl) v -= dcMean;

        int ptr = 0;
        float prev = 0.0f;
        for (int n = 0; n < totalLen; ++n)
        {
            const float cur = dl[static_cast<size_t>(ptr)];
            float next = damping * 0.5f * (cur + prev);
            if (bodyDrive > 0.001f)
                next = std::tanh(next * (1.0f + bodyDrive)) / (1.0f + 0.55f * bodyDrive);
            prev = cur;
            dl[static_cast<size_t>(ptr)] = next;
            const float env = std::min(1.0f, static_cast<float>(n) / 36.0f);
            w.samples[static_cast<size_t>(n)] = cur * env;
            ptr = (ptr + 1) % delayLen;
        }
        applyShortTailFade(w.samples, 2048);
        normalize(w.samples, 0.86f);
        return w;
    }

    // Exact-Periodic Classic Synth Oscillators (Sine, Tri, Saw, Square/PWM, Sync, SuperSaw, Drawbars, Noise)
    RomWave buildSynthWave(const std::string& name, const std::string& group, int shape, float param)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;

        if (shape == 7) // White / Pink / Metallic Noise (seamless crossfaded 32768-sample buffer)
        {
            const int len = 32768;
            w.samples.resize(static_cast<size_t>(len + 8));
            Rng rng;
            float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;
            for (int n = 0; n < len; ++n)
            {
                const float r = rng.nextFloat();
                if (param < 0.3f)
                    w.samples[static_cast<size_t>(n)] = r;
                else if (param < 0.7f)
                {
                    b0 = 0.997f * b0 + r * 0.029f;
                    b1 = 0.985f * b1 + r * 0.032f;
                    b2 = 0.950f * b2 + r * 0.048f;
                    w.samples[static_cast<size_t>(n)] = (b0 + b1 + b2 + r * 0.18f) * 0.45f;
                }
                else
                {
                    const double t = static_cast<double>(n) / kRomSr;
                    static constexpr double f[6] = { 263.0, 400.0, 421.0, 474.0, 587.0, 845.0 };
                    float s = 0.0f;
                    for (double fi : f) s += (std::sin(kTwoPi * fi * 3.1 * t) > 0.0 ? 1.0f : -1.0f);
                    w.samples[static_cast<size_t>(n)] = s * 0.14f + r * 0.22f;
                }
            }
            // Smooth 256-sample wrap crossfade at loop end
            for (int i = 0; i < 256; ++i)
            {
                const float a = static_cast<float>(i) / 256.0f;
                w.samples[static_cast<size_t>(len - 256 + i)] =
                    w.samples[static_cast<size_t>(len - 256 + i)] * (1.0f - a) + w.samples[static_cast<size_t>(i)] * a;
            }
            normalize(w.samples, 0.80f);
            for (int i = 0; i < 8; ++i) w.samples[static_cast<size_t>(len + i)] = w.samples[static_cast<size_t>(i)];
            w.looped = true;
            w.unpitched = true;
            w.loopStart = 0;
            w.loopEnd = len;
            return w;
        }

        // Exact integer-cycle loop -> ZERO loop discontinuity & ZERO fast beat wobble!
        const int loopLen = (shape == 5) ? 32768 : 2048;
        const int baseCycles = (shape == 5) ? 268 : 17; // 32768 @ 32kHz -> 0.97 Hz bin -> ultra-smooth slow SuperSaw!
        w.rootFreqHz = kRomSr * static_cast<double>(baseCycles) / static_cast<double>(loopLen);
        w.looped = true;
        w.loopStart = 0;
        w.loopEnd = loopLen;
        w.samples.assign(static_cast<size_t>(loopLen + 8), 0.0f);

        auto addExactBin = [&](int bin, double amp, double ph0) {
            if (bin <= 0 || kRomSr * bin / loopLen >= kRomSr * 0.44) return;
            const double wStep = kTwoPi * static_cast<double>(bin) / static_cast<double>(loopLen);
            const double c = std::cos(wStep), s = std::sin(wStep);
            double re = std::cos(ph0) * amp;
            double im = std::sin(ph0) * amp;
            for (int n = 0; n < loopLen; ++n)
            {
                w.samples[static_cast<size_t>(n)] += static_cast<float>(im);
                const double nRe = re * c - im * s;
                const double nIm = re * s + im * c;
                re = nRe;
                im = nIm;
            }
        };

        if (shape == 0) // Pure Sine
        {
            addExactBin(baseCycles, 1.0, 0.0);
        }
        else if (shape == 1) // Band-limited Triangle
        {
            for (int h = 1; h <= 27; h += 2)
                addExactBin(baseCycles * h, ((((h - 1) / 2) % 2 == 0) ? 1.0 : -1.0) / (h * h), 0.0);
        }
        else if (shape == 2) // Band-limited JP Saw
        {
            for (int h = 1; h <= 45; ++h)
                addExactBin(baseCycles * h, std::pow(1.0 / h, 1.0 - param * 0.15), 0.0);
        }
        else if (shape == 3) // Band-limited Square / PWM
        {
            const double pw = std::clamp(static_cast<double>(param), 0.08, 0.50);
            for (int h = 1; h <= 45; ++h)
                addExactBin(baseCycles * h, std::sin(3.14159265358979323846 * h * pw) / h, 1.5707963);
        }
        else if (shape == 4) // Band-limited Sync Lead (exact integer ratio harmonics!)
        {
            const int peakH = 2 + static_cast<int>(param * 4.0f);
            for (int h = 1; h <= 40; ++h)
            {
                const double d = static_cast<double>(h - peakH) / 2.2;
                const double form = 0.25 + 1.0 * std::exp(-0.5 * d * d);
                addExactBin(baseCycles * h, (1.0 / h) * form, h * 0.12);
            }
        }
        else if (shape == 5) // Ultra-smooth slow-drift SuperSaw (0.97 Hz bin spacing -> zero fast wobble!)
        {
            static constexpr int kBinOff[3] = { -1, 0, 1 };
            for (int v = 0; v < 3; ++v)
            {
                const int off = kBinOff[v];
                for (int h = 1; h <= 24; ++h)
                    addExactBin(baseCycles * h + off, 1.0 / h, v * 1.27 + h * 0.17);
            }
        }
        else if (shape == 6) // Hammond B3 Drawbar Organ (exact integer drawbar ratios!)
        {
            // Sub-octave 16' + 5-1/3' + 8' + 4' + 2-2/3' + 2' + 1-3/5' + 1-1/3' + 1'
            // Use baseCycles = 34 so 16' is bin 17 (exact integer!)
            const int b8 = 34;
            w.rootFreqHz = kRomSr * static_cast<double>(b8) / static_cast<double>(loopLen);
            static constexpr int kBins[9] = { 17, 51, 34, 68, 102, 136, 170, 204, 272 };
            for (int b = 0; b < 9; ++b)
            {
                const double wt = (param > 0.5f) ? 1.0 : (b < 4 ? 1.0 : (b == 4 ? 0.35 : 0.08));
                addExactBin(kBins[b], wt, b * 0.41);
            }
        }

        normalize(w.samples, 0.86f);
        for (int i = 0; i < 8; ++i)
            w.samples[static_cast<size_t>(loopLen + i)] = w.samples[static_cast<size_t>(i)];
        return w;
    }

    // Punchy Studio Drum & Hit ROM Wave (One-shot, zero DC, clean fade)
    RomWave buildDrumWave(const std::string& name, const std::string& group, int drumType)
    {
        RomWave w;
        w.name = name;
        w.group = group;
        w.sampleRate = kRomSr;
        w.rootFreqHz = kC4;
        w.looped = false;
        w.unpitched = true;

        const int len = static_cast<int>(kRomSr * (drumType == 11 || drumType == 12 ? 1.35 : 0.65));
        w.samples.assign(static_cast<size_t>(len), 0.0f);
        Rng rng;
        double ph = 0.0;
        float hpState = 0.0f, prevIn = 0.0f, lpState = 0.0f;

        for (int n = 0; n < len; ++n)
        {
            const double t = static_cast<double>(n) / kRomSr;
            const float nz = rng.nextFloat();
            double y = 0.0;
            switch (drumType)
            {
                case 0: case 1: case 2:
                {
                    const double fStart = (drumType == 2) ? 210.0 : (drumType == 0 ? 175.0 : 140.0);
                    const double fEnd   = (drumType == 1) ? 44.0  : (drumType == 2 ? 52.0 : 58.0);
                    const double pDec   = (drumType == 2) ? 42.0  : 30.0;
                    const double aDec   = (drumType == 1) ? 3.2   : (drumType == 2 ? 7.5 : 9.0);
                    ph += kTwoPi * (fEnd + (fStart - fEnd) * std::exp(-t * pDec)) / kRomSr;
                    y = std::tanh(1.35 * std::sin(ph) * std::exp(-t * aDec)) + (drumType == 1 ? 0.10 : 0.40) * nz * std::exp(-t * 220.0);
                    break;
                }
                case 3: case 4: case 5:
                {
                    const double fBody = (drumType == 3) ? 195.0 : (drumType == 4 ? 180.0 : 210.0);
                    ph += kTwoPi * (fBody + 70.0 * std::exp(-t * 50.0)) / kRomSr;
                    hpState = 0.82f * (hpState + nz - prevIn);
                    prevIn = nz;
                    y = std::sin(ph) * std::exp(-t * 18.0) * 0.58 + hpState * std::exp(-t * (drumType == 5 ? 11.0 : 14.0)) * 0.82;
                    break;
                }
                case 6:
                    ph += kTwoPi * 480.0 / kRomSr;
                    y = (std::sin(ph) + 0.6 * std::sin(ph * 2.41) + 0.35 * nz) * std::exp(-t * 65.0);
                    break;
                case 7:
                {
                    hpState = 0.85f * (hpState + nz - prevIn);
                    prevIn = nz;
                    const double bursts = std::exp(-std::abs(t) * 320.0) + std::exp(-std::abs(t - 0.011) * 320.0)
                                        + std::exp(-std::abs(t - 0.022) * 280.0) + (t > 0.022 ? std::exp(-(t - 0.022) * 14.0) * 0.7 : 0.0);
                    y = hpState * bursts;
                    break;
                }
                case 8: case 9: case 10: case 11: case 12:
                {
                    static constexpr double mf[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
                    double met = 0.0;
                    for (double f : mf) met += (std::sin(kTwoPi * f * 4.2 * t) > 0.0 ? 1.0 : -1.0);
                    const float raw = static_cast<float>(met * 0.14 + nz * 0.45);
                    hpState = 0.88f * (hpState + raw - prevIn);
                    prevIn = raw;
                    const double dec = (drumType == 8) ? 46.0 : (drumType == 9 ? 26.0 : (drumType == 10 ? 6.5 : (drumType == 11 ? 2.2 : 3.6)));
                    y = hpState * std::exp(-t * dec);
                    if (drumType == 12) y += 0.25 * std::sin(kTwoPi * 1680.0 * t) * std::exp(-t * 4.8);
                    break;
                }
                case 13: case 14: case 15:
                {
                    const double f0 = (drumType == 13) ? 95.0 : (drumType == 14 ? 135.0 : 185.0);
                    ph += kTwoPi * (f0 + f0 * 0.85 * std::exp(-t * 24.0)) / kRomSr;
                    y = (std::sin(ph) + 0.15 * nz * std::exp(-t * 90.0)) * std::exp(-t * 8.5);
                    break;
                }
                case 16:
                {
                    const double s1 = std::sin(kTwoPi * 540.0 * t) > 0.0 ? 1.0 : -1.0;
                    const double s2 = std::sin(kTwoPi * 800.0 * t) > 0.0 ? 1.0 : -1.0;
                    lpState = 0.72f * lpState + 0.28f * static_cast<float>(s1 + s2);
                    y = lpState * std::exp(-t * 14.0);
                    break;
                }
                case 17:
                    hpState = 0.90f * (hpState + nz - prevIn);
                    prevIn = nz;
                    y = hpState * (1.0 - std::exp(-t * 120.0)) * std::exp(-t * 18.0);
                    break;
                case 18:
                    ph += kTwoPi * (240.0 + 160.0 * std::exp(-t * 38.0)) / kRomSr;
                    y = (std::sin(ph) + 0.2 * std::sin(ph * 1.58)) * std::exp(-t * 12.0);
                    break;
                case 19: default:
                {
                    static constexpr double notes[5] = { 130.81, 196.00, 261.63, 311.13, 392.00 };
                    double s = 0.0;
                    for (double fn : notes)
                        for (int h = 1; h <= 7; ++h)
                            s += (1.0 / h) * std::sin(kTwoPi * fn * h * t);
                    y = (s * 0.14 + 0.20 * nz * std::exp(-t * 35.0)) * std::exp(-t * 4.5);
                    break;
                }
            }
            w.samples[static_cast<size_t>(n)] = static_cast<float>(y);
        }
        applyShortTailFade(w.samples, 512);
        normalize(w.samples, 0.88f);
        return w;
    }

    WaveRom()
    {
        int i = 0;
        auto add = [&](RomWave&& w) {
            if (i < kNumRomWaves) waves_[static_cast<size_t>(i++)] = std::move(w);
        };

        // --- INT-A: 5-Zone Acoustic Pianos & 3-Zone Roland SA Electric Pianos (0..11) ---
        add(buildMultiZonePiano("Grand Piano ", "INT-A", 0.80f, 0.18f, 0.00025f, 0.70f, 0.72f));
        add(buildMultiZonePiano("Bright Piano", "INT-A", 0.96f, 0.24f, 0.00030f, 0.85f, 0.80f));
        add(buildMultiZonePiano("House Piano ", "INT-A", 1.00f, 0.30f, 0.00036f, 1.15f, 1.05f));
        add(buildMultiZoneEp("Rhodes Mk1  ", "INT-A", 7.00, 0.34, 8.5, 13.98, 0.18, 0.90, 0.65));
        add(buildMultiZoneEp("Stage Tine  ", "INT-A", 7.00, 0.46, 7.2, 14.00, 0.30, 0.78, 0.60));
        add(buildMultiZoneEp("DX CrystalEP", "INT-A", 7.00, 0.56, 6.0, 14.00, 0.42, 0.62, 0.56));
        add(buildMultiZoneEp("Wurlitzer EP", "INT-A", 3.00, 0.34, 9.5, 5.00,  0.18, 1.15, 0.92));
        add(buildMultiZoneEp("MKS-20 EP   ", "INT-A", 6.00, 0.38, 8.2, 12.00, 0.22, 0.95, 0.62));
        add(buildPluckWave("Clavinet D6 ", "INT-A", 0.88f, 0.9965f, 0.22f, 0.32f));
        add(buildPluckWave("Harpsichord ", "INT-A", 0.94f, 0.9972f, 0.12f, 0.14f));
        add(buildBellFmWave("Celesta     ", "INT-A", 3.5, 1.1, 8.5, 7.0, 0.28, 1.6));
        add(buildMultiZonePiano("HonkyTonk   ", "INT-A", 0.80f, 0.18f, 0.00045f, 3.80f, 1.20f));

        // --- INT-A: Exact-Periodic Organs (12..19) ---
        add(buildSynthWave("Jazz B3 888 ", "INT-A", 6, 0.30f));
        add(buildSynthWave("Full B3 Org ", "INT-A", 6, 0.92f));
        add(buildHarmonicWave("Perc Organ  ", "INT-A", { 1.0f, 0.82f, 0.88f, 0.42f, 0.15f, 0.24f }, 0));
        add(buildHarmonicWave("House Organ ", "INT-A", { 1.0f, 0.0f, 0.90f, 0.14f, 0.0f, 0.44f }, 0));
        add(buildFormantWave("Pipe Organ  ", "INT-A", 420.0f, 1280.0f, 2850.0f, 260.0f, 420.0f, 650.0f, 0.0f, 0.0025f, true));
        add(buildHarmonicWave("Reed Organ  ", "INT-A", { 1.0f, 0.42f, 0.68f, 0.30f, 0.44f, 0.20f, 0.22f }, 1));
        add(buildFormantWave("Accordion   ", "INT-A", 580.0f, 1620.0f, 3100.0f, 280.0f, 440.0f, 520.0f, 0.0f, 0.0038f, true));
        add(buildFormantWave("Harmonica   ", "INT-A", 740.0f, 1950.0f, 3400.0f, 240.0f, 380.0f, 450.0f, 0.0f, 0.0f, false));

        // --- INT-A: Full-Decay Guitars & Basses (20..35) ---
        add(buildPluckWave("Nylon Guitar", "INT-A", 0.56f, 0.9968f, 0.32f, 0.04f));
        add(buildPluckWave("Steel Guitar", "INT-A", 0.84f, 0.9974f, 0.18f, 0.08f));
        add(buildPluckWave("12-Str Gtr  ", "INT-A", 0.90f, 0.9976f, 0.15f, 0.12f));
        add(buildPluckWave("Jazz Guitar ", "INT-A", 0.44f, 0.9970f, 0.42f, 0.06f));
        add(buildPluckWave("Clean Strat ", "INT-A", 0.78f, 0.9972f, 0.24f, 0.12f));
        add(buildPluckWave("Muted Guitar", "INT-A", 0.58f, 0.9860f, 0.28f, 0.16f));
        add(buildPluckWave("Overdrv Gtr ", "INT-A", 0.90f, 0.9980f, 0.16f, 0.95f));
        add(buildPluckWave("Dist Guitar ", "INT-A", 0.94f, 0.9984f, 0.14f, 1.55f));
        add(buildPluckWave("Acoustic Bs ", "INT-A", 0.38f, 0.9968f, 0.40f, 0.04f, true));
        add(buildPluckWave("Finger Bass ", "INT-A", 0.52f, 0.9974f, 0.34f, 0.08f, true));
        add(buildPluckWave("Pick Bass   ", "INT-A", 0.80f, 0.9972f, 0.20f, 0.20f, true));
        add(buildPluckWave("Fretless Bs ", "INT-A", 0.48f, 0.9978f, 0.46f, 0.12f, true));
        add(buildPluckWave("Slap Bass 1 ", "INT-A", 0.92f, 0.9968f, 0.14f, 0.58f, true));
        add(buildHarmonicWave("Synth Bass 1", "INT-A", { 1.0f, 0.82f, 0.65f, 0.50f, 0.38f, 0.28f, 0.20f, 0.14f }, 0));
        add(buildHarmonicWave("TB Acid Bass", "INT-A", { 1.0f, 0.92f, 0.84f, 0.72f, 0.60f, 0.48f, 0.36f, 0.26f, 0.18f }, 0));
        add(buildHarmonicWave("Sub Sine Bs ", "INT-A", { 1.0f, 0.16f, 0.03f }, 0));

        // --- INT-A: Exact-Periodic Zero-Wobble Strings & Choirs (36..49) ---
        add(buildFormantWave("Warm Strings", "INT-A", 380.0f, 1180.0f, 2400.0f, 240.0f, 480.0f, 700.0f, 0.0f, 0.0042f, true, true));
        add(buildFormantWave("JV Strings  ", "INT-A", 440.0f, 1420.0f, 2950.0f, 260.0f, 520.0f, 750.0f, 0.0f, 0.0052f, true, true));
        add(buildFormantWave("Marcato Str ", "INT-A", 480.0f, 1650.0f, 3200.0f, 280.0f, 540.0f, 800.0f, 0.0f, 0.0036f, true, false));
        add(buildPluckWave("Pizzicato   ", "INT-A", 0.56f, 0.9915f, 0.35f, 0.03f));
        add(buildFormantWave("Solo Violin ", "INT-A", 500.0f, 1850.0f, 3450.0f, 210.0f, 390.0f, 580.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("Solo Cello  ", "INT-A", 280.0f, 920.0f,  2150.0f, 190.0f, 340.0f, 500.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("Synth Str 1 ", "INT-A", 520.0f, 1550.0f, 3100.0f, 350.0f, 680.0f, 900.0f, 0.0f, 0.0068f, true));
        add(buildFormantWave("Synth Str 2 ", "INT-A", 620.0f, 1900.0f, 3600.0f, 400.0f, 720.0f, 980.0f, 0.0f, 0.0072f, false));
        add(buildFormantWave("Choir Aahs  ", "INT-A", 730.0f, 1090.0f, 2440.0f, 110.0f, 160.0f, 280.0f, 0.0f, 0.0046f, true, true));
        add(buildFormantWave("Choir Oohs  ", "INT-A", 320.0f, 820.0f,  2280.0f, 95.0f,  150.0f, 260.0f, 0.0f, 0.0044f, true, true));
        add(buildFormantWave("SynVox Pad  ", "INT-A", 520.0f, 1780.0f, 2750.0f, 120.0f, 190.0f, 320.0f, 0.0f, 0.0056f, true));
        add(buildFormantWave("Angel Choir ", "INT-A", 420.0f, 2100.0f, 3100.0f, 130.0f, 220.0f, 380.0f, 0.0f, 0.0062f, true));
        add(buildFormantWave("Boys Choir  ", "INT-A", 650.0f, 1380.0f, 2850.0f, 115.0f, 180.0f, 300.0f, 0.0f, 0.0038f, true));
        add(buildPluckWave("Orch Harp   ", "INT-A", 0.72f, 0.9978f, 0.25f, 0.02f));

        // --- INT-A: Brass & Woodwinds (50..63) ---
        add(buildFormantWave("Brass Sect  ", "INT-A", 640.0f, 1480.0f, 2680.0f, 220.0f, 360.0f, 520.0f, 0.0f, 0.0034f, true, true));
        add(buildFormantWave("Trumpet     ", "INT-A", 780.0f, 1820.0f, 3150.0f, 180.0f, 310.0f, 440.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("Mute Trumpt ", "INT-A", 1180.0f, 2350.0f, 3600.0f, 160.0f, 240.0f, 350.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("Trombone    ", "INT-A", 420.0f, 1080.0f, 2100.0f, 180.0f, 290.0f, 420.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("French Horn ", "INT-A", 360.0f, 940.0f,  1950.0f, 160.0f, 260.0f, 420.0f, 0.0f, 0.0022f, true));
        add(buildFormantWave("Alto Sax    ", "INT-A", 560.0f, 1520.0f, 2780.0f, 170.0f, 280.0f, 400.0f, 0.0f, 0.0f, true, true));
        add(buildFormantWave("Tenor Sax   ", "INT-A", 460.0f, 1280.0f, 2420.0f, 170.0f, 280.0f, 410.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("Oboe        ", "INT-A", 920.0f, 2180.0f, 3300.0f, 140.0f, 240.0f, 380.0f, 0.0f, 0.0f, true));
        add(buildFormantWave("Clarinet    ", "INT-A", 480.0f, 1460.0f, 2600.0f, 160.0f, 260.0f, 420.0f, 0.0f, 0.0f, false));
        add(buildFormantWave("Flute       ", "INT-A", 340.0f, 980.0f,  1850.0f, 140.0f, 240.0f, 380.0f, 0.0f, 0.0f, false, true));
        add(buildFormantWave("Pan Pipes   ", "INT-A", 380.0f, 1120.0f, 2200.0f, 150.0f, 280.0f, 440.0f, 0.0f, 0.0f, false));
        add(buildFormantWave("Shakuhachi  ", "INT-A", 460.0f, 1450.0f, 2900.0f, 180.0f, 310.0f, 520.0f, 0.0f, 0.0f, false, true));
        add(buildFormantWave("Recorder    ", "INT-A", 360.0f, 1080.0f, 1950.0f, 120.0f, 220.0f, 360.0f, 0.0f, 0.0f, false));
        add(buildFormantWave("Synth Brass ", "INT-A", 720.0f, 1740.0f, 3100.0f, 340.0f, 560.0f, 820.0f, 0.0f, 0.0044f, true));

        // --- INT-B: Synth Waveforms, Glassy Bells, Mallets & Ethnic (64..95) ---
        add(buildSynthWave("JP-8 Saw    ", "INT-B", 2, 0.45f));
        add(buildSynthWave("Fat SuperSaw", "INT-B", 5, 0.0065f));
        add(buildSynthWave("Juno Square ", "INT-B", 3, 0.50f));
        add(buildSynthWave("Juno Pulse25", "INT-B", 3, 0.25f));
        add(buildSynthWave("Pulse 12%   ", "INT-B", 3, 0.12f));
        add(buildSynthWave("Triangle    ", "INT-B", 1, 0.0f));
        add(buildSynthWave("Pure Sine   ", "INT-B", 0, 0.0f));
        add(buildSynthWave("Sync Lead   ", "INT-B", 4, 0.65f));
        add(buildSynthWave("White Noise ", "INT-B", 7, 0.10f));
        add(buildSynthWave("Pink Noise  ", "INT-B", 7, 0.50f));
        add(buildSynthWave("Metal Noise ", "INT-B", 7, 0.90f));
        add(buildBellFmWave("FantasiaBell", "INT-B", 3.5, 2.2, 4.8, 7.0, 0.85, 1.15));
        add(buildBellFmWave("Crystal Bell", "INT-B", 2.0, 2.6, 4.2, 5.41, 1.05, 1.05));
        add(buildBellFmWave("Tubular Bell", "INT-B", 2.756, 3.2, 3.4, 5.404, 1.15, 1.10));
        add(buildBellFmWave("Glockenspiel", "INT-B", 3.98, 1.8, 7.2, 8.1, 0.52, 1.85));
        add(buildBellFmWave("Vibraphone  ", "INT-B", 4.0, 1.1, 6.8, 1.0, 0.22, 1.15));
        add(buildBellFmWave("Marimba     ", "INT-B", 4.0, 1.6, 14.0, 10.0, 0.28, 2.8));
        add(buildBellFmWave("Kalimba     ", "INT-B", 2.92, 1.8, 11.0, 6.2, 0.42, 2.4));
        add(buildBellFmWave("Steel Drum  ", "INT-B", 2.0, 2.0, 8.2, 3.0, 0.72, 1.9));
        add(buildBellFmWave("Music Box   ", "INT-B", 4.2, 1.5, 9.0, 9.5, 0.35, 1.8));
        add(buildPluckWave("Koto        ", "INT-B", 0.90f, 0.9964f, 0.15f, 0.28f));
        add(buildPluckWave("Sitar       ", "INT-B", 0.94f, 0.9974f, 0.11f, 0.95f));
        add(buildPluckWave("Banjo       ", "INT-B", 0.92f, 0.9940f, 0.16f, 0.24f));
        add(buildPluckWave("Shamisen    ", "INT-B", 0.86f, 0.9925f, 0.18f, 0.40f));
        add(buildFormantWave("Warm Pad    ", "INT-B", 350.0f, 1050.0f, 2200.0f, 340.0f, 640.0f, 920.0f, 0.0f, 0.0065f, true));
        add(buildFormantWave("Glass Pad   ", "INT-B", 820.0f, 2350.0f, 3800.0f, 260.0f, 480.0f, 760.0f, 0.0f, 0.0058f, false));
        add(buildFormantWave("Sweep Pad   ", "INT-B", 580.0f, 1850.0f, 3400.0f, 310.0f, 520.0f, 800.0f, 0.0f, 0.0072f, true));
        add(buildFormantWave("Atmosphere  ", "INT-B", 520.0f, 1620.0f, 3250.0f, 290.0f, 500.0f, 780.0f, 0.0f, 0.0068f, false));
        add(buildBellFmWave("Metallic FM ", "INT-B", 1.414, 3.4, 3.2, 3.73, 1.2, 1.2));
        add(buildBellFmWave("Sci-Fi Bell ", "INT-B", 2.31, 4.0, 2.5, 6.18, 1.5, 1.1));
        add(buildSynthWave("Rave Chord  ", "INT-B", 5, 0.0110f));
        add(buildFormantWave("Breath Air  ", "INT-B", 950.0f, 2400.0f, 4100.0f, 420.0f, 680.0f, 960.0f, 0.0f, 0.0040f, false));

        // --- Drum / Percussion ROM (96..115) ---
        add(buildDrumWave("Pop Kick    ", "INT-B", 0));
        add(buildDrumWave("808 Kick    ", "INT-B", 1));
        add(buildDrumWave("909 Kick    ", "INT-B", 2));
        add(buildDrumWave("Acous Snare ", "INT-B", 3));
        add(buildDrumWave("808 Snare   ", "INT-B", 4));
        add(buildDrumWave("909 Snare   ", "INT-B", 5));
        add(buildDrumWave("Rimshot     ", "INT-B", 6));
        add(buildDrumWave("Hand Clap   ", "INT-B", 7));
        add(buildDrumWave("Closed Hat  ", "INT-B", 8));
        add(buildDrumWave("Pedal Hat   ", "INT-B", 9));
        add(buildDrumWave("Open Hat    ", "INT-B", 10));
        add(buildDrumWave("Crash Cymb  ", "INT-B", 11));
        add(buildDrumWave("Ride Cymb   ", "INT-B", 12));
        add(buildDrumWave("Low Tom     ", "INT-B", 13));
        add(buildDrumWave("Mid Tom     ", "INT-B", 14));
        add(buildDrumWave("Hi Tom      ", "INT-B", 15));
        add(buildDrumWave("Cowbell     ", "INT-B", 16));
        add(buildDrumWave("Tambourine  ", "INT-B", 17));
        add(buildDrumWave("Conga/Bongo ", "INT-B", 18));
        add(buildDrumWave("Orch Hit    ", "INT-B", 19));

        // --- Expansion Board Waves: XP-A Orchestral, XP-B Vintage, XP-C Session, XP-D Techno (116..127) ---
        add(buildFormantWave("EXP Film Str", "XP-A ", 410.0f, 1340.0f, 2850.0f, 280.0f, 520.0f, 780.0f, 0.0f, 0.0058f, true, true));
        add(buildFormantWave("EXP SoloHrn ", "XP-A ", 340.0f, 890.0f,  1880.0f, 150.0f, 240.0f, 380.0f, 0.0f, 0.0022f, true));
        add(buildFormantWave("EXP ChoirLo ", "XP-A ", 480.0f, 1020.0f, 2320.0f, 110.0f, 170.0f, 290.0f, 0.0f, 0.0050f, true));
        add(buildSynthWave("EXP JP8000  ", "XP-B ", 5, 0.0092f));
        add(buildSynthWave("EXP OB Saw  ", "XP-B ", 5, 0.0048f));
        add(buildSynthWave("EXP MG Lead ", "XP-B ", 2, 0.72f));
        add(buildMultiZonePiano("EXP SessPno ", "XP-C ", 0.74f, 0.18f, 0.00032f, 0.90f, 1.05f));
        add(buildMultiZoneEp("EXP Dyno EP ", "XP-C ", 7.00, 0.42, 8.5, 14.00, 0.28, 0.78, 0.88));
        add(buildPluckWave("EXP FunkGtr ", "XP-C ", 0.85f, 0.9950f, 0.20f, 0.18f));
        add(buildSynthWave("EXP Hoover  ", "XP-D ", 5, 0.0120f));
        add(buildSynthWave("EXP AcidSqr ", "XP-D ", 3, 0.32f));
        add(buildBellFmWave("EXP RaveStb ", "XP-D ", 1.5, 2.8, 7.5, 3.0, 1.1, 1.4));
    }
};

} // namespace n1080

#include "NConvProcessor.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace NConv
{
namespace
{
inline float peakToDb(float peak) noexcept
{
    return static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4, static_cast<double>(peak))));
}
} // namespace

Processor::Processor() = default;

void Processor::prepare(double sampleRate, int maxBlockSize)
{
    sr = std::max(8000.0, sampleRate);
    maxBlock = std::max(16, maxBlockSize);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sr;
    spec.maximumBlockSize = static_cast<juce::uint32>(maxBlock);
    spec.numChannels = 2;

    convolution.prepare(spec);

    preDelayMaxSamples = static_cast<int>(std::ceil(sr * 0.28)) + 64;
    preDelayBufL.assign(static_cast<size_t>(preDelayMaxSamples), 0.0f);
    preDelayBufR.assign(static_cast<size_t>(preDelayMaxSamples), 0.0f);
    preDelayWritePos = 0;

    modMaxSamples = static_cast<int>(std::ceil(sr * 0.05)) + 64;
    modBufL.assign(static_cast<size_t>(modMaxSamples), 0.0f);
    modBufR.assign(static_cast<size_t>(modMaxSamples), 0.0f);
    modWritePos = 0;
    modPhaseL = 0.0;
    modPhaseR = 0.25;

    duckEnv = 0.0;
    duckAttCoeff = std::exp(-1.0 / (0.008 * sr));
    duckRelCoeff = std::exp(-1.0 / (0.220 * sr));

    dryBuffer.setSize(2, maxBlock, false, true, true);
    wetBuffer.setSize(2, maxBlock, false, true, true);

    for (int ch = 0; ch < 2; ++ch)
    {
        hpfFilter[static_cast<size_t>(ch)].reset();
        lpfFilter[static_cast<size_t>(ch)].reset();
        dcBlocker[static_cast<size_t>(ch)].prepare(sr, 5.0);
    }

    smoothMix.reset(sr, 0.015);
    smoothWidth.reset(sr, 0.015);
    smoothOutGain.reset(sr, 0.015);
    smoothPreDelaySamp.reset(sr, 0.025);
    smoothTailMod.reset(sr, 0.020);
    smoothDuck.reset(sr, 0.020);

    forceRebuild.store(true, std::memory_order_release);
    lastIrBank = -1;
    lastIrBankB = -1;
}

void Processor::reset()
{
    convolution.reset();
    std::fill(preDelayBufL.begin(), preDelayBufL.end(), 0.0f);
    std::fill(preDelayBufR.begin(), preDelayBufR.end(), 0.0f);
    preDelayWritePos = 0;

    std::fill(modBufL.begin(), modBufL.end(), 0.0f);
    std::fill(modBufR.begin(), modBufR.end(), 0.0f);
    modWritePos = 0;
    modPhaseL = 0.0;
    modPhaseR = 0.25;
    duckEnv = 0.0;

    for (int ch = 0; ch < 2; ++ch)
    {
        hpfFilter[static_cast<size_t>(ch)].reset();
        lpfFilter[static_cast<size_t>(ch)].reset();
        dcBlocker[static_cast<size_t>(ch)].reset();
    }

    meterInL.store(-60.0f, std::memory_order_relaxed);
    meterInR.store(-60.0f, std::memory_order_relaxed);
    meterOutL.store(-60.0f, std::memory_order_relaxed);
    meterOutR.store(-60.0f, std::memory_order_relaxed);
    meterWetL.store(-60.0f, std::memory_order_relaxed);
    meterWetR.store(-60.0f, std::memory_order_relaxed);
    meterDuckGrDb.store(0.0f, std::memory_order_relaxed);
}

bool Processor::loadCustomIrFromFile(const juce::File& file, juce::String& errorOut)
{
    if (!file.existsAsFile())
    {
        errorOut = "IR file does not exist.";
        return false;
    }

    juce::AudioFormatManager mgr;
    mgr.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(mgr.createReaderFor(file));
    if (!reader)
    {
        errorOut = "Unsupported audio format (use .wav or .aiff).";
        return false;
    }

    const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                                 static_cast<juce::int64>(reader->sampleRate * 12.0)));
    if (numSamples <= 4)
    {
        errorOut = "IR file is empty.";
        return false;
    }

    const int fileCh = static_cast<int>(reader->numChannels);
    juce::AudioBuffer<float> loaded(std::max(1, fileCh), numSamples);
    if (!reader->read(&loaded, 0, numSamples, 0, true, true))
    {
        errorOut = "Failed to read IR audio samples.";
        return false;
    }

    // Ensure stereo
    juce::AudioBuffer<float> stereo(2, numSamples);
    stereo.copyFrom(0, 0, loaded, 0, 0, numSamples);
    stereo.copyFrom(1, 0, loaded, fileCh > 1 ? 1 : 0, 0, numSamples);

    {
        const juce::ScopedLock sl(customIrLock);
        rawCustomIr = std::move(stereo);
        rawCustomIrSr = std::max(8000.0, reader->sampleRate);
        customIrPath = file.getFullPathName();
    }

    customIrActive.store(true, std::memory_order_release);
    customIrSerial.fetch_add(1, std::memory_order_release);
    forceRebuild.store(true, std::memory_order_release);
    return true;
}

void Processor::clearCustomIr()
{
    customIrActive.store(false, std::memory_order_release);
    forceRebuild.store(true, std::memory_order_release);
}

juce::String Processor::getCustomIrPath() const
{
    const juce::ScopedLock sl(customIrLock);
    return customIrPath;
}

juce::String Processor::getCustomIrName() const
{
    const juce::ScopedLock sl(customIrLock);
    if (customIrPath.isEmpty())
        return {};
    return juce::File(customIrPath).getFileNameWithoutExtension();
}

juce::AudioBuffer<float> Processor::generateBuiltInIr(int irBank, double sampleRate)
{
    const double fs = std::max(8000.0, sampleRate);

    // Duration in seconds per IR mode
    double durSec = 1.6;
    switch (irBank)
    {
        case 0: durSec = 0.65; break;  // Studio Room
        case 1: durSec = 2.40; break;  // Concert Hall
        case 2: durSec = 1.80; break;  // EMT Plate
        case 3: durSec = 1.35; break;  // Spring Tank
        case 4: durSec = 0.055; break; // 4x12 V30 Cab
        case 5: durSec = 0.048; break; // 1x12 Tweed Cab
        case 6: durSec = 0.065; break; // Bass 8x10 Cab
        case 7: durSec = 1.60; break;  // Reverse Swell
        default: durSec = 1.50; break;
    }

    const int n = std::max(64, static_cast<int>(std::round(durSec * fs)));
    juce::AudioBuffer<float> ir(2, n);
    ir.clear();

    auto* L = ir.getWritePointer(0);
    auto* R = ir.getWritePointer(1);

    std::mt19937 rngL(static_cast<uint32_t>(104729 + irBank * 7919));
    std::mt19937 rngR(static_cast<uint32_t>(314159 + irBank * 6271));
    std::uniform_real_distribution<double> uni(-1.0, 1.0);

    if (irBank <= 3 || irBank == 7)
    {
        // Reverb & Spatial IRs (Room, Hall, Plate, Spring, Reverse Swell)
        nbundle::dsp::Biquad64 lpL, lpR, hpL, hpR;
        double lpFreq = 9000.0;
        double hpFreq = 90.0;
        double decayRate = 4.2;

        if (irBank == 0)      { lpFreq = 8500.0;  hpFreq = 110.0; decayRate = 8.5; } // Studio Room
        else if (irBank == 1) { lpFreq = 7200.0;  hpFreq = 75.0;  decayRate = 2.8; } // Concert Hall
        else if (irBank == 2) { lpFreq = 12500.0; hpFreq = 130.0; decayRate = 3.6; } // EMT Plate
        else if (irBank == 3) { lpFreq = 5200.0;  hpFreq = 180.0; decayRate = 4.4; } // Spring Tank
        else                  { lpFreq = 9500.0;  hpFreq = 120.0; decayRate = 3.2; } // Reverse Swell

        lpL.setLowpass(fs, lpFreq, 0.707);
        lpR.setLowpass(fs, lpFreq, 0.707);
        hpL.setHighpass(fs, hpFreq, 0.707);
        hpR.setHighpass(fs, hpFreq, 0.707);

        // Early reflections for Room & Hall
        if (irBank == 0 || irBank == 1)
        {
            const int numEarly = (irBank == 0) ? 14 : 22;
            const double maxEarlyMs = (irBank == 0) ? 38.0 : 85.0;
            for (int e = 0; e < numEarly; ++e)
            {
                const double tMs = 3.5 + (maxEarlyMs - 3.5) * (static_cast<double>(e) / numEarly);
                const int idxL = std::clamp(static_cast<int>(tMs * 0.001 * fs), 1, n - 1);
                const int idxR = std::clamp(idxL + static_cast<int>((uni(rngR) * 3.0) * 0.001 * fs), 1, n - 1);
                const float amp = static_cast<float>(0.55 * std::exp(-tMs * 0.025) * (e % 2 == 0 ? 1.0 : -0.85));
                L[idxL] += amp;
                R[idxR] += amp * 0.94f;
            }
        }

        // Spring Tank dispersion chirps & modal resonances
        nbundle::dsp::Biquad64 springRes1L, springRes2L, springRes1R, springRes2R;
        springRes1L.setBandpass(fs, 340.0, 5.5);
        springRes2L.setBandpass(fs, 1180.0, 4.2);
        springRes1R.setBandpass(fs, 355.0, 5.5);
        springRes2R.setBandpass(fs, 1240.0, 4.2);

        for (int i = 0; i < n; ++i)
        {
            const double t = static_cast<double>(i) / fs;
            const double normT = static_cast<double>(i) / static_cast<double>(n - 1);

            double env = 1.0;
            if (irBank == 7)
            {
                // Reverse Swell: smooth exponential rise peaking at 92%, then smooth 8% fade-out
                if (normT < 0.92)
                    env = std::pow(normT / 0.92, 2.4);
                else
                    env = std::cos(((normT - 0.92) / 0.08) * (nbundle::dsp::kPi * 0.5));
            }
            else
            {
                // Fade-in over first few ms for smooth density buildup (except plate which is instant)
                const double attackSec = (irBank == 2) ? 0.001 : (irBank == 1 ? 0.022 : 0.008);
                const double attack = std::min(1.0, t / attackSec);
                env = attack * std::exp(-decayRate * t);
            }

            double nL = uni(rngL);
            double nR = uni(rngR);

            if (irBank == 3)
            {
                // Spring flutter + metallic resonance
                const double chirp = std::sin(nbundle::dsp::kTwoPi * (140.0 + 480.0 * std::exp(-8.0 * t)) * t) * std::exp(-6.0 * t);
                nL = 0.55 * nL + 1.8 * springRes1L.process(nL) + 1.2 * springRes2L.process(nL) + 0.35 * chirp;
                nR = 0.55 * nR + 1.8 * springRes1R.process(nR) + 1.2 * springRes2R.process(nR) - 0.32 * chirp;
            }

            // Progressive HF damping along tail
            double fL = hpL.process(lpL.process(nL));
            double fR = hpR.process(lpR.process(nR));

            // Keep slight stereo correlation on Plate/Room, wider on Hall/Swell
            const double cross = (irBank == 0) ? 0.25 : (irBank == 2 ? 0.18 : 0.08);
            const double outL = fL + cross * fR;
            const double outR = fR + cross * fL;

            L[i] += static_cast<float>(outL * env);
            R[i] += static_cast<float>(outR * env);
        }
    }
    else
    {
        // Guitar & Bass Cabinet IRs (4x12 V30, 1x12 Tweed, Bass 8x10)
        // Impulse passed through multi-band speaker EQ + cab resonance + mic phase/room reflection
        nbundle::dsp::Biquad64 hp, lp1, lp2, bodyPeak, midBite, notch;
        if (irBank == 4) // 4x12 V30 Cab
        {
            hp.setHighpass(fs, 82.0, 0.85);
            bodyPeak.setPeak(fs, 118.0, 1.6, 5.5);
            notch.setPeak(fs, 480.0, 1.4, -3.5);
            midBite.setPeak(fs, 2350.0, 1.8, 6.2);
            lp1.setLowpass(fs, 4600.0, 0.85);
            lp2.setLowpass(fs, 6200.0, 0.707);
        }
        else if (irBank == 5) // 1x12 Tweed Cab
        {
            hp.setHighpass(fs, 95.0, 0.75);
            bodyPeak.setPeak(fs, 165.0, 1.3, 4.5);
            notch.setPeak(fs, 620.0, 1.2, -2.0);
            midBite.setPeak(fs, 1450.0, 1.4, 4.8);
            lp1.setLowpass(fs, 4100.0, 0.78);
            lp2.setLowpass(fs, 5600.0, 0.707);
        }
        else // 6: Bass 8x10 Cab
        {
            hp.setHighpass(fs, 42.0, 0.90);
            bodyPeak.setPeak(fs, 68.0, 1.4, 6.0);
            notch.setPeak(fs, 380.0, 1.3, -4.0);
            midBite.setPeak(fs, 1750.0, 1.5, 3.8);
            lp1.setLowpass(fs, 3400.0, 0.80);
            lp2.setLowpass(fs, 4800.0, 0.707);
        }

        // Room/mic micro-delay on R channel (0.18 ms off-axis stereo mic blend)
        const int micOffset = std::max(1, static_cast<int>(std::round(0.00018 * fs)));
        const int refl1 = std::clamp(static_cast<int>(0.0042 * fs), 2, n - 1);
        const int refl2 = std::clamp(static_cast<int>(0.0115 * fs), 3, n - 1);

        for (int i = 0; i < n; ++i)
        {
            double excite = (i == 0) ? 1.0 : 0.0;
            if (i == refl1) excite += 0.14;
            if (i == refl2) excite -= 0.08;
            // Tiny cab wood diffusion
            if (i > 2 && i < n / 2)
                excite += 0.012 * uni(rngL) * std::exp(-static_cast<double>(i) / (0.008 * fs));

            double y = lp2.process(lp1.process(midBite.process(notch.process(bodyPeak.process(hp.process(excite))))));
            const double fadeOut = (i > n - 32) ? static_cast<double>(n - 1 - i) / 32.0 : 1.0;
            y *= fadeOut;

            L[i] = static_cast<float>(y);
            const int rIdx = std::min(n - 1, i + micOffset);
            R[rIdx] += static_cast<float>(y * 0.96);
        }
    }

    // Normalize peak to 0.85 so waveform visualization & convolution are clean
    float maxPeak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i)
            maxPeak = std::max(maxPeak, std::abs(ir.getSample(ch, i)));

    if (maxPeak > 1.0e-6f)
        ir.applyGain(0.85f / maxPeak);

    return ir;
}

void Processor::rebuildAndLoadIr(int irBank, int irBankB, float irBlendPct,
                                 float trimPct, float stretchFactor, float decayPct, bool reverseIr)
{
    juce::AudioBuffer<float> baseIr;
    double irSr = sr;

    if (customIrActive.load(std::memory_order_acquire))
    {
        const juce::ScopedLock sl(customIrLock);
        if (rawCustomIr.getNumSamples() > 4)
        {
            baseIr.makeCopyOf(rawCustomIr);
            irSr = rawCustomIrSr;
        }
        else
        {
            baseIr = generateBuiltInIr(irBank, sr);
            irSr = sr;
        }
    }
    else
    {
        const float blendFrac = std::clamp(irBlendPct * 0.01f, 0.0f, 1.0f);
        if (blendFrac <= 0.001f || irBank == irBankB)
        {
            baseIr = generateBuiltInIr(irBank, sr);
        }
        else if (blendFrac >= 0.999f)
        {
            baseIr = generateBuiltInIr(irBankB, sr);
        }
        else
        {
            auto irA = generateBuiltInIr(irBank, sr);
            auto irB = generateBuiltInIr(irBankB, sr);
            const int lenA = irA.getNumSamples();
            const int lenB = irB.getNumSamples();
            const int maxLen = std::max(lenA, lenB);

            baseIr.setSize(2, maxLen);
            baseIr.clear();

            const float theta = blendFrac * (static_cast<float>(nbundle::dsp::kPi) * 0.5f);
            const float gA = std::cos(theta);
            const float gB = std::sin(theta);

            for (int ch = 0; ch < 2; ++ch)
            {
                auto* dst = baseIr.getWritePointer(ch);
                const auto* srcA = irA.getReadPointer(ch);
                const auto* srcB = irB.getReadPointer(ch);
                for (int i = 0; i < lenA; ++i)
                    dst[i] += srcA[i] * gA;
                for (int i = 0; i < lenB; ++i)
                    dst[i] += srcB[i] * gB;
            }

            float maxPeak = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < maxLen; ++i)
                    maxPeak = std::max(maxPeak, std::abs(baseIr.getSample(ch, i)));
            if (maxPeak > 1.0e-6f)
                baseIr.applyGain(0.85f / maxPeak);
        }
        irSr = sr;
    }

    // Apply IR time stretch (0.5x .. 2.0x)
    const float stretch = std::clamp(stretchFactor, 0.5f, 2.0f);
    if (std::abs(stretch - 1.0f) > 0.005f)
    {
        const int srcLen = baseIr.getNumSamples();
        const int dstLen = std::clamp(static_cast<int>(std::round(srcLen * stretch)),
                                      32,
                                      static_cast<int>(irSr * 16.0));
        juce::AudioBuffer<float> stretched(2, dstLen);
        const int srcCh = baseIr.getNumChannels();
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* src = baseIr.getReadPointer(ch < srcCh ? ch : 0);
            float* dst = stretched.getWritePointer(ch);
            for (int i = 0; i < dstLen; ++i)
            {
                const double srcPos = static_cast<double>(i) / static_cast<double>(stretch);
                const int idx0 = std::clamp(static_cast<int>(std::floor(srcPos)), 0, srcLen - 1);
                const int idx1 = std::min(idx0 + 1, srcLen - 1);
                const float frac = static_cast<float>(srcPos - idx0);
                dst[i] = src[idx0] + (src[idx1] - src[idx0]) * frac;
            }
        }
        baseIr = std::move(stretched);
    }

    const int origSamples = baseIr.getNumSamples();
    const float trimFrac = std::clamp(trimPct / 100.0f, 0.10f, 1.0f);
    const int trimmedSamples = std::clamp(static_cast<int>(std::round(origSamples * trimFrac)), 32, origSamples);

    juce::AudioBuffer<float> shaped(2, trimmedSamples);
    shaped.copyFrom(0, 0, baseIr, 0, 0, trimmedSamples);
    shaped.copyFrom(1, 0, baseIr, baseIr.getNumChannels() > 1 ? 1 : 0, 0, trimmedSamples);

    // Apply Decay / Damping envelope (100% = untouched, <100% = exponential damping)
    const float decayFrac = std::clamp(decayPct / 100.0f, 0.10f, 1.0f);
    if (decayFrac < 0.995f)
    {
        const double dampCoeff = (1.0 - static_cast<double>(decayFrac)) * 6.5;
        for (int i = 0; i < trimmedSamples; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(std::max(1, trimmedSamples - 1));
            const float env = static_cast<float>(std::exp(-dampCoeff * norm));
            shaped.setSample(0, i, shaped.getSample(0, i) * env);
            shaped.setSample(1, i, shaped.getSample(1, i) * env);
        }
    }

    // Short fade-out at the end to avoid truncation click
    const int fadeLen = std::min(64, trimmedSamples / 4);
    for (int i = 0; i < fadeLen; ++i)
    {
        const float g = static_cast<float>(fadeLen - i) / static_cast<float>(fadeLen);
        const int idx = trimmedSamples - 1 - i;
        shaped.setSample(0, idx, shaped.getSample(0, idx) * g);
        shaped.setSample(1, idx, shaped.getSample(1, idx) * g);
    }

    // Reverse IR if toggled
    if (reverseIr)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* data = shaped.getWritePointer(ch);
            std::reverse(data, data + trimmedSamples);
        }
    }

    // Update OLED waveform snapshot (downsampled envelope)
    {
        std::array<float, kWaveformPoints> wf {};
        for (int p = 0; p < kWaveformPoints; ++p)
        {
            const int start = (p * trimmedSamples) / kWaveformPoints;
            const int end = std::max(start + 1, ((p + 1) * trimmedSamples) / kWaveformPoints);
            float peak = 0.0f;
            for (int i = start; i < end && i < trimmedSamples; ++i)
            {
                const float m = 0.5f * (std::abs(shaped.getSample(0, i)) + std::abs(shaped.getSample(1, i)));
                if (m > peak) peak = m;
            }
            wf[static_cast<size_t>(p)] = peak;
        }
        float wfMax = 0.0f;
        for (float v : wf) wfMax = std::max(wfMax, v);
        if (wfMax > 1.0e-6f)
            for (float& v : wf) v /= wfMax;

        const juce::SpinLock::ScopedLockType sl(waveformLock);
        irWaveform = wf;
    }

    activeIrLengthMs.store(static_cast<float>(trimmedSamples * 1000.0 / irSr), std::memory_order_relaxed);

    convolution.loadImpulseResponse(std::move(shaped),
                                    irSr,
                                    juce::dsp::Convolution::Stereo::yes,
                                    juce::dsp::Convolution::Trim::no,
                                    juce::dsp::Convolution::Normalise::yes);
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool  power      = nbundle::dsp::loadBool (apvts, params::kPower,     true);
    const int   irBank     = nbundle::dsp::loadInt  (apvts, params::kIrBank,    1);
    const int   irBankB    = nbundle::dsp::loadInt  (apvts, params::kIrBankB,   2);
    const float irBlend    = nbundle::dsp::loadFloat(apvts, params::kIrBlend,   0.0f);
    const float preDelayMs = nbundle::dsp::loadFloat(apvts, params::kPreDelay,  12.0f);
    const float irTrim     = nbundle::dsp::loadFloat(apvts, params::kIrTrim,    100.0f);
    const float irStretch  = nbundle::dsp::loadFloat(apvts, params::kIrStretch, 1.0f);
    const float decay      = nbundle::dsp::loadFloat(apvts, params::kDecay,     100.0f);
    const bool  reverseIr  = nbundle::dsp::loadBool (apvts, params::kReverse,   false);
    const float hpfHz      = nbundle::dsp::loadFloat(apvts, params::kHpf,       60.0f);
    const float lpfHz      = nbundle::dsp::loadFloat(apvts, params::kLpf,       14000.0f);
    const float widthPct   = nbundle::dsp::loadFloat(apvts, params::kWidth,     100.0f);
    const float tailModPct = nbundle::dsp::loadFloat(apvts, params::kTailMod,   0.0f);
    const float duckPct    = nbundle::dsp::loadFloat(apvts, params::kDuck,      0.0f);
    const float mixPct     = nbundle::dsp::loadFloat(apvts, params::kMix,       38.0f);
    const bool  killDry    = nbundle::dsp::loadBool (apvts, params::kKillDry,   false);
    const float outDb      = nbundle::dsp::loadFloat(apvts, params::kOutput,    0.0f);

    // Measure input peak
    float inPeakL = 0.0f, inPeakR = 0.0f;
    {
        const float* inL = buffer.getReadPointer(0);
        const float* inR = buffer.getReadPointer(numCh > 1 ? 1 : 0);
        for (int i = 0; i < numSamples; ++i)
        {
            inPeakL = std::max(inPeakL, std::abs(inL[i]));
            inPeakR = std::max(inPeakR, std::abs(inR[i]));
        }
    }

    // Check if IR needs rebuilding
    const bool curCustomActive = customIrActive.load(std::memory_order_acquire);
    const uint32_t curCustomSerial = customIrSerial.load(std::memory_order_acquire);
    const bool blendActive = (irBlend > 0.01f || lastIrBlend > 0.01f);
    const bool needRebuild = forceRebuild.exchange(false, std::memory_order_acq_rel)
                          || (irBank != lastIrBank && !curCustomActive)
                          || (irBankB != lastIrBankB && !curCustomActive && blendActive)
                          || (std::abs(irBlend - lastIrBlend) > 0.25f && !curCustomActive)
                          || std::abs(irTrim - lastIrTrim) > 0.25f
                          || std::abs(irStretch - lastIrStretch) > 0.005f
                          || std::abs(decay - lastDecay) > 0.25f
                          || (reverseIr != lastReverse)
                          || (curCustomActive != lastCustomActive)
                          || (curCustomActive && curCustomSerial != lastCustomSerial);

    if (needRebuild)
    {
        lastIrBank = irBank;
        lastIrBankB = irBankB;
        lastIrBlend = irBlend;
        lastIrTrim = irTrim;
        lastIrStretch = irStretch;
        lastDecay = decay;
        lastReverse = reverseIr;
        lastCustomActive = curCustomActive;
        lastCustomSerial = curCustomSerial;
        rebuildAndLoadIr(irBank, irBankB, irBlend, irTrim, irStretch, decay, reverseIr);
    }

    if (!power)
    {
        meterInL.store(peakToDb(inPeakL), std::memory_order_relaxed);
        meterInR.store(peakToDb(inPeakR), std::memory_order_relaxed);
        meterOutL.store(peakToDb(inPeakL), std::memory_order_relaxed);
        meterOutR.store(peakToDb(inPeakR), std::memory_order_relaxed);
        meterWetL.store(-60.0f, std::memory_order_relaxed);
        meterWetR.store(-60.0f, std::memory_order_relaxed);
        meterDuckGrDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    if (dryBuffer.getNumSamples() < numSamples)
    {
        dryBuffer.setSize(2, numSamples, false, false, true);
        wetBuffer.setSize(2, numSamples, false, false, true);
    }

    dryBuffer.copyFrom(0, 0, buffer, 0, 0, numSamples);
    dryBuffer.copyFrom(1, 0, buffer, numCh > 1 ? 1 : 0, 0, numSamples);

    wetBuffer.copyFrom(0, 0, dryBuffer, 0, 0, numSamples);
    wetBuffer.copyFrom(1, 0, dryBuffer, 1, 0, numSamples);

    // Run partitioned FFT convolution on wetBuffer
    {
        juce::dsp::AudioBlock<float> wetBlock(wetBuffer.getArrayOfWritePointers(), 2, static_cast<size_t>(numSamples));
        juce::dsp::ProcessContextReplacing<float> ctx(wetBlock);
        convolution.process(ctx);
    }

    // Update tone filters
    for (int ch = 0; ch < 2; ++ch)
    {
        hpfFilter[static_cast<size_t>(ch)].setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
        lpfFilter[static_cast<size_t>(ch)].setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);
    }

    smoothMix.setTargetValue(killDry ? 1.0f : std::clamp(mixPct * 0.01f, 0.0f, 1.0f));
    smoothWidth.setTargetValue(std::clamp(widthPct * 0.01f, 0.0f, 2.0f));
    smoothOutGain.setTargetValue(static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(outDb))));
    smoothPreDelaySamp.setTargetValue(static_cast<float>(std::clamp(preDelayMs * 0.001 * sr,
                                                                     0.0,
                                                                     static_cast<double>(preDelayMaxSamples - 4))));
    smoothTailMod.setTargetValue(std::clamp(tailModPct * 0.01f, 0.0f, 1.0f));
    smoothDuck.setTargetValue(std::clamp(duckPct * 0.01f, 0.0f, 1.0f));

    auto* outL = buffer.getWritePointer(0);
    auto* outR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    const auto* dryL = dryBuffer.getReadPointer(0);
    const auto* dryR = dryBuffer.getReadPointer(1);
    auto* wetL = wetBuffer.getWritePointer(0);
    auto* wetR = wetBuffer.getWritePointer(1);

    float outPeakL = 0.0f, outPeakR = 0.0f;
    float wetPeakL = 0.0f, wetPeakR = 0.0f;
    float maxDuckGrDb = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float mix = smoothMix.getNextValue();
        const float width = smoothWidth.getNextValue();
        const float outGain = smoothOutGain.getNextValue();
        const float pdSamp = smoothPreDelaySamp.getNextValue();
        const float tailMod = smoothTailMod.getNextValue();
        const float duckAmt = smoothDuck.getNextValue();

        // Write convolved wet to pre-delay ring buffer
        preDelayBufL[static_cast<size_t>(preDelayWritePos)] = wetL[i];
        preDelayBufR[static_cast<size_t>(preDelayWritePos)] = wetR[i];

        float delL = wetL[i];
        float delR = wetR[i];
        if (pdSamp > 0.5f)
        {
            float readPos = static_cast<float>(preDelayWritePos) - pdSamp;
            while (readPos < 0.0f)
                readPos += static_cast<float>(preDelayMaxSamples);
            const int idx0 = static_cast<int>(readPos) % preDelayMaxSamples;
            const int idx1 = (idx0 + 1) % preDelayMaxSamples;
            const float frac = readPos - std::floor(readPos);
            delL = preDelayBufL[static_cast<size_t>(idx0)] * (1.0f - frac) + preDelayBufL[static_cast<size_t>(idx1)] * frac;
            delR = preDelayBufR[static_cast<size_t>(idx0)] * (1.0f - frac) + preDelayBufR[static_cast<size_t>(idx1)] * frac;
        }
        preDelayWritePos = (preDelayWritePos + 1) % preDelayMaxSamples;

        // Tone filters + DC block on wet
        double fL = dcBlocker[0].process(lpfFilter[0].process(hpfFilter[0].process(static_cast<double>(delL))));
        double fR = dcBlocker[1].process(lpfFilter[1].process(hpfFilter[1].process(static_cast<double>(delR))));

        // Stereo Tail Modulation (chorus / pitch-drift)
        modBufL[static_cast<size_t>(modWritePos)] = static_cast<float>(fL);
        modBufR[static_cast<size_t>(modWritePos)] = static_cast<float>(fR);
        if (tailMod > 0.001f)
        {
            const double lfoHz = 0.45 + 0.75 * static_cast<double>(tailMod);
            const double phaseInc = lfoHz / sr;
            modPhaseL += phaseInc;
            if (modPhaseL >= 1.0) modPhaseL -= 1.0;
            modPhaseR += phaseInc;
            if (modPhaseR >= 1.0) modPhaseR -= 1.0;

            const double modDepthMs = 3.5 * static_cast<double>(tailMod);
            const double delSampL = (6.0 + modDepthMs * std::sin(nbundle::dsp::kTwoPi * modPhaseL)) * 0.001 * sr;
            const double delSampR = (6.0 + modDepthMs * std::sin(nbundle::dsp::kTwoPi * modPhaseR)) * 0.001 * sr;

            auto readMod = [&](const std::vector<float>& buf, double delaySamps) -> double
            {
                double rp = static_cast<double>(modWritePos) - delaySamps;
                while (rp < 0.0)
                    rp += static_cast<double>(modMaxSamples);
                const int i0 = static_cast<int>(rp) % modMaxSamples;
                const int i1 = (i0 + 1) % modMaxSamples;
                const double fr = rp - std::floor(rp);
                return static_cast<double>(buf[static_cast<size_t>(i0)]) * (1.0 - fr)
                     + static_cast<double>(buf[static_cast<size_t>(i1)]) * fr;
            };

            const double mL = readMod(modBufL, delSampL);
            const double mR = readMod(modBufR, delSampR);
            const double modMix = 0.65 * static_cast<double>(tailMod);
            fL = fL * (1.0 - modMix) + mL * modMix;
            fR = fR * (1.0 - modMix) + mR * modMix;
        }
        modWritePos = (modWritePos + 1) % modMaxSamples;

        // Stereo Width (M/S)
        const double mid = 0.5 * (fL + fR);
        const double side = 0.5 * (fL - fR) * static_cast<double>(width);
        float wL = static_cast<float>(mid + side);
        float wR = static_cast<float>(mid - side);

        // Envelope Ducking under dry input
        const double dryAbs = static_cast<double>(std::max(std::abs(dryL[i]), std::abs(dryR[i])));
        const double envCoeff = (dryAbs > duckEnv) ? duckAttCoeff : duckRelCoeff;
        duckEnv = envCoeff * duckEnv + (1.0 - envCoeff) * dryAbs;
        if (duckAmt > 0.001f)
        {
            const double envDb = nbundle::dsp::linToDb(std::max(1.0e-5, duckEnv));
            const double overDb = std::max(0.0, envDb + 36.0);
            const double grDb = std::min(24.0, overDb * 0.65 * static_cast<double>(duckAmt));
            const float duckGain = static_cast<float>(nbundle::dsp::dbToLin(-grDb));
            wL *= duckGain;
            wR *= duckGain;
            maxDuckGrDb = std::max(maxDuckGrDb, static_cast<float>(grDb));
        }

        wetPeakL = std::max(wetPeakL, std::abs(wL));
        wetPeakR = std::max(wetPeakR, std::abs(wR));

        const float dryGain = killDry ? 0.0f : (1.0f - mix);
        const float finalL = (dryL[i] * dryGain + wL * mix) * outGain;
        const float finalR = (dryR[i] * dryGain + wR * mix) * outGain;

        outL[i] = finalL;
        outPeakL = std::max(outPeakL, std::abs(finalL));
        if (outR != nullptr)
        {
            outR[i] = finalR;
            outPeakR = std::max(outPeakR, std::abs(finalR));
        }
        else
        {
            outPeakR = outPeakL;
        }
    }

    meterInL.store(peakToDb(inPeakL), std::memory_order_relaxed);
    meterInR.store(peakToDb(inPeakR), std::memory_order_relaxed);
    meterOutL.store(peakToDb(outPeakL), std::memory_order_relaxed);
    meterOutR.store(peakToDb(outPeakR), std::memory_order_relaxed);
    meterWetL.store(peakToDb(wetPeakL), std::memory_order_relaxed);
    meterWetR.store(peakToDb(wetPeakR), std::memory_order_relaxed);
    meterDuckGrDb.store(maxDuckGrDb, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inLDb = meterInL.load(std::memory_order_relaxed);
    s.inRDb = meterInR.load(std::memory_order_relaxed);
    s.outLDb = meterOutL.load(std::memory_order_relaxed);
    s.outRDb = meterOutR.load(std::memory_order_relaxed);
    s.wetLDb = meterWetL.load(std::memory_order_relaxed);
    s.wetRDb = meterWetR.load(std::memory_order_relaxed);
    s.duckGrDb = meterDuckGrDb.load(std::memory_order_relaxed);
    s.irLengthMs = activeIrLengthMs.load(std::memory_order_relaxed);
    s.customIrActive = customIrActive.load(std::memory_order_relaxed);
    return s;
}

std::array<float, Processor::kWaveformPoints> Processor::getIrWaveform() const noexcept
{
    const juce::SpinLock::ScopedLockType sl(waveformLock);
    return irWaveform;
}

double Processor::getColorEqMagnitude(double freqHz, float hpfHz, float lpfHz) const noexcept
{
    nbundle::dsp::Biquad64 hp, lp;
    hp.setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
    lp.setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);
    return hp.magnitudeAt(freqHz, sr) * lp.magnitudeAt(freqHz, sr);
}
} // namespace NConv

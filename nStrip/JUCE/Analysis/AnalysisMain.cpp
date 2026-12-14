#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NStripProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

struct HarmonicMetrics
{
    double fundDb { -140.0 };
    double h2Db   { -140.0 };
    double h3Db   { -140.0 };
    double thdPct { 0.0 };
    double dcDb   { -140.0 };
};

HarmonicMetrics measureHarmonics(NStrip::Processor& dsp, juce::AudioProcessorValueTreeState& state,
                                 double sr, double freqHz, double ampLinear)
{
    constexpr int blockSize = 512;
    const int totalSamples  = static_cast<int>(sr * 0.8);
    const int settleSamples = static_cast<int>(sr * 0.4);

    juce::dsp::ProcessSpec spec { sr, static_cast<juce::uint32>(blockSize), 2 };
    dsp.prepare(spec);

    juce::AudioBuffer<float> buf(2, blockSize);
    double phase = 0.0;
    const double inc = 2.0 * juce::MathConstants<double>::pi * freqHz / sr;

    double dcSum = 0.0;
    double c1 = 0.0, s1 = 0.0;
    double c2 = 0.0, s2 = 0.0;
    double c3 = 0.0, s3 = 0.0;
    double sqSum = 0.0;
    int count = 0;

    for (int offset = 0; offset < totalSamples; offset += blockSize)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const float x = static_cast<float>(ampLinear * std::sin(phase));
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
            phase += inc;
        }

        dsp.process(buf, nullptr, state);

        for (int i = 0; i < blockSize; ++i)
        {
            const int n = offset + i;
            if (n >= settleSamples)
            {
                const double y = buf.getSample(0, i);
                const double ph = 2.0 * juce::MathConstants<double>::pi * freqHz * static_cast<double>(n) / sr;
                dcSum += y;
                sqSum += y * y;
                c1 += y * std::cos(ph);       s1 += y * std::sin(ph);
                c2 += y * std::cos(2.0 * ph); s2 += y * std::sin(2.0 * ph);
                c3 += y * std::cos(3.0 * ph); s3 += y * std::sin(3.0 * ph);
                ++count;
            }
        }
    }

    const double invN = 1.0 / std::max(1, count);
    const double dc = std::abs(dcSum * invN);
    const double a1 = 2.0 * invN * std::hypot(c1, s1);
    const double a2 = 2.0 * invN * std::hypot(c2, s2);
    const double a3 = 2.0 * invN * std::hypot(c3, s3);

    const double totalRms2 = sqSum * invN - dc * dc;
    const double fundRms2  = 0.5 * a1 * a1;
    const double harmRms   = std::sqrt(std::max(0.0, totalRms2 - fundRms2));

    HarmonicMetrics m;
    m.fundDb = 20.0 * std::log10(std::max(1.0e-9, a1));
    m.h2Db   = 20.0 * std::log10(std::max(1.0e-9, a2));
    m.h3Db   = 20.0 * std::log10(std::max(1.0e-9, a3));
    m.thdPct = 100.0 * harmRms / std::max(1.0e-9, std::sqrt(fundRms2));
    m.dcDb   = 20.0 * std::log10(std::max(1.0e-9, dc));
    return m;
}

double measureGainDb(NStrip::Processor& dsp, juce::AudioProcessorValueTreeState& state,
                     double sr, double freqHz, double ampLinear = 0.25)
{
    constexpr int blockSize = 512;
    const int totalSamples  = static_cast<int>(sr * 0.6);
    const int settleSamples = static_cast<int>(sr * 0.3);

    juce::dsp::ProcessSpec spec { sr, static_cast<juce::uint32>(blockSize), 2 };
    dsp.prepare(spec);

    juce::AudioBuffer<float> buf(2, blockSize);
    double phase = 0.0;
    const double inc = 2.0 * juce::MathConstants<double>::pi * freqHz / sr;
    double inPow = 0.0, outPow = 0.0;

    for (int offset = 0; offset < totalSamples; offset += blockSize)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const float x = static_cast<float>(ampLinear * std::sin(phase));
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
            phase += inc;
            if (offset + i >= settleSamples)
                inPow += static_cast<double>(x) * static_cast<double>(x);
        }

        dsp.process(buf, nullptr, state);

        for (int i = 0; i < blockSize; ++i)
        {
            if (offset + i >= settleSamples)
            {
                const double y = buf.getSample(0, i);
                outPow += y * y;
            }
        }
    }

    return 10.0 * std::log10(std::max(1.0e-18, outPow / std::max(1.0e-18, inPow)));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NStripAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    // Load a rich showcase preset ("Lead Vocal Console Strip") with AUTO engaged
    proc.setCurrentProgram(10); // Lead Vocal Console Strip
    setParam(proc.getState(), NStrip::params::autoGain, 1.0f);
    setParam(proc.getState(), NStrip::params::eqAir, 1.5f);

    // Feed a short realistic harmonic signal so RTA, meters, GR, and preamp saturation look alive
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    for (int blk = 0; blk < 45; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double s = 0.22 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                           + 0.16 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * t)
                           + 0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 1200.0 * t)
                           + 0.09 * std::sin(2.0 * juce::MathConstants<double>::pi * 3400.0 * t)
                           + 0.06 * std::sin(2.0 * juce::MathConstants<double>::pi * 8200.0 * t);
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.96));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NStripAudioProcessorEditor*>(editor.get()))
        e->refreshVisualsNow();

    const int w = editor->getWidth();
    const int h = editor->getHeight();
    juce::Image img(juce::Image::ARGB, w * 2, h * 2, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        editor->paintEntireComponent(g, true);
    }

    juce::File outFile(outPath);
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    if (auto stream = outFile.createOutputStream())
    {
        juce::PNGImageFormat png;
        png.writeImageToStream(img, *stream);
        std::cout << "Saved 2x UI screenshot to " << outFile.getFullPathName() << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
        return 0;
    }
    std::cerr << "Failed to write screenshot to " << outPath << "\n";
    return 1;
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    std::cout << "=== nStrip Offline DSP Verification Suite ===\n\n";

    NStripAudioProcessor proc;
    auto& state = proc.getState();
    NStrip::Processor dsp;
    constexpr double sr = 48000.0;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail) {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(38) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Preamp VINT-76 1:1 Harmonic Profile (2nd & 3rd harmonics + DC rejection)
    {
        proc.setCurrentProgram(0); // Vintage 76 Console Default
        setParam(state, NStrip::params::preGain, 36.0f);
        setParam(state, NStrip::params::preDrive, 60.0f);
        setParam(state, NStrip::params::outDrive, 0.0f);
        setParam(state, NStrip::params::oversampling, 2.0f); // 4x

        const auto m1k  = measureHarmonics(dsp, state, sr, 1000.0, 0.25);
        const auto m60  = measureHarmonics(dsp, state, sr, 60.0, 0.25);
        const bool hasWarmHarmonics = (m1k.thdPct > 0.5 && m1k.h2Db > -65.0 && m1k.h3Db > -65.0);
        const bool lfFluxBloom      = (m60.thdPct > m1k.thdPct * 0.95);
        const bool dcClean          = (m1k.dcDb < -70.0);

        check("Preamp VINT-76 Harmonics (1 kHz)", hasWarmHarmonics,
              "THD=" + std::to_string(m1k.thdPct).substr(0, 5) + "%, H2=" + std::to_string(m1k.h2Db).substr(0, 6) + " dB, H3=" + std::to_string(m1k.h3Db).substr(0, 6) + " dB");
        check("Preamp Nickel LF Flux Bloom (60 Hz)", lfFluxBloom,
              "60Hz THD=" + std::to_string(m60.thdPct).substr(0, 5) + "% vs 1kHz=" + std::to_string(m1k.thdPct).substr(0, 5) + "%");
        check("Preamp Asymmetric DC Rejection", dcClean,
              "DC=" + std::to_string(m1k.dcDb).substr(0, 6) + " dBFS");
    }

    // 2. Preamp Auto-Trim Level Compensation
    {
        proc.setCurrentProgram(0);
        setParam(state, NStrip::params::preAutoTrim, 1.0f);
        setParam(state, NStrip::params::preGain, 12.0f);
        const double gLow = measureGainDb(dsp, state, sr, 1000.0, 0.12);
        setParam(state, NStrip::params::preGain, 30.0f);
        const double gHigh = measureGainDb(dsp, state, sr, 1000.0, 0.12);
        const double diff = std::abs(gHigh - gLow);
        check("Preamp Auto-Trim Compensation", diff < 3.5,
              "g@+12dB=" + std::to_string(gLow).substr(0, 5) + " dB, g@+30dB=" + std::to_string(gHigh).substr(0, 5) + " dB");
    }

    // 3. EQ & Filter Accuracy (CLEAN voicing)
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1); // Init Flat Zero-Color
        setParam(state, NStrip::params::hpfEnable, 1.0f);
        setParam(state, NStrip::params::hpfFreq, 100.0f);
        setParam(state, NStrip::params::hpfSlope, 2.0f); // 18 dB/oct
        const double g50 = measureGainDb(dsp, state, sr, 50.0, 0.25);
        check("HPF 18 dB/oct @ 100 Hz (50 Hz cut)", g50 < -15.0 && g50 > -22.0,
              "50Hz gain=" + std::to_string(g50).substr(0, 6) + " dB");

        setParam(state, NStrip::params::hpfEnable, 0.0f);
        setParam(state, NStrip::params::hmfGain, 6.0f);
        setParam(state, NStrip::params::hmfFreq, 2500.0f);
        setParam(state, NStrip::params::hmfQ, 1.0f);
        const double g2k5 = measureGainDb(dsp, state, sr, 2500.0, 0.15);
        check("EQ HMF +6 dB @ 2.5 kHz Accuracy", std::abs(g2k5 - 6.0) < 0.35,
              "Measured=" + std::to_string(g2k5).substr(0, 5) + " dB");
    }

    // 4. Compressor FB-VCA Gain Reduction
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::compIn, 1.0f);
        setParam(state, NStrip::params::compMode, 0.0f); // FB-VCA
        setParam(state, NStrip::params::compThresh, -20.0f);
        setParam(state, NStrip::params::compRatio, 4.0f);
        setParam(state, NStrip::params::compAttack, 1.0f);
        setParam(state, NStrip::params::compRelease, 100.0f);
        const double gr = measureGainDb(dsp, state, sr, 1000.0, 0.5); // -6 dBFS peak
        check("Compressor FB-VCA Attenuation", gr < -4.0 && gr > -16.0,
              "Net gain=" + std::to_string(gr).substr(0, 6) + " dB");
    }

    // 5. Gate Attenuation
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::gateIn, 1.0f);
        setParam(state, NStrip::params::gateExpMode, 0.0f); // Gate
        setParam(state, NStrip::params::gateThresh, -20.0f);
        setParam(state, NStrip::params::gateRange, 24.0f);
        setParam(state, NStrip::params::gateHold, 10.0f);
        setParam(state, NStrip::params::gateRelease, 60.0f);
        const double gQuiet = measureGainDb(dsp, state, sr, 1000.0, 0.01); // -40 dBFS
        check("Gate Attenuation Below Threshold", gQuiet < -18.0,
              "Quiet gain=" + std::to_string(gQuiet).substr(0, 6) + " dB");
    }

    // 6. Latency-Aligned DELTA Nulling (when flat/clean)
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::oversampling, 1.0f); // 2x
        setParam(state, NStrip::params::delta, 1.0f);
        const double deltaDb = measureGainDb(dsp, state, sr, 1000.0, 0.25);
        check("Latency-Aligned DELTA Null (2x OS)", deltaDb < -35.0,
              "Delta residual=" + std::to_string(deltaDb).substr(0, 6) + " dB");
    }

    // 7. Variable Harmonic Morph (WIDE-90 H2 vs H3) & Passive AIR Shelf
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::preIn, 1.0f);
        setParam(state, NStrip::params::preModel, 1.0f); // WIDE-90
        setParam(state, NStrip::params::preGain, 32.0f);
        setParam(state, NStrip::params::preDrive, 65.0f);
        setParam(state, NStrip::params::oversampling, 2.0f);

        setParam(state, NStrip::params::preHarmMorph, -100.0f); // Pure H2 Warm
        const auto mH2 = measureHarmonics(dsp, state, sr, 1000.0, 0.25);

        setParam(state, NStrip::params::preHarmMorph, 100.0f);  // Pure H3 Grit
        const auto mH3 = measureHarmonics(dsp, state, sr, 1000.0, 0.25);

        check("WIDE-90 H2/H3 Harmonic Morph", (mH2.h2Db > mH3.h2Db + 6.0) && (mH3.h3Db > mH2.h3Db + 1.0),
              "H2@even=" + std::to_string(mH2.h2Db).substr(0, 6) + " dB vs odd=" + std::to_string(mH3.h2Db).substr(0, 6)
              + " dB | H3@odd=" + std::to_string(mH3.h3Db).substr(0, 6) + " dB");

        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::eqAir, 6.0f);
        const double g18k = measureGainDb(dsp, state, sr, 18000.0, 0.15);
        check("Passive 18 kHz AIR Shelf (+6 dB)", g18k > 2.2 && g18k < 5.5,
              "18kHz gain=" + std::to_string(g18k).substr(0, 5) + " dB");
    }

    // 8. Drive & H2/H3 Rapid Sweep Zero-Crackle Stress Test
    {
        proc.setCurrentProgram(0);
        setParam(state, NStrip::params::preModel, 1.0f); // WIDE-90
        setParam(state, NStrip::params::preGain, 34.0f);
        setParam(state, NStrip::params::oversampling, 1.0f);
        juce::dsp::ProcessSpec spec { sr, 256, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, 256);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
        float prevY = 0.0f;
        float maxStep = 0.0f;
        for (int blk = 0; blk < 60; ++blk)
        {
            const float t = static_cast<float>(blk) / 59.0f;
            setParam(state, NStrip::params::preDrive, t * 100.0f);
            setParam(state, NStrip::params::preHarmMorph, -100.0f + 200.0f * t);
            for (int i = 0; i < 256; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += inc;
            }
            dsp.process(buf, nullptr, state);
            for (int i = 0; i < 256; ++i)
            {
                const float y = buf.getSample(0, i);
                if (blk > 2)
                    maxStep = std::max(maxStep, std::abs(y - prevY));
                prevY = y;
            }
        }
        check("Drive & H2/H3 Sweep Zero-Crackle", maxStep < 0.06f,
              "Max sample-to-sample delta=" + std::to_string(maxStep).substr(0, 6));
    }

    // 9. ITU-R BS.1770-4 K-Weighted 1:1 Auto-Gain Loudness Lock (heavy processing)
    {
        proc.setCurrentProgram(10); // Lead Vocal Console Strip (Preamp + HPF + Comp + EQ)
        setParam(state, NStrip::params::preAutoTrim, 0.0f); // Even without preamp trim
        setParam(state, NStrip::params::preGain, 18.0f);
        setParam(state, NStrip::params::compThresh, -22.0f);
        setParam(state, NStrip::params::compRatio, 6.0f);
        setParam(state, NStrip::params::hmfGain, 6.0f);
        setParam(state, NStrip::params::autoGain, 1.0f);
        const double netDb = measureGainDb(dsp, state, sr, 1000.0, 0.25);
        check("K-Weighted 1:1 Auto-Gain Lock", std::abs(netDb) < 0.35,
              "In/Out diff=" + std::to_string(netDb).substr(0, 6) + " dB (target 0.0 dB)");
    }

    // 9. CPU Headroom Benchmark (4x OS, full strip engaged)
    {
        proc.setCurrentProgram(8); // Lead Vocal Console Strip
        setParam(state, NStrip::params::oversampling, 2.0f); // 4x
        setParam(state, NStrip::params::gateIn, 1.0f);
        juce::dsp::ProcessSpec spec { sr, 512, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, 512);
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, 0.25f * std::sin(0.08f * static_cast<float>(i)));
            buf.setSample(1, i, 0.25f * std::cos(0.08f * static_cast<float>(i)));
        }

        constexpr int blocks = 200; // ~2.13 s of audio
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, nullptr, state);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * 512) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (Full Strip @ 4x OS)", cpuPct < 25.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    // 10. Dynamic EQ OS-Invariance (1x vs 4x OS)
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1); // Init Flat Zero-Color
        setParam(state, NStrip::params::hmfFreq, 1000.0f);
        setParam(state, NStrip::params::hmfQ, 1.0f);
        setParam(state, NStrip::params::hmfDynThresh, -24.0f);
        setParam(state, NStrip::params::hmfDynRange, -6.0f);

        setParam(state, NStrip::params::oversampling, 0.0f); // 1x
        const double g1x = measureGainDb(dsp, state, sr, 1000.0, 0.25);

        setParam(state, NStrip::params::oversampling, 2.0f); // 4x
        const double g4x = measureGainDb(dsp, state, sr, 1000.0, 0.25);

        check("Dynamic EQ OS-Invariant (1x vs 4x)", g1x < -1.5 && std::abs(g1x - g4x) < 0.35,
              "1x=" + std::to_string(g1x).substr(0, 6) + " dB, 4x=" + std::to_string(g4x).substr(0, 6) + " dB");
    }

    // 11. Real M/S Mode: Per-Band M/S EQ + Unlinked M/S Compressor
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::oversampling, 0.0f);
        setParam(state, NStrip::params::hmfGain, 6.0f);
        setParam(state, NStrip::params::hmfFreq, 1000.0f);
        setParam(state, NStrip::params::hmfPlacement, 1.0f); // M-only

        // Pure Mid (L = +x, R = +x) should get +6 dB
        const double gMid = measureGainDb(dsp, state, sr, 1000.0, 0.15);

        // Pure Side (L = +x, R = -x) should stay ~0 dB
        constexpr int bs = 512;
        juce::dsp::ProcessSpec spec { sr, bs, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, bs);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
        double inP = 0.0, outP = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < bs; ++i)
            {
                const float x = static_cast<float>(0.15 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, -x);
                ph += inc;
                if (blk >= 20) inP += static_cast<double>(x) * static_cast<double>(x);
            }
            dsp.process(buf, nullptr, state);
            if (blk >= 20)
                for (int i = 0; i < bs; ++i)
                {
                    const double y = buf.getSample(0, i);
                    outP += y * y;
                }
        }
        const double gSide = 10.0 * std::log10(std::max(1.0e-18, outP / std::max(1.0e-18, inP)));
        check("Per-Band M/S EQ Isolation (M-only)", std::abs(gMid - 6.0) < 0.4 && std::abs(gSide) < 0.25,
              "Mid=" + std::to_string(gMid).substr(0, 5) + " dB, Side=" + std::to_string(gSide).substr(0, 5) + " dB");

        // Unlinked M/S Compressor: hot Mid + quiet Side -> Mid compresses, Side stays untouched
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::oversampling, 0.0f);
        setParam(state, NStrip::params::msMode, 1.0f);
        setParam(state, NStrip::params::compIn, 1.0f);
        setParam(state, NStrip::params::compThresh, -20.0f);
        setParam(state, NStrip::params::compRatio, 8.0f);
        setParam(state, NStrip::params::compAttack, 1.0f);
        setParam(state, NStrip::params::compRelease, 80.0f);
        dsp.prepare(spec);
        double phM = 0.0, phS = 0.0;
        const double incM = 2.0 * juce::MathConstants<double>::pi * 400.0 / sr;
        const double incS = 2.0 * juce::MathConstants<double>::pi * 2200.0 / sr;
        double inMidP = 0.0, outMidP = 0.0, inSideP = 0.0, outSideP = 0.0;
        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < bs; ++i)
            {
                const double m = 0.45 * std::sin(phM);   // loud Mid (-7 dBFS)
                const double s = 0.02 * std::sin(phS);   // quiet Side (-34 dBFS, well below -20 dB thresh)
                buf.setSample(0, i, static_cast<float>(0.70710678 * (m + s)));
                buf.setSample(1, i, static_cast<float>(0.70710678 * (m - s)));
                phM += incM;
                phS += incS;
                if (blk >= 25) { inMidP += m * m; inSideP += s * s; }
            }
            dsp.process(buf, nullptr, state);
            if (blk >= 25)
            {
                for (int i = 0; i < bs; ++i)
                {
                    const double yL = buf.getSample(0, i);
                    const double yR = buf.getSample(1, i);
                    const double mOut = 0.70710678 * (yL + yR);
                    const double sOut = 0.70710678 * (yL - yR);
                    outMidP  += mOut * mOut;
                    outSideP += sOut * sOut;
                }
            }
        }
        const double midGr  = 10.0 * std::log10(std::max(1.0e-18, outMidP  / std::max(1.0e-18, inMidP)));
        const double sideGr = 10.0 * std::log10(std::max(1.0e-18, outSideP / std::max(1.0e-18, inSideP)));
        check("Unlinked M/S Compressor Detection", midGr < -5.0 && std::abs(sideGr) < 0.5,
              "Mid gain=" + std::to_string(midGr).substr(0, 6) + " dB, Side gain=" + std::to_string(sideGr).substr(0, 5) + " dB");
    }

    // 12. Gate Lookahead PDC, Expander 4:1 vs 2:1, & SC Listen Safety
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::oversampling, 0.0f);
        setParam(state, NStrip::params::gateIn, 1.0f);
        setParam(state, NStrip::params::gateExpMode, 1.0f); // Expander
        setParam(state, NStrip::params::gateThresh, -20.0f);
        setParam(state, NStrip::params::gateRange, 30.0f);
        setParam(state, NStrip::params::gateRelease, 40.0f);

        setParam(state, NStrip::params::gateExpRatio, 0.0f); // 2:1
        const double gExp2 = measureGainDb(dsp, state, sr, 1000.0, 0.03); // ~-30.5 dBFS (~10.5 dB below thresh)
        setParam(state, NStrip::params::gateExpRatio, 1.0f); // 4:1
        const double gExp4 = measureGainDb(dsp, state, sr, 1000.0, 0.03);
        check("Expander 4:1 vs 2:1 Slope", gExp4 < gExp2 - 8.0,
              "2:1=" + std::to_string(gExp2).substr(0, 6) + " dB, 4:1=" + std::to_string(gExp4).substr(0, 6) + " dB");

        // Gate Lookahead PDC + DELTA nulling when gate is open
        setParam(state, NStrip::params::gateThresh, -60.0f);
        setParam(state, NStrip::params::gateLookahead, 2.0f); // 2 ms = 96 samples @ 48 kHz
        setParam(state, NStrip::params::delta, 1.0f);
        const double lookDelta = measureGainDb(dsp, state, sr, 1000.0, 0.25);
        const int lookLat = dsp.getLatencySamples();
        check("Gate Lookahead PDC & DELTA Null", lookLat == 96 && lookDelta < -35.0,
              "Latency=" + std::to_string(lookLat) + " smp, Delta=" + std::to_string(lookDelta).substr(0, 6) + " dB");

        // SC Listen safety limiting & finite output
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NStrip::params::scListen, 1.0f);
        setParam(state, NStrip::params::compScHpf, 200.0f);
        juce::dsp::ProcessSpec spec { sr, 512, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, 512);
        for (int i = 0; i < 512; ++i)
        {
            const float x = 4.0f * std::sin(0.2f * static_cast<float>(i)); // hot +12 dBFS key
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
        }
        dsp.process(buf, nullptr, state);
        bool allFinite = true;
        float maxPeak = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
            {
                const float y = buf.getSample(ch, i);
                if (!std::isfinite(y)) allFinite = false;
                maxPeak = std::max(maxPeak, std::abs(y));
            }
        check("SC Listen Audition & Safety Limit", allFinite && maxPeak > 0.2f && maxPeak <= 0.96f,
              "Peak=" + std::to_string(maxPeak).substr(0, 5) + ", Finite=" + (allFinite ? "yes" : "NO"));
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

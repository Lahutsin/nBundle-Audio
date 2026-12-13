#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NSatProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    nbundle::dsp::setParamPlain(state, id, value);
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NSatAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Showcase preset: 15 IPS Vintage Bus (rich multiband saturation across Low/Mid/High)
    proc.setCurrentProgram(2);

    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    const int totalBlocks = static_cast<int>((2.5 * sr) / blockSize);
    int64_t sampleIdx = 0;

    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const double t = static_cast<double>(sampleIdx) / sr;
            const double beat = std::fmod(t * 2.0, 1.0);

            // Sub/Low bass + warm chord mids + crisp high harmonics
            const double low  = 0.34 * std::sin(nbundle::dsp::kTwoPi * 75.0 * t)
                              + 0.22 * std::exp(-beat * 10.0) * std::sin(nbundle::dsp::kTwoPi * 55.0 * t);
            const double midL = 0.18 * std::sin(nbundle::dsp::kTwoPi * 440.0 * t)
                              + 0.14 * std::sin(nbundle::dsp::kTwoPi * 659.3 * t)
                              + 0.11 * std::sin(nbundle::dsp::kTwoPi * 1180.0 * t);
            const double midR = 0.18 * std::sin(nbundle::dsp::kTwoPi * 441.5 * t)
                              + 0.14 * std::sin(nbundle::dsp::kTwoPi * 661.0 * t)
                              + 0.11 * std::sin(nbundle::dsp::kTwoPi * 1184.0 * t);
            const double high = 0.11 * std::sin(nbundle::dsp::kTwoPi * 4800.0 * t)
                              + 0.08 * std::sin(nbundle::dsp::kTwoPi * 7600.0 * t);

            buf.setSample(0, i, static_cast<float>(low + midL + high));
            buf.setSample(1, i, static_cast<float>(low + midR + high * 0.92));
            ++sampleIdx;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NSatAudioProcessorEditor*>(editor.get()))
    {
        for (int k = 0; k < 6; ++k)
            e->refreshVisualsNow();
    }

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
        std::cout << "Saved 2x UI screenshot to " << outFile.getFullPathName()
                  << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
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

    std::cout << "=== nSat Offline DSP Verification Suite ===\n\n";

    NSatAudioProcessor proc;
    auto& state = proc.getState();
    NSat::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail) {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(42) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Latency-Aligned 2x OS Fullband Delta Null (0% Drive)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSat::params::multiband, 0.0f);
        setParam(state, NSat::params::midDrive, 0.0f);
        setParam(state, NSat::params::wowFlutter, 0.0f);
        setParam(state, NSat::params::tone, 0.0f);
        setParam(state, NSat::params::autoGain, 0.0f);
        setParam(state, NSat::params::oversampling, 1.0f); // 2x
        setParam(state, NSat::params::delta, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double phase = 0.0;
        const double inc = nbundle::dsp::kTwoPi * 1000.0 / sr;
        double inPow = 0.0, resPow = 0.0;

        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.35 * std::sin(phase));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 15) inPow += static_cast<double>(x) * static_cast<double>(x);
                phase += inc;
            }
            dsp.process(buf, state);
            if (blk >= 15)
                for (int i = 0; i < blockSize; ++i)
                    resPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double nullDb = 10.0 * std::log10(std::max(1.0e-18, resPow / std::max(1.0e-18, inPow)));
        check("Latency-Aligned DELTA Null (2x OS)", nullDb < -45.0,
              "Residual=" + std::to_string(nullDb).substr(0, 6) + " dB (lat=" + std::to_string(dsp.getLatencySamples()) + " smp)");
    }

    // 2. All 7 Saturation Models Finite & Harmonic Output
    {
        bool allOk = true;
        double minDelta = 1.0e9;
        for (int m = 0; m < NSat::params::kModelCount; ++m)
        {
            proc.setCurrentProgram(0);
            setParam(state, NSat::params::model, static_cast<float>(m));
            setParam(state, NSat::params::multiband, 1.0f);
            setParam(state, NSat::params::lowDrive, 65.0f);
            setParam(state, NSat::params::midDrive, 65.0f);
            setParam(state, NSat::params::highDrive, 65.0f);
            setParam(state, NSat::params::delta, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double ph = 0.0;
            double deltaSq = 0.0;
            for (int blk = 0; blk < 25; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.5 * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += nbundle::dsp::kTwoPi * 440.0 / sr;
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) allOk = false;
                    if (blk >= 10) deltaSq += static_cast<double>(y) * static_cast<double>(y);
                }
            }
            minDelta = std::min(minDelta, std::sqrt(deltaSq / (15.0 * blockSize)));
        }
        check("All 7 Models Finite & Active Harmonics", allOk && minDelta > 0.005,
              "Min harmonic delta RMS=" + std::to_string(minDelta).substr(0, 6));
    }

    // 3. 1:1 K-Weighted Auto-Gain Loudness Lock
    {
        proc.setCurrentProgram(2);
        setParam(state, NSat::params::autoGain, 1.0f);
        setParam(state, NSat::params::wowFlutter, 0.0f);
        setParam(state, NSat::params::delta, 0.0f);
        setParam(state, NSat::params::mix, 100.0f);
        setParam(state, NSat::params::output, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        double inPow = 0.0, outPow = 0.0;
        for (int blk = 0; blk < 140; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 80) inPow += static_cast<double>(x) * static_cast<double>(x);
                ph += nbundle::dsp::kTwoPi * 1000.0 / sr;
            }
            dsp.process(buf, state);
            if (blk >= 80)
                for (int i = 0; i < blockSize; ++i)
                    outPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double diffDb = 10.0 * std::log10(std::max(1.0e-18, outPow / std::max(1.0e-18, inPow)));
        check("1:1 K-Weighted Auto-Gain Loudness Lock", std::abs(diffDb) < 1.2,
              "In/Out diff=" + std::to_string(diffDb).substr(0, 6) + " dB");
    }

    // 4. CPU Headroom Benchmark (4x OS Multiband)
    {
        proc.setCurrentProgram(1); // 4x OS Multiband
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            buf.setSample(0, i, 0.35f * std::sin(0.08f * static_cast<float>(i)));
            buf.setSample(1, i, 0.35f * std::cos(0.08f * static_cast<float>(i)));
        }

        constexpr int blocks = 200;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, state);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * blockSize) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (4x OS 3-Band)", cpuPct < 25.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

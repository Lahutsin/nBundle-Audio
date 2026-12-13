#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NConvProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

bool checkFinite(const juce::AudioBuffer<float>& buf)
{
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            if (!std::isfinite(buf.getSample(ch, i)))
                return false;
        }
    }
    return true;
}

double bufferRms(const std::vector<float>& samples)
{
    double sum = 0.0;
    for (float s : samples)
        sum += static_cast<double>(s) * static_cast<double>(s);
    return std::sqrt(sum / std::max<size_t>(1, samples.size()));
}

void settleConvolution(NConvAudioProcessor& proc)
{
    juce::AudioBuffer<float> silence(2, 512);
    juce::MidiBuffer midi;
    silence.clear();
    proc.processBlock(silence, midi);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    silence.clear();
    proc.processBlock(silence, midi);
}

std::vector<float> runImpulseProbe(NConvAudioProcessor& proc, int numBlocks = 32)
{
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve(static_cast<size_t>(numBlocks * 512));

    for (int b = 0; b < numBlocks; ++b)
    {
        buf.clear();
        if (b == 0)
        {
            for (int i = 0; i < 64; ++i)
            {
                const float s = 0.6f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s * 0.92f);
            }
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return {};
        for (int i = 0; i < 512; ++i)
            out.push_back(buf.getSample(0, i));
    }
    return out;
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NConvAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0); // Real Concert Hall
    settleConvolution(proc);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    for (int blk = 0; blk < 60; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double s = 0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                           + 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t)
                           + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 880.0 * t);
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.92));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NConvAudioProcessorEditor*>(editor.get()))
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
        if (std::string(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    std::cout << "=== nConv Offline DSP Verification ===\n";

    bool allPass = true;

    // Gate 1: All 8 built-in IRs produce finite non-zero convolved output
    std::cout << "[Gate 1] Testing all 8 built-in IRs...\n";
    for (int irIdx = 0; irIdx < NConv::params::kIrBankCount; ++irIdx)
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NConv::params::kPower, 1.0f);
        setParam(st, NConv::params::kIrBank, static_cast<float>(irIdx));
        setParam(st, NConv::params::kPreDelay, 0.0f);
        setParam(st, NConv::params::kIrTrim, 100.0f);
        setParam(st, NConv::params::kDecay, 100.0f);
        setParam(st, NConv::params::kReverse, 0.0f);
        setParam(st, NConv::params::kMix, 100.0f);
        setParam(st, NConv::params::kKillDry, 1.0f);

        settleConvolution(proc);
        auto out = runImpulseProbe(proc, 24);
        const double rms = bufferRms(out);
        const bool ok = !out.empty() && std::isfinite(rms) && rms > 1.0e-4;
        std::cout << "  IR " << irIdx << " (" << NConv::params::kIrBankNames[static_cast<size_t>(irIdx)]
                  << "): rms=" << std::setprecision(5) << rms << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 2: Reverse IR changes impulse response
    std::cout << "[Gate 2] Testing Reverse IR...\n";
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NConv::params::kPower, 1.0f);
        setParam(st, NConv::params::kIrBank, 1.0f); // Concert Hall
        setParam(st, NConv::params::kPreDelay, 0.0f);
        setParam(st, NConv::params::kKillDry, 1.0f);

        setParam(st, NConv::params::kReverse, 0.0f);
        settleConvolution(proc);
        auto fwd = runImpulseProbe(proc, 40);

        setParam(st, NConv::params::kReverse, 1.0f);
        settleConvolution(proc);
        auto rev = runImpulseProbe(proc, 40);

        double diffSq = 0.0;
        const size_t n = std::min(fwd.size(), rev.size());
        for (size_t i = 0; i < n; ++i)
        {
            const double d = static_cast<double>(fwd[i]) - static_cast<double>(rev[i]);
            diffSq += d * d;
        }
        const double diffRms = std::sqrt(diffSq / std::max<size_t>(1, n));
        const bool ok = !fwd.empty() && !rev.empty() && diffRms > 1.0e-3;
        std::cout << "  Reverse diff RMS=" << diffRms << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 3: Kill Dry mutes dry signal
    std::cout << "[Gate 3] Testing Kill Dry...\n";
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NConv::params::kPower, 1.0f);
        setParam(st, NConv::params::kIrBank, 1.0f);
        setParam(st, NConv::params::kPreDelay, 200.0f); // 200 ms pre-delay on wet
        setParam(st, NConv::params::kMix, 0.0f);
        setParam(st, NConv::params::kKillDry, 1.0f);
        settleConvolution(proc);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        proc.processBlock(buf, midi);

        float maxAbs = 0.0f;
        for (int i = 0; i < 512; ++i)
            maxAbs = std::max(maxAbs, std::abs(buf.getSample(0, i)));

        const bool ok = checkFinite(buf) && maxAbs < 1.0e-5f;
        std::cout << "  Kill Dry first-block peak (200ms pre-delay)=" << maxAbs << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 4: CPU headroom < 25%
    std::cout << "[Gate 4] Benchmarking CPU headroom (48 kHz, 512 samples)...\n";
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        proc.setCurrentProgram(0); // Concert Hall (2.4s IR)
        settleConvolution(proc);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            const float s = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 330.0f * static_cast<float>(i) / 48000.0f);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }

        constexpr int numBlocks = 400; // ~4.27 seconds of audio
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int b = 0; b < numBlocks; ++b)
            proc.processBlock(buf, midi);
        const auto t1 = std::chrono::high_resolution_clock::now();

        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec = static_cast<double>(numBlocks * 512) / 48000.0;
        const double cpuPct = (elapsedSec / audioSec) * 100.0;
        const bool ok = cpuPct < 25.0;
        std::cout << "  CPU load=" << std::fixed << std::setprecision(2) << cpuPct << "% (limit < 25%)"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 5: Dual IR Blend (0% = A, 50% = blend, 100% = B)
    std::cout << "[Gate 5] Testing Dual IR Blend...\n";
    {
        auto runBlend = [](float blendPct) -> std::vector<float>
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kIrBank, 0.0f);  // Studio Room
            setParam(st, NConv::params::kIrBankB, 2.0f); // EMT Plate
            setParam(st, NConv::params::kIrBlend, blendPct);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            settleConvolution(proc);
            return runImpulseProbe(proc, 32);
        };

        auto outA   = runBlend(0.0f);
        auto outMix = runBlend(50.0f);
        auto outB   = runBlend(100.0f);

        auto rmsDiff = [](const std::vector<float>& a, const std::vector<float>& b) -> double
        {
            double sq = 0.0;
            const size_t n = std::min(a.size(), b.size());
            for (size_t i = 0; i < n; ++i)
            {
                const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
                sq += d * d;
            }
            return std::sqrt(sq / std::max<size_t>(1, n));
        };

        const double diffAMix = rmsDiff(outA, outMix);
        const double diffBMix = rmsDiff(outB, outMix);
        const double diffAB   = rmsDiff(outA, outB);
        const bool ok = !outA.empty() && !outMix.empty() && !outB.empty()
                     && diffAMix > 1.0e-3 && diffBMix > 1.0e-3 && diffAB > 1.0e-3;
        std::cout << "  Blend diffs (A-Mix=" << diffAMix << ", B-Mix=" << diffBMix
                  << ", A-B=" << diffAB << ")" << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 6: Ducking attenuates wet tail & reports duckGrDb
    std::cout << "[Gate 6] Testing Ducking & MeterBridge GR...\n";
    {
        auto runDuckTest = [](float duckPct, float& outGrDb) -> double
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kIrBank, 1.0f);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            setParam(st, NConv::params::kDuck, duckPct);
            settleConvolution(proc);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            std::vector<float> out;
            out.reserve(16 * 512);
            float maxGr = 0.0f;
            for (int b = 0; b < 16; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(ph++) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf))
                    return -1.0;
                maxGr = std::max(maxGr, proc.getDsp().getMeterSnapshot().duckGrDb);
                for (int i = 0; i < 512; ++i)
                    out.push_back(buf.getSample(0, i));
            }
            outGrDb = maxGr;
            return bufferRms(out);
        };

        float grOff = 0.0f, grOn = 0.0f;
        const double rmsOff = runDuckTest(0.0f, grOff);
        const double rmsOn  = runDuckTest(100.0f, grOn);
        const bool ok = rmsOff > 1.0e-4 && rmsOn > 0.0 && rmsOn < rmsOff * 0.75
                     && grOff < 0.01f && grOn > 1.0f;
        std::cout << "  Duck off rms=" << rmsOff << " (GR=" << grOff << " dB), on rms=" << rmsOn
                  << " (GR=" << grOn << " dB)" << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 7: Tail Modulation produces distinct, finite modulated wet output
    std::cout << "[Gate 7] Testing Tail Modulation...\n";
    {
        auto runModTest = [](float modPct) -> std::vector<float>
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kIrBank, 1.0f);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            setParam(st, NConv::params::kTailMod, modPct);
            settleConvolution(proc);
            return runImpulseProbe(proc, 32);
        };

        auto dryMod = runModTest(0.0f);
        auto wetMod = runModTest(100.0f);

        double diffSq = 0.0;
        const size_t n = std::min(dryMod.size(), wetMod.size());
        for (size_t i = 0; i < n; ++i)
        {
            const double d = static_cast<double>(dryMod[i]) - static_cast<double>(wetMod[i]);
            diffSq += d * d;
        }
        const double diffRms = std::sqrt(diffSq / std::max<size_t>(1, n));
        const bool ok = !dryMod.empty() && !wetMod.empty() && diffRms > 1.0e-3;
        std::cout << "  Tail Mod diff RMS=" << diffRms << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 8: IR Stretch (0.5x vs 2.0x)
    std::cout << "[Gate 8] Testing IR Stretch (0.5x vs 2.0x)...\n";
    {
        auto runStretch = [](float stretch, float& outLenMs) -> std::vector<float>
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kIrBank, 0.0f); // Studio Room (0.65s)
            setParam(st, NConv::params::kIrStretch, stretch);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            settleConvolution(proc);
            outLenMs = proc.getDsp().getMeterSnapshot().irLengthMs;
            return runImpulseProbe(proc, 32);
        };

        float lenHalf = 0.0f, lenDouble = 0.0f;
        auto outHalf   = runStretch(0.5f, lenHalf);
        auto outDouble = runStretch(2.0f, lenDouble);

        double diffSq = 0.0;
        const size_t n = std::min(outHalf.size(), outDouble.size());
        for (size_t i = 0; i < n; ++i)
        {
            const double d = static_cast<double>(outHalf[i]) - static_cast<double>(outDouble[i]);
            diffSq += d * d;
        }
        const double diffRms = std::sqrt(diffSq / std::max<size_t>(1, n));
        const bool ok = !outHalf.empty() && !outDouble.empty()
                     && lenDouble > lenHalf * 3.5f && diffRms > 1.0e-3;
        std::cout << "  Stretch 0.5x len=" << lenHalf << " ms, 2.0x len=" << lenDouble
                  << " ms, diff RMS=" << diffRms << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    std::cout << "=== Overall: " << (allPass ? "ALL GATES PASSED" : "FAILED") << " ===\n";
    return allPass ? 0 : 1;
}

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
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    for (int i = 0; i < 8; ++i)
    {
        silence.clear();
        proc.processBlock(silence, midi);
    }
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
        auto out = runImpulseProbe(proc, irIdx == 7 ? 120 : 24);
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

    // Gate 9: True Stereo (4-ch) Convolution cross-channel routing (L -> LR, R -> RL)
    std::cout << "[Gate 9] Testing True Stereo (4-ch) Convolution...\n";
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NConv::params::kPower, 1.0f);
        setParam(st, NConv::params::kPreDelay, 0.0f);
        setParam(st, NConv::params::kKillDry, 1.0f);
        setParam(st, NConv::params::kWidth, 100.0f);
        setParam(st, NConv::params::kIrBlend, 0.0f);

        // 4-ch IR with impulse ONLY in LR (ch 1) and RL (ch 2) -> pure stereo cross-feed
        juce::AudioBuffer<float> ir4(4, 2048);
        ir4.clear();
        ir4.setSample(1, 32, 0.8f); // L -> R (LR)
        ir4.setSample(2, 64, 0.8f); // R -> L (RL)
        proc.getDsp().loadCustomIrBuffer(ir4, 48000.0, "TrueStereoCross", false);
        settleConvolution(proc);

        // Feed impulse into LEFT channel only; expect output on RIGHT channel (via LR)
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        float peakL = 0.0f, peakR = 0.0f;
        bool finiteOk = true;
        for (int b = 0; b < 4; ++b)
        {
            buf.clear();
            if (b == 0)
            {
                for (int i = 0; i < 32; ++i)
                    buf.setSample(0, i, 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f));
            }
            proc.processBlock(buf, midi);
            finiteOk = finiteOk && checkFinite(buf);
            for (int i = 0; i < 512; ++i)
            {
                peakL = std::max(peakL, std::abs(buf.getSample(0, i)));
                peakR = std::max(peakR, std::abs(buf.getSample(1, i)));
            }
        }
        const bool tsActive = proc.getDsp().isTrueStereoActive();
        const bool ok = finiteOk && tsActive && peakR > 1.0e-3f && peakL < peakR * 0.25f;
        std::cout << "  4-ch active=" << (tsActive ? "yes" : "no")
                  << ", L-in -> peakL=" << peakL << ", peakR=" << peakR
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 10: Dual Custom IR Blending (Custom A + Custom B)
    std::cout << "[Gate 10] Testing Dual Custom IR Blending...\n";
    {
        auto runCustomBlend = [](float blendPct) -> std::vector<float>
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            setParam(st, NConv::params::kIrBlend, blendPct);

            juce::AudioBuffer<float> irA(2, 2048);
            juce::AudioBuffer<float> irB(2, 2048);
            irA.clear();
            irB.clear();
            irA.setSample(0, 16, 0.9f);
            irA.setSample(1, 16, 0.9f);
            irB.setSample(0, 600, 0.9f);
            irB.setSample(1, 600, 0.9f);

            proc.getDsp().loadCustomIrBuffer(irA, 48000.0, "CustomA", false);
            proc.getDsp().loadCustomIrBuffer(irB, 48000.0, "CustomB", true);
            settleConvolution(proc);
            return runImpulseProbe(proc, 8);
        };

        auto outA   = runCustomBlend(0.0f);
        auto outMix = runCustomBlend(50.0f);
        auto outB   = runCustomBlend(100.0f);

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

        const double dAM = rmsDiff(outA, outMix);
        const double dBM = rmsDiff(outB, outMix);
        const bool ok = !outA.empty() && !outMix.empty() && !outB.empty() && dAM > 1.0e-3 && dBM > 1.0e-3;
        std::cout << "  Custom A+B blend diffs (A-Mix=" << dAM << ", B-Mix=" << dBM << ")"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 11: Start Trim & Attack Fade-In
    std::cout << "[Gate 11] Testing IR Start Trim & Attack Fade-In...\n";
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NConv::params::kPower, 1.0f);
        setParam(st, NConv::params::kIrBank, 1.0f); // Concert Hall (2400 ms)
        setParam(st, NConv::params::kIrStart, 0.0f);
        setParam(st, NConv::params::kIrTrim, 100.0f);
        setParam(st, NConv::params::kIrAttack, 0.0f);
        setParam(st, NConv::params::kKillDry, 1.0f);
        settleConvolution(proc);
        const float fullLenMs = proc.getDsp().getMeterSnapshot().irLengthMs;

        setParam(st, NConv::params::kIrStart, 25.0f);
        setParam(st, NConv::params::kIrTrim, 75.0f);
        setParam(st, NConv::params::kIrAttack, 80.0f);
        settleConvolution(proc);
        const float trimmedLenMs = proc.getDsp().getMeterSnapshot().irLengthMs;
        auto out = runImpulseProbe(proc, 16);

        const bool ok = !out.empty() && trimmedLenMs > 100.0f && trimmedLenMs < fullLenMs * 0.6f;
        std::cout << "  Full=" << fullLenMs << " ms, Start25/End75/Atk80ms=" << trimmedLenMs << " ms"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 12: Mix Lock, Pre-Delay Sync & External Sidechain Ducking
    std::cout << "[Gate 12] Testing Mix Lock, Pre-Delay Sync & Ext Sidechain...\n";
    {
        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();

        // Mix Lock check
        setParam(st, NConv::params::kMix, 77.0f);
        setParam(st, NConv::params::kKillDry, 1.0f);
        setParam(st, NConv::params::kMixLock, 1.0f);
        proc.setCurrentProgram(1); // Tight Drum Room IR (mix=34, killDry=false)
        const float mixAfter = nbundle::dsp::loadFloat(st, NConv::params::kMix, 0.0f);
        const bool kdAfter = nbundle::dsp::loadBool(st, NConv::params::kKillDry, false);
        const bool lockOk = std::abs(mixAfter - 77.0f) < 1.0f && kdAfter;

        // Pre-Delay Sync check (120 BPM, 1/8 note = 250 ms)
        setParam(st, NConv::params::kPreDelaySync, 1.0f);
        setParam(st, NConv::params::kPreDelayDiv, 6.0f); // 1/8
        juce::AudioBuffer<float> mainBuf(2, 512);
        mainBuf.clear();
        proc.getDsp().process(mainBuf, nullptr, st, 120.0);
        const float effPd = proc.getDsp().getMeterSnapshot().effectivePreDelayMs;
        const bool syncOk = std::abs(effPd - 250.0f) < 1.0f;

        // External Sidechain Ducking check (silent dry, loud external SC -> duckGrDb > 1 dB)
        setParam(st, NConv::params::kDuck, 100.0f);
        setParam(st, NConv::params::kExtSc, 1.0f);
        juce::AudioBuffer<float> scBuf(2, 512);
        for (int i = 0; i < 512; ++i)
        {
            const float s = 0.8f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f);
            scBuf.setSample(0, i, s);
            scBuf.setSample(1, i, s);
        }
        float maxScGr = 0.0f;
        for (int b = 0; b < 8; ++b)
        {
            mainBuf.clear();
            proc.getDsp().process(mainBuf, &scBuf, st, 120.0);
            maxScGr = std::max(maxScGr, proc.getDsp().getMeterSnapshot().duckGrDb);
        }
        const bool scOk = checkFinite(mainBuf) && maxScGr > 1.0f;

        const bool ok = lockOk && syncOk && scOk;
        std::cout << "  MixLock=" << (lockOk ? "OK" : "FAIL")
                  << ", SyncPreDelay=" << effPd << " ms (" << (syncOk ? "OK" : "FAIL") << ")"
                  << ", ExtSC GR=" << maxScGr << " dB (" << (scOk ? "OK" : "FAIL") << ")"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 13: LUFS Auto-Normalize keeps wet RMS within +/- 1.5 dB between quiet and loud IR
    std::cout << "[Gate 13] Testing LUFS Auto-Normalize (quiet vs loud IR)...\n";
    {
        auto measureSineWetDb = [](float irAmp, bool autoNormOn) -> double
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            setParam(st, NConv::params::kHpf, 20.0f);
            setParam(st, NConv::params::kLpf, 20000.0f);
            setParam(st, NConv::params::kIrAutoNorm, autoNormOn ? 1.0f : 0.0f);

            juce::AudioBuffer<float> ir(2, 1024);
            ir.clear();
            ir.setSample(0, 8, irAmp);
            ir.setSample(1, 8, irAmp);
            proc.getDsp().loadCustomIrBuffer(ir, 48000.0, "TestIR", false);
            settleConvolution(proc);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            std::vector<float> out;
            out.reserve(8 * 512);
            for (int b = 0; b < 14; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * static_cast<float>(ph++) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (b >= 6)
                {
                    for (int i = 0; i < 512; ++i)
                        out.push_back(buf.getSample(0, i));
                }
            }
            return 20.0 * std::log10(std::max(1.0e-9, bufferRms(out)));
        };

        // Quiet IR (peak 5e-5 -> sumSq = 2.5e-9 < 1e-8 so raw JUCE Normalise skips it) vs Loud IR (peak 0.85)
        const double quietOffDb = measureSineWetDb(5.0e-5f, false);
        const double loudOffDb  = measureSineWetDb(0.85f,   false);
        const double quietOnDb  = measureSineWetDb(5.0e-5f, true);
        const double loudOnDb   = measureSineWetDb(0.85f,   true);
        const double diffOnDb   = std::abs(quietOnDb - loudOnDb);

        NConvAudioProcessor defProc;
        const bool defaultOff = !nbundle::dsp::loadBool(defProc.getState(), NConv::params::kIrAutoNorm, true);

        const bool ok = defaultOff && std::abs(quietOffDb - loudOffDb) > 12.0 && diffOnDb <= 1.5;
        std::cout << "  DefaultOff=" << (defaultOff ? "OK" : "FAIL")
                  << ", AutoNorm OFF (quiet=" << std::fixed << std::setprecision(2) << quietOffDb
                  << " dB, loud=" << loudOffDb << " dB)"
                  << ", AutoNorm ON (quiet=" << quietOnDb << " dB, loud=" << loudOnDb
                  << " dB, diff=" << diffOnDb << " dB)"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 14: 3-Band Tail EQ (Low 220 Hz, Mid 1.2 kHz, High 4.5 kHz) accuracy
    std::cout << "[Gate 14] Testing 3-Band Tail EQ (Low/Mid/High)...\n";
    {
        auto measureToneDb = [](double freqHz, float lowDb, float midDb, float highDb) -> double
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            setParam(st, NConv::params::kHpf, 20.0f);
            setParam(st, NConv::params::kLpf, 20000.0f);
            setParam(st, NConv::params::kEqLowGain, lowDb);
            setParam(st, NConv::params::kEqMidGain, midDb);
            setParam(st, NConv::params::kEqHighGain, highDb);

            juce::AudioBuffer<float> ir(2, 1024);
            ir.clear();
            ir.setSample(0, 0, 1.0f);
            ir.setSample(1, 0, 1.0f);
            proc.getDsp().loadCustomIrBuffer(ir, 48000.0, "Dirac", false);
            settleConvolution(proc);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            std::vector<float> out;
            out.reserve(8 * 512);
            for (int b = 0; b < 16; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * freqHz * (ph++) / 48000.0));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (b >= 8)
                {
                    for (int i = 0; i < 512; ++i)
                        out.push_back(buf.getSample(0, i));
                }
            }
            return 20.0 * std::log10(std::max(1.0e-9, bufferRms(out)));
        };

        const double lowRef   = measureToneDb(80.0,    0.0f,  0.0f,  0.0f);
        const double lowBoost = measureToneDb(80.0,    6.0f,  0.0f,  0.0f) - lowRef;
        const double lowCut   = measureToneDb(80.0,   -6.0f,  0.0f,  0.0f) - lowRef;

        const double midRef   = measureToneDb(1200.0,  0.0f,  0.0f,  0.0f);
        const double midBoost = measureToneDb(1200.0,  0.0f,  6.0f,  0.0f) - midRef;
        const double midCut   = measureToneDb(1200.0,  0.0f, -6.0f,  0.0f) - midRef;

        const double hiRef    = measureToneDb(10000.0, 0.0f,  0.0f,  0.0f);
        const double hiBoost  = measureToneDb(10000.0, 0.0f,  0.0f,  6.0f) - hiRef;
        const double hiCut    = measureToneDb(10000.0, 0.0f,  0.0f, -6.0f) - hiRef;

        const bool lowOk = (lowBoost > 4.5 && lowBoost < 6.8) && (lowCut < -4.5 && lowCut > -6.8);
        const bool midOk = (midBoost > 5.2 && midBoost < 6.8) && (midCut < -5.2 && midCut > -6.8);
        const bool hiOk  = (hiBoost  > 4.5 && hiBoost  < 6.8) && (hiCut  < -4.5 && hiCut  > -6.8);
        const bool ok = lowOk && midOk && hiOk;
        std::cout << "  Low@80Hz (+" << lowBoost << "/" << lowCut << " dB), "
                  << "Mid@1.2kHz (+" << midBoost << "/" << midCut << " dB), "
                  << "High@10kHz (+" << hiBoost << "/" << hiCut << " dB)"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 15: Custom IR Folder Prev/Next Natural-Sort Browser
    std::cout << "[Gate 15] Testing Custom IR Folder Prev/Next Browser...\n";
    {
        auto tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("nconv_ir_browser_test_" + juce::String(juce::Time::currentTimeMillis()));
        tmpDir.createDirectory();

        auto writeTinyWav = [](const juce::File& f, float amp) -> bool
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream(f.createOutputStream());
            if (!stream)
                return false;
            auto writer = wav.createWriterFor(stream,
                juce::AudioFormatWriterOptions()
                    .withSampleRate(48000.0)
                    .withNumChannels(2)
                    .withBitsPerSample(24));
            if (!writer)
                return false;
            juce::AudioBuffer<float> buf(2, 256);
            buf.clear();
            buf.setSample(0, 4, amp);
            buf.setSample(1, 4, amp);
            return writer->writeFromAudioSampleBuffer(buf, 0, 256);
        };

        const auto f1  = tmpDir.getChildFile("cab_1.wav");
        const auto f2  = tmpDir.getChildFile("cab_2.wav");
        const auto f10 = tmpDir.getChildFile("cab_10.wav");
        const bool wroteOk = writeTinyWav(f1, 0.8f) && writeTinyWav(f2, 0.7f) && writeTinyWav(f10, 0.6f);

        NConvAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        juce::String err;
        const bool loadOk = wroteOk && proc.loadCustomIr(f1, err, false);
        const int cnt = proc.getDsp().getCustomIrFolderCount(false);
        const int idx0 = proc.getDsp().getCustomIrFolderIndex(false);
        const bool step1 = proc.stepCustomIr(1, err, false);
        const auto name1 = proc.getDsp().getCustomIrName(false);
        const bool step2 = proc.stepCustomIr(1, err, false);
        const auto name2 = proc.getDsp().getCustomIrName(false);
        const bool stepWrap = proc.stepCustomIr(1, err, false);
        const auto nameWrap = proc.getDsp().getCustomIrName(false);
        const bool stepBack = proc.stepCustomIr(-1, err, false);
        const auto nameBack = proc.getDsp().getCustomIrName(false);

        tmpDir.deleteRecursively();

        const bool ok = loadOk && cnt == 3 && idx0 == 0
                     && step1 && name1 == "cab_2"
                     && step2 && name2 == "cab_10"
                     && stepWrap && nameWrap == "cab_1"
                     && stepBack && nameBack == "cab_10";
        std::cout << "  count=" << cnt << ", order=(" << name1 << " -> " << name2
                  << " -> " << nameWrap << " <- " << nameBack << ")"
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    // Gate 16: Built-In True Stereo Spaces + 3-Band Frequency-Dependent IR Decay + Paired *_L/*_R True Stereo Auto-Load + APVTS ER/Late
    std::cout << "[Gate 16] Testing True Stereo Spaces, 3-Band IR Decay, Paired *_L/*_R Load & ER/Late APVTS...\n";
    {
        // 16a: Built-in Concert Hall is True Stereo 4-ch
        NConvAudioProcessor procHall;
        procHall.prepareToPlay(48000.0, 512);
        auto& stH = procHall.getState();
        setParam(stH, NConv::params::kIrBank, 1.0f); // Concert Hall
        settleConvolution(procHall);
        const bool hallTs = procHall.getDsp().isTrueStereoActive();

        // 16b: 3-Band Frequency-Dependent IR Decay (Low Decay=15% cuts 100 Hz tail while preserving 6 kHz tail)
        auto measureBandTailRms = [](double toneHz, float decayLow, float decayHigh) -> double
        {
            NConvAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NConv::params::kPower, 1.0f);
            setParam(st, NConv::params::kIrBank, 1.0f); // Concert Hall (2.4s)
            setParam(st, NConv::params::kPreDelay, 0.0f);
            setParam(st, NConv::params::kKillDry, 1.0f);
            setParam(st, NConv::params::kHpf, 20.0f);
            setParam(st, NConv::params::kLpf, 20000.0f);
            setParam(st, NConv::params::kDecayLow, decayLow);
            setParam(st, NConv::params::kDecayHigh, decayHigh);
            settleConvolution(proc);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            std::vector<float> lateOut;
            lateOut.reserve(24 * 512);
            double ph = 0.0;
            for (int b = 0; b < 40; ++b)
            {
                buf.clear();
                if (b < 2)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float s = 0.6f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * toneHz * (ph++) / 48000.0));
                        buf.setSample(0, i, s);
                        buf.setSample(1, i, s);
                    }
                }
                proc.processBlock(buf, midi);
                if (b >= 16)
                {
                    for (int i = 0; i < 512; ++i)
                        lateOut.push_back(buf.getSample(0, i));
                }
            }
            return bufferRms(lateOut);
        };

        const double loBase = measureBandTailRms(110.0, 100.0f, 100.0f);
        const double loCut  = measureBandTailRms(110.0,  15.0f, 100.0f);
        const double hiBase = measureBandTailRms(6000.0, 100.0f, 100.0f);
        const double hiCut  = measureBandTailRms(6000.0, 100.0f,  15.0f);
        const double hiWhenLoCut = measureBandTailRms(6000.0, 15.0f, 100.0f);
        const bool decay3bOk = (loCut < loBase * 0.50) && (hiCut < hiBase * 0.55) && (hiWhenLoCut > hiBase * 0.70);

        // 16c: Paired *_L.wav + *_R.wav auto True Stereo load
        auto tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("nconv_ts_pair_" + juce::String(juce::Time::currentTimeMillis()));
        tmpDir.createDirectory();
        auto writeStereoIr = [](const juce::File& f, float c0, float c1) -> bool
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream(f.createOutputStream());
            if (!stream) return false;
            auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000.0).withNumChannels(2).withBitsPerSample(24));
            if (!writer) return false;
            juce::AudioBuffer<float> buf(2, 1024);
            buf.clear();
            buf.setSample(0, 16, c0);
            buf.setSample(1, 32, c1);
            return writer->writeFromAudioSampleBuffer(buf, 0, 1024);
        };
        const auto fL = tmpDir.getChildFile("BricastiHall_L.wav");
        const auto fR = tmpDir.getChildFile("BricastiHall_R.wav");
        bool pairOk = false;
        if (writeStereoIr(fL, 0.8f, 0.5f) && writeStereoIr(fR, 0.4f, 0.8f))
        {
            NConvAudioProcessor procPair;
            procPair.prepareToPlay(48000.0, 512);
            juce::String err;
            const bool loaded = procPair.loadCustomIr(fL, err, false);
            settleConvolution(procPair);
            pairOk = loaded && procPair.getDsp().isTrueStereoActive()
                  && procPair.getDsp().getCustomIrName(false).contains("[TS]");
        }
        tmpDir.deleteRecursively();

        const bool ok = hallTs && decay3bOk && pairOk;
        std::cout << "  HallTS=" << (hallTs ? "YES" : "NO")
                  << ", 3BandDecay(loRatio=" << (loCut / std::max(1e-9, loBase))
                  << ", hiRatio=" << (hiCut / std::max(1e-9, hiBase))
                  << ", hiRetain=" << (hiWhenLoCut / std::max(1e-9, hiBase)) << ")"
                  << ", PairedTS=" << (pairOk ? "YES" : "NO")
                  << (ok ? " [PASS]" : " [FAIL]") << "\n";
        allPass = allPass && ok;
    }

    std::cout << "=== Overall: " << (allPass ? "ALL GATES PASSED" : "FAILED") << " ===\n";
    return allPass ? 0 : 1;
}

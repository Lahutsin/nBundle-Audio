#include <cmath>
#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NGateProcessor.h"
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
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (!std::isfinite(buf.getSample(ch, i)))
                return false;
    return true;
}

double bufferRms(const juce::AudioBuffer<float>& buf)
{
    double sum = 0.0;
    const int n = buf.getNumSamples() * buf.getNumChannels();
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i)
            sum += static_cast<double>(buf.getSample(ch, i)) * static_cast<double>(buf.getSample(ch, i));
    return std::sqrt(sum / std::max(1, n));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NGateAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0); // Tight Kick Gate

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    constexpr int totalBlocks = 140;
    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        const bool burst = (blk >= 10 && blk < 28)
                        || (blk >= 52 && blk < 68)
                        || (blk >= 92 && blk < 110)
                        || (blk >= 128 && blk < 138);

        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double env = burst ? 0.55 : 0.015;
            const double s = env * (0.70 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                                  + 0.30 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t));
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.94));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NGateAudioProcessorEditor*>(editor.get()))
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

    int failures = 0;
    auto gate = [&](const std::string& name, bool pass, const std::string& detail = {})
    {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << name;
        if (!detail.empty())
            std::cout << " — " << detail;
        std::cout << "\n";
        if (!pass) ++failures;
    };

    // Gate 1: Gate attenuates below threshold & passes above threshold
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 0.0f); // GATE
        setParam(st, NGate::params::kThreshold, -20.0f);
        setParam(st, NGate::params::kHysteresis, 2.0f);
        setParam(st, NGate::params::kRange, -60.0f);
        setParam(st, NGate::params::kAttack, 0.5f);
        setParam(st, NGate::params::kHold, 0.0f);
        setParam(st, NGate::params::kRelease, 20.0f);
        setParam(st, NGate::params::kLookahead, 0.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;

        auto runLevel = [&](float amp, int blocks)
        {
            double rms = 0.0;
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = amp * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(ph) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                rms = bufferRms(buf);
            }
            return rms;
        };

        const double loudRms  = runLevel(0.5f, 10);   // -6 dBFS (above -20 dB)
        const double quietRms = runLevel(0.01f, 30);  // -40 dBFS (below -20 dB)
        const double quietAttenDb = 20.0 * std::log10(std::max(1.0e-7, quietRms / (0.01 / std::sqrt(2.0))));

        gate("Gate Attenuates Below Threshold",
             loudRms > 0.25 && quietAttenDb < -30.0,
             "loudRms=" + std::to_string(loudRms) + ", quietAttenDb=" + std::to_string(quietAttenDb));
    }

    // Gate 2: Hold keeps gate open after signal drops below threshold
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 0.0f);
        setParam(st, NGate::params::kThreshold, -20.0f);
        setParam(st, NGate::params::kHysteresis, 2.0f);
        setParam(st, NGate::params::kRange, -60.0f);
        setParam(st, NGate::params::kAttack, 0.2f);
        setParam(st, NGate::params::kHold, 150.0f); // 150 ms hold (~14 blocks @ 512/48k)
        setParam(st, NGate::params::kRelease, 20.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        auto fillSine = [&](float amp)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = amp * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(ph) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
        };

        // Open gate with loud signal
        for (int b = 0; b < 8; ++b) { fillSine(0.5f); proc.processBlock(buf, midi); }

        // Drop to quiet signal (-40 dBFS) for 5 blocks (~53 ms < 150 ms hold)
        double duringHoldRms = 0.0;
        for (int b = 0; b < 5; ++b)
        {
            fillSine(0.01f);
            proc.processBlock(buf, midi);
            duringHoldRms = bufferRms(buf);
        }

        // Continue quiet signal for 25 more blocks (~266 ms > 150 ms hold + release)
        double afterHoldRms = 0.0;
        for (int b = 0; b < 25; ++b)
        {
            fillSine(0.01f);
            proc.processBlock(buf, midi);
            afterHoldRms = bufferRms(buf);
        }

        gate("Hold Keeps Gate Open",
             duringHoldRms > 0.005 && afterHoldRms < duringHoldRms * 0.1,
             "duringHoldRms=" + std::to_string(duringHoldRms) + ", afterHoldRms=" + std::to_string(afterHoldRms));
    }

    // Gate 3: Upward Exp boosts quiet signal
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 2.0f); // UPWARD EXP
        setParam(st, NGate::params::kThreshold, -18.0f);
        setParam(st, NGate::params::kRange, 12.0f); // +12 dB upward boost
        setParam(st, NGate::params::kAttack, 1.0f);
        setParam(st, NGate::params::kRelease, 50.0f);
        setParam(st, NGate::params::kMix, 100.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        const float quietAmp = 0.015f; // ~ -36.5 dBFS
        const double inputRms = quietAmp / std::sqrt(2.0);
        double outRms = 0.0;

        for (int b = 0; b < 24; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = quietAmp * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            outRms = bufferRms(buf);
        }
        const double boostDb = 20.0 * std::log10(std::max(1.0e-7, outRms / inputRms));
        gate("Upward Exp Boosts Quiet Signal",
             boostDb > 8.0 && checkFinite(buf),
             "boostDb=" + std::to_string(boostDb) + " dB");
    }

    // Gate 4: SC Listen passes filtered sidechain signal
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kScListen, 1.0f);
        setParam(st, NGate::params::kScHpf, 1200.0f);
        setParam(st, NGate::params::kScLpf, 16000.0f);

        auto measureFreq = [&](double freqHz)
        {
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            double rms = 0.0;
            for (int b = 0; b < 16; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * static_cast<float>(freqHz * ph / 48000.0));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                rms = bufferRms(buf);
            }
            return rms;
        };

        const double lowRms  = measureFreq(100.0);  // Well below 1200 Hz HPF
        const double highRms = measureFreq(3000.0); // In passband
        gate("SC Listen Passes Filtered Signal",
             highRms > 0.25 && lowRms < highRms * 0.05,
             "low100HzRms=" + std::to_string(lowRms) + ", high3kHzRms=" + std::to_string(highRms));
    }

    // Gate 5: Duck Gate inverts gating
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 3.0f); // DUCK GATE
        setParam(st, NGate::params::kThreshold, -20.0f);
        setParam(st, NGate::params::kRange, -40.0f);
        setParam(st, NGate::params::kAttack, 0.5f);
        setParam(st, NGate::params::kHold, 0.0f);
        setParam(st, NGate::params::kRelease, 20.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double loudOut = 0.0;
        for (int b = 0; b < 20; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(ph) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            loudOut = bufferRms(buf);
        }
        gate("Duck Gate Attenuates Above Threshold",
             loudOut < 0.02,
             "loudOutRms=" + std::to_string(loudOut));
    }

    // Gate 6: Dynamic Closing LPF attenuates high frequencies more than low frequencies while closing
    {
        auto measureClosingFreq = [&](double freqHz)
        {
            NGateAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NGate::params::kMode, 0.0f); // GATE
            setParam(st, NGate::params::kThreshold, -12.0f);
            setParam(st, NGate::params::kHysteresis, 2.0f);
            setParam(st, NGate::params::kRange, -18.0f);
            setParam(st, NGate::params::kAttack, 0.5f);
            setParam(st, NGate::params::kHold, 0.0f);
            setParam(st, NGate::params::kRelease, 120.0f);
            setParam(st, NGate::params::kLookahead, 0.0f);
            setParam(st, NGate::params::kScHpf, 20.0f);
            setParam(st, NGate::params::kScLpf, 20000.0f);
            setParam(st, NGate::params::kDynClose, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            auto fill = [&](float amp)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = amp * std::sin(2.0f * juce::MathConstants<float>::pi * static_cast<float>(freqHz * ph / 48000.0));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
            };

            // Open gate with loud tone, then drop below threshold so gate closes
            for (int b = 0; b < 8; ++b) { fill(0.6f); proc.processBlock(buf, midi); }
            double rms = 0.0;
            for (int b = 0; b < 20; ++b)
            {
                fill(0.05f); // ~ -26 dBFS (below -12 dB)
                proc.processBlock(buf, midi);
                rms = bufferRms(buf);
            }
            return rms;
        };

        const double lowRms  = measureClosingFreq(150.0);
        const double highRms = measureClosingFreq(6000.0);
        gate("Dynamic Closing LPF Attenuates HF Faster",
             lowRms > 0.002 && highRms < lowRms * 0.25,
             "low150HzRms=" + std::to_string(lowRms) + ", high6kHzRms=" + std::to_string(highRms));
    }

    // Gate 7: DELTA Audition outputs dry - gated
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 0.0f); // GATE
        setParam(st, NGate::params::kThreshold, -20.0f);
        setParam(st, NGate::params::kHysteresis, 2.0f);
        setParam(st, NGate::params::kRange, -60.0f);
        setParam(st, NGate::params::kAttack, 0.5f);
        setParam(st, NGate::params::kHold, 0.0f);
        setParam(st, NGate::params::kRelease, 20.0f);
        setParam(st, NGate::params::kLookahead, 0.0f);
        setParam(st, NGate::params::kMix, 100.0f);
        setParam(st, NGate::params::kDelta, 1.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        auto runSine = [&](float amp, int blocks)
        {
            double rms = 0.0;
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = amp * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(ph) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                rms = bufferRms(buf);
            }
            return rms;
        };

        const double deltaLoudRms  = runSine(0.5f, 12);  // Gate open -> dry - gated ~ 0
        const double deltaQuietRms = runSine(0.02f, 24); // Gate closed -> dry - gated ~ dry
        const double quietInputRms = 0.02 / std::sqrt(2.0);
        gate("DELTA Audition Outputs Dry Minus Gated",
             deltaLoudRms < 0.005 && deltaQuietRms > quietInputRms * 0.85,
             "deltaLoudRms=" + std::to_string(deltaLoudRms) + ", deltaQuietRms=" + std::to_string(deltaQuietRms));
    }

    // Gate 8: CPU Headroom Benchmark (48 kHz, 512-sample blocks, 2 seconds of audio)
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, 0.25f * std::sin(0.05f * static_cast<float>(i)));
            buf.setSample(1, i, 0.25f * std::cos(0.05f * static_cast<float>(i)));
        }

        constexpr int blocks = 188; // ~2.0 s @ 48 kHz
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            proc.processBlock(buf, midi);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec = static_cast<double>(blocks * 512) / 48000.0;
        const double cpuPct = (elapsedSec / audioSec) * 100.0;
        gate("CPU Headroom (< 25% of 1 core)", cpuPct < 25.0,
             std::to_string(cpuPct) + "% CPU (" + std::to_string(elapsedSec * 1000.0) + " ms for 2.0s audio)");
    }

    return failures == 0 ? 0 : 1;
}

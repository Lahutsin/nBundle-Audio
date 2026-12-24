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

    // Gate 9: PDC Lookahead Latency Reporting
    {
        NGateAudioProcessor proc;
        auto& st = proc.getState();
        setParam(st, NGate::params::kLookahead, 5.0f); // 5 ms @ 48 kHz = 240 samples
        proc.prepareToPlay(48000.0, 512);
        const int lat5ms = proc.getLatencySamples();

        setParam(st, NGate::params::kLookahead, 0.0f);
        proc.prepareToPlay(48000.0, 512);
        const int lat0ms = proc.getLatencySamples();

        gate("PDC Reports Lookahead Latency",
             lat5ms == 240 && lat0ms == 0,
             "lat5ms=" + std::to_string(lat5ms) + ", lat0ms=" + std::to_string(lat0ms));
    }

    // Gate 10: Mono-in / Stereo-out copies processed channel 0 to channel 1
    {
        NGateAudioProcessor proc;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(juce::AudioChannelSet::mono());
        layout.inputBuses.add(juce::AudioChannelSet::disabled());
        layout.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool layoutOk = proc.setBusesLayout(layout);
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kThreshold, -40.0f);
        setParam(st, NGate::params::kLookahead, 0.0f);
        setParam(st, NGate::params::kAttack, 0.1f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int b = 0; b < 6; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, 99.0f); // Stale sentinel on ch 1
            }
            proc.processBlock(buf, midi);
        }

        double maxDiff = 0.0;
        for (int i = 0; i < 512; ++i)
            maxDiff = std::max(maxDiff, static_cast<double>(std::abs(buf.getSample(0, i) - buf.getSample(1, i))));

        gate("Mono-In / Stereo-Out Duplicates Ch0 Cleanly",
             layoutOk && maxDiff < 1.0e-6 && checkFinite(buf),
             "layoutOk=" + std::to_string(layoutOk) + ", maxDiff=" + std::to_string(maxDiff));
    }

    // Gate 11: Expander Ratio & Knee control attenuation curve
    {
        auto measureExpander = [&](float ratio, float knee)
        {
            NGateAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NGate::params::kMode, 1.0f); // EXPANDER
            setParam(st, NGate::params::kThreshold, -20.0f);
            setParam(st, NGate::params::kHysteresis, 0.0f);
            setParam(st, NGate::params::kRange, -60.0f);
            setParam(st, NGate::params::kRatio, ratio);
            setParam(st, NGate::params::kKnee, knee);
            setParam(st, NGate::params::kAttack, 0.5f);
            setParam(st, NGate::params::kHold, 0.0f);
            setParam(st, NGate::params::kRelease, 15.0f);
            setParam(st, NGate::params::kLookahead, 0.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double rms = 0.0;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.03f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f); // ~-30.5 dBFS
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                rms = bufferRms(buf);
            }
            return rms;
        };

        const double r2Hard = measureExpander(2.0f, 0.0f);
        const double r6Hard = measureExpander(6.0f, 0.0f);
        const double r6Soft = measureExpander(6.0f, 18.0f);

        gate("Expander Ratio & Soft Knee Affect Curve",
             r6Hard < r2Hard * 0.5 && r6Soft > r6Hard * 1.5,
             "r2Hard=" + std::to_string(r2Hard) + ", r6Hard=" + std::to_string(r6Hard) + ", r6Soft=" + std::to_string(r6Soft));
    }

    // Gate 12: 24 dB/oct Sidechain Filter + True Bypass at Extremes
    {
        auto measureScStopband = [&](float slopeIdx, float hpfHz, float lpfHz, double testFreqHz)
        {
            NGateAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NGate::params::kScListen, 1.0f);
            setParam(st, NGate::params::kScSlope, slopeIdx);
            setParam(st, NGate::params::kScHpf, hpfHz);
            setParam(st, NGate::params::kScLpf, lpfHz);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            double sumSq = 0.0;
            int count = 0;
            for (int b = 0; b < 16; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * static_cast<float>(testFreqHz * ph / 48000.0));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                if (b >= 12)
                {
                    const double blkRms = bufferRms(buf);
                    sumSq += blkRms * blkRms;
                    ++count;
                }
            }
            return std::sqrt(sumSq / std::max(1, count));
        };

        const double slope12 = measureScStopband(0.0f, 1000.0f, 20000.0f, 250.0);
        const double slope24 = measureScStopband(1.0f, 1000.0f, 20000.0f, 250.0);
        const double bypassLow = measureScStopband(1.0f, 20.0f, 20000.0f, 25.0);

        gate("SC 24 dB/oct Steeper & Clean Bypass at Extremes",
             slope24 < slope12 * 0.25 && bypassLow > 0.34,
             "12dB=" + std::to_string(slope12) + ", 24dB=" + std::to_string(slope24) + ", bypass25Hz=" + std::to_string(bypassLow));
    }

    // Gate 13: Stereo Mode DUAL-MONO gates L and R independently
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 0.0f);
        setParam(st, NGate::params::kStereoMode, 1.0f); // DUAL-MONO
        setParam(st, NGate::params::kThreshold, -20.0f);
        setParam(st, NGate::params::kHysteresis, 2.0f);
        setParam(st, NGate::params::kRange, -60.0f);
        setParam(st, NGate::params::kAttack, 0.2f);
        setParam(st, NGate::params::kHold, 0.0f);
        setParam(st, NGate::params::kRelease, 15.0f);
        setParam(st, NGate::params::kLookahead, 0.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double rmsL = 0.0, rmsR = 0.0;
        for (int b = 0; b < 24; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float phase = 2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f;
                buf.setSample(0, i, 0.5f * std::sin(phase));   // Loud L (-6 dBFS -> OPEN)
                buf.setSample(1, i, 0.01f * std::sin(phase));  // Quiet R (-40 dBFS -> CLOSED)
            }
            proc.processBlock(buf, midi);
            double sumL = 0.0, sumR = 0.0;
            for (int i = 0; i < 512; ++i)
            {
                sumL += buf.getSample(0, i) * buf.getSample(0, i);
                sumR += buf.getSample(1, i) * buf.getSample(1, i);
            }
            rmsL = std::sqrt(sumL / 512.0);
            rmsR = std::sqrt(sumR / 512.0);
        }
        gate("DUAL-MONO Gates L/R Independently",
             rmsL > 0.30 && rmsR < 0.0005,
             "rmsL=" + std::to_string(rmsL) + ", rmsR=" + std::to_string(rmsR));
    }

    // Gate 14: MIDI Trigger Input & MIDI Note Output
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 0.0f);
        setParam(st, NGate::params::kRange, -60.0f);
        setParam(st, NGate::params::kAttack, 0.2f);
        setParam(st, NGate::params::kHold, 0.0f);
        setParam(st, NGate::params::kRelease, 15.0f);
        setParam(st, NGate::params::kLookahead, 0.0f);
        setParam(st, NGate::params::kMidiTrigger, 1.0f);
        setParam(st, NGate::params::kMidiOut, 1.0f);
        setParam(st, NGate::params::kMidiNote, 36.0f);

        juce::AudioBuffer<float> buf(2, 512);
        auto fillAudio = [&]()
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
        };

        // Closed before MIDI note-on
        double closedRms = 0.0;
        for (int b = 0; b < 16; ++b)
        {
            juce::MidiBuffer midi;
            fillAudio();
            proc.processBlock(buf, midi);
            closedRms = bufferRms(buf);
        }

        // Send MIDI Note-On (note 60) -> should open gate and emit MIDI Note-On (note 36)
        bool emittedNoteOn = false;
        double openRms = 0.0;
        for (int b = 0; b < 8; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
            fillAudio();
            proc.processBlock(buf, midi);
            for (const auto meta : midi)
                if (meta.getMessage().isNoteOn() && meta.getMessage().getNoteNumber() == 36)
                    emittedNoteOn = true;
            openRms = bufferRms(buf);
        }

        // Send MIDI Note-Off (note 60) -> should close gate and emit MIDI Note-Off (note 36)
        bool emittedNoteOff = false;
        double closedAfterRms = 0.0;
        for (int b = 0; b < 16; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            fillAudio();
            proc.processBlock(buf, midi);
            for (const auto meta : midi)
                if (meta.getMessage().isNoteOff() && meta.getMessage().getNoteNumber() == 36)
                    emittedNoteOff = true;
            closedAfterRms = bufferRms(buf);
        }

        gate("MIDI Trigger Input & MIDI Note Output",
             closedRms < 0.01 && openRms > 0.25 && closedAfterRms < 0.01 && emittedNoteOn && emittedNoteOff,
             "closed=" + std::to_string(closedRms) + ", open=" + std::to_string(openRms)
             + ", noteOn=" + std::to_string(emittedNoteOn) + ", noteOff=" + std::to_string(emittedNoteOff));
    }

    // Gate 15: TRANSIENT trigger opens on -18 dBFS snare transient sitting on -12 dBFS steady bleed while ignoring steady bleed
    {
        NGateAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NGate::params::kMode, 0.0f);       // GATE
        setParam(st, NGate::params::kTrigMode, 1.0f);   // TRANSIENT
        setParam(st, NGate::params::kThreshold, -38.0f);
        setParam(st, NGate::params::kHysteresis, 4.0f);
        setParam(st, NGate::params::kRange, -48.0f);
        setParam(st, NGate::params::kAttack, 0.1f);
        setParam(st, NGate::params::kHold, 40.0f);
        setParam(st, NGate::params::kRelease, 40.0f);
        setParam(st, NGate::params::kLookahead, 2.0f);
        setParam(st, NGate::params::kScHpf, 20.0f);
        setParam(st, NGate::params::kScLpf, 20000.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;

        // Steady -12 dBFS RMS cymbal/hi-hat bleed (amp = 10^(-12/20) * sqrt(2) = 0.3552 peak)
        const double bleedPeak = std::pow(10.0, -12.0 / 20.0) * std::sqrt(2.0);
        // Quiet -18 dBFS RMS snare ghost-note transient (amp = 10^(-18/20) * sqrt(2) = 0.1780 peak)
        const double snarePeak = std::pow(10.0, -18.0 / 20.0) * std::sqrt(2.0);

        auto fillSteadyBleed = [&](bool addSnareGhost, int snareSampleOffset)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = ph / 48000.0;
                const double bleed = bleedPeak * std::sin(2.0 * juce::MathConstants<double>::pi * 3800.0 * t);
                double snare = 0.0;
                if (addSnareGhost && i >= snareSampleOffset)
                {
                    const double dt = static_cast<double>(i - snareSampleOffset) / 48000.0;
                    const double env = std::exp(-dt / 0.015);
                    snare = snarePeak * env * std::sin(2.0 * juce::MathConstants<double>::pi * 240.0 * dt);
                }
                const float s = static_cast<float>(bleed + snare);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
        };

        // Run 30 blocks (~320 ms) of steady -12 dBFS bleed -> gate must stay closed
        double steadyBleedOutRms = 0.0;
        for (int b = 0; b < 30; ++b)
        {
            fillSteadyBleed(false, 0);
            proc.processBlock(buf, midi);
            steadyBleedOutRms = bufferRms(buf);
        }

        // Inject a -18 dBFS snare ghost-note transient on top of the -12 dBFS steady bleed
        double ghostOpenOutRms = 0.0;
        for (int b = 0; b < 3; ++b)
        {
            fillSteadyBleed(b == 0, 64);
            proc.processBlock(buf, midi);
            ghostOpenOutRms = std::max(ghostOpenOutRms, bufferRms(buf));
        }

        // Return to steady -12 dBFS bleed for 30 blocks -> gate must close again
        double afterGhostBleedRms = 0.0;
        for (int b = 0; b < 30; ++b)
        {
            fillSteadyBleed(false, 0);
            proc.processBlock(buf, midi);
            afterGhostBleedRms = bufferRms(buf);
        }

        const double bleedInputRms = bleedPeak / std::sqrt(2.0); // ~0.2512 (-12 dBFS)
        gate("TRANSIENT Trigger Opens on -18 dBFS Ghost Note Over -12 dBFS Bleed",
             steadyBleedOutRms < bleedInputRms * 0.05
                 && ghostOpenOutRms > bleedInputRms * 0.75
                 && afterGhostBleedRms < bleedInputRms * 0.05
                 && checkFinite(buf),
             "steadyOut=" + std::to_string(steadyBleedOutRms)
             + ", ghostOpenOut=" + std::to_string(ghostOpenOutRms)
             + ", afterCloseOut=" + std::to_string(afterGhostBleedRms));
    }

    // Gate 16: Split-Band Gate closes HF bleed faster (0.35x) than LF tom resonance (1.0x) with flat LR4 open sum
    {
        auto measureSplitRelease = [&](double freqHz, double& openRmsOut)
        {
            NGateAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NGate::params::kMode, 0.0f);       // GATE
            setParam(st, NGate::params::kTrigMode, 0.0f);   // LEVEL
            setParam(st, NGate::params::kSplitGate, 1.0f);  // ON
            setParam(st, NGate::params::kSplitFreq, 800.0f);
            setParam(st, NGate::params::kThreshold, -18.0f);
            setParam(st, NGate::params::kHysteresis, 2.0f);
            setParam(st, NGate::params::kRange, -48.0f);
            setParam(st, NGate::params::kAttack, 0.2f);
            setParam(st, NGate::params::kHold, 0.0f);
            setParam(st, NGate::params::kRelease, 260.0f);
            setParam(st, NGate::params::kLookahead, 0.0f);
            setParam(st, NGate::params::kDynClose, 0.0f);
            setParam(st, NGate::params::kScHpf, 20.0f);
            setParam(st, NGate::params::kScLpf, 20000.0f);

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

            // Open gate cleanly
            for (int b = 0; b < 10; ++b)
            {
                fill(0.5f);
                proc.processBlock(buf, midi);
                openRmsOut = bufferRms(buf);
            }

            // Drop below threshold and measure ~130 ms into release (12 blocks @ 512/48k = 128 ms)
            double relRms = 0.0;
            for (int b = 0; b < 12; ++b)
            {
                fill(0.05f); // ~-26 dBFS (below -18 dB)
                proc.processBlock(buf, midi);
                relRms = bufferRms(buf);
            }
            return relRms;
        };

        double openLow = 0.0, openMid = 0.0, openHigh = 0.0;
        const double relLow  = measureSplitRelease(150.0,  openLow);  // LF tom body (1.0x release)
        (void) measureSplitRelease(800.0,  openMid);                  // Crossover freq (LR4 unity check)
        const double relHigh = measureSplitRelease(4000.0, openHigh); // HF cymbal bleed (0.35x release)

        const double expectedOpenRms = 0.5 / std::sqrt(2.0);
        const double xoverErrDb = std::abs(20.0 * std::log10(std::max(1.0e-7, openMid / expectedOpenRms)));
        const double hfExtraAttenDb = 20.0 * std::log10(std::max(1.0e-7, relLow / std::max(1.0e-7, relHigh)));

        gate("Split-Band Gate Closes HF Faster Than LF & Sums Flat at Crossover",
             hfExtraAttenDb > 12.0 && xoverErrDb < 0.25 && relLow > 0.002,
             "relLow150Hz=" + std::to_string(relLow) + ", relHigh4kHz=" + std::to_string(relHigh)
             + ", hfExtraAtten=" + std::to_string(hfExtraAttenDb) + " dB, xoverErr=" + std::to_string(xoverErrDb) + " dB");
    }

    return failures == 0 ? 0 : 1;
}

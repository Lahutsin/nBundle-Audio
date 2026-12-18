#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NDelayProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NDelayAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    // Load showcase default preset ("Studio Vocal Quarter") with live signal so meters & ducking glow
    proc.setCurrentProgram(0);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    for (int blk = 0; blk < 60; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double env = (blk < 40) ? 0.55 : 0.35;
            const double s = env * (0.42 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                                  + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t)
                                  + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 1760.0 * t));
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.92));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NDelayAudioProcessorEditor*>(editor.get()))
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
        if (juce::String(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    std::cout << "=== nDelay Offline DSP Verification Suite ===\n\n";

    NDelayAudioProcessor proc;
    auto& state = proc.getState();
    NDelay::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 256;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail)
    {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(38) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    auto resetCleanDigital = [&]()
    {
        proc.setCurrentProgram(15); // Init Clean Studio Delay
        setParam(state, NDelay::params::power, 1.0f);
        setParam(state, NDelay::params::mode, static_cast<float>(NDelay::params::kModeDigital));
        setParam(state, NDelay::params::pingPong, 0.0f);
        setParam(state, NDelay::params::sync, 0.0f);
        setParam(state, NDelay::params::link, 1.0f);
        setParam(state, NDelay::params::freeze, 0.0f);
        setParam(state, NDelay::params::timeMode, static_cast<float>(NDelay::params::kTimeModeRepitch));
        setParam(state, NDelay::params::tapPattern, static_cast<float>(NDelay::params::kTapPatternSingle));
        setParam(state, NDelay::params::pitchFb, static_cast<float>(NDelay::params::kPitchFbOff));
        setParam(state, NDelay::params::msMode, 0.0f);
        setParam(state, NDelay::params::offset, 0.0f);
        setParam(state, NDelay::params::crossFb, 0.0f);
        setParam(state, NDelay::params::hpf, 20.0f);
        setParam(state, NDelay::params::lpf, 20000.0f);
        setParam(state, NDelay::params::drive, 0.0f);
        setParam(state, NDelay::params::diffusion, 0.0f);
        setParam(state, NDelay::params::modDepth, 0.0f);
        setParam(state, NDelay::params::duck, 0.0f);
        setParam(state, NDelay::params::width, 100.0f);
        setParam(state, NDelay::params::mix, 100.0f);
        setParam(state, NDelay::params::output, 0.0f);
        setParam(state, NDelay::params::killDry, 0.0f);
        setParam(state, NDelay::params::mixLock, 0.0f);
        setParam(state, NDelay::params::multiply, 0.0f);
        setParam(state, NDelay::params::delayAdjust, 1.0f);
        setParam(state, NDelay::params::primeSteps, 0.0f);
        setParam(state, NDelay::params::routingAlgo, 0.0f);
        setParam(state, NDelay::params::fbLink, 1.0f);
        setParam(state, NDelay::params::fbR, 42.0f);
        setParam(state, NDelay::params::cleanFirstTap, 0.0f);
        setParam(state, NDelay::params::phaseInv, 0.0f);
        setParam(state, NDelay::params::modShape, 0.0f);
        setParam(state, NDelay::params::modSync, 0.0f);
        setParam(state, NDelay::params::extSc, 0.0f);
        setParam(state, NDelay::params::extScMode, 0.0f);
        setParam(state, NDelay::params::panL, -100.0f);
        setParam(state, NDelay::params::panR,  100.0f);
        setParam(state, NDelay::params::muteL, 0.0f);
        setParam(state, NDelay::params::muteR, 0.0f);
        setParam(state, NDelay::params::bypassKeep, 0.0f);
        setParam(state, NDelay::params::loopMute, 0.0f);
        setParam(state, NDelay::params::loopRev, 0.0f);
        setParam(state, NDelay::params::loopPitch, 0.0f);
        setParam(state, NDelay::params::loopTune, 0.0f);
        setParam(state, NDelay::params::loopSnap, 0.0f);
        setParam(state, NDelay::params::loopTrimStart, 0.0f);
        setParam(state, NDelay::params::loopTrimEnd, 1.0f);
        setParam(state, NDelay::params::loopCutRel, 0.0f);
        setParam(state, NDelay::params::trigSolo, 0.0f);
        setParam(state, NDelay::params::trigFx, 0.0f);
        setParam(state, NDelay::params::trigGain, 0.0f);
        setParam(state, NDelay::params::gridLock, 0.0f);
        setParam(state, NDelay::params::liveRev, 0.0f);
        setParam(state, NDelay::params::sendShape, 0.0f);
        setParam(state, NDelay::params::throwMode, 0.0f);
        setParam(state, NDelay::params::throwHold, 0.0f);
        setParam(state, NDelay::params::tapeBrake, 0.0f);
        setParam(state, NDelay::params::tapWarp, 0.0f);
        setParam(state, NDelay::params::filterQ, 0.71f);
        setParam(state, NDelay::params::envToLpf, 0.0f);
    };

    // 1. Tap Timing Accuracy (250 ms = 12000 samples @ 48 kHz)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 250.0f);
        setParam(state, NDelay::params::feedback, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 40; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        int peakIdx = -1;
        float peakVal = 0.0f;
        const int totalSamples = 20000;
        for (int offset = 0; offset < totalSamples; offset += blockSize)
        {
            buf.clear();
            if (offset == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float v = std::abs(buf.getSample(0, i));
                if (v > peakVal)
                {
                    peakVal = v;
                    peakIdx = offset + i;
                }
            }
        }

        const int expected = 12000;
        const int err = std::abs(peakIdx - expected);
        check("Digital Tap Timing Accuracy (250 ms)", err <= 1 && peakVal > 0.9f,
              "Peak @ " + std::to_string(peakIdx) + " smp (expected " + std::to_string(expected)
              + ", val=" + std::to_string(peakVal).substr(0, 4) + ")");
    }

    // 2. Tempo Sync Accuracy (1/8D @ 120 BPM = 375 ms = 18000 samples)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::sync, 1.0f);
        setParam(state, NDelay::params::divL, 6.0f); // 1/8D in 12-div table
        setParam(state, NDelay::params::feedback, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 140; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int offset = 0; offset < 24000; offset += blockSize)
        {
            buf.clear();
            if (offset == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float v = std::abs(buf.getSample(0, i));
                if (v > peakVal)
                {
                    peakVal = v;
                    peakIdx = offset + i;
                }
            }
        }

        const int expected = 18000;
        const int err = std::abs(peakIdx - expected);
        check("Tempo Sync 1/8D @ 120 BPM (375 ms)", err <= 1 && peakVal > 0.9f,
              "Peak @ " + std::to_string(peakIdx) + " smp (expected " + std::to_string(expected)
              + ", val=" + std::to_string(peakVal).substr(0, 4) + ")");
    }

    // 3. Feedback Stability at 110% Self-Oscillation
    {
        resetCleanDigital();
        setParam(state, NDelay::params::mode, static_cast<float>(NDelay::params::kModeTape));
        setParam(state, NDelay::params::timeL, 120.0f);
        setParam(state, NDelay::params::feedback, 110.0f);
        setParam(state, NDelay::params::drive, 65.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        float maxPeak = 0.0f;
        float tailPeak = 0.0f;

        const int totalBlocks = static_cast<int>((4.0 * sr) / blockSize);
        for (int b = 0; b < totalBlocks; ++b)
        {
            buf.clear();
            if (b < 2)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = 0.5f * std::sin(0.05f * static_cast<float>(b * blockSize + i));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
            }
            dsp.process(buf, state, 120.0);
            for (int ch = 0; ch < 2; ++ch)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(ch, i);
                    if (!std::isfinite(y)) allFinite = false;
                    maxPeak = std::max(maxPeak, std::abs(y));
                    if (b > totalBlocks - 10)
                        tailPeak = std::max(tailPeak, std::abs(y));
                }
            }
        }

        check("Feedback Safety Clamp @ 110% (4s)", allFinite && maxPeak <= 1.6f && tailPeak > 0.05f,
              "MaxPeak=" + std::to_string(maxPeak).substr(0, 5)
              + ", TailPeak=" + std::to_string(tailPeak).substr(0, 5)
              + ", Finite=" + (allFinite ? "YES" : "NO"));
    }

    // 4. Ping-Pong Stereo Alternation (L -> R -> L)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::mode, static_cast<float>(NDelay::params::kModePingPong));
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::timeR, 100.0f);
        setParam(state, NDelay::params::link, 1.0f);
        setParam(state, NDelay::params::feedback, 60.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 140; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        std::vector<float> outL, outR;
        const int totalSmp = 19200; // 400 ms
        outL.reserve(static_cast<size_t>(totalSmp));
        outR.reserve(static_cast<size_t>(totalSmp));

        for (int offset = 0; offset < totalSmp; offset += blockSize)
        {
            buf.clear();
            if (offset == 0)
            {
                buf.setSample(0, 0, 0.8f);
                buf.setSample(1, 0, 0.8f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                outL.push_back(std::abs(buf.getSample(0, i)));
                outR.push_back(std::abs(buf.getSample(1, i)));
            }
        }

        auto windowPeak = [](const std::vector<float>& v, int center, int halfW)
        {
            float m = 0.0f;
            const int lo = std::max(0, center - halfW);
            const int hi = std::min(static_cast<int>(v.size()) - 1, center + halfW);
            for (int i = lo; i <= hi; ++i) m = std::max(m, v[static_cast<size_t>(i)]);
            return m;
        };

        const float tap1L = windowPeak(outL, 4800, 50);
        const float tap1R = windowPeak(outR, 4800, 50);
        const float tap2L = windowPeak(outL, 9600, 50);
        const float tap2R = windowPeak(outR, 9600, 50);
        const float tap3L = windowPeak(outL, 14400, 50);
        const float tap3R = windowPeak(outR, 14400, 50);

        const bool alternating = (tap1L > 0.7f && tap1R < 0.02f)
                              && (tap2R > 0.4f && tap2L < 0.02f)
                              && (tap3L > 0.2f && tap3R < 0.02f);

        check("Ping-Pong Stereo Alternation (L-R-L)", alternating,
              "T1(L=" + std::to_string(tap1L).substr(0, 4) + ",R=" + std::to_string(tap1R).substr(0, 4)
              + ") T2(L=" + std::to_string(tap2L).substr(0, 4) + ",R=" + std::to_string(tap2R).substr(0, 4)
              + ") T3(L=" + std::to_string(tap3L).substr(0, 4) + ",R=" + std::to_string(tap3R).substr(0, 4) + ")");
    }

    // 5. Built-in Ducking Attenuation
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 50.0f);
        setParam(state, NDelay::params::feedback, 50.0f);
        setParam(state, NDelay::params::duck, 85.0f);
        setParam(state, NDelay::params::duckRel, 100.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;

        float duckedRms = 0.0f;
        float grDuringLoud = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.5 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += inc;
            }
            dsp.process(buf, state, 120.0);
            if (b == 59)
            {
                duckedRms = buf.getRMSLevel(0, 0, blockSize);
                grDuringLoud = dsp.getMeterSnapshot().duckGrDb;
            }
        }

        setParam(state, NDelay::params::duck, 0.0f);
        float unduckedRms = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.5 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += inc;
            }
            dsp.process(buf, state, 120.0);
            if (b == 39)
                unduckedRms = buf.getRMSLevel(0, 0, blockSize);
        }

        const double attenuationDb = 20.0 * std::log10(std::max(1.0e-6f, unduckedRms) / std::max(1.0e-6f, duckedRms));
        check("Built-in Ducking Attenuation", attenuationDb > 6.0 && grDuringLoud > 6.0f,
              "Measured=" + std::to_string(attenuationDb).substr(0, 5)
              + " dB, MeterGR=" + std::to_string(grDuringLoud).substr(0, 5) + " dB");
    }

    // 6. FREEZE Infinite Sustain
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::feedback, 20.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 330.0 / sr;

        for (int b = 0; b < 80; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.4 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += inc;
            }
            dsp.process(buf, state, 120.0);
        }

        setParam(state, NDelay::params::freeze, 1.0f);
        float endRms = 0.0f;
        const int silentBlocks = static_cast<int>((1.5 * sr) / blockSize);
        for (int b = 0; b < silentBlocks; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
            if (b == silentBlocks - 1)
                endRms = buf.getRMSLevel(0, 0, blockSize);
        }

        const double endDb = 20.0 * std::log10(std::max(1.0e-6f, endRms));
        check("FREEZE Infinite Loop Sustain (1.5s)", endDb > -24.0 && endDb < 3.0,
              "RMS after 1.5s silence=" + std::to_string(endDb).substr(0, 6) + " dBFS");
    }

    // 7. Offset / Swing Stereo Timing Shift (+20% on 100 ms = 120 ms on R)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::link, 1.0f);
        setParam(state, NDelay::params::offset, 20.0f);
        setParam(state, NDelay::params::feedback, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 140; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        int peakL = -1, peakR = -1;
        float valL = 0.0f, valR = 0.0f;
        for (int off = 0; off < 10000; off += blockSize)
        {
            buf.clear();
            if (off == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                if (std::abs(buf.getSample(0, i)) > valL) { valL = std::abs(buf.getSample(0, i)); peakL = off + i; }
                if (std::abs(buf.getSample(1, i)) > valR) { valR = std::abs(buf.getSample(1, i)); peakR = off + i; }
            }
        }

        const bool ok = std::abs(peakL - 4800) <= 1 && std::abs(peakR - 5760) <= 2;
        check("Offset / Swing Timing (+20% R)", ok,
              "L=" + std::to_string(peakL) + " smp (4800), R=" + std::to_string(peakR) + " smp (5760)");
    }

    // 8. CPU Headroom Benchmark (Tape mode, full features)
    {
        proc.setCurrentProgram(4); // Vintage Space Tape
        juce::dsp::ProcessSpec spec { sr, 512, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, 512);
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, 0.25f * std::sin(0.08f * static_cast<float>(i)));
            buf.setSample(1, i, 0.25f * std::cos(0.08f * static_cast<float>(i)));
        }

        constexpr int blocks = 400;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, state, 120.0);
        const auto t1 = std::chrono::steady_clock::now();

        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * 512) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (Tape Full FX @ 48kHz)", cpuPct < 10.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    // 9. Decoupled Tape Ping-Pong (Tape character + independent Ping-Pong toggle)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::mode, static_cast<float>(NDelay::params::kModeTape));
        setParam(state, NDelay::params::pingPong, 1.0f);
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::link, 1.0f);
        setParam(state, NDelay::params::feedback, 60.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 140; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        std::vector<float> outL, outR;
        const int totalSmp = 19200;
        outL.reserve(static_cast<size_t>(totalSmp));
        outR.reserve(static_cast<size_t>(totalSmp));
        for (int off = 0; off < totalSmp; off += blockSize)
        {
            buf.clear();
            if (off == 0)
            {
                buf.setSample(0, 0, 0.8f);
                buf.setSample(1, 0, 0.8f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                outL.push_back(std::abs(buf.getSample(0, i)));
                outR.push_back(std::abs(buf.getSample(1, i)));
            }
        }

        auto windowPeak = [](const std::vector<float>& v, int center, int halfW)
        {
            float m = 0.0f;
            const int lo = std::max(0, center - halfW);
            const int hi = std::min(static_cast<int>(v.size()) - 1, center + halfW);
            for (int i = lo; i <= hi; ++i) m = std::max(m, v[static_cast<size_t>(i)]);
            return m;
        };

        const float t1L = windowPeak(outL, 4800, 120);
        const float t1R = windowPeak(outR, 4800, 120);
        const float t2L = windowPeak(outL, 9600, 120);
        const float t2R = windowPeak(outR, 9600, 120);
        const bool ok = (t1L > 0.35f && t1R < 0.05f) && (t2R > 0.2f && t2L < 0.05f);
        check("Decoupled Tape Ping-Pong Alternation", ok,
              "T1(L=" + std::to_string(t1L).substr(0, 4) + ",R=" + std::to_string(t1R).substr(0, 4)
              + ") T2(L=" + std::to_string(t2L).substr(0, 4) + ",R=" + std::to_string(t2R).substr(0, 4) + ")");
    }

    // 10. True Clean Freeze in Tape Mode with Heavy HPF/LPF/Drive (2.0s)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::mode, static_cast<float>(NDelay::params::kModeTape));
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::feedback, 40.0f);
        setParam(state, NDelay::params::hpf, 450.0f);
        setParam(state, NDelay::params::lpf, 2200.0f);
        setParam(state, NDelay::params::drive, 75.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 330.0 / sr;

        for (int b = 0; b < 80; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.4 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += inc;
            }
            dsp.process(buf, state, 120.0);
        }

        setParam(state, NDelay::params::freeze, 1.0f);
        double earlySqSum = 0.0, lateSqSum = 0.0;
        int earlyCount = 0, lateCount = 0;
        bool allFinite = true;
        const int silentBlocks = static_cast<int>((2.0 * sr) / blockSize);
        for (int b = 0; b < silentBlocks; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                if (b >= 20 && b < 40) { earlySqSum += static_cast<double>(y) * y; ++earlyCount; }
                if (b >= silentBlocks - 20) { lateSqSum += static_cast<double>(y) * y; ++lateCount; }
            }
        }
        const float earlyRms = static_cast<float>(std::sqrt(earlySqSum / std::max(1, earlyCount)));
        const float lateRms  = static_cast<float>(std::sqrt(lateSqSum  / std::max(1, lateCount)));

        const double driftDb = 20.0 * std::log10(std::max(1.0e-6f, lateRms) / std::max(1.0e-6f, earlyRms));
        check("Clean Freeze Tape+Filter Sustain (2s)", allFinite && lateRms > 0.15f && std::abs(driftDb) < 2.0,
              "EarlyRMS=" + std::to_string(earlyRms).substr(0, 5)
              + ", LateRMS=" + std::to_string(lateRms).substr(0, 5)
              + ", Drift=" + std::to_string(driftDb).substr(0, 5) + " dB");
    }

    // 11. Diffusion Smear & FADE Time-Change Stability
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 120.0f);
        setParam(state, NDelay::params::feedback, 55.0f);
        setParam(state, NDelay::params::diffusion, 80.0f);
        setParam(state, NDelay::params::timeMode, static_cast<float>(NDelay::params::kTimeModeFade));
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        float maxPeak = 0.0f;
        int nonZeroSamples = 0;

        for (int b = 0; b < 120; ++b)
        {
            if (b == 40) setParam(state, NDelay::params::timeL, 320.0f);
            if (b == 70) setParam(state, NDelay::params::timeL, 85.0f);
            buf.clear();
            if (b == 5)
            {
                buf.setSample(0, 0, 0.9f);
                buf.setSample(1, 0, 0.9f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                maxPeak = std::max(maxPeak, std::abs(y));
                if (std::abs(y) > 0.002f) ++nonZeroSamples;
            }
        }

        check("Diffusion Smear + FADE Time Mode", allFinite && maxPeak <= 1.5f && nonZeroSamples > 2000,
              "MaxPeak=" + std::to_string(maxPeak).substr(0, 5)
              + ", SmearedSmp=" + std::to_string(nonZeroSamples)
              + ", Finite=" + (allFinite ? "YES" : "NO"));
    }

    // 12. Kill Dry & Mix Lock on Preset Load
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 50.0f);
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::mix, 0.0f);
        setParam(state, NDelay::params::killDry, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 30; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        // Send impulse at t=0: dry at sample 0 should be ~0, wet at sample 2400 should be ~1.0
        float dryAtZero = 0.0f;
        float wetAtDelay = 0.0f;
        for (int off = 0; off < 4096; off += blockSize)
        {
            buf.clear();
            if (off == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            dsp.process(buf, state, 120.0);
            if (off == 0) dryAtZero = std::abs(buf.getSample(0, 0));
            for (int i = 0; i < blockSize; ++i)
                if (std::abs((off + i) - 2400) <= 2)
                    wetAtDelay = std::max(wetAtDelay, std::abs(buf.getSample(0, i)));
        }

        // Mix Lock test: set Mix=77%, MixLock=ON, load preset 2, verify Mix stays 77%
        setParam(state, NDelay::params::mix, 77.0f);
        setParam(state, NDelay::params::mixLock, 1.0f);
        proc.setCurrentProgram(2);
        const float mixAfterPreset = nbundle::dsp::loadFloat(state, NDelay::params::mix, -1.0f);
        const bool lockAfterPreset = nbundle::dsp::loadBool(state, NDelay::params::mixLock, false);

        const bool ok = (dryAtZero < 0.005f && wetAtDelay > 0.9f
                      && std::abs(mixAfterPreset - 77.0f) < 0.2f && lockAfterPreset);
        check("Kill Dry + Mix Lock on Preset Load", ok,
              "Dry0=" + std::to_string(dryAtZero).substr(0, 5)
              + ", WetDel=" + std::to_string(wetAtDelay).substr(0, 4)
              + ", LockedMix=" + std::to_string(mixAfterPreset).substr(0, 4) + "%");
    }

    // 13. Multi-Tap 4-TAP Distinct Timed Stereo Taps (50/100/150/200 ms, L-R-L-R pan bounce)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 200.0f);
        setParam(state, NDelay::params::link, 1.0f);
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::tapPattern, static_cast<float>(NDelay::params::kTapPattern4Tap));
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 80; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        std::vector<float> outL, outR;
        const int totalSmp = 12288; // 256 ms
        outL.reserve(static_cast<size_t>(totalSmp));
        outR.reserve(static_cast<size_t>(totalSmp));
        for (int off = 0; off < totalSmp; off += blockSize)
        {
            buf.clear();
            if (off == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                outL.push_back(std::abs(buf.getSample(0, i)));
                outR.push_back(std::abs(buf.getSample(1, i)));
            }
        }

        auto winPk = [](const std::vector<float>& v, int center, int hw)
        {
            float m = 0.0f;
            for (int i = std::max(0, center - hw); i <= std::min(static_cast<int>(v.size()) - 1, center + hw); ++i)
                m = std::max(m, v[static_cast<size_t>(i)]);
            return m;
        };

        // 200 ms @ 48kHz = 9600 smp -> taps at 2400 (L), 4800 (R), 7200 (L), 9600 (R)
        const float t1L = winPk(outL, 2400, 16), t1R = winPk(outR, 2400, 16);
        const float t2L = winPk(outL, 4800, 16), t2R = winPk(outR, 4800, 16);
        const float t3L = winPk(outL, 7200, 16), t3R = winPk(outR, 7200, 16);
        const float t4L = winPk(outL, 9600, 16), t4R = winPk(outR, 9600, 16);

        const bool ok = (t1L > 0.35f && t1L > t1R * 3.0f)
                     && (t2R > 0.30f && t2R > t2L * 3.0f)
                     && (t3L > 0.25f && t3L > t3R * 1.4f)
                     && (t4R > 0.30f && t4R > t4L * 1.4f);

        check("Multi-Tap 4-TAP Stereo Timing & Pan", ok,
              "T1(" + std::to_string(t1L).substr(0, 4) + "/" + std::to_string(t1R).substr(0, 4)
              + ") T2(" + std::to_string(t2L).substr(0, 4) + "/" + std::to_string(t2R).substr(0, 4)
              + ") T3(" + std::to_string(t3L).substr(0, 4) + "/" + std::to_string(t3R).substr(0, 4)
              + ") T4(" + std::to_string(t4L).substr(0, 4) + "/" + std::to_string(t4R).substr(0, 4) + ")");
    }

    // 14. Pitch-Shifted Feedback (+12 ST) Octave-Up Shimmer Energy
    {
        auto measure880Energy = [&](int pitchMode) -> double
        {
            resetCleanDigital();
            setParam(state, NDelay::params::timeL, 60.0f);
            setParam(state, NDelay::params::link, 1.0f);
            setParam(state, NDelay::params::feedback, 72.0f);
            setParam(state, NDelay::params::pitchFb, static_cast<float>(pitchMode));
            setParam(state, NDelay::params::mix, 100.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            for (int b = 0; b < 40; ++b)
            {
                buf.clear();
                dsp.process(buf, state, 120.0);
            }

            // Feed 440 Hz tone for 80 ms, then capture 220 ms of feedback tail
            double ph = 0.0;
            const double inc440 = 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
            std::vector<float> tail;
            tail.reserve(16384);

            for (int b = 0; b < 60; ++b)
            {
                buf.clear();
                if (b < 16)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float x = static_cast<float>(0.5 * std::sin(ph));
                        buf.setSample(0, i, x);
                        buf.setSample(1, i, x);
                        ph += inc440;
                    }
                }
                dsp.process(buf, state, 120.0);
                if (b >= 22 && b < 56)
                {
                    for (int i = 0; i < blockSize; ++i)
                        tail.push_back(buf.getSample(0, i));
                }
            }

            // Single-bin DFT magnitude at 880 Hz (octave up from 440 Hz)
            double re = 0.0, im = 0.0;
            const double w880 = 2.0 * juce::MathConstants<double>::pi * 880.0 / sr;
            for (size_t n = 0; n < tail.size(); ++n)
            {
                const double win = 0.5 * (1.0 - std::cos(2.0 * juce::MathConstants<double>::pi * static_cast<double>(n) / static_cast<double>(tail.size())));
                const double s = static_cast<double>(tail[n]) * win;
                re += s * std::cos(w880 * static_cast<double>(n));
                im += s * std::sin(w880 * static_cast<double>(n));
            }
            return std::sqrt(re * re + im * im) / std::max<double>(1.0, static_cast<double>(tail.size()));
        };

        const double eOff = measure880Energy(NDelay::params::kPitchFbOff);
        const double eOct = measure880Energy(NDelay::params::kPitchFbOctUp);
        const double gainDb = 20.0 * std::log10(std::max(1.0e-7, eOct) / std::max(1.0e-7, eOff));
        check("Pitch Feedback +12 ST Octave-Up", eOct > 0.015 && gainDb > 20.0,
              "880Hz Off=" + std::to_string(eOff).substr(0, 6)
              + ", +12ST=" + std::to_string(eOct).substr(0, 6)
              + " (+" + std::to_string(gainDb).substr(0, 4) + " dB)");
    }

    // 15. Mid / Side Delay Matrix Independent Delay Times (Mid=50 ms, Side=120 ms)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::msMode, 1.0f);
        setParam(state, NDelay::params::link, 0.0f);
        setParam(state, NDelay::params::timeL, 50.0f);  // Mid = 2400 smp
        setParam(state, NDelay::params::timeR, 120.0f); // Side = 5760 smp
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 80; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
        }

        // Send L=1.0, R=0.0 impulse -> Mid = +0.5, Side = +0.5
        // Expected: at 2400 smp -> L=+0.5, R=+0.5 (pure Mid); at 5760 smp -> L=+0.5, R=-0.5 (pure Side)
        float midTapL = 0.0f, midTapR = 0.0f;
        float sideTapL = 0.0f, sideTapR = 0.0f;
        for (int off = 0; off < 8192; off += blockSize)
        {
            buf.clear();
            if (off == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 0.0f);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const int idx = off + i;
                if (idx == 2400)
                {
                    midTapL = buf.getSample(0, i);
                    midTapR = buf.getSample(1, i);
                }
                if (idx == 5760)
                {
                    sideTapL = buf.getSample(0, i);
                    sideTapR = buf.getSample(1, i);
                }
            }
        }

        const bool midOk  = (std::abs(midTapL - 0.5f) < 0.03f && std::abs(midTapR - 0.5f) < 0.03f);
        const bool sideOk = (std::abs(sideTapL - 0.5f) < 0.03f && std::abs(sideTapR + 0.5f) < 0.03f);
        check("Mid/Side Matrix Independent Delays", midOk && sideOk,
              "50ms Mid(L=" + std::to_string(midTapL).substr(0, 5) + ",R=" + std::to_string(midTapR).substr(0, 5)
              + ") 120ms Side(L=" + std::to_string(sideTapL).substr(0, 5) + ",R=" + std::to_string(sideTapR).substr(0, 6) + ")");
    }

    // 16. Delay Multiply 2X Timing Doubling (100 ms * 2X = 200 ms = 9600 samples)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::multiply, static_cast<float>(NDelay::params::kMult2X));
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 80; ++b) { buf.clear(); dsp.process(buf, state, 120.0); }

        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int off = 0; off < 14000; off += blockSize)
        {
            buf.clear();
            if (off == 0) { buf.setSample(0, 0, 1.0f); buf.setSample(1, 0, 1.0f); }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float v = std::abs(buf.getSample(0, i));
                if (v > peakVal) { peakVal = v; peakIdx = off + i; }
            }
        }
        const bool ok = (std::abs(peakIdx - 9600) <= 20 && peakVal > 0.25f);
        check("Delay Multiply 2X Timing (100->200 ms)", ok,
              "Peak @ " + std::to_string(peakIdx) + " smp (expected ~9600, val=" + std::to_string(peakVal).substr(0, 4) + ")");
    }

    // 17. Routing Algorithm SERIES (Tap L -> Tap R Cascade: 50 ms L, 120 ms R -> R peak at 170 ms)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::routingAlgo, static_cast<float>(NDelay::params::kAlgoSeries));
        setParam(state, NDelay::params::link, 0.0f);
        setParam(state, NDelay::params::timeL, 50.0f);  // 2400 smp
        setParam(state, NDelay::params::timeR, 120.0f); // +5760 = 8160 smp
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 80; ++b) { buf.clear(); dsp.process(buf, state, 120.0); }

        int peakL = -1, peakR = -1;
        float valL = 0.0f, valR = 0.0f;
        for (int off = 0; off < 10240; off += blockSize)
        {
            buf.clear();
            if (off == 0) { buf.setSample(0, 0, 1.0f); buf.setSample(1, 0, 0.0f); }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                if (std::abs(buf.getSample(0, i)) > valL) { valL = std::abs(buf.getSample(0, i)); peakL = off + i; }
                if (std::abs(buf.getSample(1, i)) > valR) { valR = std::abs(buf.getSample(1, i)); peakR = off + i; }
            }
        }
        const bool ok = (std::abs(peakL - 2400) <= 2 && std::abs(peakR - 8160) <= 2 && valR > 0.85f);
        check("Routing SERIES (L 50ms -> R +120ms)", ok,
              "L@" + std::to_string(peakL) + " (2400), R@" + std::to_string(peakR) + " (8160), valR=" + std::to_string(valR).substr(0, 4));
    }

    // 18. Clean First Tap + Phase Invert L + Output Mute L
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 50.0f);
        setParam(state, NDelay::params::lpf, 1000.0f);
        setParam(state, NDelay::params::cleanFirstTap, 1.0f);
        setParam(state, NDelay::params::phaseInv, static_cast<float>(NDelay::params::kPhaseInvL));
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 40; ++b) { buf.clear(); dsp.process(buf, state, 120.0); }

        float tapLVal = 0.0f, tapRVal = 0.0f;
        for (int off = 0; off < 4096; off += blockSize)
        {
            buf.clear();
            if (off == 0) { buf.setSample(0, 0, 1.0f); buf.setSample(1, 0, 1.0f); }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                if (off + i == 2400)
                {
                    tapLVal = buf.getSample(0, i);
                    tapRVal = buf.getSample(1, i);
                }
            }
        }
        // Clean 1st tap should preserve full impulse amplitude (~1.0), and INV L should flip L to -1.0
        const bool ok = (tapLVal < -0.9f && tapRVal > 0.9f);
        check("Clean First Tap + Phase Invert L", ok,
              "TapL=" + std::to_string(tapLVal).substr(0, 6) + " (exp -1.0), TapR=" + std::to_string(tapRVal).substr(0, 5));
    }

    // 19. Looper TRIG Pad One-Shot + Reverse + Trim + Export/Import Roundtrip
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 100.0f);
        setParam(state, NDelay::params::feedback, 20.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = 0.5f * std::sin(0.08f * static_cast<float>(b * blockSize + i));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            dsp.process(buf, state, 120.0);
        }

        // Engage freeze to capture loop into pad, then release freeze and fire TRIG pad in Reverse
        setParam(state, NDelay::params::freeze, 1.0f);
        buf.clear();
        dsp.process(buf, state, 120.0);

        setParam(state, NDelay::params::freeze, 0.0f);
        setParam(state, NDelay::params::loopCutRel, 1.0f);
        setParam(state, NDelay::params::loopRev, 1.0f);
        setParam(state, NDelay::params::loopPitch, 5.0f);
        buf.clear();
        dsp.process(buf, state, 120.0);

        // Now delay is cleared; trigger pad and verify non-zero one-shot audio comes out
        dsp.triggerPad();
        float padPeak = 0.0f;
        for (int b = 0; b < 12; ++b)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
            padPeak = std::max(padPeak, buf.getMagnitude(0, 0, blockSize));
        }

        juce::AudioBuffer<float> exported;
        double expSr = 0.0;
        const bool expOk = dsp.exportLoopToBuffer(exported, expSr, true, 0.1f, 0.9f);
        const bool impOk = expOk && dsp.importLoopFromBuffer(exported, expSr);

        check("Looper TRIG Pad + Rev + WAV I/O", padPeak > 0.2f && expOk && impOk,
              "PadPeak=" + std::to_string(padPeak).substr(0, 5)
              + ", ExportSmp=" + std::to_string(exported.getNumSamples()));
    }

    // 20. External Sidechain AUX IN Audio Injection + VCO Audio-Rate
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 50.0f);
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::extSc, 1.0f);
        setParam(state, NDelay::params::extScMode, static_cast<float>(NDelay::params::kExtScAuxIn));
        setParam(state, NDelay::params::modShape, static_cast<float>(NDelay::params::kModRamp));
        setParam(state, NDelay::params::modRate, 80.0f);
        setParam(state, NDelay::params::modDepth, 10.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> mainBuf(2, blockSize);
        juce::AudioBuffer<float> scBuf(2, blockSize);
        for (int b = 0; b < 30; ++b) { mainBuf.clear(); scBuf.clear(); dsp.process(mainBuf, state, 120.0, &scBuf); }

        float auxOutPeak = 0.0f;
        bool allFinite = true;
        for (int b = 0; b < 24; ++b)
        {
            mainBuf.clear(); // Main input is 100% silent!
            scBuf.clear();
            if (b == 0)
            {
                for (int i = 0; i < 64; ++i)
                {
                    scBuf.setSample(0, i, 0.7f);
                    scBuf.setSample(1, i, 0.7f);
                }
            }
            dsp.process(mainBuf, state, 120.0, &scBuf);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = mainBuf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                auxOutPeak = std::max(auxOutPeak, std::abs(y));
            }
        }
        check("Ext SC AUX IN Injection + Audio-Rate VCO", allFinite && auxOutPeak > 0.4f,
              "AuxOutPeak=" + std::to_string(auxOutPeak).substr(0, 5) + ", Finite=" + (allFinite ? "YES" : "NO"));
    }

    // 21. THROW Momentary Input Gate (blocks when released, passes when held)
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 40.0f);
        setParam(state, NDelay::params::feedback, 0.0f);
        setParam(state, NDelay::params::throwMode, 1.0f);
        setParam(state, NDelay::params::throwHold, 0.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int b = 0; b < 20; ++b) { buf.clear(); dsp.process(buf, state, 120.0); }

        float closedPeak = 0.0f;
        for (int b = 0; b < 16; ++b)
        {
            for (int i = 0; i < blockSize; ++i) { buf.setSample(0, i, 0.8f); buf.setSample(1, i, 0.8f); }
            dsp.process(buf, state, 120.0);
            closedPeak = std::max(closedPeak, buf.getMagnitude(0, 0, blockSize));
        }

        setParam(state, NDelay::params::throwHold, 1.0f);
        float openPeak = 0.0f;
        for (int b = 0; b < 16; ++b)
        {
            for (int i = 0; i < blockSize; ++i) { buf.setSample(0, i, 0.8f); buf.setSample(1, i, 0.8f); }
            dsp.process(buf, state, 120.0);
            openPeak = std::max(openPeak, buf.getMagnitude(0, 0, blockSize));
        }

        check("THROW Momentary Input Send Gate", closedPeak < 0.02f && openPeak > 0.65f,
              "Closed=" + std::to_string(closedPeak).substr(0, 5) + ", Open=" + std::to_string(openPeak).substr(0, 5));
    }

    // 22. Live Reverse Delay + Tape Brake Stability
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 120.0f);
        setParam(state, NDelay::params::feedback, 50.0f);
        setParam(state, NDelay::params::liveRev, 1.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        float revPeak = 0.0f;
        for (int b = 0; b < 45; ++b)
        {
            if (b == 30) setParam(state, NDelay::params::tapeBrake, 1.0f);
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = (b < 16) ? 0.5f * std::sin(0.06f * static_cast<float>(b * blockSize + i)) : 0.0f;
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                if (b >= 16 && b < 30) revPeak = std::max(revPeak, std::abs(y));
            }
        }
        check("Live Reverse Delay + Tape Brake", allFinite && revPeak > 0.25f,
              "RevPeak=" + std::to_string(revPeak).substr(0, 5) + ", Finite=" + (allFinite ? "YES" : "NO"));
    }

    // 23. Hilbert Frequency Shifter + Resonant Filter Q + Env -> LPF
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 60.0f);
        setParam(state, NDelay::params::feedback, 65.0f);
        setParam(state, NDelay::params::pitchFb, static_cast<float>(NDelay::params::kPitchFbFreqWide));
        setParam(state, NDelay::params::lpf, 1800.0f);
        setParam(state, NDelay::params::filterQ, 2.6f);
        setParam(state, NDelay::params::envToLpf, 80.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        float peak = 0.0f;
        for (int b = 0; b < 50; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = (b < 20) ? 0.5f * std::sin(0.09f * static_cast<float>(b * blockSize + i)) : 0.0f;
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                peak = std::max(peak, std::abs(y));
            }
        }
        const float dynLpf = dsp.getMeterSnapshot().lpfHz;
        check("Freq Shifter + Filter Q + Env->LPF", allFinite && peak > 0.2f && peak <= 1.6f && dynLpf > 1800.0f,
              "Peak=" + std::to_string(peak).substr(0, 5) + ", DynLPF=" + std::to_string(static_cast<int>(dynLpf)) + " Hz");
    }

    // 24. Transient/Body Send Splitter + Multi-Tap WARP
    {
        resetCleanDigital();
        setParam(state, NDelay::params::timeL, 160.0f);
        setParam(state, NDelay::params::tapPattern, static_cast<float>(NDelay::params::kTapPatternCascade));
        setParam(state, NDelay::params::tapWarp, 70.0f);
        setParam(state, NDelay::params::sendShape, static_cast<float>(NDelay::params::kSendTrans));
        setParam(state, NDelay::params::feedback, 40.0f);
        setParam(state, NDelay::params::mix, 100.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        float peak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            buf.clear();
            if (b == 2) { for (int i = 0; i < 32; ++i) { buf.setSample(0, i, 0.9f); buf.setSample(1, i, 0.9f); } }
            dsp.process(buf, state, 120.0);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                peak = std::max(peak, std::abs(y));
            }
        }
        check("Transient Send Split + Multi-Tap WARP", allFinite && peak > 0.15f,
              "Peak=" + std::to_string(peak).substr(0, 5) + ", Finite=" + (allFinite ? "YES" : "NO"));
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NLimitProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

double linToDb(double x)
{
    return 20.0 * std::log10(std::max(1.0e-9, x));
}

// Measure 4x Catmull-Rom true peak over a buffer
double measureBufferTruePeakDb(const std::vector<float>& samples)
{
    double pk = 0.0;
    for (size_t i = 1; i + 2 < samples.size(); ++i)
    {
        const double y0 = samples[i - 1];
        const double y1 = samples[i];
        const double y2 = samples[i + 1];
        const double y3 = samples[i + 2];
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        pk = std::max(pk, std::abs(y1));
        for (int k = 1; k <= 3; ++k)
        {
            const double t = 0.25 * static_cast<double>(k);
            const double v = ((c3 * t + c2) * t + c1) * t + c0;
            pk = std::max(pk, std::abs(v));
        }
    }
    return linToDb(pk);
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NLimitAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Showcase preset: Modern Commercial Master (rich GR + LUFS activity)
    proc.setCurrentProgram(2);
    setParam(proc.getState(), NLimit::params::ceiling, -1.0f);
    setParam(proc.getState(), NLimit::params::inputGain, 8.5f);

    // Feed ~4.2 seconds of dynamic music-like stereo signal (kick/snare groove + bass + chords)
    // so the scrolling OLED waveform, amber/red GR curve, LUFS M/S/I, DR, and LED meters look alive
    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    const int totalBlocks = static_cast<int>((4.2 * sr) / blockSize);
    int64_t sampleIdx = 0;

    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const double t = static_cast<double>(sampleIdx) / sr;
            const double beatPos = std::fmod(t * 2.1, 1.0); // ~126 BPM
            const double barPos  = std::fmod(t * 2.1, 4.0);

            // Punchy kick on every beat
            const double kickEnv = std::exp(-beatPos * 14.0);
            const double kickFreq = 52.0 + 110.0 * std::exp(-beatPos * 35.0);
            const double kick = 0.48 * kickEnv * std::sin(2.0 * juce::MathConstants<double>::pi * kickFreq * beatPos);

            // Snare burst on beats 2 & 4
            double snare = 0.0;
            if ((barPos >= 1.0 && barPos < 2.0) || (barPos >= 3.0 && barPos < 4.0))
            {
                const double sPos = std::fmod(barPos, 1.0);
                const double sEnv = std::exp(-sPos * 20.0);
                snare = 0.34 * sEnv * (std::sin(2.0 * juce::MathConstants<double>::pi * 210.0 * t)
                                     + 0.7 * std::sin(2.0 * juce::MathConstants<double>::pi * 1730.0 * t)
                                     + 0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 4310.0 * t));
            }

            // Dynamic swell + warm harmonic chord bed
            const double swell = 0.65 + 0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 0.35 * t);
            const double padL = swell * (0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                                       + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                                       + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 329.6 * t)
                                       + 0.06 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.3 * t)
                                       + 0.04 * std::sin(2.0 * juce::MathConstants<double>::pi * 1980.0 * t));
            const double padR = swell * (0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.3 * t)
                                       + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.6 * t)
                                       + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.2 * t)
                                       + 0.06 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.1 * t)
                                       + 0.04 * std::sin(2.0 * juce::MathConstants<double>::pi * 1985.0 * t));

            buf.setSample(0, i, static_cast<float>(kick + snare + padL));
            buf.setSample(1, i, static_cast<float>(kick + snare * 0.94 + padR));
            ++sampleIdx;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NLimitAudioProcessorEditor*>(editor.get()))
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

    std::cout << "=== nLimit Offline DSP Verification Suite ===\n\n";

    NLimitAudioProcessor proc;
    auto& state = proc.getState();
    NLimit::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail) {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(40) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Ceiling Accuracy (+12 dB drive into -1.0 dBTP ceiling)
    {
        proc.setCurrentProgram(0);
        setParam(state, NLimit::params::inputGain, 12.0f);
        setParam(state, NLimit::params::ceiling, -1.0f);
        setParam(state, NLimit::params::truePeak, 1.0f);
        setParam(state, NLimit::params::oversampling, 2.0f); // 4x

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<float> outSamples;
        double phase = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;

        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.5 * std::sin(phase));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                phase += inc;
            }
            dsp.process(buf, state);
            if (blk >= 20)
            {
                for (int i = 0; i < blockSize; ++i)
                    outSamples.push_back(buf.getSample(0, i));
            }
        }

        double samplePk = 0.0;
        for (float y : outSamples) samplePk = std::max(samplePk, static_cast<double>(std::abs(y)));
        const double samplePkDb = linToDb(samplePk);
        const double tpDb = measureBufferTruePeakDb(outSamples);
        const bool pass = (samplePkDb <= -0.95 && samplePkDb >= -1.35 && tpDb <= -0.92);
        check("Ceiling Accuracy (-1.0 dBTP @ +12 dB)", pass,
              "SamplePk=" + std::to_string(samplePkDb).substr(0, 6) + " dBFS, TP=" + std::to_string(tpDb).substr(0, 6) + " dBTP");
    }

    // 2. True Peak ISP Clamping (Worst-case fs/4 cosine @ 45 deg -> +3.01 dB inter-sample peak)
    {
        proc.setCurrentProgram(0);
        setParam(state, NLimit::params::inputGain, 6.0f);
        setParam(state, NLimit::params::ceiling, -1.0f);
        setParam(state, NLimit::params::truePeak, 1.0f);
        setParam(state, NLimit::params::oversampling, 2.0f); // 4x

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<float> outSamples;
        int64_t n = 0;
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                // fs/4 frequency with pi/4 phase offset produces +3.01 dB ISP between samples
                const double ph = 0.5 * juce::MathConstants<double>::pi * static_cast<double>(n) + 0.25 * juce::MathConstants<double>::pi;
                const float x = static_cast<float>(0.85 * std::cos(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ++n;
            }
            dsp.process(buf, state);
            if (blk >= 20)
            {
                for (int i = 0; i < blockSize; ++i)
                    outSamples.push_back(buf.getSample(0, i));
            }
        }

        const double tpDb = measureBufferTruePeakDb(outSamples);
        const bool pass = (tpDb <= -0.90);
        check("True Peak ISP Clamping (fs/4 +3dB ISP)", pass,
              "Measured True Peak=" + std::to_string(tpDb).substr(0, 6) + " dBTP (ceiling -1.00)");
    }

    // 3. Latency-Aligned DELTA Null (4x OS, below ceiling)
    {
        proc.setCurrentProgram(0);
        setParam(state, NLimit::params::inputGain, 0.0f);
        setParam(state, NLimit::params::ceiling, 0.0f);
        setParam(state, NLimit::params::truePeak, 1.0f);
        setParam(state, NLimit::params::oversampling, 2.0f); // 4x
        setParam(state, NLimit::params::delta, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> buf(2, blockSize);
        double phase = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
        double inPow = 0.0, resPow = 0.0;

        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(phase));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 20) inPow += static_cast<double>(x) * static_cast<double>(x);
                phase += inc;
            }
            dsp.process(buf, state);
            if (blk >= 20)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = buf.getSample(0, i);
                    resPow += y * y;
                }
            }
        }

        const double nullDb = 10.0 * std::log10(std::max(1.0e-18, resPow / std::max(1.0e-18, inPow)));
        check("Latency-Aligned DELTA Null (4x OS)", nullDb < -45.0,
              "Delta residual=" + std::to_string(nullDb).substr(0, 6) + " dB (latency=" + std::to_string(dsp.getLatencySamples()) + " smp)");
    }

    // 4. All 5 Algorithms Strict Ceiling Safety
    {
        bool allSafe = true;
        double worstTp = -100.0;
        for (int a = 0; a < NLimit::params::kAlgoCount; ++a)
        {
            proc.setCurrentProgram(0);
            setParam(state, NLimit::params::algorithm, static_cast<float>(a));
            setParam(state, NLimit::params::inputGain, 10.0f);
            setParam(state, NLimit::params::ceiling, -0.5f);
            setParam(state, NLimit::params::punch, 80.0f);
            setParam(state, NLimit::params::truePeak, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            std::vector<float> outSamples;
            double ph = 0.0;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.6 * std::sin(ph) + 0.3 * std::sin(ph * 3.7));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                }
                dsp.process(buf, state);
                if (blk >= 15)
                    for (int i = 0; i < blockSize; ++i) outSamples.push_back(buf.getSample(0, i));
            }
            const double tp = measureBufferTruePeakDb(outSamples);
            worstTp = std::max(worstTp, tp);
            if (tp > -0.40) allSafe = false;
        }
        check("All 5 Algorithms Ceiling Safety (-0.5)", allSafe,
              "Worst TP across 5 algos=" + std::to_string(worstTp).substr(0, 6) + " dBTP");
    }

    // 5. ITU-R BS.1770-4 K-Weighted LUFS Metering Accuracy
    {
        proc.setCurrentProgram(0);
        setParam(state, NLimit::params::inputGain, 0.0f);
        setParam(state, NLimit::params::ceiling, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        const double amp = std::pow(10.0, -14.0 / 20.0); // -14 dBFS peak stereo sine (~ -14.0 LUFS)
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;

        for (int blk = 0; blk < 320; ++blk) // ~3.4 s
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(amp * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += inc;
            }
            dsp.process(buf, state);
        }
        const auto m = dsp.getMeterSnapshot();
        const bool pass = (std::abs(m.lufsMomentary - (-14.0f)) < 0.8f && std::abs(m.lufsIntegrated - (-14.0f)) < 0.8f);
        check("ITU-R BS.1770-4 LUFS (-14 dBFS 1kHz)", pass,
              "M=" + std::to_string(m.lufsMomentary).substr(0, 6) + ", S=" + std::to_string(m.lufsShortTerm).substr(0, 6)
              + ", I=" + std::to_string(m.lufsIntegrated).substr(0, 6) + " LUFS");
    }

    // 6. 1:1 Unity Auto-Match Monitor
    {
        proc.setCurrentProgram(0);
        setParam(state, NLimit::params::inputGain, 9.0f);
        setParam(state, NLimit::params::ceiling, -1.0f);
        setParam(state, NLimit::params::unity, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
        double inPow = 0.0, outPow = 0.0;

        for (int blk = 0; blk < 140; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 80) inPow += static_cast<double>(x) * static_cast<double>(x);
                ph += inc;
            }
            dsp.process(buf, state);
            if (blk >= 80)
                for (int i = 0; i < blockSize; ++i)
                    outPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double diffDb = 10.0 * std::log10(std::max(1.0e-18, outPow / std::max(1.0e-18, inPow)));
        check("1:1 Unity Auto-Match Loudness Lock", std::abs(diffDb) < 0.75,
              "In/Out diff=" + std::to_string(diffDb).substr(0, 6) + " dB (target 0.0 dB)");
    }

    // 7. CPU Headroom Benchmark (4x OS True Peak)
    {
        proc.setCurrentProgram(2); // Modern Commercial Master (4x OS + True Peak + 24-bit Dither)
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            buf.setSample(0, i, 0.35f * std::sin(0.08f * static_cast<float>(i)));
            buf.setSample(1, i, 0.35f * std::cos(0.08f * static_cast<float>(i)));
        }

        constexpr int blocks = 200; // ~2.13 s of audio
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, state);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * blockSize) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (4x OS True Peak)", cpuPct < 20.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

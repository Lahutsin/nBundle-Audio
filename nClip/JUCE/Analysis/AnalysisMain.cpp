#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NClipProcessor.h"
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

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NClipAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Showcase Multiband Loud Master preset so all 3 bands + OLED waveform + coral clipping peaks shine!
    proc.setCurrentProgram(2); // Multiband Loud Master
    setParam(proc.getState(), NClip::params::inputDrive, 6.5f);
    setParam(proc.getState(), NClip::params::ceiling, -0.5f);

    // Feed ~4.2 seconds of punchy drum + bass + chord transients so the scrolling OLED waveform
    // shows vivid pre-clip peaks vs post-clip waveform, coral/amber clipped transients, and live meters.
    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    const int totalBlocks = static_cast<int>((4.2 * sr) / blockSize);
    int64_t sampleIdx = 0;

    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const double t = static_cast<double>(sampleIdx) / sr;
            const double beatPos = std::fmod(t * 2.2, 1.0); // ~132 BPM
            const double barPos  = std::fmod(t * 2.2, 4.0);

            // Punchy transient kick on every beat
            const double kickEnv = std::exp(-beatPos * 15.0);
            const double kickClick = std::exp(-beatPos * 85.0);
            const double kickFreq = 50.0 + 130.0 * std::exp(-beatPos * 38.0);
            const double kick = (0.56 * kickEnv + 0.24 * kickClick)
                                * std::sin(2.0 * juce::MathConstants<double>::pi * kickFreq * beatPos);

            // Sharp snare crack on beats 2 & 4
            double snare = 0.0;
            if ((barPos >= 1.0 && barPos < 2.0) || (barPos >= 3.0 && barPos < 4.0))
            {
                const double sPos = std::fmod(barPos, 1.0);
                const double sEnv = std::exp(-sPos * 22.0);
                snare = 0.44 * sEnv * (std::sin(2.0 * juce::MathConstants<double>::pi * 215.0 * t)
                                     + 0.75 * std::sin(2.0 * juce::MathConstants<double>::pi * 1840.0 * t)
                                     + 0.55 * std::sin(2.0 * juce::MathConstants<double>::pi * 4920.0 * t));
            }

            // Offbeat hi-hat transient ticks
            const double hatPos = std::fmod(t * 4.4, 1.0);
            const double hat = 0.14 * std::exp(-hatPos * 42.0)
                               * (std::sin(2.0 * juce::MathConstants<double>::pi * 6420.0 * t)
                                + 0.8 * std::sin(2.0 * juce::MathConstants<double>::pi * 9130.0 * t));

            // Dynamic synth bed
            const double swell = 0.55 + 0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 0.4 * t);
            const double padL = swell * (0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                                       + 0.09 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                                       + 0.07 * std::sin(2.0 * juce::MathConstants<double>::pi * 329.6 * t)
                                       + 0.05 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.3 * t));
            const double padR = swell * (0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.4 * t)
                                       + 0.09 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.7 * t)
                                       + 0.07 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.1 * t)
                                       + 0.05 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.2 * t));

            buf.setSample(0, i, static_cast<float>(kick + snare + hat + padL));
            buf.setSample(1, i, static_cast<float>(kick + snare * 0.94 + hat * 0.9 + padR));
            ++sampleIdx;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NClipAudioProcessorEditor*>(editor.get()))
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

    std::cout << "=== nClip Offline DSP Verification Suite ===\n\n";

    NClipAudioProcessor proc;
    auto& state = proc.getState();
    NClip::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail) {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(40) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. All 5 Clipping Modes Ceiling Safety (-1.0 dBFS @ +12 dB drive)
    {
        bool allSafe = true;
        double worstPeakDb = -100.0;
        for (int m = 0; m < NClip::params::kModeCount; ++m)
        {
            proc.setCurrentProgram(0);
            setParam(state, NClip::params::clipMode, static_cast<float>(m));
            setParam(state, NClip::params::inputDrive, 12.0f);
            setParam(state, NClip::params::ceiling, -1.0f);
            setParam(state, NClip::params::oversampling, 2.0f); // 4x

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double ph = 0.0;
            double pk = 0.0;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.55 * std::sin(ph) + 0.25 * std::sin(ph * 3.1));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                }
                dsp.process(buf, state);
                if (blk >= 15)
                    for (int i = 0; i < blockSize; ++i)
                        pk = std::max(pk, static_cast<double>(std::abs(buf.getSample(0, i))));
            }
            const double pkDb = linToDb(pk);
            worstPeakDb = std::max(worstPeakDb, pkDb);
            if (pkDb > -0.25) allSafe = false;
        }
        check("All 5 Clip Modes Ceiling Control (-1 dB)", allSafe,
              "Worst peak=" + std::to_string(worstPeakDb).substr(0, 6) + " dBFS");
    }

    // 2. Latency-Aligned DELTA Null (4x OS, below ceiling)
    {
        proc.setCurrentProgram(0);
        setParam(state, NClip::params::clipMode, 0.0f); // HARD
        setParam(state, NClip::params::knee, 0.0f);
        setParam(state, NClip::params::inputDrive, 0.0f);
        setParam(state, NClip::params::ceiling, 0.0f);
        setParam(state, NClip::params::oversampling, 2.0f); // 4x
        setParam(state, NClip::params::delta, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
        double inPow = 0.0, resPow = 0.0;
        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 15) inPow += static_cast<double>(x) * static_cast<double>(x);
                ph += inc;
            }
            dsp.process(buf, state);
            if (blk >= 15)
                for (int i = 0; i < blockSize; ++i)
                    resPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double nullDb = 10.0 * std::log10(std::max(1.0e-18, resPow / std::max(1.0e-18, inPow)));
        check("Latency-Aligned DELTA Null (4x OS)", nullDb < -50.0,
              "Residual=" + std::to_string(nullDb).substr(0, 6) + " dB (latency=" + std::to_string(dsp.getLatencySamples()) + " smp)");
    }

    // 3. K-Weighted 1:1 Auto-Gain Loudness Lock
    {
        proc.setCurrentProgram(0);
        setParam(state, NClip::params::inputDrive, 10.0f);
        setParam(state, NClip::params::ceiling, -1.0f);
        setParam(state, NClip::params::autoGain, 1.0f);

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
                const float x = static_cast<float>(0.22 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 90) inPow += static_cast<double>(x) * static_cast<double>(x);
                ph += inc;
            }
            dsp.process(buf, state);
            if (blk >= 90)
                for (int i = 0; i < blockSize; ++i)
                    outPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double diffDb = 10.0 * std::log10(std::max(1.0e-18, outPow / std::max(1.0e-18, inPow)));
        check("K-Weighted 1:1 Auto-Gain Lock", std::abs(diffDb) < 0.75,
              "In/Out diff=" + std::to_string(diffDb).substr(0, 6) + " dB");
    }

    // 4. CPU Headroom Benchmark (Multiband 4x OS)
    {
        proc.setCurrentProgram(2); // Multiband Loud Master (4x OS)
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
        check("CPU Headroom (Multiband 4x OS)", cpuPct < 20.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    // 5. Strict Ceiling Post-OS Guard (-1.0 dBFS @ +12 dB drive, zero overshoot & finite)
    {
        bool strictOk = true;
        bool allFinite = true;
        double worstPeakDb = -100.0;
        for (int m = 0; m < NClip::params::kModeCount; ++m)
        {
            proc.setCurrentProgram(0);
            setParam(state, NClip::params::clipMode, static_cast<float>(m));
            setParam(state, NClip::params::inputDrive, 12.0f);
            setParam(state, NClip::params::ceiling, -1.0f);
            setParam(state, NClip::params::strictCeiling, 1.0f);
            setParam(state, NClip::params::oversampling, 2.0f); // 4x

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double ph = 0.0;
            double pk = 0.0;
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.65 * std::sin(ph) + 0.35 * std::sin(ph * 7.3));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, -x * 0.8f);
                    ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                }
                dsp.process(buf, state);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float s = buf.getSample(ch, i);
                        if (!std::isfinite(s)) allFinite = false;
                        if (blk >= 10) pk = std::max(pk, static_cast<double>(std::abs(s)));
                    }
            }
            const double pkDb = linToDb(pk);
            worstPeakDb = std::max(worstPeakDb, pkDb);
            if (pkDb > -0.95) strictOk = false;
        }
        check("Strict Ceiling Post-OS Guard (-1.0 dBFS)", strictOk && allFinite,
              "Worst peak=" + std::to_string(worstPeakDb).substr(0, 6) + " dBFS, finite=" + (allFinite ? "yes" : "NO"));
    }

    // 6. Latency-Aligned Bypass (PDC constant across bypass)
    {
        proc.setCurrentProgram(0);
        setParam(state, NClip::params::oversampling, 2.0f); // 4x
        setParam(state, NClip::params::bypass, 0.0f);
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        buf.clear();
        dsp.process(buf, state);
        const int activeLat = dsp.getLatencySamples();

        setParam(state, NClip::params::bypass, 1.0f);
        for (int b = 0; b < 4; ++b)
            dsp.process(buf, state);
        const int bypassLat = dsp.getLatencySamples();

        check("Latency-Aligned Bypass (PDC Constant)", activeLat > 0 && activeLat == bypassLat,
              "Active=" + std::to_string(activeLat) + " smp, Bypass=" + std::to_string(bypassLat) + " smp");
    }

    // 7. Static Gain Link (1:1 inverse compensation)
    {
        proc.setCurrentProgram(0);
        setParam(state, NClip::params::inputDrive, 6.0f);
        setParam(state, NClip::params::ceiling, 0.0f);
        setParam(state, NClip::params::knee, 0.0f);
        setParam(state, NClip::params::gainLink, 1.0f);
        setParam(state, NClip::params::autoGain, 0.0f);
        setParam(state, NClip::params::oversampling, 0.0f); // 1x

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
        double inPk = 0.0, outPk = 0.0;
        for (int blk = 0; blk < 20; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.15 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 10) inPk = std::max(inPk, static_cast<double>(std::abs(x)));
                ph += inc;
            }
            dsp.process(buf, state);
            if (blk >= 10)
                for (int i = 0; i < blockSize; ++i)
                    outPk = std::max(outPk, static_cast<double>(std::abs(buf.getSample(0, i))));
        }
        const double diffDb = std::abs(linToDb(outPk) - linToDb(inPk));
        check("Static Gain Link (1:1 Inverse Comp)", diffDb < 0.2,
              "In/Out diff=" + std::to_string(diffDb).substr(0, 5) + " dB");
    }

    // 8. Stereo LINKED / M-S + Multiband Solo/Bypass & Curves
    {
        bool ok = true;
        // 8a. LINKED mode preserves L/R gain ratio when L clips
        proc.setCurrentProgram(0);
        setParam(state, NClip::params::clipMode, 0.0f);
        setParam(state, NClip::params::stereoMode, 2.0f); // LINKED
        setParam(state, NClip::params::inputDrive, 12.0f);
        setParam(state, NClip::params::ceiling, -1.0f);
        setParam(state, NClip::params::oversampling, 1.0f); // 2x
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        double pkL = 0.0, pkR = 0.0;
        for (int blk = 0; blk < 20; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(std::sin(ph));
                buf.setSample(0, i, 0.6f * s);
                buf.setSample(1, i, 0.3f * s); // exact 2:1 ratio
                ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
            }
            dsp.process(buf, state);
            if (blk >= 10)
                for (int i = 0; i < blockSize; ++i)
                {
                    pkL = std::max(pkL, static_cast<double>(std::abs(buf.getSample(0, i))));
                    pkR = std::max(pkR, static_cast<double>(std::abs(buf.getSample(1, i))));
                }
        }
        const double ratio = pkL / std::max(1.0e-6, pkR);
        if (std::abs(ratio - 2.0) > 0.1) ok = false;

        // 8b. Multiband Low Solo attenuates 6 kHz tone, and all 4 MB curves + M/S produce finite audio
        double soloAttenDb = 0.0;
        for (int curve = 0; curve < NClip::params::kMbCurveCount; ++curve)
        {
            proc.setCurrentProgram(2); // Multiband
            setParam(state, NClip::params::mbCurve, static_cast<float>(curve));
            setParam(state, NClip::params::stereoMode, 1.0f); // M/S
            setParam(state, NClip::params::lowSolo, 1.0f);
            setParam(state, NClip::params::lowXover, 160.0f);
            dsp.prepare(spec);
            double hiPk = 0.0;
            for (int blk = 0; blk < 15; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = static_cast<float>(0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * (blk * blockSize + i) / sr));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s * 0.7f);
                }
                dsp.process(buf, state);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float v = buf.getSample(ch, i);
                        if (!std::isfinite(v)) ok = false;
                        if (blk >= 8 && ch == 0) hiPk = std::max(hiPk, static_cast<double>(std::abs(v)));
                    }
            }
            if (curve == 0) soloAttenDb = linToDb(hiPk / 0.4);
        }
        if (soloAttenDb > -24.0) ok = false;

        check("Stereo LINKED/M-S + MB Solo & Curves", ok,
              "LINKED ratio=" + std::to_string(ratio).substr(0, 4) + " (exp 2.0), LowSolo@6kHz=" + std::to_string(soloAttenDb).substr(0, 6) + " dB");
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

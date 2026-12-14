#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NModProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

int renderScreenshot(const juce::String& outPath, int presetIndex = 0)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NModAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    // Showcase requested preset (default 0 = "Juno 60 Lush Chorus")
    proc.setCurrentProgram(juce::jlimit(0, std::max(0, proc.getNumPrograms() - 1), presetIndex));

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    for (int blk = 0; blk < 45; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double sL = 0.40 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                            + 0.24 * std::sin(2.0 * juce::MathConstants<double>::pi * 554.37 * t)
                            + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 1318.5 * t);
            const double sR = 0.38 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t + 0.3)
                            + 0.22 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.25 * t)
                            + 0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 1760.0 * t);
            buf.setSample(0, i, static_cast<float>(sL));
            buf.setSample(1, i, static_cast<float>(sR));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NModAudioProcessorEditor*>(editor.get()))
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
        {
            const int presetIdx = (i + 2 < argc) ? juce::String(argv[i + 2]).getIntValue() : 0;
            return renderScreenshot(argv[i + 1], presetIdx);
        }
    }

    std::cout << "=== nMod Offline DSP Verification Suite ===\n\n";

    NModAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 256;
    proc.prepareToPlay(sr, blockSize);
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail)
    {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(38) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. All 15 Factory Presets stability (no NaN / Inf / blowup)
    {
        bool allClean = true;
        float maxPeak = 0.0f;
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        for (int p = 0; p < proc.getNumPrograms(); ++p)
        {
            proc.setCurrentProgram(p);
            double ph = 0.0;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = ph / sr;
                    const float s = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * t)
                                                     + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 880.0 * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float v = buf.getSample(ch, i);
                        if (!std::isfinite(v) || std::abs(v) > 8.0f)
                            allClean = false;
                        maxPeak = std::max(maxPeak, std::abs(v));
                    }
                }
            }
        }
        check("Factory Presets Stability (" + std::to_string(proc.getNumPrograms()) + ")", allClean, "maxPeak=" + std::to_string(maxPeak));
    }

    // 2. Dimension Mode Stereo Expansion & Mono Compatibility
    {
        proc.setCurrentProgram(1); // Dimension D Studio Wide
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double sumMidSq = 0.0, sumSideSq = 0.0;
        double ph = 0.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 20)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double l = buf.getSample(0, i);
                    const double r = buf.getSample(1, i);
                    const double m = 0.5 * (l + r);
                    const double s = 0.5 * (l - r);
                    sumMidSq  += m * m;
                    sumSideSq += s * s;
                }
            }
        }
        const double midRms  = std::sqrt(sumMidSq / (40.0 * blockSize));
        const double sideRms = std::sqrt(sumSideSq / (40.0 * blockSize));
        check("Dimension Stereo + Mono Sum", midRms > 0.20 && sideRms > 0.03,
              "midRms=" + std::to_string(midRms) + " sideRms=" + std::to_string(sideRms));
    }

    // 3. Sub-Bass HPF Mono Protection (50 Hz sine with HPF at 240 Hz stays mono)
    {
        proc.setCurrentProgram(13); // Bass-Safe Sub Chorus (HPF = 240 Hz)
        setParam(proc.getState(), NMod::params::mix, 100.0f);
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double sumMidSq = 0.0, sumSideSq = 0.0;
        double ph = 0.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 50.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 25)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double l = buf.getSample(0, i);
                    const double r = buf.getSample(1, i);
                    const double m = 0.5 * (l + r);
                    const double s = 0.5 * (l - r);
                    sumMidSq  += m * m;
                    sumSideSq += s * s;
                }
            }
        }
        const double midRms  = std::sqrt(sumMidSq / (35.0 * blockSize));
        const double sideRms = std::sqrt(sumSideSq / (35.0 * blockSize));
        const double ratio   = sideRms / std::max(1.0e-6, midRms);
        check("Sub-Bass HPF Mono Protection", midRms > 0.25 && ratio < 0.08,
              "midRms=" + std::to_string(midRms) + " side/mid=" + std::to_string(ratio));
    }

    // 4. Tremolo / Auto-Pan L/R Separation at 180 deg Spread
    {
        proc.setCurrentProgram(10); // Hypnotic 1/8 Stereo Auto-Pan (180 deg)
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double maxDiff = 0.0;
        double ph = 0.0;
        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            for (int i = 0; i < blockSize; ++i)
                maxDiff = std::max(maxDiff, static_cast<double>(std::abs(buf.getSample(0, i) - buf.getSample(1, i))));
        }
        check("Auto-Pan 180-deg Separation", maxDiff > 0.25, "maxLRDiff=" + std::to_string(maxDiff));
    }

    // 5. True Through-Zero Flanger Cancellation (delayed dry vs wet crossing 0 ms)
    {
        proc.setCurrentProgram(3); // Through-Zero Tape Jet
        auto& st = proc.getState();
        setParam(st, NMod::params::tzf, 1.0f);
        setParam(st, NMod::params::rate, 2.0f);
        setParam(st, NMod::params::depth, 85.0f);
        setParam(st, NMod::params::feedback, -40.0f);
        setParam(st, NMod::params::voices, 0.0f); // 1 flanger tap
        setParam(st, NMod::params::spread, 0.0f);
        setParam(st, NMod::params::warmth, 0.0f);
        setParam(st, NMod::params::hpf, 20.0f);
        setParam(st, NMod::params::width, 100.0f);
        setParam(st, NMod::params::mix, 50.0f);

        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        double minWinRms = 10.0;
        double maxWinRms = 0.0;
        double ph = 0.0;
        // Run 1.0 s (750 blocks of 64 samples) so LFO crosses 0 ms multiple times
        for (int blk = 0; blk < 750; ++blk)
        {
            for (int i = 0; i < 64; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 40)
            {
                double sq = 0.0;
                for (int i = 0; i < 64; ++i)
                {
                    const double v = buf.getSample(0, i);
                    sq += v * v;
                }
                const double rms = std::sqrt(sq / 64.0);
                minWinRms = std::min(minWinRms, rms);
                maxWinRms = std::max(maxWinRms, rms);
            }
        }
        const double nullDb = 20.0 * std::log10(std::max(1.0e-6, minWinRms) / std::max(1.0e-6, maxWinRms));
        check("Through-Zero Flanger Null", nullDb < -12.0,
              "minRms=" + std::to_string(minWinRms) + " maxRms=" + std::to_string(maxWinRms) + " nullDb=" + std::to_string(nullDb));
    }

    // 6. Envelope Follower (envMod) Dynamic Modulation
    {
        proc.setCurrentProgram(0);
        auto& st = proc.getState();
        setParam(st, NMod::params::envMod, 100.0f);
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 20; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(0.6 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
        }
        const auto m = proc.getDsp().getMeters();
        check("Envelope Follower Tracking", m.envModPct > 99.0f && m.dynEnv > 0.4f,
              "envModPct=" + std::to_string(m.envModPct) + " dynEnv=" + std::to_string(m.dynEnv));
    }

    // 7. TZF Sub-Bass Phase Alignment & Latency Reporting
    {
        proc.setCurrentProgram(3); // Through-Zero Tape Jet
        auto& st = proc.getState();
        setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModeFlanger));
        setParam(st, NMod::params::tzf, 1.0f);
        setParam(st, NMod::params::hpf, 240.0f);
        setParam(st, NMod::params::mix, 50.0f);
        setParam(st, NMod::params::warmth, 0.0f);
        setParam(st, NMod::params::output, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double sumSq = 0.0;
        double ph = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 60.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 15)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double v = buf.getSample(0, i);
                    sumSq += v * v;
                }
            }
        }
        const double subRms = std::sqrt(sumSq / (25.0 * blockSize));
        const int latTzfOn = proc.getDsp().getCurrentLatencySamples();

        setParam(st, NMod::params::tzf, 0.0f);
        proc.processBlock(buf, midi);
        const int latTzfOff = proc.getDsp().getCurrentLatencySamples();

        // 0.5 peak sine has 0.3535 RMS; phase-aligned 60 Hz sub-bass should stay > 0.30 RMS
        check("TZF Sub-Bass Alignment & Latency",
              subRms > 0.30 && latTzfOn == 125 && latTzfOff == 0,
              "subRms=" + std::to_string(subRms) + " latOn=" + std::to_string(latTzfOn) + " latOff=" + std::to_string(latTzfOff));
    }

    // 8. Smooth Bipolar Flanger Feedback Sweep Through 0% (Zero Click)
    {
        proc.setCurrentProgram(3);
        auto& st = proc.getState();
        setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModeFlanger));
        setParam(st, NMod::params::tzf, 1.0f);
        setParam(st, NMod::params::depth, 40.0f);
        setParam(st, NMod::params::mix, 50.0f);
        setParam(st, NMod::params::warmth, 0.0f);
        setParam(st, NMod::params::hpf, 20.0f);
        setParam(st, NMod::params::feedback, 20.0f);

        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        double ph = 0.0;
        float prevSample = 0.0f;
        float maxDelta = 0.0f;

        for (int blk = 0; blk < 60; ++blk)
        {
            const float fbVal = 20.0f - static_cast<float>(blk) * (40.0f / 59.0f); // +20% -> -20%
            setParam(st, NMod::params::feedback, fbVal);
            for (int i = 0; i < 64; ++i)
            {
                const float s = static_cast<float>(0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 10)
            {
                for (int i = 0; i < 64; ++i)
                {
                    const float cur = buf.getSample(0, i);
                    maxDelta = std::max(maxDelta, std::abs(cur - prevSample));
                    prevSample = cur;
                }
            }
            else
            {
                prevSample = buf.getSample(0, 63);
            }
        }
        // A 220 Hz sine of amp 0.4 has max step ~0.0115; polarity jump would cause >0.35 click
        check("Flanger Bipolar FB Zero-Click", maxDelta < 0.08f,
              "maxSampleDelta=" + std::to_string(maxDelta));
    }

    // 9. Global LFO Shapes (TRI / DRIFT) + Host ppqPosition Phase Lock
    {
        NMod::Processor testDsp;
        testDsp.prepare({ sr, static_cast<juce::uint32>(blockSize), 2 });
        auto& st = proc.getState();
        setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModeChorus));
        setParam(st, NMod::params::sync, 1.0f);
        setParam(st, NMod::params::syncDiv, 8.0f); // 1/4 note = 1.0 beat
        setParam(st, NMod::params::envMod, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        for (int shape = 0; shape < NMod::params::kLfoShapeCount; ++shape)
        {
            setParam(st, NMod::params::lfoShape, static_cast<float>(shape));
            buf.clear();
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * (i / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            testDsp.process(buf, st, 120.0, true, true, 4.25); // 0.25 of a beat -> pi/2
            for (int i = 0; i < blockSize; ++i)
                if (!std::isfinite(buf.getSample(0, i)) || !std::isfinite(buf.getSample(1, i)))
                    allFinite = false;
        }
        // Verify deterministic phase lock on seek to exact PPQ = 8.5 (0.5 beat -> pi)
        buf.clear();
        testDsp.process(buf, st, 120.0, true, true, 8.5);
        const float ph1 = testDsp.getMeters().lfoPhaseL;
        buf.clear();
        testDsp.process(buf, st, 120.0, true, true, 8.5);
        const float ph2 = testDsp.getMeters().lfoPhaseL;

        check("LFO Shapes + PPQ Phase Lock", allFinite && std::abs(ph1 - ph2) < 1.0e-5f,
              "ph1=" + std::to_string(ph1) + " ph2=" + std::to_string(ph2));
    }

    // 10. Manual/CenterFreq Parked Phaser & Pure Envelope-Phaser (Depth = 0%)
    {
        proc.setCurrentProgram(6); // Classic Phaser
        auto& st = proc.getState();
        setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModePhaser));
        setParam(st, NMod::params::depth, 0.0f);
        setParam(st, NMod::params::envMod, 0.0f);
        setParam(st, NMod::params::feedback, 60.0f);
        setParam(st, NMod::params::mix, 100.0f);
        setParam(st, NMod::params::warmth, 0.0f);

        auto measureRmsAtManual = [&](float manualPct)
        {
            setParam(st, NMod::params::centerFreq, manualPct);
            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            double ph = 0.0, sq = 0.0;
            for (int blk = 0; blk < 25; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = static_cast<float>(0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * 780.0 * (ph / sr)));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                if (blk >= 15)
                    for (int i = 0; i < blockSize; ++i)
                        sq += static_cast<double>(buf.getSample(0, i)) * buf.getSample(0, i);
            }
            return std::sqrt(sq / (10.0 * blockSize));
        };

        const double rmsLow  = measureRmsAtManual(10.0f);
        const double rmsMid  = measureRmsAtManual(50.0f); // 780 Hz parked notch!
        const double rmsHigh = measureRmsAtManual(95.0f);
        check("Parked Phaser CenterFreq", std::abs(rmsMid - rmsLow) > 0.02 || std::abs(rmsMid - rmsHigh) > 0.02,
              "rms10=" + std::to_string(rmsLow) + " rms50=" + std::to_string(rmsMid) + " rms95=" + std::to_string(rmsHigh));
    }

    // 11. Harmonic Tremolo Opposite-Phase Low/High Modulation
    {
        proc.setCurrentProgram(9); // Vintage Tube Optical Tremolo
        auto& st = proc.getState();
        setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModeTremolo));
        setParam(st, NMod::params::harmonicTrem, 1.0f);
        setParam(st, NMod::params::sync, 0.0f);
        setParam(st, NMod::params::rate, 4.0f);
        setParam(st, NMod::params::depth, 90.0f);
        setParam(st, NMod::params::spread, 0.0f);
        setParam(st, NMod::params::centerFreq, 50.0f); // ~424 Hz crossover
        setParam(st, NMod::params::warmth, 0.0f);
        setParam(st, NMod::params::mix, 100.0f);

        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        double minLow = 10.0, maxLow = 0.0;
        double ph = 0.0;
        bool finiteOk = true;
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 64; ++i)
            {
                // Low-band 120 Hz tone should modulate strongly in Harmonic Tremolo
                const float s = static_cast<float>(0.45 * std::sin(2.0 * juce::MathConstants<double>::pi * 120.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 30)
            {
                double sq = 0.0;
                for (int i = 0; i < 64; ++i)
                {
                    const float v = buf.getSample(0, i);
                    if (!std::isfinite(v)) finiteOk = false;
                    sq += static_cast<double>(v) * v;
                }
                const double rms = std::sqrt(sq / 64.0);
                minLow = std::min(minLow, rms);
                maxLow = std::max(maxLow, rms);
            }
        }
        check("Harmonic Tremolo Modulation", finiteOk && (maxLow > minLow * 2.5),
              "minLowRms=" + std::to_string(minLow) + " maxLowRms=" + std::to_string(maxLow));
    }

    // 12. Barberpole Phaser UP vs DOWN Continuous Infinite Phase Sweep
    {
        auto runBarberpole = [&](int bpMode, float& slopeOut, float& maxDeltaOut, bool& finiteOut)
        {
            NMod::Processor bpDsp;
            bpDsp.prepare({ sr, 64, 2 });
            auto& st = proc.getState();
            proc.setCurrentProgram(15); // Infinite Barberpole Ascent
            setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModePhaser));
            setParam(st, NMod::params::barberpole, static_cast<float>(bpMode));
            setParam(st, NMod::params::rate, 2.0f);
            setParam(st, NMod::params::depth, 82.0f);
            setParam(st, NMod::params::feedback, 68.0f);
            setParam(st, NMod::params::spread, 0.0f);
            setParam(st, NMod::params::warmth, 0.0f);
            setParam(st, NMod::params::hpf, 20.0f);
            setParam(st, NMod::params::mix, 100.0f);

            juce::AudioBuffer<float> buf(2, 64);
            std::vector<float> out;
            out.reserve(64 * 1200);
            double ph = 0.0;
            finiteOut = true;
            maxDeltaOut = 0.0f;
            float prev = 0.0f;
            float lfoA = 0.0f, lfoB = 0.0f;

            // 1.6 seconds (1200 blocks of 64 samples) covers >3 full wraparound cycles at 2 Hz
            for (int blk = 0; blk < 1200; ++blk)
            {
                for (int i = 0; i < 64; ++i)
                {
                    const double t = ph / sr;
                    const float s = static_cast<float>(0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                                                     + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t)
                                                     + 0.15 * std::sin(2.0 * juce::MathConstants<double>::pi * 1540.0 * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                bpDsp.process(buf, st, 120.0);
                if (blk == 50) lfoA = bpDsp.getMeters().lfoValL;
                if (blk == 70) lfoB = bpDsp.getMeters().lfoValL;

                for (int i = 0; i < 64; ++i)
                {
                    const float v = buf.getSample(0, i);
                    if (!std::isfinite(v) || std::abs(v) > 6.0f) finiteOut = false;
                    if (blk >= 30)
                        maxDeltaOut = std::max(maxDeltaOut, std::abs(v - prev));
                    prev = v;
                    out.push_back(v);
                }
            }
            slopeOut = lfoB - lfoA;
            return out;
        };

        float slopeUp = 0.0f, slopeDn = 0.0f;
        float maxDeltaUp = 0.0f, maxDeltaDn = 0.0f;
        bool finUp = true, finDn = true;
        const auto outUp = runBarberpole(NMod::params::kBarberpoleUp, slopeUp, maxDeltaUp, finUp);
        const auto outDn = runBarberpole(NMod::params::kBarberpoleDown, slopeDn, maxDeltaDn, finDn);

        double diffSq = 0.0;
        for (size_t i = 2000; i < outUp.size(); ++i)
        {
            const double d = static_cast<double>(outUp[i]) - static_cast<double>(outDn[i]);
            diffSq += d * d;
        }
        const double diffRms = std::sqrt(diffSq / static_cast<double>(outUp.size() - 2000));
        check("Barberpole Phaser UP vs DOWN",
              finUp && finDn && slopeUp > 0.05f && slopeDn < -0.05f && diffRms > 0.02 && maxDeltaUp < 0.35f && maxDeltaDn < 0.35f,
              "slopeUp=" + std::to_string(slopeUp) + " slopeDn=" + std::to_string(slopeDn)
              + " diffRms=" + std::to_string(diffRms) + " maxDelta=" + std::to_string(std::max(maxDeltaUp, maxDeltaDn)));
    }

    // 13. External Sidechain Bus + Envelope Ducking Inversion
    {
        juce::AudioProcessor::BusesLayout scLayout;
        scLayout.inputBuses.add(juce::AudioChannelSet::stereo());
        scLayout.inputBuses.add(juce::AudioChannelSet::stereo());
        scLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool busSupported = proc.isBusesLayoutSupported(scLayout);

        auto measureTremRange = [&](bool extScOn, bool envDuckOn, float scAmp, float& dynEnvOut)
        {
            NMod::Processor scDsp;
            scDsp.prepare({ sr, 64, 2 });
            auto& st = proc.getState();
            proc.setCurrentProgram(9); // Vintage Optical Tremolo
            setParam(st, NMod::params::mode, static_cast<float>(NMod::params::kModeTremolo));
            setParam(st, NMod::params::harmonicTrem, 0.0f);
            setParam(st, NMod::params::rate, 5.0f);
            setParam(st, NMod::params::depth, 85.0f);
            setParam(st, NMod::params::envMod, 100.0f);
            setParam(st, NMod::params::extSc, extScOn ? 1.0f : 0.0f);
            setParam(st, NMod::params::envInvert, envDuckOn ? 1.0f : 0.0f);
            setParam(st, NMod::params::spread, 0.0f);
            setParam(st, NMod::params::warmth, 0.0f);
            setParam(st, NMod::params::mix, 100.0f);

            juce::AudioBuffer<float> mainBuf(2, 64);
            juce::AudioBuffer<float> scBuf(2, 64);
            double minRms = 10.0, maxRms = 0.0;
            double ph = 0.0;
            for (int blk = 0; blk < 300; ++blk)
            {
                for (int i = 0; i < 64; ++i)
                {
                    const double t = ph / sr;
                    const float mainS = static_cast<float>(0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                    const float scS   = static_cast<float>(scAmp * std::sin(2.0 * juce::MathConstants<double>::pi * 100.0 * t));
                    mainBuf.setSample(0, i, mainS);
                    mainBuf.setSample(1, i, mainS);
                    scBuf.setSample(0, i, scS);
                    scBuf.setSample(1, i, scS);
                    ph += 1.0;
                }
                scDsp.process(mainBuf, st, 120.0, false, false, 0.0, &scBuf);
                if (blk >= 60)
                {
                    double sq = 0.0;
                    for (int i = 0; i < 64; ++i)
                    {
                        const double v = mainBuf.getSample(0, i);
                        sq += v * v;
                    }
                    const double rms = std::sqrt(sq / 64.0);
                    minRms = std::min(minRms, rms);
                    maxRms = std::max(maxRms, rms);
                }
            }
            dynEnvOut = scDsp.getMeters().dynEnv;
            return maxRms - minRms;
        };

        float envBoost = 0.0f, envDuck = 0.0f, envSilentSc = 0.0f;
        const double rangeBoost    = measureTremRange(true, false, 0.8f, envBoost);
        const double rangeDuck     = measureTremRange(true, true,  0.8f, envDuck);
        (void) measureTremRange(true, false, 0.0f, envSilentSc);

        check("Ext Sidechain + Env Ducking",
              busSupported && envBoost > 0.5f && envDuck > 0.5f && envSilentSc < 0.02f && rangeDuck < rangeBoost * 0.45,
              "busOk=" + std::to_string(busSupported ? 1 : 0) + " envSc=" + std::to_string(envDuck)
              + " envZero=" + std::to_string(envSilentSc) + " boostRng=" + std::to_string(rangeBoost)
              + " duckRng=" + std::to_string(rangeDuck));
    }

    // 14. BBD Compander Warmth (Chorus / Dimension / Flanger) Clean & Musical HF Glue
    {
        auto measureChorusWarmth = [&](float warmthVal, bool& finiteOut, float& peakOut)
        {
            NMod::Processor wDsp;
            wDsp.prepare({ sr, static_cast<juce::uint32>(blockSize), 2 });
            auto& st = proc.getState();
            proc.setCurrentProgram(0); // Juno 60 Lush Chorus
            setParam(st, NMod::params::warmth, warmthVal);
            setParam(st, NMod::params::mix, 100.0f);
            setParam(st, NMod::params::hpf, 20.0f);

            juce::AudioBuffer<float> buf(2, blockSize);
            double ph = 0.0, sq = 0.0;
            finiteOut = true;
            peakOut = 0.0f;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = ph / sr;
                    // 7 kHz tone to test BBD compander de-emphasis + LPF smoothness
                    const float s = static_cast<float>(0.65 * std::sin(2.0 * juce::MathConstants<double>::pi * 7000.0 * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                wDsp.process(buf, st, 120.0);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float v = buf.getSample(0, i);
                    if (!std::isfinite(v) || std::abs(v) > 4.0f) finiteOut = false;
                    peakOut = std::max(peakOut, std::abs(v));
                    if (blk >= 15) sq += static_cast<double>(v) * v;
                }
            }
            return std::sqrt(sq / (25.0 * blockSize));
        };

        bool fin0 = true, fin100 = true;
        float pk0 = 0.0f, pk100 = 0.0f;
        const double rms0   = measureChorusWarmth(0.0f,   fin0,   pk0);
        const double rms100 = measureChorusWarmth(100.0f, fin100, pk100);
        check("BBD Compander Warmth Glue",
              fin0 && fin100 && rms100 < rms0 * 0.55 && pk100 < 2.0f,
              "rms0=" + std::to_string(rms0) + " rms100=" + std::to_string(rms100) + " peak100=" + std::to_string(pk100));
    }

    std::cout << "\nResult: " << (failures == 0 ? "ALL CHECKS PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures == 0 ? 0 : 1;
}

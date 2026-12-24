#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NSubProcessor.h"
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

    NSubAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Showcase preset: Deep 808 Sub Weight (index 1)
    proc.setCurrentProgram(1);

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
            const double kickEnv = std::exp(-beat * 6.5);

            // 60 Hz bass fundamental + 120 Hz harmonic + punchy kick transient
            const double bass = 0.42 * std::sin(nbundle::dsp::kTwoPi * 60.0 * t)
                              + 0.16 * std::sin(nbundle::dsp::kTwoPi * 120.0 * t);
            const double kick = 0.30 * kickEnv * std::sin(nbundle::dsp::kTwoPi * (56.0 + 34.0 * kickEnv) * t);
            const double topL = 0.08 * std::sin(nbundle::dsp::kTwoPi * 240.0 * t);
            const double topR = 0.08 * std::sin(nbundle::dsp::kTwoPi * 242.0 * t);

            buf.setSample(0, i, static_cast<float>(bass + kick + topL));
            buf.setSample(1, i, static_cast<float>(bass + kick + topR));
            ++sampleIdx;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NSubAudioProcessorEditor*>(editor.get()))
    {
        for (int k = 0; k < 8; ++k)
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

double measureTonePower(const std::vector<double>& signal, double sr, double targetHz)
{
    double re = 0.0, im = 0.0;
    const size_t n = signal.size();
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 * (1.0 - std::cos(nbundle::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(n - 1)));
        const double ang = nbundle::dsp::kTwoPi * targetHz * static_cast<double>(i) / sr;
        re += signal[i] * w * std::cos(ang);
        im -= signal[i] * w * std::sin(ang);
    }
    const double mag = 2.0 * std::sqrt(re * re + im * im) / (0.5 * static_cast<double>(n));
    return 20.0 * std::log10(std::max(1.0e-9, mag));
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    std::cout << "=== nSub Offline DSP Verification Suite ===\n\n";

    NSubAudioProcessor proc;
    auto& state = proc.getState();
    NSub::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail)
    {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(42) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Sub-Octave Generator (60 Hz input -> 30 Hz sub-octave generation)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 90.0f);
        setParam(state, NSub::params::subLevel, 80.0f);
        setParam(state, NSub::params::subLp, 60.0f);
        setParam(state, NSub::params::harmonics, 0.0f);
        setParam(state, NSub::params::hpfOn, 0.0f);
        setParam(state, NSub::params::soloLow, 1.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<double> captured;
        captured.reserve(40 * blockSize);
        double ph = 0.0;
        bool allFinite = true;

        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 60.0 / sr;
            }
            dsp.process(buf, state);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                if (blk >= 20) captured.push_back(static_cast<double>(y));
            }
        }
        const double sub30Db = measureTonePower(captured, sr, 30.0);
        check("Sub-Octave Generator (60Hz -> 30Hz)", allFinite && sub30Db > -24.0,
              "30 Hz level=" + std::to_string(sub30Db).substr(0, 6) + " dBFS");
    }

    // 2. Psychoacoustic Upper Harmonics (60 Hz input -> 120 Hz & 180 Hz above crossover)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 80.0f);
        setParam(state, NSub::params::subLevel, 0.0f);
        setParam(state, NSub::params::harmonics, 85.0f);
        setParam(state, NSub::params::oddEven, 0.0f);
        setParam(state, NSub::params::harmCutoff, 300.0f);
        setParam(state, NSub::params::soloLow, 1.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<double> captured;
        captured.reserve(40 * blockSize);
        double ph = 0.0;

        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 60.0 / sr;
            }
            dsp.process(buf, state);
            if (blk >= 20)
                for (int i = 0; i < blockSize; ++i)
                    captured.push_back(static_cast<double>(buf.getSample(0, i)));
        }
        const double h2Db = measureTonePower(captured, sr, 120.0);
        const double h3Db = measureTonePower(captured, sr, 180.0);
        check("Psychoacoustic Harmonics (H2 + H3)", h2Db > -30.0 && h3Db > -34.0,
              "H2=" + std::to_string(h2Db).substr(0, 6) + " dB, H3=" + std::to_string(h3Db).substr(0, 6) + " dB");
    }

    // 3. Sub Mono (pure mono below crossover)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 100.0f);
        setParam(state, NSub::params::subLevel, 0.0f);
        setParam(state, NSub::params::harmonics, 0.0f);
        setParam(state, NSub::params::punch, 0.0f);
        setParam(state, NSub::params::subMono, 1.0f);
        setParam(state, NSub::params::hpfOn, 0.0f);
        setParam(state, NSub::params::soloLow, 0.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        double sideSq = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.4 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, -x); // Pure side signal at 45 Hz
                ph += nbundle::dsp::kTwoPi * 45.0 / sr;
            }
            dsp.process(buf, state);
            if (blk >= 15)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double diff = 0.5 * (buf.getSample(0, i) - buf.getSample(1, i));
                    sideSq += diff * diff;
                }
            }
        }
        const double sideDb = 10.0 * std::log10(std::max(1.0e-18, sideSq / (25.0 * blockSize)));
        check("Sub Mono LR4 (< 100 Hz Side Reject)", sideDb < -25.0,
              "45 Hz side residual=" + std::to_string(sideDb).substr(0, 6) + " dBFS");
    }

    // 4. 24 dB/oct Sub-Sonic HPF Rumble Rejection
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::subLevel, 0.0f);
        setParam(state, NSub::params::harmonics, 0.0f);
        setParam(state, NSub::params::punch, 0.0f);
        setParam(state, NSub::params::hpfOn, 1.0f);
        setParam(state, NSub::params::hpfFreq, 38.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        double inSq = 0.0, outSq = 0.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.4 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 25) inSq += static_cast<double>(x) * static_cast<double>(x);
                ph += nbundle::dsp::kTwoPi * 12.0 / sr;
            }
            dsp.process(buf, state);
            if (blk >= 25)
                for (int i = 0; i < blockSize; ++i)
                    outSq += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double attenDb = 10.0 * std::log10(std::max(1.0e-18, outSq / std::max(1.0e-18, inSq)));
        check("Sub-Sonic 24dB/oct HPF (12Hz @ 38Hz)", attenDb < -28.0,
              "12 Hz attenuation=" + std::to_string(attenDb).substr(0, 6) + " dB");
    }

    // 5. Phase Alignment (1st-order allpass phase rotator: 0 deg vs 180 deg cancels, 90 deg finite & preserves level)
    {
        auto runSubWithPhase = [&](float phaseDeg, std::vector<double>& out) -> bool
        {
            proc.setCurrentProgram(0);
            setParam(state, NSub::params::xoverFreq, 90.0f);
            setParam(state, NSub::params::subLevel, 80.0f);
            setParam(state, NSub::params::subLp, 72.0f);
            setParam(state, NSub::params::subPhase, phaseDeg);
            setParam(state, NSub::params::harmonics, 0.0f);
            setParam(state, NSub::params::hpfOn, 0.0f);
            setParam(state, NSub::params::soloLow, 1.0f);
            setParam(state, NSub::params::autoGain, 0.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            out.clear();
            out.reserve(40 * blockSize);
            double ph = 0.0;
            bool allFinite = true;

            for (int blk = 0; blk < 60; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.45 * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += nbundle::dsp::kTwoPi * 60.0 / sr;
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) allFinite = false;
                    if (blk >= 20) out.push_back(static_cast<double>(y));
                }
            }
            return allFinite;
        };

        std::vector<double> sub0, sub90, sub180;
        const bool fin0   = runSubWithPhase(0.0f, sub0);
        const bool fin90  = runSubWithPhase(90.0f, sub90);
        const bool fin180 = runSubWithPhase(180.0f, sub180);

        double sumSq0 = 0.0, sumSq90 = 0.0, diffSq0180 = 0.0;
        for (size_t i = 0; i < sub0.size(); ++i)
        {
            sumSq0     += sub0[i] * sub0[i];
            sumSq90    += sub90[i] * sub90[i];
            const double s = sub0[i] + sub180[i];
            diffSq0180 += s * s;
        }
        const double cancelDb = 10.0 * std::log10(std::max(1.0e-18, diffSq0180 / std::max(1.0e-18, sumSq0)));
        const double levelDiffDb = std::abs(10.0 * std::log10(std::max(1.0e-18, sumSq90 / std::max(1.0e-18, sumSq0))));
        check("Sub Phase Rotator (0/90/180 deg)", fin0 && fin90 && fin180 && cancelDb < -40.0 && levelDiffDb < 0.5,
              "0+180 cancel=" + std::to_string(cancelDb).substr(0, 6) + " dB, 90d mag delta=" + std::to_string(levelDiffDb).substr(0, 4) + " dB");
    }

    // 6. Phase-Matched DELTA Null & Parallel Mix=50% Zero Phase Notch at xoverFreq
    {
        auto runXoverTone = [&](bool useDelta, float mixPct) -> double
        {
            proc.setCurrentProgram(0);
            setParam(state, NSub::params::xoverFreq, 80.0f);
            setParam(state, NSub::params::subLevel, 0.0f);
            setParam(state, NSub::params::harmonics, 0.0f);
            setParam(state, NSub::params::punch, 0.0f);
            setParam(state, NSub::params::subTight, 0.0f);
            setParam(state, NSub::params::origBass, 0.0f);
            setParam(state, NSub::params::subMono, 0.0f);
            setParam(state, NSub::params::hpfOn, 0.0f);
            setParam(state, NSub::params::soloLow, 0.0f);
            setParam(state, NSub::params::autoGain, 0.0f);
            setParam(state, NSub::params::delta, useDelta ? 1.0f : 0.0f);
            setParam(state, NSub::params::mix, mixPct);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double ph = 0.0, inSq = 0.0, outSq = 0.0;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.4 * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    if (blk >= 15) inSq += static_cast<double>(x) * static_cast<double>(x);
                    ph += nbundle::dsp::kTwoPi * 80.0 / sr;
                }
                dsp.process(buf, state);
                if (blk >= 15)
                    for (int i = 0; i < blockSize; ++i)
                        outSq += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
            }
            return 10.0 * std::log10(std::max(1.0e-18, outSq / std::max(1.0e-18, inSq)));
        };

        const double deltaNullDb = runXoverTone(true, 100.0f);
        const double mix50Db     = runXoverTone(false, 50.0f);
        check("DELTA Null & Mix=50% No Phase Notch", deltaNullDb < -80.0 && std::abs(mix50Db) < 0.15,
              "DELTA=" + std::to_string(deltaNullDb).substr(0, 6) + " dB, Mix50=" + std::to_string(mix50Db).substr(0, 5) + " dB");
    }

    // 7. PLL SYNTH & RESONATOR Sub Engines
    {
        auto testEngine = [&](int modeIdx, float targetHz, float subLpHz) -> std::pair<bool, double>
        {
            proc.setCurrentProgram(0);
            setParam(state, NSub::params::xoverFreq, 90.0f);
            setParam(state, NSub::params::subMode, static_cast<float>(modeIdx));
            setParam(state, NSub::params::subLevel, 80.0f);
            setParam(state, NSub::params::subLp, subLpHz);
            setParam(state, NSub::params::harmonics, 0.0f);
            setParam(state, NSub::params::hpfOn, 0.0f);
            setParam(state, NSub::params::soloLow, 1.0f);
            setParam(state, NSub::params::autoGain, 0.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            std::vector<double> captured;
            captured.reserve(40 * blockSize);
            double ph = 0.0;
            bool allFinite = true;
            for (int blk = 0; blk < 60; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.45 * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += nbundle::dsp::kTwoPi * 60.0 / sr;
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) allFinite = false;
                    if (blk >= 20) captured.push_back(static_cast<double>(y));
                }
            }
            return { allFinite, measureTonePower(captured, sr, targetHz) };
        };

        const auto [pllFin, pll30Db]   = testEngine(1, 30.0f, 60.0f);
        const auto [resoFin, reso60Db] = testEngine(2, 60.0f, 60.0f);
        check("PLL SYNTH (30Hz) & RESONATOR (60Hz)", pllFin && resoFin && pll30Db > -24.0 && reso60Db > -24.0,
              "PLL=" + std::to_string(pll30Db).substr(0, 6) + " dBFS, RESO=" + std::to_string(reso60Db).substr(0, 6) + " dBFS");
    }

    // 8. Real-Time Phase Correlation + 1-Click AUTO PHASE Alignment
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 90.0f);
        setParam(state, NSub::params::subMode, 2.0f); // RESONATOR at 60 Hz for exact same-band alignment check
        setParam(state, NSub::params::subLevel, 80.0f);
        setParam(state, NSub::params::subLp, 60.0f);
        setParam(state, NSub::params::subPhase, 180.0f); // Deliberately inverted
        setParam(state, NSub::params::harmonics, 0.0f);
        setParam(state, NSub::params::hpfOn, 0.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 60.0 / sr;
            }
            dsp.process(buf, state);
        }
        const auto beforeSnap = dsp.getMeterSnapshot();
        setParam(state, NSub::params::subPhase, std::round(beforeSnap.optimalPhaseDeg));
        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 60.0 / sr;
            }
            dsp.process(buf, state);
        }
        const auto afterSnap = dsp.getMeterSnapshot();
        check("AUTO PHASE Align & Phase Correlation", beforeSnap.phaseCorr < -0.5f && afterSnap.phaseCorr > 0.85f,
              "before=" + std::to_string(beforeSnap.phaseCorr).substr(0, 5)
              + " -> solved=" + std::to_string(static_cast<int>(std::round(beforeSnap.optimalPhaseDeg)))
              + " deg -> after=" + std::to_string(afterSnap.phaseCorr).substr(0, 5));
    }

    // 9. Orig Bass Trim (-12 dB) & Sub Tight (no high-band pumping)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 90.0f);
        setParam(state, NSub::params::subLevel, 0.0f);
        setParam(state, NSub::params::harmonics, 80.0f);
        setParam(state, NSub::params::punch, 0.0f);
        setParam(state, NSub::params::origBass, -12.0f);
        setParam(state, NSub::params::subTight, 80.0f);
        setParam(state, NSub::params::hpfOn, 0.0f);
        setParam(state, NSub::params::soloLow, 0.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<double> captured;
        captured.reserve(30 * blockSize);
        double phLo = 0.0, phHi = 0.0;
        bool allFinite = true;
        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(phLo) + 0.25 * std::sin(phHi));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                phLo += nbundle::dsp::kTwoPi * 55.0 / sr;
                phHi += nbundle::dsp::kTwoPi * 1000.0 / sr;
            }
            dsp.process(buf, state);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                if (blk >= 20) captured.push_back(static_cast<double>(y));
            }
        }
        const double hiOutDb = measureTonePower(captured, sr, 1000.0);
        const double hiInDb  = 20.0 * std::log10(0.25);
        const double hiDelta = std::abs(hiOutDb - hiInDb);
        const double loOutDb = measureTonePower(captured, sr, 55.0);
        const double loInDb  = 20.0 * std::log10(0.45);
        check("Orig Bass Trim & Sub Tight (Highs Clean)", allFinite && hiDelta < 0.25 && (loOutDb < loInDb - 6.0),
              "1kHz delta=" + std::to_string(hiDelta).substr(0, 4) + " dB, 55Hz trim=" + std::to_string(loOutDb - loInDb).substr(0, 5) + " dB");
    }

    // 10. YIN-Tracked PLL SYNTH on Distorted / Harmonic-Rich 80 Hz Bass -> Locked 40 Hz Sub (Zero Flutter)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 130.0f);
        setParam(state, NSub::params::subMode, 1.0f); // PLL SYNTH (YIN)
        setParam(state, NSub::params::subLevel, 80.0f);
        setParam(state, NSub::params::subLp, 72.0f);
        setParam(state, NSub::params::harmonics, 0.0f);
        setParam(state, NSub::params::hpfOn, 0.0f);
        setParam(state, NSub::params::soloLow, 1.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<double> captured;
        captured.reserve(45 * blockSize);
        double ph = 0.0;
        bool allFinite = true;

        for (int blk = 0; blk < 70; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                // Distorted 80 Hz 808/slap bass: strong 2nd (160 Hz) & 3rd (240 Hz) + asymmetric saturation
                const double raw = 0.45 * std::sin(ph)
                                 + 0.42 * std::sin(2.0 * ph + 0.4)
                                 + 0.25 * std::sin(3.0 * ph + 0.9);
                const float x = static_cast<float>(0.55 * std::tanh(raw * 2.2 + 0.25));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 80.0 / sr;
            }
            dsp.process(buf, state);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) allFinite = false;
                if (blk >= 25) captured.push_back(static_cast<double>(y));
            }
        }
        const double sub40Db = measureTonePower(captured, sr, 40.0);
        const double sub80Db = measureTonePower(captured, sr, 80.0);
        const double sub20Db = measureTonePower(captured, sr, 20.0);
        const bool lockedCleanly = allFinite && sub40Db > -18.0 && (sub40Db - sub80Db) > 15.0 && (sub40Db - sub20Db) > 15.0;
        check("YIN PLL Lock (Distorted 80Hz -> 40Hz)", lockedCleanly,
              "40Hz=" + std::to_string(sub40Db).substr(0, 6) + " dB, 80Hz=" + std::to_string(sub80Db).substr(0, 6)
              + " dB, 20Hz=" + std::to_string(sub20Db).substr(0, 6) + " dB");
    }

    // 11. Harmonic Order Tilt (WARM -100% vs CUT +100%: H4/H3 upper-bass tilt)
    {
        auto measureHarmTilt = [&](float shapeVal) -> std::tuple<double, double, double>
        {
            proc.setCurrentProgram(0);
            setParam(state, NSub::params::xoverFreq, 80.0f);
            setParam(state, NSub::params::subLevel, 0.0f);
            setParam(state, NSub::params::harmonics, 85.0f);
            setParam(state, NSub::params::oddEven, 0.0f);
            setParam(state, NSub::params::harmShape, shapeVal);
            setParam(state, NSub::params::harmCutoff, 380.0f);
            setParam(state, NSub::params::soloLow, 1.0f);
            setParam(state, NSub::params::autoGain, 0.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            std::vector<double> captured;
            captured.reserve(40 * blockSize);
            double ph = 0.0;
            for (int blk = 0; blk < 60; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.45 * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += nbundle::dsp::kTwoPi * 60.0 / sr;
                }
                dsp.process(buf, state);
                if (blk >= 20)
                    for (int i = 0; i < blockSize; ++i)
                        captured.push_back(static_cast<double>(buf.getSample(0, i)));
            }
            return {
                measureTonePower(captured, sr, 120.0),
                measureTonePower(captured, sr, 180.0),
                measureTonePower(captured, sr, 240.0)
            };
        };

        const auto [wH2, wH3, wH4] = measureHarmTilt(-100.0f);
        const auto [cH2, cH3, cH4] = measureHarmTilt(100.0f);
        const double warmTilt = wH4 - wH2;
        const double cutTilt  = cH4 - cH2;
        const double tiltShiftDb = cutTilt - warmTilt;
        check("Harmonic Order Tilt (WARM vs CUT H4/H2)", tiltShiftDb > 8.0 && cH4 > wH4 + 6.0 && wH2 > cH2 + 2.0,
              "WARM H2/H4=" + std::to_string(wH2).substr(0, 5) + "/" + std::to_string(wH4).substr(0, 5)
              + " dB, CUT H2/H4=" + std::to_string(cH2).substr(0, 5) + "/" + std::to_string(cH4).substr(0, 5) + " dB");
    }

    // 12. Zero-Latency Soft-Knee Sub Limiter (Ceiling Control, Mids/Highs Untouched)
    {
        auto runSubLim = [&](float ceilDb) -> std::tuple<bool, double, double, float>
        {
            proc.setCurrentProgram(0);
            setParam(state, NSub::params::xoverFreq, 90.0f);
            setParam(state, NSub::params::subLevel, 85.0f);
            setParam(state, NSub::params::subMode, 0.0f);
            setParam(state, NSub::params::harmonics, 0.0f);
            setParam(state, NSub::params::punch, 0.0f);
            setParam(state, NSub::params::subTight, 0.0f);
            setParam(state, NSub::params::subLimit, ceilDb);
            setParam(state, NSub::params::hpfOn, 0.0f);
            setParam(state, NSub::params::soloLow, 0.0f);
            setParam(state, NSub::params::autoGain, 0.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            std::vector<double> captured;
            captured.reserve(35 * blockSize);
            double phLo = 0.0, phHi = 0.0;
            double maxLowBandPeak = 0.0;
            bool allFinite = true;

            for (int blk = 0; blk < 55; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.65 * std::sin(phLo) + 0.12 * std::sin(phHi));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    phLo += nbundle::dsp::kTwoPi * 55.0 / sr;
                    phHi += nbundle::dsp::kTwoPi * 1000.0 / sr;
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) allFinite = false;
                    if (blk >= 20)
                    {
                        captured.push_back(static_cast<double>(y));
                        maxLowBandPeak = std::max(maxLowBandPeak, static_cast<double>(std::abs(y)));
                    }
                }
            }
            const double pkDb = 20.0 * std::log10(std::max(1.0e-9, maxLowBandPeak));
            const double hiDb = measureTonePower(captured, sr, 1000.0);
            return { allFinite, pkDb, hiDb, dsp.getMeterSnapshot().subLimGrDb };
        };

        const auto [offFin, offPkDb, offHiDb, offGr] = runSubLim(0.0f);
        const auto [limFin, limPkDb, limHiDb, limGr] = runSubLim(-6.0f);
        const double hiDelta = std::abs(limHiDb - offHiDb);
        const bool pass = offFin && limFin && offGr < 0.01f && limGr > 3.0f
                       && limPkDb < offPkDb - 3.5 && hiDelta < 0.15;
        check("Soft-Knee Sub Limiter (-6dB, Highs Clean)", pass,
              "OFF pk=" + std::to_string(offPkDb).substr(0, 5) + " dB -> LIM pk=" + std::to_string(limPkDb).substr(0, 5)
              + " dB (GR=" + std::to_string(limGr).substr(0, 4) + " dB, 1kHz delta=" + std::to_string(hiDelta).substr(0, 4) + " dB)");
    }

    // 13. CPU Headroom Benchmark
    {
        proc.setCurrentProgram(1);
        setParam(state, NSub::params::subMode, 1.0f); // Benchmark with YIN PLL active
        setParam(state, NSub::params::harmShape, 45.0f);
        setParam(state, NSub::params::subLimit, -4.0f);
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            buf.setSample(0, i, 0.35f * std::sin(0.01f * static_cast<float>(i)));
            buf.setSample(1, i, 0.35f * std::sin(0.01f * static_cast<float>(i)));
        }

        constexpr int blocks = 300;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, state);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * blockSize) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (Full Engine)", cpuPct < 10.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    // 14. Sub-Octave AUTO PHASE Alignment & PLL Phase-Lock Verification (f0=80 Hz -> f0/2=40 Hz)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSub::params::xoverFreq, 120.0f);
        setParam(state, NSub::params::subMode, 1.0f); // PLL SYNTH
        setParam(state, NSub::params::subLevel, 80.0f);
        setParam(state, NSub::params::subLp, 72.0f);
        setParam(state, NSub::params::subPhase, 0.0f);
        setParam(state, NSub::params::harmonics, 0.0f);
        setParam(state, NSub::params::hpfOn, 0.0f);
        setParam(state, NSub::params::autoGain, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 80.0 / sr;
            }
            dsp.process(buf, state);
        }
        const auto s1 = dsp.getMeterSnapshot();
        setParam(state, NSub::params::subPhase, std::round(s1.optimalPhaseDeg));
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.45 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                ph += nbundle::dsp::kTwoPi * 80.0 / sr;
            }
            dsp.process(buf, state);
        }
        const auto s2 = dsp.getMeterSnapshot();
        check("PLL Phase-Lock + Sub-Octave AUTO PHASE", s2.phaseCorr > 0.70f,
              "solved=" + std::to_string(static_cast<int>(std::round(s1.optimalPhaseDeg)))
              + " deg -> corr=" + std::to_string(s2.phaseCorr).substr(0, 5));
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

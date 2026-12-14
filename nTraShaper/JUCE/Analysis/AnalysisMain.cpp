#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NTraShaperProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

// Synthesize a realistic stereo drum groove (kick + snare + hats) for OLED & DSP tests
void generateDrumPattern(juce::AudioBuffer<float>& buf, double sr, int startSample)
{
    const int n = buf.getNumSamples();
    uint32_t rng = 0x12345678u + static_cast<uint32_t>(startSample);
    auto nextNoise = [&]() -> double
    {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng & 0xffffu) / 32768.0) - 1.0;
    };

    const double stepSec = 0.21; // ~142 BPM eighth-note hits
    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(startSample + i) / sr;
        const int stepIdx = static_cast<int>(std::floor(t / stepSec));
        const double localT = t - static_cast<double>(stepIdx) * stepSec;

        double sL = 0.0;
        double sR = 0.0;

        // Kick on even steps (0, 2, 4...)
        if ((stepIdx % 2) == 0)
        {
            const double pitchEnv = 52.0 + 140.0 * std::exp(-localT * 42.0);
            const double ampEnv = std::exp(-localT * 10.5) * (1.0 - std::exp(-localT * 900.0));
            const double click = std::exp(-localT * 160.0) * 0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 2400.0 * localT);
            const double body = 0.55 * ampEnv * std::sin(2.0 * juce::MathConstants<double>::pi * pitchEnv * localT);
            sL += body + click;
            sR += body + click;
        }
        else
        {
            // Snare on odd steps (1, 3, 5...)
            const double bodyEnv = std::exp(-localT * 14.0) * (1.0 - std::exp(-localT * 1200.0));
            const double noiseEnv = std::exp(-localT * 11.0) * (1.0 - std::exp(-localT * 800.0));
            const double tone = 0.34 * bodyEnv * std::sin(2.0 * juce::MathConstants<double>::pi * 210.0 * localT);
            const double nL = nextNoise();
            const double nR = nextNoise();
            sL += tone + 0.36 * noiseEnv * nL;
            sR += tone + 0.36 * noiseEnv * nR;
        }

        // Crisp hi-hat on every half-step
        const double hatT = std::fmod(t, stepSec * 0.5);
        const double hatEnv = std::exp(-hatT * 42.0) * (1.0 - std::exp(-hatT * 1800.0));
        const double hatSig = 0.14 * hatEnv * std::sin(2.0 * juce::MathConstants<double>::pi * 6800.0 * hatT) * nextNoise();
        sL += hatSig * 0.85;
        sR += hatSig * 1.15;

        buf.setSample(0, i, static_cast<float>(sL));
        if (buf.getNumChannels() > 1)
            buf.setSample(1, i, static_cast<float>(sR));
    }
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NTraShaperAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);
    proc.setCurrentProgram(0); // "Punchy 3-Band Drums"

    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;

    // Feed ~1.1 seconds of realistic percussive drum bursts so scrolling OLED is full and alive
    for (int blk = 0; blk < 104; ++blk)
    {
        generateDrumPattern(buf, sr, blk * blockSize);
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NTraShaperAudioProcessorEditor*>(editor.get()))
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

    std::cout << "=== nTraShaper Offline DSP Verification Suite ===\n\n";

    NTraShaperAudioProcessor proc;
    auto& state = proc.getState();
    constexpr double sr = 48000.0;
    constexpr int blockSize = 256;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail)
    {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(38) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Neutral 3-Band LR4 flat sum check
    {
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1); // Init Neutral
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double inRms = 0.0, outRms = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            generateDrumPattern(buf, sr, blk * blockSize);
            if (blk >= 10)
                for (int i = 0; i < blockSize; ++i)
                    inRms += buf.getSample(0, i) * buf.getSample(0, i);
            proc.processBlock(buf, midi);
            if (blk >= 10)
                for (int i = 0; i < blockSize; ++i)
                    outRms += buf.getSample(0, i) * buf.getSample(0, i);
        }
        const double diffDb = 10.0 * std::log10((outRms + 1e-12) / (inRms + 1e-12));
        check("Neutral 3-Band LR4 Unity", std::abs(diffDb) < 0.35, "RMS diff = " + std::to_string(diffDb) + " dB");
    }

    // 2. Attack boost increases transient peak
    {
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1);
        setParam(state, NTraShaper::params::mode, 0.0f); // Single
        setParam(state, NTraShaper::params::lowAttack, 80.0f);
        setParam(state, NTraShaper::params::softClip, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        float inPk = 0.0f, outPk = 0.0f;
        for (int blk = 0; blk < 30; ++blk)
        {
            generateDrumPattern(buf, sr, blk * blockSize);
            for (int i = 0; i < blockSize; ++i)
                inPk = std::max(inPk, std::abs(buf.getSample(0, i)));
            proc.processBlock(buf, midi);
            for (int i = 0; i < blockSize; ++i)
                outPk = std::max(outPk, std::abs(buf.getSample(0, i)));
        }
        const double boostDb = 20.0 * std::log10((outPk + 1e-9) / (inPk + 1e-9));
        check("Attack +80% Transient Boost", boostDb > 2.5, "Peak boost = +" + std::to_string(boostDb) + " dB");
    }

    // 3. ADAA1 Soft Clip ceiling (-0.3 dBFS)
    {
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(state, NTraShaper::params::softClip, 1.0f);
        setParam(state, NTraShaper::params::output, 12.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        float maxOut = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            generateDrumPattern(buf, sr, blk * blockSize);
            proc.processBlock(buf, midi);
            for (int i = 0; i < blockSize; ++i)
                maxOut = std::max(maxOut, std::abs(buf.getSample(0, i)));
        }
        const double maxDb = 20.0 * std::log10(std::max(1.0e-7f, maxOut));
        check("ADAA1 Soft Clip Ceiling (-0.3 dBFS)", maxDb <= -0.25, "Max peak = " + std::to_string(maxDb) + " dBFS");
    }

    // 4. All factory presets finite / zero NaN
    {
        bool allFinite = true;
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        for (int p = 0; p < proc.getNumPrograms(); ++p)
        {
            proc.prepareToPlay(sr, blockSize);
            proc.setCurrentProgram(p);
            for (int blk = 0; blk < 12; ++blk)
            {
                generateDrumPattern(buf, sr, blk * blockSize);
                proc.processBlock(buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < blockSize; ++i)
                        if (!std::isfinite(buf.getSample(ch, i)))
                            allFinite = false;
            }
        }
        check("All 14 Factory Presets Finite", allFinite, allFinite ? "Zero NaN/Inf" : "Non-finite output detected");
    }

    // 5. 1.5 ms Lookahead latency & Delta dry-wet alignment (Single mode)
    {
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1); // Init Neutral
        setParam(state, NTraShaper::params::mode, 0.0f); // Single (no LR4 all-pass phase shift)
        setParam(state, NTraShaper::params::lookahead, 1.0f);
        setParam(state, NTraShaper::params::delta, 1.0f);
        setParam(state, NTraShaper::params::softClip, 0.0f);
        setParam(state, NTraShaper::params::autoGain, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double deltaRms = 0.0;
        for (int blk = 0; blk < 20; ++blk)
        {
            generateDrumPattern(buf, sr, blk * blockSize);
            proc.processBlock(buf, midi);
            if (blk >= 10)
                for (int i = 0; i < blockSize; ++i)
                    deltaRms += buf.getSample(0, i) * buf.getSample(0, i);
        }
        const int latOn = proc.getLatencySamples();
        const double deltaDb = 10.0 * std::log10((deltaRms / (10.0 * blockSize)) + 1e-14);

        setParam(state, NTraShaper::params::lookahead, 0.0f);
        generateDrumPattern(buf, sr, 0);
        proc.processBlock(buf, midi);
        const int latOff = proc.getDsp().getLatencySamples();

        const bool ok = (latOn == 72) && (latOff == 0) && (deltaDb < -80.0);
        check("1.5ms Lookahead Latency & Delta Null", ok,
              "latOn=" + std::to_string(latOn) + " smp, latOff=" + std::to_string(latOff)
              + " smp, delta=" + std::to_string(deltaDb) + " dB");
    }

    // 6. Click-free Lookahead toggle on steady 440 Hz sine
    {
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1);
        setParam(state, NTraShaper::params::mode, 0.0f);
        setParam(state, NTraShaper::params::lookahead, 1.0f);
        setParam(state, NTraShaper::params::softClip, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        float prevSample = 0.0f;
        float maxStep = 0.0f;
        for (int blk = 0; blk < 12; ++blk)
        {
            if (blk == 5)
                setParam(state, NTraShaper::params::lookahead, 0.0f);
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(blk * blockSize + i) / sr;
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (blk >= 4)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float cur = buf.getSample(0, i);
                    if (blk > 4 || i > 0)
                        maxStep = std::max(maxStep, std::abs(cur - prevSample));
                    prevSample = cur;
                }
            }
        }
        // 440 Hz sine at 0.5 amp has natural max step ~0.029; click-free 10ms crossfade stays well below 0.15
        check("Click-Free Lookahead Toggle", maxStep < 0.15f, "Max sample step = " + std::to_string(maxStep));
    }

    // 7. Detection SC HPF blocks sub-bass from false-triggering attack
    {
        auto runSubBurst = [&](float scHpfHz) -> float
        {
            proc.prepareToPlay(sr, blockSize);
            proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1);
            setParam(state, NTraShaper::params::mode, 0.0f);
            setParam(state, NTraShaper::params::lowAttack, 90.0f);
            setParam(state, NTraShaper::params::softClip, 0.0f);
            setParam(state, NTraShaper::params::scHpf, scHpfHz);

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            float maxOut = 0.0f;
            for (int blk = 0; blk < 16; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const int idx = blk * blockSize + i;
                    const double t = static_cast<double>(idx) / sr;
                    double env = 0.0;
                    if (idx >= 512)
                    {
                        const double localT = static_cast<double>(idx - 512) / sr;
                        // Smooth realistic 45 Hz sub-bass kick envelope (no 1-sample click)
                        env = 0.5 * std::exp(-localT * 8.0) * (1.0 - std::exp(-localT * 180.0));
                    }
                    const float s = static_cast<float>(env * std::sin(2.0 * juce::MathConstants<double>::pi * 45.0 * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                for (int i = 0; i < blockSize; ++i)
                    maxOut = std::max(maxOut, std::abs(buf.getSample(0, i)));
            }
            return maxOut;
        };

        const float pkOff = runSubBurst(20.0f);
        const float pkHpf = runSubBurst(500.0f);
        check("SC HPF Blocks 45Hz False Trigger", pkHpf < pkOff * 0.65f,
              "HPF=OFF pk=" + std::to_string(pkOff) + ", HPF=500Hz pk=" + std::to_string(pkHpf));
    }

    // 8. Stereo Channel Modes: Dual-Mono & M-S independence
    {
        auto measureRWithL = [&](bool loudL, float chMode) -> float
        {
            proc.prepareToPlay(sr, blockSize);
            proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1);
            setParam(state, NTraShaper::params::mode, 0.0f);
            setParam(state, NTraShaper::params::channelMode, chMode);
            setParam(state, NTraShaper::params::lowAttack, 90.0f);
            setParam(state, NTraShaper::params::softClip, 0.0f);

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            float maxR = 0.0f;
            for (int blk = 0; blk < 20; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const int idx = blk * blockSize + i;
                    const double t = static_cast<double>(idx) / sr;
                    const double envL = loudL ? ((idx % 2048 < 300) ? 0.5 : 0.0) : 0.0;
                    const double sL = envL * std::sin(2.0 * juce::MathConstants<double>::pi * 800.0 * t);
                    const double sR = 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 600.0 * t);
                    if (chMode == 1.0f)
                    {
                        // M-S test: Mid gets burst (sL), Side gets steady tone (sR)
                        buf.setSample(0, i, static_cast<float>(sL + sR));
                        buf.setSample(1, i, static_cast<float>(sL - sR));
                    }
                    else
                    {
                        buf.setSample(0, i, static_cast<float>(sL));
                        buf.setSample(1, i, static_cast<float>(sR));
                    }
                }
                proc.processBlock(buf, midi);
                if (blk >= 8)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float val = (chMode == 1.0f)
                            ? 0.5f * (buf.getSample(0, i) - buf.getSample(1, i)) // Side component
                            : buf.getSample(1, i);                               // R component
                        maxR = std::max(maxR, std::abs(val));
                    }
                }
            }
            return maxR;
        };

        const float dualQuietL = measureRWithL(false, 2.0f);
        const float dualLoudL  = measureRWithL(true,  2.0f);
        const float msQuietM   = measureRWithL(false, 1.0f);
        const float msLoudM    = measureRWithL(true,  1.0f);

        const float dualDiff = std::abs(dualLoudL - dualQuietL);
        const float msDiff   = std::abs(msLoudM - msQuietM);
        check("Dual-Mono & M-S Channel Isolation", dualDiff < 1.0e-4f && msDiff < 1.0e-4f,
              "dualDiff=" + std::to_string(dualDiff) + ", msDiff=" + std::to_string(msDiff));
    }

    // 9. Adjustable Soft Clip Ceiling (-6.0 dBFS)
    {
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(state, NTraShaper::params::softClip, 1.0f);
        setParam(state, NTraShaper::params::clipCeiling, -6.0f);
        setParam(state, NTraShaper::params::output, 12.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        float maxOut = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            generateDrumPattern(buf, sr, blk * blockSize);
            proc.processBlock(buf, midi);
            for (int i = 0; i < blockSize; ++i)
                maxOut = std::max(maxOut, std::abs(buf.getSample(0, i)));
        }
        const double maxDb = 20.0 * std::log10(std::max(1.0e-7f, maxOut));
        check("Adjustable Clip Ceiling (-6.0 dBFS)", maxDb <= -5.9 && maxDb > -8.5,
              "Max peak = " + std::to_string(maxDb) + " dBFS");
    }

    // 10. External Sidechain triggering via Processor::process()
    {
        NTraShaper::Processor dsp;
        dsp.prepare(sr, blockSize);
        proc.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1);
        setParam(state, NTraShaper::params::mode, 0.0f);
        setParam(state, NTraShaper::params::lowAttack, 90.0f);
        setParam(state, NTraShaper::params::extSc, 1.0f);
        setParam(state, NTraShaper::params::softClip, 0.0f);

        juce::AudioBuffer<float> mainBuf(2, blockSize);
        juce::AudioBuffer<float> scBuf(2, blockSize);
        float maxOut = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            generateDrumPattern(scBuf, sr, blk * blockSize);
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(blk * blockSize + i) / sr;
                const float pad = static_cast<float>(0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                mainBuf.setSample(0, i, pad);
                mainBuf.setSample(1, i, pad);
            }
            dsp.process(mainBuf, state, &scBuf);
            if (blk >= 6)
                for (int i = 0; i < blockSize; ++i)
                    maxOut = std::max(maxOut, std::abs(mainBuf.getSample(0, i)));
        }
        check("External Sidechain Trigger", maxOut > 0.38f, "Steady 0.25 pad boosted to " + std::to_string(maxOut));
    }

    std::cout << "\nResult: " << (failures == 0 ? "ALL PASSED" : std::to_string(failures) + " FAILED") << "\n";
    return failures == 0 ? 0 : 1;
}

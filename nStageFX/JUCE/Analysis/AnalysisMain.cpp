#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NStageFXProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

bool checkFiniteAndBounded(const juce::AudioBuffer<float>& buf, float maxAbs = 4.0f)
{
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            const float s = buf.getSample(ch, i);
            if (!std::isfinite(s) || std::abs(s) > maxAbs)
                return false;
        }
    }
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

void fillTestSignal(juce::AudioBuffer<float>& buf, double& phase, double sr, double freqHz = 220.0, float amp = 0.35f)
{
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const double t = phase / sr;
        const float s = amp * static_cast<float>(
            0.55 * std::sin(2.0 * juce::MathConstants<double>::pi * freqHz * t)
          + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * (freqHz * 3.0) * t)
          + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 4200.0 * t));
        buf.setSample(0, i, s);
        if (buf.getNumChannels() > 1)
            buf.setSample(1, i, s * 0.94f);
        phase += 1.0;
    }
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NStageFXAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(2); // "Spiral Lift-Off"
    setParam(proc.getState(), NStageFX::params::kMacroAmount, 64.0f);
    setParam(proc.getState(), NStageFX::params::kBandLow, -32.0f);
    setParam(proc.getState(), NStageFX::params::kBandMid, 18.0f);
    setParam(proc.getState(), NStageFX::params::kBandHigh, 26.0f);
    setParam(proc.getState(), NStageFX::params::kFxDuck, 55.0f);
    setParam(proc.getState(), NStageFX::params::kBuildWidth, 68.0f);
    setParam(proc.getState(), NStageFX::params::kPadOverdub, 1.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    for (int blk = 0; blk < 140; ++blk)
    {
        const bool burst = (blk % 16) < 10;
        if (burst)
            fillTestSignal(buf, ph, 48000.0, 110.0, 0.38f);
        else
            buf.clear();

        if (blk == 20 || blk == 45 || blk == 70 || blk == 95)
            setParam(proc.getState(), NStageFX::params::kPadActive, 1.0f);
        else if (blk == 24 || blk == 49 || blk == 74 || blk == 99)
            setParam(proc.getState(), NStageFX::params::kPadActive, 0.0f);

        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NStageFXAudioProcessorEditor*>(editor.get()))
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
        if (std::string(argv[i]) == "--render-ui" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    std::cout << "=== nStageFX DSP Verification Suite ===\n";
    int failures = 0;
    auto check = [&](const std::string& name, bool ok, const std::string& detail = {})
    {
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << name;
        if (!detail.empty())
            std::cout << " (" << detail << ")";
        std::cout << "\n";
        if (!ok)
            ++failures;
    };

    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;

    // 1. Transparent Passthrough Test
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        juce::AudioBuffer<float> buf(2, blockSize), ref(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double maxErr = 0.0;
        bool finiteOk = true;
        for (int b = 0; b < 30; ++b)
        {
            fillTestSignal(buf, ph, sr);
            ref.makeCopyOf(buf);
            proc.processBlock(buf, midi);
            finiteOk = finiteOk && checkFiniteAndBounded(buf);
            if (b >= 10)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < blockSize; ++i)
                        maxErr = std::max(maxErr, std::abs(static_cast<double>(buf.getSample(ch, i) - ref.getSample(ch, i))));
            }
        }
        check("Neutral passthrough unity & finite", finiteOk && maxErr < 1.0e-4,
              "maxErr=" + std::to_string(maxErr));
    }

    // 2. All 10 Macro FX Modes
    for (int mode = 0; mode < NStageFX::params::kMacroModeCount; ++mode)
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kMacroMode, static_cast<float>(mode));
        setParam(proc.getState(), NStageFX::params::kMacroAmount, 70.0f);
        setParam(proc.getState(), NStageFX::params::kMacroSub1, 55.0f);
        setParam(proc.getState(), NStageFX::params::kMacroSub2, 65.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        bool ok = true;
        double rmsSum = 0.0;
        for (int b = 0; b < 60; ++b)
        {
            if (b < 30) fillTestSignal(buf, ph, sr, 220.0, 0.30f);
            else buf.clear();
            proc.processBlock(buf, midi);
            ok = ok && checkFiniteAndBounded(buf);
            rmsSum += bufferRms(buf);
        }
        check(std::string("Macro FX: ") + NStageFX::params::kMacroModeNames[static_cast<size_t>(mode)],
              ok && rmsSum > 0.05, "rmsSum=" + std::to_string(rmsSum));
    }

    // 3. Macro FREEZE sustains energy with zero input
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kMacroMode, static_cast<float>(NStageFX::params::MacroReverbUp));
        setParam(proc.getState(), NStageFX::params::kMacroAmount, 75.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int b = 0; b < 25; ++b)
        {
            fillTestSignal(buf, ph, sr, 330.0, 0.35f);
            proc.processBlock(buf, midi);
        }
        setParam(proc.getState(), NStageFX::params::kMacroFreeze, 1.0f);
        bool ok = true;
        double tailRms = 0.0;
        for (int b = 0; b < 90; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            ok = ok && checkFiniteAndBounded(buf);
            if (b == 89) tailRms = bufferRms(buf);
        }
        check("Macro FREEZE sustains infinite drone", ok && tailRms > 0.015, "tailRms=" + std::to_string(tailRms));
    }

    // 4. Auto-Build Ramp (2 Bars @ 128 BPM = 8 beats = 3.75 sec) + Auto-Drop completion
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kBpmSync, 0.0f);
        setParam(proc.getState(), NStageFX::params::kManualBpm, 128.0f);
        setParam(proc.getState(), NStageFX::params::kRampBars, 0.0f); // 2B = 8 beats
        setParam(proc.getState(), NStageFX::params::kRampAutoDrop, 1.0f);
        setParam(proc.getState(), NStageFX::params::kRampPadRoll, 1.0f);
        setParam(proc.getState(), NStageFX::params::kRampTrigger, 1.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        bool ok = true;
        bool sawRampActive = false;
        bool sawAutoExit = false;
        bool completed = false;

        // 3.75 sec @ 48kHz = ~352 blocks of 512
        for (int b = 0; b < 380; ++b)
        {
            fillTestSignal(buf, ph, sr, 180.0, 0.30f);
            proc.processBlock(buf, midi);
            ok = ok && checkFiniteAndBounded(buf);
            const auto m = proc.getDsp().getMeters();
            if (m.rampActive) sawRampActive = true;
            if (m.exitActive) sawAutoExit = true;
            if (proc.getDsp().consumePendingRampComplete())
                completed = true;
        }
        check("Auto-Build Ramp runs, triggers Auto-Drop Exit, and completes",
              ok && sawRampActive && sawAutoExit && completed);
    }

    // 5. FX Ducking (1/4 PUMP + AUDIO)
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kMacroMode, static_cast<float>(NStageFX::params::MacroNoise));
        setParam(proc.getState(), NStageFX::params::kMacroAmount, 80.0f);
        setParam(proc.getState(), NStageFX::params::kFxDuck, 85.0f);
        setParam(proc.getState(), NStageFX::params::kFxDuckMode, static_cast<float>(NStageFX::params::DuckPump14));

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        float peakDuck = 0.0f;
        for (int b = 0; b < 45; ++b)
        {
            fillTestSignal(buf, ph, sr);
            proc.processBlock(buf, midi);
            peakDuck = std::max(peakDuck, proc.getDsp().getMeters().duckGrDb);
        }
        check("FX Duck 1/4 PUMP produces rhythmic GR", peakDuck > 4.0f, "peakDuckDb=" + std::to_string(peakDuck));
    }

    // 6. Mono Sub sums anti-phase 70 Hz sub to mono when active
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kBandLow, 10.0f); // activate processing
        setParam(proc.getState(), NStageFX::params::kMonoSub, 1.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double sideRms = 0.0;
        for (int b = 0; b < 25; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 70.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, -s); // pure side sub-bass
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (b == 24)
            {
                double sum = 0.0;
                for (int i = 0; i < blockSize; ++i)
                {
                    const double side = 0.5 * (buf.getSample(0, i) - buf.getSample(1, i));
                    sum += side * side;
                }
                sideRms = std::sqrt(sum / blockSize);
            }
        }
        check("Mono Sub removes <120Hz side energy", sideRms < 0.08, "sideRms=" + std::to_string(sideRms));
    }

    // 7. Band FX Cut/Add, Chop/Roll, Gate/Drive
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kBandMode, static_cast<float>(NStageFX::params::BandCutAdd));
        setParam(proc.getState(), NStageFX::params::kBandLow, -100.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double outRms = 0.0;
        for (int b = 0; b < 25; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.4f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 80.0 * (ph / sr)));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (b == 24) outRms = bufferRms(buf);
        }
        check("Band FX Cut/Add kills 80Hz sub-bass", outRms < 0.03, "outRms=" + std::to_string(outRms));

        for (int bm = 1; bm <= 2; ++bm)
        {
            setParam(proc.getState(), NStageFX::params::kBandMode, static_cast<float>(bm));
            setParam(proc.getState(), NStageFX::params::kBandLow, -65.0f);
            setParam(proc.getState(), NStageFX::params::kBandMid, 65.0f);
            setParam(proc.getState(), NStageFX::params::kBandHigh, 50.0f);
            bool ok = true;
            for (int b = 0; b < 40; ++b)
            {
                fillTestSignal(buf, ph, sr);
                proc.processBlock(buf, midi);
                ok = ok && checkFiniteAndBounded(buf);
            }
            check(std::string("Band FX Mode: ") + NStageFX::params::kBandModeNames[static_cast<size_t>(bm)], ok);
        }
    }

    // 8. Pad Roll + Shaper + Chromatic MIDI + Overdub
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kPadLevel, 90.0f);
        setParam(proc.getState(), NStageFX::params::kPadPos, 75.0f);
        setParam(proc.getState(), NStageFX::params::kPadDecay, 45.0f);
        setParam(proc.getState(), NStageFX::params::kPadTone, 25.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        for (int slot = 0; slot < 4; ++slot)
        {
            setParam(proc.getState(), NStageFX::params::kPadSlot, static_cast<float>(slot));
            setParam(proc.getState(), NStageFX::params::kPadActive, 1.0f);
            setParam(proc.getState(), NStageFX::params::kPadReverse, (slot % 2 == 1) ? 1.0f : 0.0f);
            double peakRms = 0.0;
            bool ok = true;
            for (int b = 0; b < 30; ++b)
            {
                buf.clear();
                proc.processBlock(buf, midi);
                ok = ok && checkFiniteAndBounded(buf);
                peakRms = std::max(peakRms, bufferRms(buf));
            }
            setParam(proc.getState(), NStageFX::params::kPadActive, 0.0f);
            check(std::string("Pad Roll Slot + Shaper: ") + NStageFX::params::kPadSlotNames[static_cast<size_t>(slot)],
                  ok && peakRms > 0.01, "peakRms=" + std::to_string(peakRms));
        }

        // Snapshots store & recall
        setParam(proc.getState(), NStageFX::params::kMacroAmount, 88.0f);
        proc.storeSnapshot(3);
        setParam(proc.getState(), NStageFX::params::kMacroAmount, 10.0f);
        proc.recallSnapshot(3);
        const float recalled = nbundle::dsp::loadFloat(proc.getState(), NStageFX::params::kMacroAmount, 0.0f);
        check("Snapshot S4 Store & Recall", std::abs(recalled - 88.0f) < 0.5f, "recalled=" + std::to_string(recalled));
    }

    // 9. Exit FX: Vinyl Brake, Backspin, Echo Out + Auto-Reset
    for (int em = 0; em < NStageFX::params::kExitModeCount; ++em)
    {
        NStageFXAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NStageFX::params::kExitMode, static_cast<float>(em));
        setParam(proc.getState(), NStageFX::params::kExitTime, 45.0f);
        setParam(proc.getState(), NStageFX::params::kExitAutoReset, 1.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        bool ok = true;
        for (int b = 0; b < 20; ++b) { fillTestSignal(buf, ph, sr); proc.processBlock(buf, midi); }
        setParam(proc.getState(), NStageFX::params::kExitTrigger, 1.0f);
        double exitRms = 0.0;
        for (int b = 0; b < 35; ++b)
        {
            fillTestSignal(buf, ph, sr);
            proc.processBlock(buf, midi);
            ok = ok && checkFiniteAndBounded(buf);
            exitRms += bufferRms(buf);
        }
        setParam(proc.getState(), NStageFX::params::kExitTrigger, 0.0f);
        fillTestSignal(buf, ph, sr);
        proc.processBlock(buf, midi);
        const bool autoResetFired = proc.getDsp().consumePendingAutoReset();

        check(std::string("Exit FX: ") + NStageFX::params::kExitModeNames[static_cast<size_t>(em)],
              ok && exitRms > 0.02 && autoResetFired);
    }

    std::cout << "=== Done. Failures: " << failures << " ===\n";
    return failures == 0 ? 0 : 1;
}

#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NDoubleProcessor.h"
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

    NDoubleAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0); // Wide Pop Chorus Vox

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    constexpr int totalBlocks = 60;
    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double s = 0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                           + 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t)
                           + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t);
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.96));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NDoubleAudioProcessorEditor*>(editor.get()))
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

std::vector<float> runProbe(int voicesMode, float detuneCents, float delayMs, bool killDry, float mixPct, int numBlocks = 24)
{
    NDoubleAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NDouble::params::kPower, 1.0f);
    setParam(st, NDouble::params::kVoices, static_cast<float>(voicesMode));
    setParam(st, NDouble::params::kDetune, detuneCents);
    setParam(st, NDouble::params::kDelaySpread, delayMs);
    setParam(st, NDouble::params::kModulation, 25.0f);
    setParam(st, NDouble::params::kFormantSpread, 30.0f);
    setParam(st, NDouble::params::kWidth, 125.0f);
    setParam(st, NDouble::params::kMix, mixPct);
    setParam(st, NDouble::params::kKillDry, killDry ? 1.0f : 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve(static_cast<size_t>(numBlocks * 512));

    double ph = 0.0;
    for (int b = 0; b < numBlocks; ++b)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float s = 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 330.0f * static_cast<float>(ph) / 48000.0f);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return {};
        for (int i = 0; i < 512; ++i)
            out.push_back(buf.getSample(0, i));
    }
    return out;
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
    auto gate = [&](const std::string& name, bool passed, const std::string& detail)
    {
        std::cout << (passed ? "[PASS] " : "[FAIL] ") << name << " -- " << detail << "\n";
        if (!passed) ++failures;
    };

    // Gate 1: Finite & active across all factory presets
    {
        NDoubleAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        bool allOk = true;
        double minRms = 999.0;

        for (int p = 0; p < proc.getNumPrograms(); ++p)
        {
            proc.setCurrentProgram(p);
            for (int b = 0; b < 12; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(b * 512 + i) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf))
                {
                    allOk = false;
                    break;
                }
            }
            minRms = std::min(minRms, bufferRms(buf));
        }
        gate("Finite & Active All Presets", allOk && minRms > 0.02,
             "minRms=" + std::to_string(minRms));
    }

    // Gate 2: 2 VOICES vs 4 VOICES distinct output
    {
        const auto v2 = runProbe(0, 18.0f, 18.0f, true, 100.0f);
        const auto v4 = runProbe(1, 18.0f, 18.0f, true, 100.0f);
        double diff = 0.0;
        if (v2.size() == v4.size() && !v2.empty())
        {
            for (size_t i = 4096; i < v2.size(); ++i)
                diff += std::abs(v2[i] - v4[i]);
            diff /= static_cast<double>(v2.size() - 4096);
        }
        gate("2 vs 4 Voices Distinct", diff > 0.005, "meanAbsDiff=" + std::to_string(diff));
    }

    // Gate 3: Detune Pitch Spread (0 cents vs 35 cents)
    {
        const auto d0  = runProbe(1, 0.0f, 12.0f, true, 100.0f);
        const auto d35 = runProbe(1, 35.0f, 12.0f, true, 100.0f);
        double diff = 0.0;
        if (d0.size() == d35.size() && !d0.empty())
        {
            for (size_t i = 4096; i < d0.size(); ++i)
                diff += std::abs(d0[i] - d35[i]);
            diff /= static_cast<double>(d0.size() - 4096);
        }
        gate("Detune Pitch Spread", diff > 0.02, "meanAbsDiff=" + std::to_string(diff));
    }

    // Gate 4: Kill Dry (mix=0% with killDry=false is dry; killDry=true outputs wet-only)
    {
        const auto dryOnly = runProbe(1, 20.0f, 16.0f, false, 0.0f);
        const auto killDry = runProbe(1, 20.0f, 16.0f, true, 0.0f);
        double diff = 0.0;
        double kdRms = 0.0;
        if (dryOnly.size() == killDry.size() && !dryOnly.empty())
        {
            for (size_t i = 4096; i < dryOnly.size(); ++i)
            {
                diff += std::abs(dryOnly[i] - killDry[i]);
                kdRms += static_cast<double>(killDry[i]) * static_cast<double>(killDry[i]);
            }
            diff /= static_cast<double>(dryOnly.size() - 4096);
            kdRms = std::sqrt(kdRms / static_cast<double>(dryOnly.size() - 4096));
        }
        gate("Kill Dry Routing", diff > 0.02 && kdRms > 0.05,
             "diff=" + std::to_string(diff) + " kdRms=" + std::to_string(kdRms));
    }

    // Gate 5: CPU Headroom (< 25% of real-time budget)
    {
        NDoubleAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        proc.setCurrentProgram(2); // 4-Voice Thickener
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;

        constexpr int blocks = 200;
        const double audioSeconds = static_cast<double>(blocks * 512) / 48000.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double cpuPct = (elapsedSec / audioSeconds) * 100.0;
        gate("CPU Headroom (<25%)", cpuPct < 25.0,
             std::to_string(cpuPct) + "% RT");
    }

    // Gate 6: Harmony Pitch Shift (UNISON vs +12 ST vs OCT +/-)
    {
        auto runHarmony = [](int harmonyIdx, NDouble::MeterSnapshot& snapOut)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 1.0f); // 4 VOICES
            setParam(st, NDouble::params::kHarmonyMode, static_cast<float>(harmonyIdx));
            setParam(st, NDouble::params::kDetune, 0.0f);
            setParam(st, NDouble::params::kModulation, 0.0f);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            std::vector<float> out;
            out.reserve(24 * 512);
            double ph = 0.0;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(ph++) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                for (int i = 0; i < 512; ++i)
                    out.push_back(buf.getSample(0, i));
            }
            snapOut = proc.getDsp().getMeterSnapshot();
            return out;
        };

        NDouble::MeterSnapshot snapUni, snapOctUp, snapOctSplit;
        const auto yUni = runHarmony(0, snapUni);
        const auto yOctUp = runHarmony(1, snapOctUp);
        const auto yOctSplit = runHarmony(3, snapOctSplit);

        double diff = 0.0;
        for (size_t i = 4096; i < yUni.size(); ++i)
            diff += std::abs(yUni[i] - yOctUp[i]);
        diff /= static_cast<double>(yUni.size() - 4096);

        const bool pitchTelemetryOk = (snapOctUp.voices[2].cents > 1100.0f)
                                   && (snapOctSplit.voices[2].cents > 1100.0f)
                                   && (snapOctSplit.voices[3].cents < -1100.0f);
        gate("Harmony Pitch Shift", diff > 0.02 && pitchTelemetryOk,
             "diff=" + std::to_string(diff)
             + " L2=" + std::to_string(snapOctSplit.voices[2].cents) + "c"
             + " R2=" + std::to_string(snapOctSplit.voices[3].cents) + "c");
    }

    // Gate 7: Built-in Ducking Attenuation & Release
    {
        auto runDuck = [](float duckPct, float& activeGrOut, float& releasedGrOut)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 1.0f);
            setParam(st, NDouble::params::kDuck, duckPct);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            double activeRmsSum = 0.0;

            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 330.0f * static_cast<float>(ph++) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (b >= 12)
                    activeRmsSum += bufferRms(buf);
            }
            activeGrOut = proc.getDsp().getMeterSnapshot().duckGrDb;

            for (int b = 0; b < 48; ++b)
            {
                buf.clear();
                proc.processBlock(buf, midi);
            }
            releasedGrOut = proc.getDsp().getMeterSnapshot().duckGrDb;
            return activeRmsSum / 12.0;
        };

        float gr0 = 0.0f, rel0 = 0.0f, gr100 = 0.0f, rel100 = 0.0f;
        const double rms0 = runDuck(0.0f, gr0, rel0);
        const double rms100 = runDuck(100.0f, gr100, rel100);
        const bool ok = (rms100 < rms0 * 0.55) && (gr100 > 4.0f) && (rel100 < 0.5f);
        gate("Ducking Attenuation & Release", ok,
             "rms0=" + std::to_string(rms0) + " rms100=" + std::to_string(rms100)
             + " gr=" + std::to_string(gr100) + "dB rel=" + std::to_string(rel100) + "dB");
    }

    // Gate 8: Pre-Delay Tempo Sync (1/16 @ 120 BPM = 125 ms)
    {
        NDoubleAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NDouble::params::kPower, 1.0f);
        setParam(st, NDouble::params::kVoices, 0.0f);
        setParam(st, NDouble::params::kDelaySpread, 4.0f);
        setParam(st, NDouble::params::kPreDelay, 0.0f);
        setParam(st, NDouble::params::kPreSync, 1.0f);
        setParam(st, NDouble::params::kPreSyncDiv, 2.0f); // 1/16
        setParam(st, NDouble::params::kKillDry, 1.0f);
        setParam(st, NDouble::params::kMix, 100.0f);

        NDouble::Processor dsp;
        dsp.prepare(48000.0, 512);

        juce::AudioBuffer<float> buf(2, 512);
        double earlyPeak = 0.0;
        double latePeak = 0.0;

        // 24 blocks = 12288 samples (~256 ms). Impulse burst in block 0; 1/16 @ 120 BPM = 125 ms = 6000 samples.
        for (int b = 0; b < 24; ++b)
        {
            buf.clear();
            if (b == 0)
            {
                for (int i = 0; i < 128; ++i)
                {
                    const float s = 0.6f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
            }
            dsp.process(buf, st, 120.0);
            for (int i = 0; i < 512; ++i)
            {
                const int sampleIdx = b * 512 + i;
                const double absVal = std::abs(static_cast<double>(buf.getSample(0, i)));
                if (sampleIdx < 4800) // < 100 ms
                    earlyPeak = std::max(earlyPeak, absVal);
                else if (sampleIdx >= 5800 && sampleIdx < 9600) // 120..200 ms
                    latePeak = std::max(latePeak, absVal);
            }
        }
        const auto snap = dsp.getMeterSnapshot();
        const bool ok = (earlyPeak < 0.005) && (latePeak > 0.05) && (std::abs(snap.preDelayMs - 125.0f) < 0.5f);
        gate("Pre-Delay Tempo Sync", ok,
             "earlyPeak=" + std::to_string(earlyPeak) + " latePeak=" + std::to_string(latePeak)
             + " preDelayMs=" + std::to_string(snap.preDelayMs));
    }

    return failures == 0 ? 0 : 1;
}

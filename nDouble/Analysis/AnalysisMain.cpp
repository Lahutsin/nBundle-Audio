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

            const int pdcBlocks = (proc.getLatencySamples() + 511) / 512;
            for (int b = 0; b < 48 + pdcBlocks; ++b)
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

    // Gate 9: Harmony Mode in 2 VOICES mode (+12 ST & OCT +/-)
    {
        auto run2VHarmony = [](int harmonyIdx, NDouble::MeterSnapshot& snapOut)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 0.0f); // 2 VOICES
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
                if (!checkFinite(buf))
                    return std::vector<float>{};
                for (int i = 0; i < 512; ++i)
                    out.push_back(buf.getSample(0, i));
            }
            snapOut = proc.getDsp().getMeterSnapshot();
            return out;
        };

        NDouble::MeterSnapshot snapUni, snapOctUp, snapOctSplit;
        const auto yUni = run2VHarmony(0, snapUni);
        const auto yOctUp = run2VHarmony(1, snapOctUp);
        const auto yOctSplit = run2VHarmony(3, snapOctSplit);

        double diff = 0.0;
        if (yUni.size() == yOctUp.size() && yUni.size() > 4096)
        {
            for (size_t i = 4096; i < yUni.size(); ++i)
                diff += std::abs(yUni[i] - yOctUp[i]);
            diff /= static_cast<double>(yUni.size() - 4096);
        }
        const bool ok = !yUni.empty() && !yOctUp.empty() && !yOctSplit.empty()
                     && diff > 0.02
                     && snapOctUp.voices[0].cents > 1100.0f && snapOctUp.voices[1].cents > 1100.0f
                     && snapOctSplit.voices[0].cents > 1100.0f && snapOctSplit.voices[1].cents < -1100.0f;
        gate("2-Voice Harmony Mode", ok,
             "diff=" + std::to_string(diff)
             + " L1=" + std::to_string(snapOctSplit.voices[0].cents) + "c"
             + " R1=" + std::to_string(snapOctSplit.voices[1].cents) + "c");
    }

    // Gate 10: VOCAL LOCK (PSOLA Formant-Preserving Harmony)
    {
        auto runVocalLock = [](bool lockOn, NDouble::MeterSnapshot& snapOut)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 0.0f); // 2 VOICES
            setParam(st, NDouble::params::kHarmonyMode, 1.0f); // +12 ST
            setParam(st, NDouble::params::kFormantLock, lockOn ? 1.0f : 0.0f);
            setParam(st, NDouble::params::kDetune, 0.0f);
            setParam(st, NDouble::params::kModulation, 0.0f);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            std::vector<float> out;
            out.reserve(32 * 512);
            double ph = 0.0;
            for (int b = 0; b < 32; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = ph++ / 48000.0;
                    // Harmonic vocal-like signal (F0 = 200 Hz + formants)
                    const float s = static_cast<float>(
                        0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 200.0 * t)
                      + 0.16 * std::sin(2.0 * juce::MathConstants<double>::pi * 600.0 * t)
                      + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 1200.0 * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf))
                    return std::vector<float>{};
                for (int i = 0; i < 512; ++i)
                    out.push_back(buf.getSample(0, i));
            }
            snapOut = proc.getDsp().getMeterSnapshot();
            return out;
        };

        NDouble::MeterSnapshot snapOff, snapOn;
        const auto yOff = runVocalLock(false, snapOff);
        const auto yOn = runVocalLock(true, snapOn);
        double diff = 0.0;
        double rmsOn = 0.0;
        if (yOff.size() == yOn.size() && yOn.size() > 8192)
        {
            for (size_t i = 8192; i < yOn.size(); ++i)
            {
                diff += std::abs(yOff[i] - yOn[i]);
                rmsOn += static_cast<double>(yOn[i]) * static_cast<double>(yOn[i]);
            }
            diff /= static_cast<double>(yOn.size() - 8192);
            rmsOn = std::sqrt(rmsOn / static_cast<double>(yOn.size() - 8192));
        }
        const bool ok = !yOn.empty() && rmsOn > 0.05 && diff > 0.01 && snapOn.vocalLockActive;
        gate("Vocal Lock PSOLA Harmony", ok,
             "rmsOn=" + std::to_string(rmsOn) + " diff=" + std::to_string(diff)
             + " lockActive=" + std::to_string(snapOn.vocalLockActive));
    }

    // Gate 11: Wet Sibilance Guard (ducks 7.2 kHz sibilant on wet, spares 220 Hz vowel)
    {
        auto runSibProbe = [](float freqHz, float sibPct, float& grOut)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 1.0f);
            setParam(st, NDouble::params::kSibGuard, sibPct);
            setParam(st, NDouble::params::kLpf, 18000.0f);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            double rmsSum = 0.0;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * freqHz * static_cast<float>(ph++) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf))
                    return -1.0;
                if (b >= 12)
                    rmsSum += bufferRms(buf);
            }
            grOut = proc.getDsp().getMeterSnapshot().sibGrDb;
            return rmsSum / 12.0;
        };

        float grSibOff = 0.0f, grSibOn = 0.0f, grVowelOn = 0.0f;
        const double rmsSibOff = runSibProbe(7200.0f, 0.0f, grSibOff);
        const double rmsSibOn  = runSibProbe(7200.0f, 100.0f, grSibOn);
        const double rmsVowelOff = runSibProbe(220.0f, 0.0f, grSibOff);
        const double rmsVowelOn  = runSibProbe(220.0f, 100.0f, grVowelOn);

        const bool ok = (rmsSibOn > 0.0) && (rmsSibOn < rmsSibOff * 0.50) && (grSibOn > 5.0f)
                     && (grVowelOn < 0.5f) && (std::abs(rmsVowelOn - rmsVowelOff) < rmsVowelOff * 0.05);
        gate("Wet Sibilance Guard", ok,
             "sibRms0=" + std::to_string(rmsSibOff) + " sibRms100=" + std::to_string(rmsSibOn)
             + " sibGr=" + std::to_string(grSibOn) + "dB vowelGr=" + std::to_string(grVowelOn) + "dB");
    }

    // Gate 12: Per-Voice Stage Pan & Trim Offsets
    {
        NDoubleAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NDouble::params::kPower, 1.0f);
        setParam(st, NDouble::params::kVoices, 0.0f); // 2 VOICES (L1, R1)
        setParam(st, NDouble::params::kWidth, 100.0f);
        setParam(st, NDouble::params::kKillDry, 1.0f);
        setParam(st, NDouble::params::kMix, 100.0f);
        // Push both voices right and boost R1 while attenuating L1
        setParam(st, NDouble::params::kVoicePan[0], 1.0f);
        setParam(st, NDouble::params::kVoicePan[1], 0.14f);
        setParam(st, NDouble::params::kVoiceTrim[0], -12.0f);
        setParam(st, NDouble::params::kVoiceTrim[1], 6.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double lEnergy = 0.0, rEnergy = 0.0;
        bool finiteOk = true;
        for (int b = 0; b < 24; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.3f * std::sin(2.0f * juce::MathConstants<float>::pi * 330.0f * static_cast<float>(ph++) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            finiteOk = finiteOk && checkFinite(buf);
            if (b >= 12)
            {
                for (int i = 0; i < 512; ++i)
                {
                    lEnergy += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
                    rEnergy += static_cast<double>(buf.getSample(1, i)) * static_cast<double>(buf.getSample(1, i));
                }
            }
        }
        const bool ok = finiteOk && (rEnergy > lEnergy * 4.0);
        gate("Per-Voice Stage Pan & Trim", ok,
             "lE=" + std::to_string(lEnergy) + " rE=" + std::to_string(rEnergy));
    }

    // Gate 13: Scale-Aware Diatonic Harmonizer (C Major: C4->E4 +4st vs D4->F4 +3st, plus 5TH/3RD)
    {
        auto runDiatonicNote = [](double noteHz, int harmModeIdx, int keyIdx, int scaleIdx)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 0.0f); // 2 VOICES (L1, R1 carry harmony)
            setParam(st, NDouble::params::kHarmonyMode, static_cast<float>(harmModeIdx));
            setParam(st, NDouble::params::kHarmKey, static_cast<float>(keyIdx));
            setParam(st, NDouble::params::kHarmScale, static_cast<float>(scaleIdx));
            setParam(st, NDouble::params::kDetune, 0.0f);
            setParam(st, NDouble::params::kModulation, 0.0f);
            setParam(st, NDouble::params::kFormantLock, 1.0f);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int b = 0; b < 32; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = ph++ / 48000.0;
                    const float s = static_cast<float>(
                        0.32 * std::sin(2.0 * juce::MathConstants<double>::pi * noteHz * t)
                      + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * (2.0 * noteHz) * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
            }
            return proc.getDsp().getMeterSnapshot();
        };

        const auto snapC4 = runDiatonicNote(261.6256, 5, 0, 0); // C4, 3RD UP, C Major -> +400c (E4)
        const auto snapD4 = runDiatonicNote(293.6648, 5, 0, 0); // D4, 3RD UP, C Major -> +300c (F4)
        const auto snapTriad = runDiatonicNote(261.6256, 9, 0, 0); // C4, 5TH/3RD, C Major -> +700c / +400c

        const bool c4Ok = std::abs(snapC4.voices[0].cents - 400.0f) < 15.0f;
        const bool d4Ok = std::abs(snapD4.voices[0].cents - 300.0f) < 15.0f;
        const bool triadOk = std::abs(snapTriad.voices[0].cents - 700.0f) < 15.0f
                          && std::abs(snapTriad.voices[1].cents - 400.0f) < 15.0f;
        gate("Diatonic Harmonizer (C Major 3rd/Triad)", c4Ok && d4Ok && triadOk,
             "C4_3rd=" + std::to_string(snapC4.voices[0].cents) + "c"
             + " D4_3rd=" + std::to_string(snapD4.voices[0].cents) + "c"
             + " C4_5th3rd=" + std::to_string(snapTriad.voices[0].cents) + "/" + std::to_string(snapTriad.voices[1].cents) + "c");
    }

    // Gate 14: True PSOLA Formant Spread in VOCAL LOCK Mode
    {
        auto measureCentroidLR = [](float formantSpreadPct, bool& lockActiveOut, double& rmsOut)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 0.0f); // 2 VOICES (L1 = +formant, R1 = -formant)
            setParam(st, NDouble::params::kHarmonyMode, 0.0f); // UNISON
            setParam(st, NDouble::params::kFormantLock, 1.0f); // VOCAL LOCK ON
            setParam(st, NDouble::params::kFormantSpread, formantSpreadPct);
            setParam(st, NDouble::params::kDetune, 0.0f);
            setParam(st, NDouble::params::kDelaySpread, 4.0f);
            setParam(st, NDouble::params::kModulation, 0.0f);
            setParam(st, NDouble::params::kWidth, 100.0f);
            setParam(st, NDouble::params::kHpf, 20.0f);
            setParam(st, NDouble::params::kLpf, 18000.0f);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            double numL = 0.0, denL = 0.0, numR = 0.0, denR = 0.0;
            double prevL = 0.0, prevR = 0.0;
            double sqSum = 0.0;
            int count = 0;

            for (int b = 0; b < 36; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = ph++ / 48000.0;
                    // Vocal-like impulse-train formant around 900 Hz at F0 = 180 Hz
                    const float s = static_cast<float>(
                        0.22 * std::sin(2.0 * juce::MathConstants<double>::pi * 180.0 * t)
                      + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 900.0 * t)
                      + 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 1080.0 * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf))
                    return std::pair<double, double>{ -1.0, -1.0 };

                if (b >= 20)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const double l = buf.getSample(0, i);
                        const double r = buf.getSample(1, i);
                        // High-frequency energy proxy via first-difference ratio (proportional to spectral centroid)
                        const double dl = l - prevL;
                        const double dr = r - prevR;
                        prevL = l;
                        prevR = r;
                        numL += dl * dl;
                        denL += l * l;
                        numR += dr * dr;
                        denR += r * r;
                        sqSum += 0.5 * (l * l + r * r);
                        ++count;
                    }
                }
            }
            lockActiveOut = proc.getDsp().getMeterSnapshot().vocalLockActive;
            rmsOut = std::sqrt(sqSum / std::max(1, count));
            const double brightL = std::sqrt(numL / std::max(1.0e-12, denL));
            const double brightR = std::sqrt(numR / std::max(1.0e-12, denR));
            return std::pair<double, double>{ brightL, brightR };
        };

        bool lockOn = false;
        double rmsSpread = 0.0;
        const auto lrSpread = measureCentroidLR(100.0f, lockOn, rmsSpread);
        bool lockZero = false;
        double rmsZero = 0.0;
        const auto lrZero = measureCentroidLR(0.0f, lockZero, rmsZero);

        // With +100% formantSpread in VOCAL LOCK, L (+4st formant) must be markedly brighter than R (-4st formant)
        const bool ok = lockOn && rmsSpread > 0.05 && lrSpread.first > lrSpread.second * 1.15
                     && std::abs(lrZero.first - lrZero.second) < 0.05;
        gate("True PSOLA Formant Spread", ok,
             "brightL=" + std::to_string(lrSpread.first) + " brightR=" + std::to_string(lrSpread.second)
             + " zeroL=" + std::to_string(lrZero.first) + " zeroR=" + std::to_string(lrZero.second)
             + " lockActive=" + std::to_string(lockOn));
    }

    // Gate 15: LR4 Low Mono Crossover (monos 90 Hz below 180 Hz, keeps 1200 Hz wide)
    {
        auto measureSideMidRatio = [](double freqHz, float lowMonoHz)
        {
            NDoubleAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NDouble::params::kPower, 1.0f);
            setParam(st, NDouble::params::kVoices, 0.0f);
            setParam(st, NDouble::params::kDetune, 20.0f);
            setParam(st, NDouble::params::kDelaySpread, 20.0f);
            setParam(st, NDouble::params::kModulation, 0.0f);
            setParam(st, NDouble::params::kWidth, 150.0f);
            setParam(st, NDouble::params::kHpf, 20.0f);
            setParam(st, NDouble::params::kLpf, 18000.0f);
            setParam(st, NDouble::params::kLowMonoFreq, lowMonoHz);
            setParam(st, NDouble::params::kKillDry, 1.0f);
            setParam(st, NDouble::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double ph = 0.0;
            double midE = 0.0, sideE = 0.0;

            for (int b = 0; b < 32; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * static_cast<float>(freqHz) * static_cast<float>(ph++) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf))
                    return -1.0;
                if (b >= 16)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const double l = buf.getSample(0, i);
                        const double r = buf.getSample(1, i);
                        const double m = 0.5 * (l + r);
                        const double sd = 0.5 * (l - r);
                        midE += m * m;
                        sideE += sd * sd;
                    }
                }
            }
            return std::sqrt(sideE / std::max(1.0e-12, midE));
        };

        const double lowOff  = measureSideMidRatio(90.0, 20.0f);
        const double lowOn   = measureSideMidRatio(90.0, 180.0f);
        const double highOff = measureSideMidRatio(1200.0, 20.0f);
        const double highOn  = measureSideMidRatio(1200.0, 180.0f);

        const bool ok = (lowOff > 0.15) && (lowOn < lowOff * 0.20) && (lowOn < 0.12)
                     && (highOff > 0.20) && (highOn > highOff * 0.75);
        gate("LR4 Low Mono Crossover", ok,
             "90Hz_SM(off/on)=" + std::to_string(lowOff) + "/" + std::to_string(lowOn)
             + " 1200Hz_SM(off/on)=" + std::to_string(highOff) + "/" + std::to_string(highOn));
    }

    // Gate 16: PDC Reporting + WSOLA/PSOLA Latency Alignment + +/-35c Diatonic Hysteresis
    {
        NDoubleAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        const int pdc = proc.getLatencySamples();
        const bool pdcOk = (pdc == proc.getDsp().getLatencySamples()) && (pdc >= 2000 && pdc <= 2600);

        // Diatonic +/-35c hysteresis: sing C4 (261.63 Hz), then drift +65c sharp (past +50c midpoint,
        // inside +85c hysteresis) -> must hold +400c (C4->E4) without flipping to C#4!
        auto& st = proc.getState();
        setParam(st, NDouble::params::kPower, 1.0f);
        setParam(st, NDouble::params::kVoices, 0.0f);
        setParam(st, NDouble::params::kHarmonyMode, 5.0f); // 3RD UP
        setParam(st, NDouble::params::kHarmKey, 0.0f);     // C
        setParam(st, NDouble::params::kHarmScale, 0.0f);   // Major
        setParam(st, NDouble::params::kDetune, 0.0f);
        setParam(st, NDouble::params::kModulation, 0.0f);
        setParam(st, NDouble::params::kFormantLock, 1.0f);
        setParam(st, NDouble::params::kKillDry, 1.0f);
        setParam(st, NDouble::params::kMix, 100.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        const double c4Hz = 261.6256;
        const double boundarySharpHz = c4Hz * std::pow(2.0, 65.0 / 1200.0); // +65c sharp of C4
        for (int b = 0; b < 40; ++b)
        {
            const double f = (b < 20) ? c4Hz : boundarySharpHz;
            for (int i = 0; i < 512; ++i)
            {
                ph += 2.0 * juce::MathConstants<double>::pi * f / 48000.0;
                const float s = static_cast<float>(0.35 * std::sin(ph) + 0.14 * std::sin(2.0 * ph));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const float heldCents = proc.getDsp().getMeterSnapshot().voices[0].cents;
        const bool hystOk = std::abs(heldCents - 400.0f) < 15.0f;

        gate("PDC + Diatonic +/-35c Hysteresis", pdcOk && hystOk,
             "pdc=" + std::to_string(pdc) + " heldCents(+65c)=" + std::to_string(heldCents));
    }

    return failures == 0 ? 0 : 1;
}

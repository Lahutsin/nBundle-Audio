#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NVerDelProcessor.h"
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

    NVerDelAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    // Load "Future Cathedral" (or preset 4 "Lead Vox Ducking Plate") so OLED shows taps, envelope, EQ & Duck GR
    proc.setCurrentProgram(0);
    setParam(proc.getState(), NVerDel::params::kDuck, 45.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    constexpr int totalBlocks = 180;
    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        const bool activeBurst = (blk >= 15 && blk < 42)
                              || (blk >= 95 && blk < 120)
                              || (blk >= 162 && blk < 176);

        for (int i = 0; i < 512; ++i)
        {
            double s = 0.0;
            if (activeBurst)
            {
                const double t = ph / 48000.0;
                s = 0.30 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                  + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * t)
                  + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t)
                  + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 1320.0 * t);
            }
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.92));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NVerDelAudioProcessorEditor*>(editor.get()))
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

std::vector<float> runImpulseProbe(int routing, int revMode, int echoMode, float spreadPct, float duckPct, int numBlocks = 48)
{
    NVerDelAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NVerDel::params::kPower, 1.0f);
    setParam(st, NVerDel::params::kRouting, static_cast<float>(routing));
    setParam(st, NVerDel::params::kRevMode, static_cast<float>(revMode));
    setParam(st, NVerDel::params::kEchoMode, static_cast<float>(echoMode));
    setParam(st, NVerDel::params::kEchoDelay, 60.0f);
    setParam(st, NVerDel::params::kEchoFeedback, 45.0f);
    setParam(st, NVerDel::params::kEchoSpread, spreadPct);
    setParam(st, NVerDel::params::kDuck, duckPct);
    setParam(st, NVerDel::params::kMix, 100.0f);
    setParam(st, NVerDel::params::kRevLevel, 80.0f);
    setParam(st, NVerDel::params::kEchoLevel, 80.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    std::vector<float> tail;
    tail.reserve(static_cast<size_t>(numBlocks * 512));

    for (int b = 0; b < numBlocks; ++b)
    {
        buf.clear();
        if (b == 0)
        {
            for (int i = 0; i < 64; ++i)
            {
                const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s * 0.9f);
            }
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return {};
        for (int i = 0; i < 512; ++i)
            tail.push_back(buf.getSample(0, i));
    }
    return tail;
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

    // Gate 1: Routing flip (ECHO>REV vs REV>ECHO)
    {
        auto t0 = runImpulseProbe(0, 3, 0, 30.0f, 0.0f, 32);
        auto t1 = runImpulseProbe(1, 3, 0, 30.0f, 0.0f, 32);
        double diff = 0.0;
        if (t0.size() == t1.size() && !t0.empty())
        {
            for (size_t i = 0; i < t0.size(); ++i)
                diff += std::abs(t0[i] - t1[i]);
        }
        gate("Routing Flip (ECHO>REV vs REV>ECHO)", !t0.empty() && !t1.empty() && diff > 1.0,
             "L1 diff = " + std::to_string(diff));
    }

    // Gate 2: All 8 Reverb Modes finite & active
    {
        bool allOk = true;
        for (int m = 0; m < NVerDel::params::kRevModeCount; ++m)
        {
            auto t = runImpulseProbe(0, m, 0, 20.0f, 0.0f, 24);
            double energy = 0.0;
            for (float v : t) energy += std::abs(v);
            if (t.empty() || energy < 1.0)
            {
                allOk = false;
                std::cerr << "  Reverb mode " << m << " failed (empty=" << t.empty() << ", energy=" << energy << ")\n";
            }
        }
        gate("All 8 Reverb Modes Finite & Active", allOk);
    }

    // Gate 3: All 12 Echo Modes finite & active
    {
        bool allOk = true;
        for (int m = 0; m < NVerDel::params::kEchoModeCount; ++m)
        {
            auto t = runImpulseProbe(0, 3, m, 35.0f, 0.0f, 28);
            double energy = 0.0;
            for (float v : t) energy += std::abs(v);
            if (t.empty() || energy < 1.0)
            {
                allOk = false;
                std::cerr << "  Echo mode " << m << " failed (empty=" << t.empty() << ", energy=" << energy << ")\n";
            }
        }
        gate("All 12 Echo Modes Finite & Active", allOk);
    }

    // Gate 4: Spread Diffusion (0% vs 100%)
    {
        auto s0 = runImpulseProbe(0, 3, 0, 0.0f, 0.0f, 30);
        auto s1 = runImpulseProbe(0, 3, 0, 100.0f, 0.0f, 30);
        double diff = 0.0;
        if (s0.size() == s1.size() && !s0.empty())
        {
            for (size_t i = 0; i < s0.size(); ++i)
                diff += std::abs(s0[i] - s1[i]);
        }
        gate("Echo Spread Diffusion (0% vs 100%)", !s0.empty() && !s1.empty() && diff > 0.5,
             "L1 diff = " + std::to_string(diff));
    }

    // Gate 5: Reverse & Sparkle Pitch-Shift Modes finite & distinct
    {
        auto revOctUp = runImpulseProbe(0, 3, 7, 25.0f, 0.0f, 32);
        auto sparkle  = runImpulseProbe(0, 3, 10, 25.0f, 0.0f, 32);
        double e1 = 0.0, e2 = 0.0;
        for (float v : revOctUp) e1 += std::abs(v);
        for (float v : sparkle)  e2 += std::abs(v);
        gate("Reverse Oct-Up & Sparkle Pitch-Shift", !revOctUp.empty() && !sparkle.empty() && e1 > 1.0 && e2 > 1.0);
    }

    // Gate 6: Self-Ducking reduces wet level during sustained input
    {
        auto runDuck = [](float duckPct)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            setParam(proc.getState(), NVerDel::params::kMix, 100.0f);
            setParam(proc.getState(), NVerDel::params::kDuck, duckPct);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double totalRms = 0.0;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (b >= 12)
                    totalRms += bufferRms(buf);
            }
            return totalRms / 12.0;
        };
        const double r0 = runDuck(0.0f);
        const double r100 = runDuck(100.0f);
        gate("Self-Ducking Attenuation (0% vs 100%)", r100 < r0 * 0.75,
             "rms0=" + std::to_string(r0) + ", rms100=" + std::to_string(r100));
    }

    // Gate 7: Mix Lock preserves user Mix on preset load
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParam(proc.getState(), NVerDel::params::kMix, 23.0f);
        setParam(proc.getState(), NVerDel::params::kMixLock, 1.0f);
        proc.setCurrentProgram(5);
        const float mixAfter = nbundle::dsp::loadFloat(proc.getState(), NVerDel::params::kMix, -1.0f);
        gate("Mix Lock Preserves User Mix", std::abs(mixAfter - 23.0f) < 0.2f,
             "mixAfter=" + std::to_string(mixAfter));
    }

    // Gate 8: CPU Headroom Benchmark (48 kHz, 512-sample blocks, 2 seconds of audio)
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParam(proc.getState(), NVerDel::params::kEchoMode, 11.0f); // SWARM + HALL
        setParam(proc.getState(), NVerDel::params::kEchoSpread, 100.0f);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, 0.1f * std::sin(0.05f * static_cast<float>(i)));
            buf.setSample(1, i, 0.1f * std::cos(0.05f * static_cast<float>(i)));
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

    // Gate 9: Parallel Routing + Kill Dry
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParam(proc.getState(), NVerDel::params::kRouting, 2.0f); // PARALLEL
        setParam(proc.getState(), NVerDel::params::kKillDry, 1.0f);
        setParam(proc.getState(), NVerDel::params::kMix, 0.0f);
        setParam(proc.getState(), NVerDel::params::kRevLevel, 0.0f);
        setParam(proc.getState(), NVerDel::params::kEchoLevel, 0.0f);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, 0.5f);
            buf.setSample(1, i, 0.5f);
        }
        proc.processBlock(buf, midi);
        const double mutedRms = bufferRms(buf);

        setParam(proc.getState(), NVerDel::params::kRevLevel, 80.0f);
        setParam(proc.getState(), NVerDel::params::kEchoLevel, 80.0f);
        for (int b = 0; b < 6; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = (b == 0 && i < 64) ? 0.5f : 0.0f;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const double wetRms = bufferRms(buf);
        gate("Parallel Routing + Kill Dry",
             checkFinite(buf) && mutedRms < 1e-4 && wetRms > 1e-4,
             "mutedRms=" + std::to_string(mutedRms) + ", wetRms=" + std::to_string(wetRms));
    }

    // Gate 10: Ping-Pong & L/R Offset
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 256);
        setParam(proc.getState(), NVerDel::params::kRouting, 2.0f);
        setParam(proc.getState(), NVerDel::params::kKillDry, 1.0f);
        setParam(proc.getState(), NVerDel::params::kRevLevel, 0.0f);
        setParam(proc.getState(), NVerDel::params::kEchoLevel, 100.0f);
        setParam(proc.getState(), NVerDel::params::kEchoMode, 0.0f); // MODERN
        setParam(proc.getState(), NVerDel::params::kEchoDelay, 20.0f);
        setParam(proc.getState(), NVerDel::params::kEchoFeedback, 75.0f);
        setParam(proc.getState(), NVerDel::params::kEchoSpread, 0.0f);
        setParam(proc.getState(), NVerDel::params::kEchoPingPong, 1.0f);
        setParam(proc.getState(), NVerDel::params::kEchoOffset, 15.0f);

        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        double sumL = 0.0, sumR = 0.0;
        for (int b = 0; b < 16; ++b)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float s = (b == 0 && i < 64) ? 0.6f : 0.0f;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            for (int i = 0; i < 256; ++i)
            {
                sumL += std::abs(buf.getSample(0, i));
                sumR += std::abs(buf.getSample(1, i));
            }
        }
        gate("Ping-Pong & L/R Offset",
             checkFinite(buf) && sumL > 0.1 && sumR > 0.05,
             "sumL=" + std::to_string(sumL) + ", sumR=" + std::to_string(sumR));
    }

    // Gate 11: Echo Freeze & Clear Panic
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParam(proc.getState(), NVerDel::params::kRouting, 2.0f);
        setParam(proc.getState(), NVerDel::params::kKillDry, 1.0f);
        setParam(proc.getState(), NVerDel::params::kRevLevel, 0.0f);
        setParam(proc.getState(), NVerDel::params::kEchoLevel, 100.0f);
        setParam(proc.getState(), NVerDel::params::kEchoDelay, 20.0f);
        setParam(proc.getState(), NVerDel::params::kEchoSpread, 0.0f);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            const float s = 0.5f * std::sin(0.08f * static_cast<float>(i));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        proc.processBlock(buf, midi);

        setParam(proc.getState(), NVerDel::params::kEchoFreeze, 1.0f);
        for (int b = 0; b < 30; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
        }
        const double frozenRms = bufferRms(buf);

        proc.getDsp().requestClearTails();
        buf.clear();
        proc.processBlock(buf, midi);
        const double clearedRms = bufferRms(buf);

        gate("Echo Freeze & Clear Panic",
             frozenRms > 0.005 && clearedRms < 1e-6,
             "frozenRms=" + std::to_string(frozenRms) + ", clearedRms=" + std::to_string(clearedRms));
    }

    // Gate 12: Diffusion & Pre-Delay Sync
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParam(proc.getState(), NVerDel::params::kRevDiffusion, 20.0f);
        setParam(proc.getState(), NVerDel::params::kRevPreSync, 1.0f);
        setParam(proc.getState(), NVerDel::params::kRevPreSyncDiv, 4.0f);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, (i < 32) ? 0.5f : 0.0f);
            buf.setSample(1, i, (i < 32) ? 0.5f : 0.0f);
        }
        proc.processBlock(buf, midi);
        const double rms = bufferRms(buf);
        gate("Diffusion & Pre-Delay Sync",
             checkFinite(buf) && rms > 1e-4,
             "rms=" + std::to_string(rms));
    }

    // Gate 13: Independent L/R Echo Sync Divisions (1/4 L vs 1/8D R)
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParam(proc.getState(), NVerDel::params::kRouting, 2.0f);
        setParam(proc.getState(), NVerDel::params::kKillDry, 1.0f);
        setParam(proc.getState(), NVerDel::params::kRevLevel, 0.0f);
        setParam(proc.getState(), NVerDel::params::kEchoLevel, 100.0f);
        setParam(proc.getState(), NVerDel::params::kEchoSpread, 0.0f);
        setParam(proc.getState(), NVerDel::params::kEchoSync, 1.0f);
        setParam(proc.getState(), NVerDel::params::kEchoSyncDiv, 8.0f);  // 1/4 = 500ms @ 120 BPM
        setParam(proc.getState(), NVerDel::params::kEchoSyncDivR, 7.0f); // index 7 = 1/8D (375ms @ 120 BPM)

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double diffSum = 0.0;
        for (int b = 0; b < 60; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = (b == 0 && i < 64) ? 0.6f : 0.0f;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            for (int i = 0; i < 512; ++i)
                diffSum += std::abs(buf.getSample(0, i) - buf.getSample(1, i));
        }
        gate("Independent L/R Echo Sync",
             checkFinite(buf) && diffSum > 0.5,
             "L/R diffSum=" + std::to_string(diffSum));
    }

    // Gate 14: Reverb Loop Pitch-Shifter (Shimmer)
    {
        auto runShimmer = [](float shimPct)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            setParam(proc.getState(), NVerDel::params::kRouting, 2.0f);
            setParam(proc.getState(), NVerDel::params::kKillDry, 1.0f);
            setParam(proc.getState(), NVerDel::params::kEchoLevel, 0.0f);
            setParam(proc.getState(), NVerDel::params::kRevLevel, 100.0f);
            setParam(proc.getState(), NVerDel::params::kRevDecay, 4.5f);
            setParam(proc.getState(), NVerDel::params::kRevShimmer, shimPct);
            setParam(proc.getState(), NVerDel::params::kRevShimmerPitch, 4.0f); // +12 st
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            for (int b = 0; b < 45; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = (b == 0) ? 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f) : 0.0f;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
            }
            return bufferRms(buf);
        };
        const double r0 = runShimmer(0.0f);
        const double r100 = runShimmer(100.0f);
        gate("Reverb Loop Pitch-Shifter (Shimmer)",
             r100 > 1e-4 && std::abs(r100 - r0) > 1e-4,
             "rms0=" + std::to_string(r0) + ", rms100=" + std::to_string(r100));
    }

    // Gate 15: Echo Feedback HPF/LPF filtering
    {
        auto runEchoFilter = [](float hpfHz, float lpfHz)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NVerDel::params::kRouting, 2.0f);
            setParam(st, NVerDel::params::kKillDry, 1.0f);
            setParam(st, NVerDel::params::kRevLevel, 0.0f);
            setParam(st, NVerDel::params::kEchoLevel, 100.0f);
            setParam(st, NVerDel::params::kEchoMode, 0.0f);
            setParam(st, NVerDel::params::kEchoDelay, 25.0f);
            setParam(st, NVerDel::params::kEchoFeedback, 75.0f);
            setParam(st, NVerDel::params::kEchoSpread, 0.0f);
            setParam(st, NVerDel::params::kEchoHpf, hpfHz);
            setParam(st, NVerDel::params::kEchoLpf, lpfHz);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double rms = 0.0;
            for (int b = 0; b < 32; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = (b == 0) ? 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 6000.0f * static_cast<float>(i) / 48000.0f) : 0.0f;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf)) return -1.0;
                if (b >= 16) rms += bufferRms(buf);
            }
            return rms / 16.0;
        };
        const double rOpen = runEchoFilter(20.0f, 20000.0f);
        const double rDark = runEchoFilter(20.0f, 800.0f);
        gate("Echo Feedback HPF/LPF",
             rOpen > 1e-4 && rDark >= 0.0 && rDark < rOpen * 0.35,
             "openRms=" + std::to_string(rOpen) + ", lpf800Rms=" + std::to_string(rDark));
    }

    // Gate 16: Series Cross-Send (0% vs 100%)
    {
        auto runCross = [](float crossPct)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NVerDel::params::kRouting, 0.0f); // ECHO > REV
            setParam(st, NVerDel::params::kKillDry, 1.0f);
            setParam(st, NVerDel::params::kEchoLevel, 100.0f);
            setParam(st, NVerDel::params::kRevLevel, 100.0f);
            setParam(st, NVerDel::params::kEchoDelay, 50.0f);
            setParam(st, NVerDel::params::kEchoFeedback, 60.0f);
            setParam(st, NVerDel::params::kCrossSend, crossPct);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            std::vector<float> out;
            for (int b = 0; b < 32; ++b)
            {
                buf.clear();
                if (b == 0)
                    for (int i = 0; i < 64; ++i) { buf.setSample(0, i, 0.5f); buf.setSample(1, i, 0.5f); }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf)) return std::vector<float>{};
                for (int i = 0; i < 512; ++i) out.push_back(buf.getSample(0, i));
            }
            return out;
        };
        auto c0 = runCross(0.0f);
        auto c100 = runCross(100.0f);
        double diff = 0.0;
        if (c0.size() == c100.size() && !c0.empty())
            for (size_t i = 0; i < c0.size(); ++i) diff += std::abs(c0[i] - c100[i]);
        gate("Series Cross-Send (0% vs 100%)",
             !c0.empty() && !c100.empty() && diff > 1.0,
             "L1 diff=" + std::to_string(diff));
    }

    // Gate 17: Ducking Target (REV vs ECHO) & Release
    {
        auto runDuckTarget = [](int targetIdx, float revLvl, float echoLvl)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NVerDel::params::kRouting, 2.0f);
            setParam(st, NVerDel::params::kMix, 100.0f);
            setParam(st, NVerDel::params::kRevLevel, revLvl);
            setParam(st, NVerDel::params::kEchoLevel, echoLvl);
            setParam(st, NVerDel::params::kDuck, 100.0f);
            setParam(st, NVerDel::params::kDuckTarget, static_cast<float>(targetIdx));
            setParam(st, NVerDel::params::kDuckRelease, 40.0f);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double totalRms = 0.0;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float>(i) / 48000.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf)) return -1.0;
                if (b >= 12) totalRms += bufferRms(buf);
            }
            return totalRms / 12.0;
        };
        // Only Echo active: targeting ECHO (2) should duck much more than targeting REV (1)
        const double echoDucked = runDuckTarget(2, 0.0f, 100.0f);
        const double echoUnducked = runDuckTarget(1, 0.0f, 100.0f);
        gate("Ducking Target (REV vs ECHO) & Release",
             echoDucked > 0.0 && echoUnducked > 0.0 && echoDucked < echoUnducked * 0.7,
             "echoDucked=" + std::to_string(echoDucked) + ", echoUnducked=" + std::to_string(echoUnducked));
    }

    // Gate 18: Clean Echo Freeze (in LOFI mode) & Time-Change FADE mode & Reverb Freeze RMS Guard
    {
        NVerDelAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NVerDel::params::kRouting, 2.0f);
        setParam(st, NVerDel::params::kKillDry, 1.0f);
        setParam(st, NVerDel::params::kRevLevel, 100.0f);
        setParam(st, NVerDel::params::kEchoLevel, 100.0f);
        setParam(st, NVerDel::params::kEchoMode, 4.0f); // LOFI
        setParam(st, NVerDel::params::kEchoDriveDetune, 80.0f);
        setParam(st, NVerDel::params::kEchoHpf, 600.0f);
        setParam(st, NVerDel::params::kEchoLpf, 2200.0f);
        setParam(st, NVerDel::params::kEchoDelay, 25.0f);
        setParam(st, NVerDel::params::kEchoTimeMode, 1.0f); // FADE

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        bool finiteOk = true;
        for (int b = 0; b < 8; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = (b < 2) ? 0.45f * std::sin(0.07f * static_cast<float>(b * 512 + i)) : 0.0f;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            if (b == 3) setParam(st, NVerDel::params::kEchoDelay, 60.0f); // trigger FADE crossfade
            proc.processBlock(buf, midi);
            finiteOk = finiteOk && checkFinite(buf);
        }

        // Engage both Echo Freeze and Reverb Freeze and hold for 120 blocks (~1.28 s)
        setParam(st, NVerDel::params::kEchoFreeze, 1.0f);
        setParam(st, NVerDel::params::kFreeze, 1.0f);
        double lateRms = 0.0;
        for (int b = 0; b < 120; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            finiteOk = finiteOk && checkFinite(buf);
            if (b >= 100) lateRms += bufferRms(buf);
        }
        lateRms /= 20.0;
        gate("Clean Echo/Rev Freeze & Time FADE Mode",
             finiteOk && lateRms > 0.005 && lateRms < 1.5,
             "lateFrozenRms=" + std::to_string(lateRms));
    }

    // Gate 19: Echo Feedback Pitch-Shift (+12 ST octave-up repeat energy)
    {
        auto goertzelMag = [](const std::vector<float>& x, double targetHz, double sr)
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * targetHz / sr;
            const double coeff = 2.0 * std::cos(w);
            double s0 = 0.0, s1 = 0.0, s2 = 0.0;
            for (float v : x)
            {
                s0 = static_cast<double>(v) + coeff * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            const double re = s1 - s2 * std::cos(w);
            const double im = s2 * std::sin(w);
            return std::sqrt(re * re + im * im) / std::max<size_t>(1, x.size());
        };

        auto runEchoPitch = [&](int pitchIdx)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NVerDel::params::kRouting, 2.0f);
            setParam(st, NVerDel::params::kKillDry, 1.0f);
            setParam(st, NVerDel::params::kRevLevel, 0.0f);
            setParam(st, NVerDel::params::kEchoLevel, 100.0f);
            setParam(st, NVerDel::params::kEchoMode, 0.0f); // MODERN
            setParam(st, NVerDel::params::kEchoDelay, 50.0f);
            setParam(st, NVerDel::params::kEchoFeedback, 65.0f);
            setParam(st, NVerDel::params::kEchoSpread, 0.0f);
            setParam(st, NVerDel::params::kEchoPitch, static_cast<float>(pitchIdx));

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            std::vector<float> tail;
            for (int b = 0; b < 32; ++b)
            {
                buf.clear();
                if (b < 4)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const double t = static_cast<double>(b * 512 + i) / 48000.0;
                        const float s = 0.5f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                        buf.setSample(0, i, s);
                        buf.setSample(1, i, s);
                    }
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf)) return std::vector<float>{};
                if (b >= 6 && b < 22)
                    for (int i = 0; i < 512; ++i)
                        tail.push_back(buf.getSample(0, i));
            }
            return tail;
        };

        const auto tailOff = runEchoPitch(0);
        const auto tailUp  = runEchoPitch(1); // +12 ST
        const double mag880Off = goertzelMag(tailOff, 880.0, 48000.0);
        const double mag880Up  = goertzelMag(tailUp,  880.0, 48000.0);
        gate("Echo Feedback Pitch-Shift (+12 ST)",
             !tailOff.empty() && !tailUp.empty() && mag880Up > 0.015 && mag880Up > mag880Off * 5.0,
             "880Hz mag OFF=" + std::to_string(mag880Off) + ", +12ST=" + std::to_string(mag880Up));
    }

    // Gate 20: Ducking Sidechain Filter (HPF 400 Hz ignores 60 Hz sub-bass, still ducks 1 kHz vocal)
    {
        auto runDuckFreq = [](double freqHz, float duckHpfHz)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NVerDel::params::kRouting, 2.0f);
            setParam(st, NVerDel::params::kMix, 100.0f);
            setParam(st, NVerDel::params::kRevLevel, 100.0f);
            setParam(st, NVerDel::params::kEchoLevel, 0.0f);
            setParam(st, NVerDel::params::kDuck, 100.0f);
            setParam(st, NVerDel::params::kDuckHpf, duckHpfHz);
            setParam(st, NVerDel::params::kDuckLpf, 20000.0f);
            setParam(st, NVerDel::params::kDuckRelease, 40.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            float lastGr = 0.0f;
            for (int b = 0; b < 32; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = static_cast<double>(b * 512 + i) / 48000.0;
                    const float s = 0.45f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * freqHz * t));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf)) return -1.0f;
                lastGr = proc.getDsp().getMeterSnapshot().duckGrDb;
            }
            return lastGr;
        };

        const float grSub60 = runDuckFreq(60.0, 400.0f);
        const float grVox1k = runDuckFreq(1000.0, 400.0f);
        gate("Ducking Sidechain HPF 400Hz (60Hz vs 1kHz)",
             grSub60 >= 0.0f && grSub60 < 1.5f && grVox1k > 6.0f,
             "gr60Hz=" + std::to_string(grSub60) + " dB, gr1kHz=" + std::to_string(grVox1k) + " dB");
    }

    // Gate 21: Echo Multi-Tap Rhythm Patterns (STRAIGHT vs GOLDEN vs CASCADE)
    {
        auto runPattern = [](int patIdx)
        {
            NVerDelAudioProcessor proc;
            proc.prepareToPlay(48000.0, 512);
            auto& st = proc.getState();
            setParam(st, NVerDel::params::kRouting, 2.0f);
            setParam(st, NVerDel::params::kKillDry, 1.0f);
            setParam(st, NVerDel::params::kRevLevel, 0.0f);
            setParam(st, NVerDel::params::kEchoLevel, 100.0f);
            setParam(st, NVerDel::params::kEchoMode, 0.0f);
            setParam(st, NVerDel::params::kEchoDelay, 80.0f);
            setParam(st, NVerDel::params::kEchoFeedback, 50.0f);
            setParam(st, NVerDel::params::kEchoSpread, 0.0f);
            setParam(st, NVerDel::params::kEchoPattern, static_cast<float>(patIdx));

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            std::vector<float> out;
            for (int b = 0; b < 32; ++b)
            {
                buf.clear();
                if (b == 0)
                {
                    for (int i = 0; i < 64; ++i)
                    {
                        const float s = 0.6f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(i) / 48000.0f);
                        buf.setSample(0, i, s);
                        buf.setSample(1, i, s);
                    }
                }
                proc.processBlock(buf, midi);
                if (!checkFinite(buf)) return std::vector<float>{};
                for (int i = 0; i < 512; ++i)
                    out.push_back(buf.getSample(0, i));
            }
            return out;
        };

        const auto pStraight = runPattern(0);
        const auto pGolden   = runPattern(1);
        const auto pCascade  = runPattern(3);
        double diffGolden = 0.0, diffCascade = 0.0;
        if (!pStraight.empty() && pStraight.size() == pGolden.size() && pStraight.size() == pCascade.size())
        {
            for (size_t i = 0; i < pStraight.size(); ++i)
            {
                diffGolden  += std::abs(pStraight[i] - pGolden[i]);
                diffCascade += std::abs(pStraight[i] - pCascade[i]);
            }
        }
        gate("Echo Multi-Tap Patterns (GOLDEN & CASCADE)",
             !pStraight.empty() && !pGolden.empty() && !pCascade.empty() && diffGolden > 2.0 && diffCascade > 2.0,
             "diffGolden=" + std::to_string(diffGolden) + ", diffCascade=" + std::to_string(diffCascade));
    }

    return failures == 0 ? 0 : 1;
}

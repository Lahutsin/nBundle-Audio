#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NFilterProcessor.h"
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
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (!std::isfinite(buf.getSample(ch, i)))
                return false;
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

void fillSine(juce::AudioBuffer<float>& buf, double freqHz, double amp, double sr, double& phase)
{
    const double inc = juce::MathConstants<double>::twoPi * freqHz / sr;
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const float s = static_cast<float>(amp * std::sin(phase));
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            buf.setSample(ch, i, s);
        phase += inc;
    }
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NFilterAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(3); // "1/8 Step Acid Gate" - shows resonant LP + LFO + Step Sequencer + Drive
    setParam(proc.getState(), NFilter::params::kFilterRouting, 2.0f); // PARALLEL
    setParam(proc.getState(), NFilter::params::kFilterBMode, 2.0f);   // HP 24dB
    setParam(proc.getState(), NFilter::params::kFilterBMorph, 14.0f); // +14 st
    setParam(proc.getState(), NFilter::params::kSpread, 24.0f);
    setParam(proc.getState(), NFilter::params::kLfoStereo, 90.0f);
    setParam(proc.getState(), NFilter::params::kTrigReset, 1.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    for (int blk = 0; blk < 90; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double s = 0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                           + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                           + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t)
                           + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 880.0 * t);
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.94));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NFilterAudioProcessorEditor*>(editor.get()))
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
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::string(argv[i]) == "--screenshot")
            return renderScreenshot(argv[i + 1]);
    }

    constexpr double kSr = 48000.0;
    constexpr int kBlock = 512;
    bool allPass = true;

    std::cout << "=== nFilter Offline DSP Verification ===\n";

    // Gate 1: All 7 filter modes finite & active
    for (int mode = 0; mode < NFilter::params::kFilterModeCount; ++mode)
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kFilterMode, static_cast<float>(mode));
        setParam(st, NFilter::params::kCutoff, 1000.0f);
        setParam(st, NFilter::params::kResonance, 45.0f);
        setParam(st, NFilter::params::kDrive, 30.0f);
        setParam(st, NFilter::params::kMix, 100.0f);
        setParam(st, NFilter::params::kLfoDepth, 0.0f);
        setParam(st, NFilter::params::kEnvDepth, 0.0f);
        setParam(st, NFilter::params::kStepDepth, 0.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        double ph1 = 0.0, ph2 = 0.0;
        bool finite = true;
        double rmsSum = 0.0;

        for (int blk = 0; blk < 16; ++blk)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float s = static_cast<float>(0.3 * std::sin(ph1) + 0.2 * std::sin(ph2));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph1 += juce::MathConstants<double>::twoPi * 240.0 / kSr;
                ph2 += juce::MathConstants<double>::twoPi * 1600.0 / kSr;
            }
            proc.processBlock(buf, midi);
            finite = finite && checkFinite(buf);
            rmsSum += bufferRms(buf);
        }

        const double avgRms = rmsSum / 16.0;
        const bool pass = finite && (avgRms > 1.0e-3);
        allPass = allPass && pass;
        std::cout << "[Gate 1." << mode << "] Mode " << NFilter::params::kFilterModeNames[static_cast<size_t>(mode)]
                  << ": finite=" << (finite ? "YES" : "NO")
                  << ", avgRMS=" << std::fixed << std::setprecision(4) << avgRms
                  << " -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 2: LP 24dB attenuates high freq vs low freq
    {
        auto measureFreqRms = [&](double freqHz) -> double
        {
            NFilterAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            auto& st = proc.getState();
            setParam(st, NFilter::params::kPower, 1.0f);
            setParam(st, NFilter::params::kFilterMode, 0.0f); // LP 24dB
            setParam(st, NFilter::params::kCutoff, 500.0f);
            setParam(st, NFilter::params::kResonance, 10.0f);
            setParam(st, NFilter::params::kDrive, 0.0f);
            setParam(st, NFilter::params::kMix, 100.0f);
            setParam(st, NFilter::params::kLfoDepth, 0.0f);
            setParam(st, NFilter::params::kEnvDepth, 0.0f);
            setParam(st, NFilter::params::kStepDepth, 0.0f);

            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 20; ++blk)
            {
                fillSine(buf, freqHz, 0.5, kSr, ph);
                proc.processBlock(buf, midi);
            }
            return bufferRms(buf);
        };

        const double lowRms  = measureFreqRms(100.0);
        const double highRms = measureFreqRms(8000.0);
        const double attenDb = 20.0 * std::log10(std::max(1.0e-7, lowRms) / std::max(1.0e-7, highRms));
        const bool pass = attenDb > 24.0;
        allPass = allPass && pass;
        std::cout << "[Gate 2] LP 24dB Attenuation (100Hz vs 8kHz @ Fc=500Hz): "
                  << std::fixed << std::setprecision(2) << attenDb << " dB -> "
                  << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 3: LFO modulates cutoff over time
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kCutoff, 1000.0f);
        setParam(st, NFilter::params::kLfoShape, 0.0f); // Sine
        setParam(st, NFilter::params::kLfoSync, 0.0f);
        setParam(st, NFilter::params::kLfoRate, 4.0f);
        setParam(st, NFilter::params::kLfoDepth, 75.0f);
        setParam(st, NFilter::params::kEnvDepth, 0.0f);
        setParam(st, NFilter::params::kStepDepth, 0.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        double ph = 0.0;
        float minFc = 20000.0f, maxFc = 20.0f;
        for (int blk = 0; blk < 30; ++blk)
        {
            fillSine(buf, 220.0, 0.3, kSr, ph);
            proc.processBlock(buf, midi);
            const auto snap = proc.getDsp().getMeterSnapshot();
            minFc = std::min(minFc, snap.modCutoffL);
            maxFc = std::max(maxFc, snap.modCutoffL);
        }
        const float ratio = maxFc / std::max(1.0f, minFc);
        const bool pass = ratio > 2.5f;
        allPass = allPass && pass;
        std::cout << "[Gate 3] LFO Cutoff Modulation Range: "
                  << std::fixed << std::setprecision(1) << minFc << " Hz .. " << maxFc << " Hz (ratio="
                  << std::setprecision(2) << ratio << "x) -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 4: Envelope Follower responds to input level
    {
        auto measureEnvCutoff = [&](double amp) -> float
        {
            NFilterAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            auto& st = proc.getState();
            setParam(st, NFilter::params::kPower, 1.0f);
            setParam(st, NFilter::params::kCutoff, 300.0f);
            setParam(st, NFilter::params::kLfoDepth, 0.0f);
            setParam(st, NFilter::params::kStepDepth, 0.0f);
            setParam(st, NFilter::params::kEnvDepth, 80.0f);
            setParam(st, NFilter::params::kEnvAttack, 5.0f);
            setParam(st, NFilter::params::kEnvRelease, 100.0f);

            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 20; ++blk)
            {
                fillSine(buf, 220.0, amp, kSr, ph);
                proc.processBlock(buf, midi);
            }
            return proc.getDsp().getMeterSnapshot().modCutoffL;
        };

        const float fcQuiet = measureEnvCutoff(0.01);
        const float fcLoud  = measureEnvCutoff(0.65);
        const bool pass = (fcLoud > fcQuiet * 2.0f);
        allPass = allPass && pass;
        std::cout << "[Gate 4] Env Follower Cutoff Response: quiet="
                  << std::fixed << std::setprecision(1) << fcQuiet << " Hz, loud=" << fcLoud
                  << " Hz -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 5: CPU headroom < 25%
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.setCurrentProgram(3); // Full modulation + drive + LP24

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        double ph = 0.0;
        constexpr int kBlocks = 400;
        const double realTimeSec = static_cast<double>(kBlocks * kBlock) / kSr;

        const auto t0 = std::chrono::steady_clock::now();
        for (int blk = 0; blk < kBlocks; ++blk)
        {
            fillSine(buf, 220.0, 0.35, kSr, ph);
            proc.processBlock(buf, midi);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double cpuPct = (elapsedSec / realTimeSec) * 100.0;
        const bool pass = cpuPct < 25.0;
        allPass = allPass && pass;
        std::cout << "[Gate 5] CPU Headroom (400 blocks @ 48kHz): "
                  << std::fixed << std::setprecision(2) << cpuPct << "% -> "
                  << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 6: Dual Filter (SERIAL / PARALLEL distinct from SINGLE)
    {
        auto measureRoutingRms = [&](int routing) -> double
        {
            NFilterAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            auto& st = proc.getState();
            setParam(st, NFilter::params::kPower, 1.0f);
            setParam(st, NFilter::params::kFilterMode, 0.0f);   // Filter A: LP 24dB
            setParam(st, NFilter::params::kFilterRouting, static_cast<float>(routing));
            setParam(st, NFilter::params::kFilterBMode, 2.0f);  // Filter B: HP 24dB
            setParam(st, NFilter::params::kFilterBMorph, 12.0f); // +12 st (2000 Hz)
            setParam(st, NFilter::params::kCutoff, 1000.0f);
            setParam(st, NFilter::params::kResonance, 15.0f);
            setParam(st, NFilter::params::kDrive, 0.0f);
            setParam(st, NFilter::params::kMix, 100.0f);
            setParam(st, NFilter::params::kLfoDepth, 0.0f);
            setParam(st, NFilter::params::kEnvDepth, 0.0f);
            setParam(st, NFilter::params::kStepDepth, 0.0f);

            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            double phLow = 0.0, phHigh = 0.0;
            for (int blk = 0; blk < 20; ++blk)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    // 150 Hz (passed by LP@1k, cut by HP@2k) + 5000 Hz (cut by LP@1k, passed by HP@2k)
                    const float s = static_cast<float>(0.4 * std::sin(phLow) + 0.4 * std::sin(phHigh));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    phLow  += juce::MathConstants<double>::twoPi * 150.0 / kSr;
                    phHigh += juce::MathConstants<double>::twoPi * 5000.0 / kSr;
                }
                proc.processBlock(buf, midi);
            }
            return bufferRms(buf);
        };

        const double rmsSingle   = measureRoutingRms(0);
        const double rmsSerial   = measureRoutingRms(1);
        const double rmsParallel = measureRoutingRms(2);
        const bool pass = (rmsSerial < rmsSingle * 0.35)
                       && (std::abs(rmsParallel - rmsSingle) > 0.02)
                       && (rmsParallel > rmsSerial * 2.0);
        allPass = allPass && pass;
        std::cout << "[Gate 6] Dual Filter Routing (SINGLE=" << std::fixed << std::setprecision(4) << rmsSingle
                  << ", SERIAL=" << rmsSerial << ", PARALLEL=" << rmsParallel << ") -> "
                  << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 7: Transient Trigger Reset resets LFO & 8-step sequencer to step 0
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kLfoSync, 0.0f);
        setParam(st, NFilter::params::kLfoRate, 2.0f);
        setParam(st, NFilter::params::kStepSync, 0.0f);
        setParam(st, NFilter::params::kStepRate, 16.0f);
        setParam(st, NFilter::params::kTrigReset, 1.0f);
        setParam(st, NFilter::params::kTrigThresh, -18.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;

        // Run ~25 blocks of quiet signal (-60 dB) so stepIndex advances past 0
        double ph = 0.0;
        for (int blk = 0; blk < 25; ++blk)
        {
            fillSine(buf, 220.0, 0.001, kSr, ph);
            proc.processBlock(buf, midi);
        }
        const int stepBefore = proc.getDsp().getMeterSnapshot().stepIndex;

        // Feed 1 block of loud transient (-6 dB > -18 dB threshold)
        fillSine(buf, 220.0, 0.5, kSr, ph);
        proc.processBlock(buf, midi);
        const int stepAfter = proc.getDsp().getMeterSnapshot().stepIndex;

        const bool pass = (stepBefore > 0) && (stepAfter == 0);
        allPass = allPass && pass;
        std::cout << "[Gate 7] Transient Trigger Reset: stepBefore=" << stepBefore
                  << ", stepAfter=" << stepAfter << " -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 8: 4-Pole ZDF Ladder Self-Oscillation @ 100% Resonance (finite & active on silence)
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kFilterMode, 0.0f); // LP 24dB Ladder
        setParam(st, NFilter::params::kCutoff, 800.0f);
        setParam(st, NFilter::params::kResonance, 100.0f);
        setParam(st, NFilter::params::kDrive, 20.0f);
        setParam(st, NFilter::params::kMix, 100.0f);
        setParam(st, NFilter::params::kLfoDepth, 0.0f);
        setParam(st, NFilter::params::kEnvDepth, 0.0f);
        setParam(st, NFilter::params::kStepDepth, 0.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        bool finite = true;
        double lastRms = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            finite = finite && checkFinite(buf);
            lastRms = bufferRms(buf);
        }
        const bool pass = finite && (lastRms > 0.02) && (lastRms < 2.0);
        allPass = allPass && pass;
        std::cout << "[Gate 8] LP24 Self-Oscillation @ 100% Res: finite=" << (finite ? "YES" : "NO")
                  << ", rms=" << std::fixed << std::setprecision(4) << lastRms
                  << " -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 9: Click-free powerOn bypass crossfade
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kFilterMode, 0.0f);
        setParam(st, NFilter::params::kCutoff, 250.0f);
        setParam(st, NFilter::params::kMix, 100.0f);
        setParam(st, NFilter::params::kLfoDepth, 0.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 6; ++blk)
        {
            fillSine(buf, 440.0, 0.5, kSr, ph);
            proc.processBlock(buf, midi);
        }
        float prevSample = buf.getSample(0, kBlock - 1);
        setParam(st, NFilter::params::kPower, 0.0f);
        fillSine(buf, 440.0, 0.5, kSr, ph);
        proc.processBlock(buf, midi);
        const bool finite = checkFinite(buf);
        float maxDelta = 0.0f;
        for (int i = 0; i < kBlock; ++i)
        {
            const float cur = buf.getSample(0, i);
            maxDelta = std::max(maxDelta, std::abs(cur - prevSample));
            prevSample = cur;
        }
        // Max delta of 440Hz sine @ 0.5 amp is ~0.029; click-free crossfade keeps maxDelta < 0.08
        const bool pass = finite && (maxDelta < 0.08f);
        allPass = allPass && pass;
        std::cout << "[Gate 9] Click-Free Bypass Crossfade: maxDelta=" << std::fixed << std::setprecision(4)
                  << maxDelta << " -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 10: Polymetric Step Length (5 steps)
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kStepSync, 0.0f);
        setParam(st, NFilter::params::kStepRate, 20.0f);
        setParam(st, NFilter::params::kStepLength, 5.0f);
        setParam(st, NFilter::params::kStepSmooth, 50.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        int maxStepSeen = 0;
        for (int blk = 0; blk < 40; ++blk)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            maxStepSeen = std::max(maxStepSeen, proc.getDsp().getMeterSnapshot().stepIndex);
        }
        const bool pass = (maxStepSeen == 4);
        allPass = allPass && pass;
        std::cout << "[Gate 10] Polymetric Step Length (5): maxStepSeen=" << maxStepSeen
                  << " -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 11: MIDI Key-Tracking & MIDI Retrigger
    {
        NFilterAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NFilter::params::kPower, 1.0f);
        setParam(st, NFilter::params::kCutoff, 1000.0f);
        setParam(st, NFilter::params::kSpread, 0.0f);
        setParam(st, NFilter::params::kLfoDepth, 0.0f);
        setParam(st, NFilter::params::kEnvDepth, 0.0f);
        setParam(st, NFilter::params::kStepDepth, 0.0f);
        setParam(st, NFilter::params::kStepSync, 0.0f);
        setParam(st, NFilter::params::kStepRate, 16.0f);
        setParam(st, NFilter::params::kMidiTrack, 100.0f);
        setParam(st, NFilter::params::kMidiRetrig, 1.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        for (int blk = 0; blk < 20; ++blk)
        {
            buf.clear();
            proc.processBlock(buf, midi);
        }
        const int stepBefore = proc.getDsp().getMeterSnapshot().stepIndex;

        // Send MIDI Note-On C5 (72 = +12 st -> +1 octave -> ~2000 Hz)
        midi.addEvent(juce::MidiMessage::noteOn(1, 72, (juce::uint8) 100), 0);
        buf.clear();
        proc.processBlock(buf, midi);
        const int stepAfter = proc.getDsp().getMeterSnapshot().stepIndex;

        midi.clear();
        for (int blk = 0; blk < 4; ++blk)
        {
            buf.clear();
            proc.processBlock(buf, midi);
        }
        const float trackedFc = proc.getDsp().getMeterSnapshot().modCutoffL;
        const bool pass = (stepBefore > 0) && (stepAfter == 0) && (trackedFc > 1900.0f && trackedFc < 2100.0f);
        allPass = allPass && pass;
        std::cout << "[Gate 11] MIDI Key-Track & Retrig: stepBefore=" << stepBefore
                  << ", stepAfter=" << stepAfter << ", trackedFc=" << std::fixed << std::setprecision(1)
                  << trackedFc << " Hz -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 12: Dedicated 3-Band FORMANT Mode (A vs I Vowel Morphing)
    {
        auto measureFormantTone = [&](float cutoffHz, double probeFreqHz) -> double
        {
            NFilterAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            auto& st = proc.getState();
            setParam(st, NFilter::params::kPower, 1.0f);
            setParam(st, NFilter::params::kFilterMode, 6.0f); // FORMANT
            setParam(st, NFilter::params::kFilterRouting, 0.0f);
            setParam(st, NFilter::params::kCutoff, cutoffHz);
            setParam(st, NFilter::params::kResonance, 75.0f);
            setParam(st, NFilter::params::kDrive, 0.0f);
            setParam(st, NFilter::params::kMix, 100.0f);
            setParam(st, NFilter::params::kLfoDepth, 0.0f);
            setParam(st, NFilter::params::kEnvDepth, 0.0f);
            setParam(st, NFilter::params::kStepDepth, 0.0f);

            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 20; ++blk)
            {
                fillSine(buf, probeFreqHz, 0.4, kSr, ph);
                proc.processBlock(buf, midi);
            }
            return bufferRms(buf);
        };

        // Cutoff=20Hz -> Vowel A (F1=730, F2=1090, F3=2440)
        // Cutoff=632.5Hz -> Vowel I (F1=270, F2=2290, F3=3010)
        const double rmsA_730  = measureFormantTone(20.0f, 730.0);
        const double rmsA_270  = measureFormantTone(20.0f, 270.0);
        const double rmsA_1600 = measureFormantTone(20.0f, 1600.0);
        const double rmsA_2440 = measureFormantTone(20.0f, 2440.0);

        const double rmsI_270  = measureFormantTone(632.5f, 270.0);
        const double rmsI_730  = measureFormantTone(632.5f, 730.0);
        const double rmsI_2290 = measureFormantTone(632.5f, 2290.0);

        const bool passA = (rmsA_730 > rmsA_270 * 2.0) && (rmsA_2440 > rmsA_1600 * 1.4);
        const bool passI = (rmsI_270 > rmsI_730 * 2.0) && (rmsI_2290 > rmsI_730 * 1.8);
        const bool passMorph = (rmsA_730 > rmsI_730 * 2.0) && (rmsI_270 > rmsA_270 * 2.0);
        const bool pass = passA && passI && passMorph;
        allPass = allPass && pass;
        std::cout << "[Gate 12] FORMANT 3-Peak Morph (A: 730Hz=" << std::fixed << std::setprecision(4) << rmsA_730
                  << ", 270Hz=" << rmsA_270 << ", 2440Hz=" << rmsA_2440
                  << " | I: 270Hz=" << rmsI_270 << ", 730Hz=" << rmsI_730 << ", 2290Hz=" << rmsI_2290
                  << ") -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 13: Drive Routing (PRE vs POST vs BOTH)
    {
        auto renderDriveMode = [&](int drivePos, std::vector<float>& outSamples) -> bool
        {
            NFilterAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            auto& st = proc.getState();
            setParam(st, NFilter::params::kPower, 1.0f);
            setParam(st, NFilter::params::kFilterMode, 0.0f); // LP 24dB
            setParam(st, NFilter::params::kCutoff, 600.0f);
            setParam(st, NFilter::params::kResonance, 72.0f);
            setParam(st, NFilter::params::kDrive, 85.0f);
            setParam(st, NFilter::params::kDrivePos, static_cast<float>(drivePos));
            setParam(st, NFilter::params::kMix, 100.0f);
            setParam(st, NFilter::params::kLfoDepth, 0.0f);
            setParam(st, NFilter::params::kEnvDepth, 0.0f);
            setParam(st, NFilter::params::kStepDepth, 0.0f);

            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            double ph = 0.0;
            bool finite = true;
            for (int blk = 0; blk < 16; ++blk)
            {
                fillSine(buf, 580.0, 0.65, kSr, ph);
                proc.processBlock(buf, midi);
                finite = finite && checkFinite(buf);
            }
            outSamples.resize(static_cast<size_t>(kBlock));
            for (int i = 0; i < kBlock; ++i)
                outSamples[static_cast<size_t>(i)] = buf.getSample(0, i);
            return finite;
        };

        auto diffRms = [](const std::vector<float>& a, const std::vector<float>& b) -> double
        {
            double s = 0.0;
            for (size_t i = 0; i < a.size(); ++i)
            {
                const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
                s += d * d;
            }
            return std::sqrt(s / std::max<size_t>(1, a.size()));
        };

        std::vector<float> preBuf, postBuf, bothBuf;
        const bool okPre  = renderDriveMode(0, preBuf);
        const bool okPost = renderDriveMode(1, postBuf);
        const bool okBoth = renderDriveMode(2, bothBuf);
        const double dPrePost  = diffRms(preBuf, postBuf);
        const double dPreBoth  = diffRms(preBuf, bothBuf);
        const double dPostBoth = diffRms(postBuf, bothBuf);
        const bool pass = okPre && okPost && okBoth
                       && (dPrePost > 0.02) && (dPreBoth > 0.01) && (dPostBoth > 0.02);
        allPass = allPass && pass;
        std::cout << "[Gate 13] Drive Routing PRE/POST/BOTH diffs: pre-post=" << std::fixed << std::setprecision(4)
                  << dPrePost << ", pre-both=" << dPreBoth << ", post-both=" << dPostBoth
                  << " -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    // Gate 14: MIDI Velocity-to-Cutoff & MIDI ADSR Envelope
    {
        auto measureVelCutoff = [&](juce::uint8 velocity) -> float
        {
            NFilterAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            auto& st = proc.getState();
            setParam(st, NFilter::params::kPower, 1.0f);
            setParam(st, NFilter::params::kCutoff, 300.0f);
            setParam(st, NFilter::params::kLfoDepth, 0.0f);
            setParam(st, NFilter::params::kEnvDepth, 0.0f);
            setParam(st, NFilter::params::kStepDepth, 0.0f);
            setParam(st, NFilter::params::kMidiTrack, 0.0f);
            setParam(st, NFilter::params::kMidiVel, 100.0f);
            setParam(st, NFilter::params::kMidiEnv, 0.0f);

            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, velocity), 0);
            buf.clear();
            proc.processBlock(buf, midi);
            midi.clear();
            for (int blk = 0; blk < 4; ++blk)
            {
                buf.clear();
                proc.processBlock(buf, midi);
            }
            return proc.getDsp().getMeterSnapshot().modCutoffL;
        };

        const float fcSoft = measureVelCutoff(20);
        const float fcHard = measureVelCutoff(127);

        // MIDI ADSR Envelope on silent audio
        NFilterAudioProcessor envProc;
        envProc.prepareToPlay(kSr, kBlock);
        auto& est = envProc.getState();
        setParam(est, NFilter::params::kPower, 1.0f);
        setParam(est, NFilter::params::kCutoff, 300.0f);
        setParam(est, NFilter::params::kLfoDepth, 0.0f);
        setParam(est, NFilter::params::kStepDepth, 0.0f);
        setParam(est, NFilter::params::kEnvDepth, 80.0f);
        setParam(est, NFilter::params::kEnvAttack, 2.0f);
        setParam(est, NFilter::params::kEnvRelease, 60.0f);
        setParam(est, NFilter::params::kMidiVel, 0.0f);
        setParam(est, NFilter::params::kMidiEnv, 1.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        buf.clear();
        envProc.processBlock(buf, midi);
        const float fcIdle = envProc.getDsp().getMeterSnapshot().modCutoffL;

        midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 110), 0);
        buf.clear();
        envProc.processBlock(buf, midi);
        const float fcPeak = envProc.getDsp().getMeterSnapshot().modCutoffL;

        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        buf.clear();
        envProc.processBlock(buf, midi);
        midi.clear();
        for (int blk = 0; blk < 30; ++blk)
        {
            buf.clear();
            envProc.processBlock(buf, midi);
        }
        const float fcReleased = envProc.getDsp().getMeterSnapshot().modCutoffL;

        const bool passVel = (fcHard > fcSoft * 3.5f);
        const bool passEnv = (fcPeak > fcIdle * 3.0f) && (fcReleased < fcPeak * 0.4f);
        const bool pass = passVel && passEnv;
        allPass = allPass && pass;
        std::cout << "[Gate 14] MIDI Vel & ADSR Env: velSoft=" << std::fixed << std::setprecision(1) << fcSoft
                  << " Hz, velHard=" << fcHard << " Hz | envIdle=" << fcIdle
                  << " Hz, envPeak=" << fcPeak << " Hz, envRel=" << fcReleased
                  << " Hz -> " << (pass ? "PASS" : "FAIL") << "\n";
    }

    std::cout << "Overall: " << (allPass ? "ALL GATES PASSED" : "FAILED") << "\n";
    return allPass ? 0 : 1;
}

#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NVerbProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

double toDb(double lin)
{
    return 20.0 * std::log10(std::max(1.0e-9, lin));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NVerbAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    // Load "Lead Vox Ducking Hall" so OLED shows lush decay envelope, Tail EQ curve, and Ducking GR
    proc.setCurrentProgram(1);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    // Process ~2.2 seconds of pulsed harmonic bursts + natural tail decay so OLED scrolling history looks alive
    constexpr int totalBlocks = 210;
    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        // Two musical phrases (blocks 20..50 and 120..155) plus a fresh transient near the end (blocks 185..202)
        const bool activeBurst = (blk >= 20 && blk < 52)
                              || (blk >= 115 && blk < 150)
                              || (blk >= 186 && blk < 204);

        for (int i = 0; i < 512; ++i)
        {
            double s = 0.0;
            if (activeBurst)
            {
                const double t = ph / 48000.0;
                s = 0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                  + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * t)
                  + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t)
                  + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 1760.0 * t);
            }
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.94));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NVerbAudioProcessorEditor*>(editor.get()))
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

    std::cout << "=== nVerb Offline DSP Verification Suite ===\n\n";

    NVerbAudioProcessor proc;
    auto& state = proc.getState();
    NVerb::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail) {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(40) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Finite Tail Stability across all 5 modes
    {
        bool allFinite = true;
        bool allNonZero = true;
        float maxPeakAll = 0.0f;
        for (int m = 0; m < NVerb::params::kModeCount; ++m)
        {
            proc.setCurrentProgram(proc.getNumPrograms() - 1); // Init Studio Hall
            setParam(state, NVerb::params::mode, static_cast<float>(m));
            setParam(state, NVerb::params::decay, 2.5f);
            setParam(state, NVerb::params::killDry, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);

            juce::AudioBuffer<float> buf(2, blockSize);
            double tailSq = 0.0;
            for (int blk = 0; blk < 90; ++blk)
            {
                buf.clear();
                if (blk == 0)
                {
                    buf.setSample(0, 0, 0.8f);
                    buf.setSample(1, 0, 0.8f);
                }
                dsp.process(buf, state, 120.0);
                for (int c = 0; c < 2; ++c)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float y = buf.getSample(c, i);
                        if (!std::isfinite(y))
                            allFinite = false;
                        maxPeakAll = std::max(maxPeakAll, std::abs(y));
                        if (blk >= 4 && blk < 40)
                            tailSq += static_cast<double>(y) * static_cast<double>(y);
                    }
                }
            }
            if (tailSq < 1.0e-7)
                allNonZero = false;
        }
        check("All 8 Modes Finite & Non-Zero Tail", allFinite && allNonZero && maxPeakAll < 4.0f,
              "modes=" + std::to_string(NVerb::params::kModeCount)
              + ", finite=" + std::string(allFinite ? "yes" : "no")
              + ", peak=" + std::to_string(maxPeakAll).substr(0, 5));
    }

    // 2. RT60 Decay Accuracy (1.5 s decay -> ~30 dB drop over 0.75 s)
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kHall));
        setParam(state, NVerb::params::decay, 1.5f);
        setParam(state, NVerb::params::preDelay, 0.0f);
        setParam(state, NVerb::params::dampFreq, 18000.0f);
        setParam(state, NVerb::params::hpfFreq, 20.0f);
        setParam(state, NVerb::params::lpfFreq, 20000.0f);
        setParam(state, NVerb::params::duckAmount, 0.0f);
        setParam(state, NVerb::params::killDry, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> buf(2, blockSize);
        double earlySq = 0.0, lateSq = 0.0;
        int earlyCount = 0, lateCount = 0;

        // Excite with 40 ms burst (4 blocks), then measure RMS at t=0.15s..0.25s vs t=0.90s..1.00s (delta = 0.75s = 0.5*RT60)
        for (int blk = 0; blk < 110; ++blk)
        {
            buf.clear();
            if (blk < 4)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = static_cast<double>(blk * blockSize + i) / sr;
                    const float x = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t)
                                                     + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 1120.0 * t));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
            }
            dsp.process(buf, state, 120.0);

            const double blkTimeSec = static_cast<double>(blk * blockSize) / sr;
            if (blkTimeSec >= 0.15 && blkTimeSec < 0.25)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = buf.getSample(0, i);
                    earlySq += y * y;
                    ++earlyCount;
                }
            }
            else if (blkTimeSec >= 0.90 && blkTimeSec < 1.00)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = buf.getSample(0, i);
                    lateSq += y * y;
                    ++lateCount;
                }
            }
        }

        const double earlyDb = toDb(std::sqrt(earlySq / std::max(1, earlyCount)));
        const double lateDb  = toDb(std::sqrt(lateSq / std::max(1, lateCount)));
        const double dropDb  = earlyDb - lateDb; // Target ~30 dB for 0.75 s on 1.5 s RT60
        check("RT60 Decay Accuracy (1.5 s)", dropDb > 22.0 && dropDb < 38.0,
              "0.75s drop=" + std::to_string(dropDb).substr(0, 5) + " dB (target ~30 dB)");
    }

    // 3. Freeze Infinite Sustain
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kPlate));
        setParam(state, NVerb::params::decay, 1.2f);
        setParam(state, NVerb::params::preDelay, 0.0f);
        setParam(state, NVerb::params::killDry, 1.0f);
        setParam(state, NVerb::params::freeze, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);

        // Excite for 0.15 s
        for (int blk = 0; blk < 14; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(blk * blockSize + i) / sr;
                const float x = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * t));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            dsp.process(buf, state, 120.0);
        }

        // Engage FREEZE and feed 2.0 s of silence (~188 blocks)
        setParam(state, NVerb::params::freeze, 1.0f);
        double startSq = 0.0, endSq = 0.0;
        int startCnt = 0, endCnt = 0;
        for (int blk = 0; blk < 190; ++blk)
        {
            buf.clear();
            dsp.process(buf, state, 120.0);
            if (blk >= 10 && blk < 20)
            {
                for (int i = 0; i < blockSize; ++i) { const double y = buf.getSample(0, i); startSq += y * y; ++startCnt; }
            }
            else if (blk >= 175 && blk < 185)
            {
                for (int i = 0; i < blockSize; ++i) { const double y = buf.getSample(0, i); endSq += y * y; ++endCnt; }
            }
        }
        const double startDb = toDb(std::sqrt(startSq / std::max(1, startCnt)));
        const double endDb   = toDb(std::sqrt(endSq / std::max(1, endCnt)));
        const double driftDb = std::abs(endDb - startDb);
        check("Freeze Infinite Sustain (2.0 s)", endDb > -38.0 && driftDb < 3.5,
              "start=" + std::to_string(startDb).substr(0, 6) + " dB, end=" + std::to_string(endDb).substr(0, 6)
              + " dB, drift=" + std::to_string(driftDb).substr(0, 4) + " dB");
    }

    // 4. Built-in Self-Ducking Attenuation
    {
        auto measureWetRmsDb = [&](float duckPct, float& grReported) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::decay, 2.5f);
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::duckAmount, duckPct);
            setParam(state, NVerb::params::duckRelease, 150.0f);
            setParam(state, NVerb::params::killDry, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);

            double sq = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 60; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = static_cast<double>(blk * blockSize + i) / sr;
                    const float x = static_cast<float>(0.45 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
                dsp.process(buf, state, 120.0);
                if (blk >= 30)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const double y = buf.getSample(0, i);
                        sq += y * y;
                        ++cnt;
                    }
                }
            }
            grReported = dsp.getMeterSnapshot().duckGrDb;
            return toDb(std::sqrt(sq / std::max(1, cnt)));
        };

        float grOff = 0.0f, grOn = 0.0f;
        const double wetOff = measureWetRmsDb(0.0f, grOff);
        const double wetOn  = measureWetRmsDb(100.0f, grOn);
        const double atten  = wetOff - wetOn;
        check("Built-in Self-Ducking Attenuation", atten > 10.0 && grOn > 10.0f,
              "atten=" + std::to_string(atten).substr(0, 5) + " dB, meterGR=" + std::to_string(grOn).substr(0, 5) + " dB");
    }

    // 5. Shimmer Octave-Up Spectral Lift
    {
        auto measure880Energy = [&](int modeIdx) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mode, static_cast<float>(modeIdx));
            setParam(state, NVerb::params::decay, 3.0f);
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::dampFreq, 16000.0f);
            setParam(state, NVerb::params::lpfFreq, 18000.0f);
            setParam(state, NVerb::params::killDry, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);

            double c880 = 0.0, s880 = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 70; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const int n = blk * blockSize + i;
                    const double t = static_cast<double>(n) / sr;
                    const float x = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
                dsp.process(buf, state, 120.0);
                if (blk >= 30)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const int n = blk * blockSize + i;
                        const double ph = 2.0 * juce::MathConstants<double>::pi * 880.0 * static_cast<double>(n) / sr;
                        const double y = buf.getSample(0, i);
                        c880 += y * std::cos(ph);
                        s880 += y * std::sin(ph);
                        ++cnt;
                    }
                }
            }
            const double amp = 2.0 * std::hypot(c880, s880) / std::max(1, cnt);
            return toDb(amp);
        };

        const double hall880 = measure880Energy(NVerb::params::kHall);
        const double shim880 = measure880Energy(NVerb::params::kShimmer);
        check("Shimmer Octave-Up (+12 st) Lift", shim880 > hall880 + 12.0,
              "880Hz: SHIMMER=" + std::to_string(shim880).substr(0, 6) + " dB vs HALL=" + std::to_string(hall880).substr(0, 6) + " dB");
    }

    // 6. CPU Headroom Benchmark (SHIMMER + Ducking + Modulation)
    {
        proc.setCurrentProgram(12); // Celestial Octave Shimmer
        setParam(state, NVerb::params::duckAmount, 50.0f);
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> buf(2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            buf.setSample(0, i, 0.25f * std::sin(0.07f * static_cast<float>(i)));
            buf.setSample(1, i, 0.25f * std::cos(0.07f * static_cast<float>(i)));
        }

        constexpr int blocks = 200; // ~2.13 s of audio
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, state, 120.0);
        const auto t1 = std::chrono::steady_clock::now();

        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * blockSize) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (Shimmer + Mod + Duck)", cpuPct < 15.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    // 7. Tail EQ Low/High Shelf & Damping Contour Verification
    {
        const float flatLow  = NVerb::Processor::computeTailResponseDb(100.0f, 20.0f, 20000.0f, 0.0f, 0.0f, 20000.0f, static_cast<float>(sr));
        const float boostLow = NVerb::Processor::computeTailResponseDb(100.0f, 20.0f, 20000.0f, 6.0f, 0.0f, 20000.0f, static_cast<float>(sr));
        const float flatHi   = NVerb::Processor::computeTailResponseDb(8000.0f, 20.0f, 20000.0f, 0.0f, 0.0f, 20000.0f, static_cast<float>(sr));
        const float cutHi    = NVerb::Processor::computeTailResponseDb(8000.0f, 20.0f, 20000.0f, 0.0f, -6.0f, 20000.0f, static_cast<float>(sr));
        const float lowDelta = boostLow - flatLow;
        const float hiDelta  = cutHi - flatHi;
        check("Tail EQ Low/High Shelf Accuracy",
              lowDelta > 4.5f && lowDelta < 6.5f && hiDelta < -4.2f && hiDelta > -6.5f,
              "100Hz +6dB=" + std::to_string(lowDelta).substr(0, 4) + " dB, 8kHz -6dB=" + std::to_string(hiDelta).substr(0, 5) + " dB");
    }

    // 8. Mono-to-Stereo Layout Support & External Sidechain Ducking
    {
        NVerbAudioProcessor::BusesLayout m2s;
        m2s.inputBuses.add(juce::AudioChannelSet::mono());
        m2s.inputBuses.add(juce::AudioChannelSet::stereo());
        m2s.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool m2sOk = proc.isBusesLayoutSupported(m2s);

        // External sidechain ducking: quiet main signal + loud sidechain signal -> strong ducking when extSc=ON
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NVerb::params::decay, 2.5f);
        setParam(state, NVerb::params::preDelay, 0.0f);
        setParam(state, NVerb::params::duckAmount, 100.0f);
        setParam(state, NVerb::params::duckRelease, 120.0f);
        setParam(state, NVerb::params::extSc, 1.0f);
        setParam(state, NVerb::params::killDry, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);

        juce::AudioBuffer<float> mainBuf(2, blockSize);
        juce::AudioBuffer<float> scBuf(2, blockSize);
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(blk * blockSize + i) / sr;
                const float mainX = static_cast<float>(0.02 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                const float scX   = static_cast<float>(0.65 * std::sin(2.0 * juce::MathConstants<double>::pi * 120.0 * t));
                mainBuf.setSample(0, i, mainX);
                mainBuf.setSample(1, i, mainX);
                scBuf.setSample(0, i, scX);
                scBuf.setSample(1, i, scX);
            }
            dsp.process(mainBuf, state, 120.0, &scBuf);
        }
        const float extGr = dsp.getMeterSnapshot().duckGrDb;
        check("Mono-to-Stereo + Ext Sidechain Ducking", m2sOk && extGr > 12.0f,
              "m2s=" + std::string(m2sOk ? "yes" : "no") + ", extScGR=" + std::to_string(extGr).substr(0, 5) + " dB");
    }

    // 9. Mix Lock & Output Gain
    {
        setParam(state, NVerb::params::mix, 67.5f);
        setParam(state, NVerb::params::mixLock, 1.0f);
        proc.setCurrentProgram(0);
        const float mixAfter0 = nbundle::dsp::loadFloat(state, NVerb::params::mix, 0.0f);
        proc.setCurrentProgram(2);
        const float mixAfter2 = nbundle::dsp::loadFloat(state, NVerb::params::mix, 0.0f);
        setParam(state, NVerb::params::mixLock, 0.0f);
        const bool lockOk = std::abs(mixAfter0 - 67.5f) < 0.2f && std::abs(mixAfter2 - 67.5f) < 0.2f;

        auto measureGainOut = [&](float outDb) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mix, 0.0f);
            setParam(state, NVerb::params::outputGain, outDb);
            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double sq = 0.0;
            for (int blk = 0; blk < 12; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = 0.25f * std::sin(0.05f * static_cast<float>(blk * blockSize + i));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
                dsp.process(buf, state, 120.0);
                if (blk == 11)
                    for (int i = 0; i < blockSize; ++i)
                        sq += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
            }
            return toDb(std::sqrt(sq / blockSize));
        };
        const double g0 = measureGainOut(0.0f);
        const double g6 = measureGainOut(6.0f);
        const double gainDelta = g6 - g0;
        check("Mix Lock & Output Gain (+6 dB)", lockOk && gainDelta > 5.5 && gainDelta < 6.5,
              "lock=" + std::string(lockOk ? "yes" : "no") + ", +6dB delta=" + std::to_string(gainDelta).substr(0, 4) + " dB");
    }

    // 10. ER Level & Bass Decay Multiplier (LF RT60)
    {
        auto measureErEarlyRms = [&](float erPct) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kRoom));
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::erLevel, erPct);
            setParam(state, NVerb::params::killDry, 1.0f);
            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double sq = 0.0;
            for (int blk = 0; blk < 6; ++blk)
            {
                buf.clear();
                if (blk == 0) { buf.setSample(0, 0, 0.9f); buf.setSample(1, 0, 0.9f); }
                dsp.process(buf, state, 120.0);
                if (blk >= 1 && blk <= 3)
                    for (int i = 0; i < blockSize; ++i)
                        sq += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
            }
            return toDb(std::sqrt(sq / (3 * blockSize)));
        };
        const double er0   = measureErEarlyRms(0.0f);
        const double er100 = measureErEarlyRms(100.0f);

        auto measureBassTailDb = [&](float bMult) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kHall));
            setParam(state, NVerb::params::decay, 1.6f);
            setParam(state, NVerb::params::bassMult, bMult);
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::hpfFreq, 20.0f);
            setParam(state, NVerb::params::killDry, 1.0f);
            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double sq = 0.0;
            int cnt = 0;
            bool finite = true;
            for (int blk = 0; blk < 80; ++blk)
            {
                buf.clear();
                if (blk < 6)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const double t = static_cast<double>(blk * blockSize + i) / sr;
                        const float x = static_cast<float>(0.45 * std::sin(2.0 * juce::MathConstants<double>::pi * 90.0 * t));
                        buf.setSample(0, i, x);
                        buf.setSample(1, i, x);
                    }
                }
                dsp.process(buf, state, 120.0);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) finite = false;
                    if (blk >= 55 && blk < 75)
                    {
                        sq += static_cast<double>(y) * static_cast<double>(y);
                        ++cnt;
                    }
                }
            }
            return finite ? toDb(std::sqrt(sq / std::max(1, cnt))) : -999.0;
        };
        const double bassShort = measureBassTailDb(0.5f);
        const double bassLong  = measureBassTailDb(2.0f);
        check("ER Level & Bass Mult (LF RT60)",
              (er100 > er0 + 2.0) && (bassLong > bassShort + 8.0),
              "ER100-ER0=" + std::to_string(er100 - er0).substr(0, 4) + " dB, Bass2x-0.5x=" + std::to_string(bassLong - bassShort).substr(0, 5) + " dB");
    }

    // 11. NONLIN / Gated Reverb: Dense Flat Burst & Steep Cutoff
    {
        proc.setCurrentProgram(proc.getNumPrograms() - 1);
        setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kNonlin));
        setParam(state, NVerb::params::decay, 1.0f); // hold ~0.30s
        setParam(state, NVerb::params::preDelay, 0.0f);
        setParam(state, NVerb::params::killDry, 1.0f);
        setParam(state, NVerb::params::duckAmount, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);

        double burstEarlySq = 0.0, burstLateSq = 0.0, postGateSq = 0.0;
        int burstEarlyCnt = 0, burstLateCnt = 0, postGateCnt = 0;
        bool finite = true;
        for (int blk = 0; blk < 90; ++blk)
        {
            buf.clear();
            if (blk < 2)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = static_cast<double>(blk * blockSize + i) / sr;
                    const float x = static_cast<float>(0.45 * std::sin(2.0 * juce::MathConstants<double>::pi * 260.0 * t)
                                                     + 0.30 * std::sin(2.0 * juce::MathConstants<double>::pi * 1240.0 * t));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
            }
            dsp.process(buf, state, 120.0);
            const double tSec = static_cast<double>(blk * blockSize) / sr;
            for (int i = 0; i < blockSize; ++i)
            {
                const float y = buf.getSample(0, i);
                if (!std::isfinite(y)) finite = false;
                if (tSec >= 0.06 && tSec < 0.14)      { burstEarlySq += y * y; ++burstEarlyCnt; }
                else if (tSec >= 0.16 && tSec < 0.25) { burstLateSq  += y * y; ++burstLateCnt;  }
                else if (tSec >= 0.55 && tSec < 0.75) { postGateSq   += y * y; ++postGateCnt;   }
            }
        }
        const double burstEarlyDb = toDb(std::sqrt(burstEarlySq / std::max(1, burstEarlyCnt)));
        const double burstLateDb  = toDb(std::sqrt(burstLateSq  / std::max(1, burstLateCnt)));
        const double postGateDb   = toDb(std::sqrt(postGateSq   / std::max(1, postGateCnt)));
        const double flatnessDb   = std::abs(burstEarlyDb - burstLateDb);
        const double cutoffDropDb = burstLateDb - postGateDb;
        check("NONLIN Flat Burst & Steep Gate Cutoff",
              finite && burstLateDb > -32.0 && flatnessDb < 6.0 && cutoffDropDb > 22.0,
              "flatness=" + std::to_string(flatnessDb).substr(0, 4) + " dB, gateDrop=" + std::to_string(cutoffDropDb).substr(0, 5) + " dB");
    }

    // 12. SPRING & BLACKHOLE Distinct Tail Signatures vs HALL
    {
        auto renderModeTail = [&](int modeIdx, std::vector<float>& outSamples) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mode, static_cast<float>(modeIdx));
            setParam(state, NVerb::params::decay, 3.0f);
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::dampFreq, 14000.0f);
            setParam(state, NVerb::params::lpfFreq, 18000.0f);
            setParam(state, NVerb::params::modDepth, 50.0f);
            setParam(state, NVerb::params::killDry, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            outSamples.clear();
            outSamples.reserve(60 * blockSize);
            bool finite = true;
            for (int blk = 0; blk < 60; ++blk)
            {
                buf.clear();
                if (blk == 0)
                {
                    for (int i = 0; i < 64; ++i)
                    {
                        const float x = 0.6f * std::sin(0.28f * static_cast<float>(i));
                        buf.setSample(0, i, x);
                        buf.setSample(1, i, x);
                    }
                }
                dsp.process(buf, state, 120.0);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) finite = false;
                    outSamples.push_back(y);
                }
            }
            return finite;
        };

        auto relDiffRatio = [](const std::vector<float>& a, const std::vector<float>& b) {
            double diffSq = 0.0;
            double refSq  = 0.0;
            const size_t n = std::min(a.size(), b.size());
            for (size_t i = 0; i < n; ++i)
            {
                const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
                diffSq += d * d;
                refSq  += 0.5 * (static_cast<double>(a[i]) * a[i] + static_cast<double>(b[i]) * b[i]);
            }
            return std::sqrt(diffSq / std::max(1.0e-12, refSq));
        };

        std::vector<float> hallSig, springSig, blackholeSig, shimmerSig;
        const bool okH = renderModeTail(NVerb::params::kHall, hallSig);
        const bool okS = renderModeTail(NVerb::params::kSpring, springSig);
        const bool okB = renderModeTail(NVerb::params::kBlackhole, blackholeSig);
        const bool okM = renderModeTail(NVerb::params::kShimmer, shimmerSig);

        const double springVsHall = relDiffRatio(springSig, hallSig);
        const double bhVsHall     = relDiffRatio(blackholeSig, hallSig);
        const double bhVsShimmer  = relDiffRatio(blackholeSig, shimmerSig);
        check("SPRING & BLACKHOLE Distinct Tails",
              okH && okS && okB && okM && springVsHall > 0.8 && bhVsHall > 0.8 && bhVsShimmer > 0.8,
              "SPRING/HALL diff=" + std::to_string(springVsHall).substr(0, 4)
              + "x, BH/HALL=" + std::to_string(bhVsHall).substr(0, 4)
              + "x, BH/SHIM=" + std::to_string(bhVsShimmer).substr(0, 4) + "x");
    }

    // 13. High RT60 Multiplier (True 3-Band FDN Decay EQ)
    {
        auto measureHighTailDb = [&](float hMult) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kHall));
            setParam(state, NVerb::params::decay, 1.8f);
            setParam(state, NVerb::params::bassMult, 1.0f);
            setParam(state, NVerb::params::highMult, hMult);
            setParam(state, NVerb::params::dampFreq, 18000.0f);
            setParam(state, NVerb::params::lpfFreq, 20000.0f);
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::killDry, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);

            double sq = 0.0;
            int cnt = 0;
            bool finite = true;
            for (int blk = 0; blk < 85; ++blk)
            {
                buf.clear();
                if (blk < 5)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const double t = static_cast<double>(blk * blockSize + i) / sr;
                        const float x = static_cast<float>(0.40 * std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * t));
                        buf.setSample(0, i, x);
                        buf.setSample(1, i, x);
                    }
                }
                dsp.process(buf, state, 120.0);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) finite = false;
                    if (blk >= 50 && blk < 75)
                    {
                        sq += static_cast<double>(y) * static_cast<double>(y);
                        ++cnt;
                    }
                }
            }
            return finite ? toDb(std::sqrt(sq / std::max(1, cnt))) : -999.0;
        };

        const double hiShort = measureHighTailDb(0.25f);
        const double hiMid   = measureHighTailDb(1.00f);
        const double hiLong  = measureHighTailDb(1.50f);
        check("High RT60 Multiplier (0.25x..1.5x)",
              hiShort > -200.0 && hiMid > hiShort + 8.0 && hiLong > hiMid + 1.5,
              "0.25x=" + std::to_string(hiShort).substr(0, 6) + " dB, 1.0x=" + std::to_string(hiMid).substr(0, 6)
              + " dB, 1.5x=" + std::to_string(hiLong).substr(0, 6) + " dB");
    }

    // 14. Diffusion Control (4-Stage Allpass Input Diffuser Density)
    {
        auto measureEarlyCrestDb = [&](float diffPct) {
            proc.setCurrentProgram(proc.getNumPrograms() - 1);
            setParam(state, NVerb::params::mode, static_cast<float>(NVerb::params::kHall));
            setParam(state, NVerb::params::decay, 2.0f);
            setParam(state, NVerb::params::preDelay, 0.0f);
            setParam(state, NVerb::params::erLevel, 0.0f);
            setParam(state, NVerb::params::diffusion, diffPct);
            setParam(state, NVerb::params::killDry, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);

            // Settle parameter smoothers (smoothDiff) before injecting the test impulse
            for (int blk = 0; blk < 8; ++blk)
            {
                buf.clear();
                dsp.process(buf, state, 120.0);
            }

            double sq = 0.0;
            double peak = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 12; ++blk)
            {
                buf.clear();
                if (blk == 0)
                {
                    buf.setSample(0, 0, 0.9f);
                    buf.setSample(1, 0, 0.9f);
                }
                dsp.process(buf, state, 120.0);
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = std::abs(static_cast<double>(buf.getSample(0, i)));
                    peak = std::max(peak, y);
                    sq += y * y;
                    ++cnt;
                }
            }
            const double rms = std::sqrt(sq / std::max(1, cnt));
            return toDb(peak / std::max(1.0e-9, rms));
        };

        const double crest0   = measureEarlyCrestDb(0.0f);
        const double crest100 = measureEarlyCrestDb(100.0f);
        check("Diffusion Control (0% vs 100% Smear)",
              crest0 > crest100 + 3.0,
              "crest0%=" + std::to_string(crest0).substr(0, 5) + " dB, crest100%=" + std::to_string(crest100).substr(0, 5) + " dB");
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

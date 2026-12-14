#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NImageProcessor.h"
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

double rmsChannel(const juce::AudioBuffer<float>& buf, int ch, int startSample = 0)
{
    double sum = 0.0;
    const int n = buf.getNumSamples() - startSample;
    for (int i = startSample; i < buf.getNumSamples(); ++i)
    {
        const double v = static_cast<double>(buf.getSample(ch, i));
        sum += v * v;
    }
    return std::sqrt(sum / std::max(1, n));
}

double rmsSide(const juce::AudioBuffer<float>& buf, int startSample = 0)
{
    double sum = 0.0;
    const int n = buf.getNumSamples() - startSample;
    for (int i = startSample; i < buf.getNumSamples(); ++i)
    {
        const double s = 0.5 * (static_cast<double>(buf.getSample(0, i)) - static_cast<double>(buf.getSample(1, i)));
        sum += s * s;
    }
    return std::sqrt(sum / std::max(1, n));
}

double rmsMid(const juce::AudioBuffer<float>& buf, int startSample = 0)
{
    double sum = 0.0;
    const int n = buf.getNumSamples() - startSample;
    for (int i = startSample; i < buf.getNumSamples(); ++i)
    {
        const double m = 0.5 * (static_cast<double>(buf.getSample(0, i)) + static_cast<double>(buf.getSample(1, i)));
        sum += m * m;
    }
    return std::sqrt(sum / std::max(1, n));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0); // "Master Clean Tight Low"

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    constexpr int totalBlocks = 140;
    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        const double mod = 0.65 + 0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * static_cast<double>(blk) / 36.0);
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double low  = 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 75.0 * t);
            const double midL = 0.24 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t);
            const double midR = 0.24 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t + 1.10 * mod);
            const double hiL  = 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 4800.0 * t);
            const double hiR  = 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 4800.0 * t + 1.55 * mod);
            buf.setSample(0, i, static_cast<float>((low + midL + hiL) * mod));
            buf.setSample(1, i, static_cast<float>((low * 0.85 + midR + hiR) * mod));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NImageAudioProcessorEditor*>(editor.get()))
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

bool gateLr4FlatSum()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kXoverLow, 200.0f);
    setParam(st, NImage::params::kXoverHigh, 2800.0f);
    setParam(st, NImage::params::kMonoMaker, 0.0f);
    setParam(st, NImage::params::kStereoize, 0.0f);
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);
    setParam(st, NImage::params::kLowPan, 0.0f);
    setParam(st, NImage::params::kMidPan, 0.0f);
    setParam(st, NImage::params::kHighPan, 0.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    const double freqs[] = { 60.0, 200.0, 800.0, 2800.0, 8000.0 };
    double maxErrDb = 0.0;
    juce::MidiBuffer midi;

    for (double f : freqs)
    {
        proc.releaseResources();
        proc.prepareToPlay(48000.0, 512);

        juce::AudioBuffer<float> buf(2, 512);
        double inSumSq = 0.0, outSumSq = 0.0;
        long count = 0;
        double ph = 0.0;
        for (int blk = 0; blk < 48; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.4f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * f * ph / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s * 0.7f);
                ph += 1.0;
            }
            if (blk >= 24)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double v = buf.getSample(0, i);
                    inSumSq += v * v;
                }
            }
            proc.processBlock(buf, midi);
            if (!checkFinite(buf))
                return false;
            if (blk >= 24)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double v = buf.getSample(0, i);
                    outSumSq += v * v;
                }
                count += 512;
            }
        }
        const double inRms = std::sqrt(inSumSq / std::max(1L, count));
        const double outRms = std::sqrt(outSumSq / std::max(1L, count));
        const double errDb = std::abs(20.0 * std::log10(std::max(1.0e-9, outRms) / std::max(1.0e-9, inRms)));
        maxErrDb = std::max(maxErrDb, errDb);
    }

    const bool ok = maxErrDb < 0.05;
    std::cout << "[GATE] LR4 Flat Sum: maxErrDb=" << std::fixed << std::setprecision(4) << maxErrDb
              << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateMonoMaker()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kMonoMaker, 1.0f);
    setParam(st, NImage::params::kMonoMakerFreq, 150.0f);
    setParam(st, NImage::params::kStereoize, 0.0f);
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    double outSideRms = 0.0;
    double outMidRms = 0.0;

    // 50 Hz wide stereo input (L and R 90 deg out of phase)
    for (int blk = 0; blk < 32; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            buf.setSample(0, i, 0.4f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 50.0 * t)));
            buf.setSample(1, i, 0.4f * static_cast<float>(std::cos(2.0 * juce::MathConstants<double>::pi * 50.0 * t)));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
        if (blk == 31)
        {
            outSideRms = rmsSide(buf);
            outMidRms = rmsMid(buf);
        }
    }

    const double sideSuppressDb = 20.0 * std::log10(std::max(1.0e-9, outSideRms) / std::max(1.0e-9, outMidRms));
    const bool ok = sideSuppressDb < -25.0;
    std::cout << "[GATE] Mono Maker (<100Hz collapse): sideRatioDb=" << std::fixed << std::setprecision(2)
              << sideSuppressDb << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateStereoize()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kMonoMaker, 0.0f);
    setParam(st, NImage::params::kStereoize, 85.0f);
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    double inMidSumSq = 0.0, outMidSumSq = 0.0, outSideSumSq = 0.0;
    long count = 0;

    for (int blk = 0; blk < 40; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const float m = 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 880.0 * t)
                                                       + 0.6 * std::sin(2.0 * juce::MathConstants<double>::pi * 2400.0 * t));
            buf.setSample(0, i, m);
            buf.setSample(1, i, m);
            ph += 1.0;
        }
        if (blk >= 20)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double m = 0.5 * (buf.getSample(0, i) + buf.getSample(1, i));
                inMidSumSq += m * m;
            }
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
        if (blk >= 20)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double m = 0.5 * (buf.getSample(0, i) + buf.getSample(1, i));
                const double s = 0.5 * (buf.getSample(0, i) - buf.getSample(1, i));
                outMidSumSq += m * m;
                outSideSumSq += s * s;
            }
            count += 512;
        }
    }

    const double inMidRms = std::sqrt(inMidSumSq / std::max(1L, count));
    const double outMidRms = std::sqrt(outMidSumSq / std::max(1L, count));
    const double outSideRms = std::sqrt(outSideSumSq / std::max(1L, count));
    const double midErrDb = std::abs(20.0 * std::log10(std::max(1.0e-9, outMidRms) / std::max(1.0e-9, inMidRms)));
    const bool ok = (outSideRms > 0.05) && (midErrDb < 0.05);
    std::cout << "[GATE] Stereoize (mono->stereo, phase-safe): outSideRms=" << std::fixed << std::setprecision(4)
              << outSideRms << ", midErrDb=" << midErrDb << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gatePerBandWidth()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kXoverLow, 200.0f);
    setParam(st, NImage::params::kXoverHigh, 2800.0f);
    setParam(st, NImage::params::kMonoMaker, 0.0f);
    setParam(st, NImage::params::kStereoize, 0.0f);
    setParam(st, NImage::params::kLowWidth, 0.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 200.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    double lowSide = 0.0, highSide = 0.0;

    // Test 50 Hz stereo -> LowWidth=0% should collapse Low band to mono
    for (int blk = 0; blk < 24; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            buf.setSample(0, i, 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 50.0 * t)));
            buf.setSample(1, i, -0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 50.0 * t)));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (blk == 23)
            lowSide = rmsSide(buf);
    }

    // Test 6000 Hz stereo -> HighWidth=200% should double Side RMS
    double inHighSide = 0.0;
    for (int blk = 0; blk < 24; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            buf.setSample(0, i, 0.25f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * t)));
            buf.setSample(1, i, -0.25f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * t)));
            ph += 1.0;
        }
        if (blk == 23)
            inHighSide = rmsSide(buf);
        proc.processBlock(buf, midi);
        if (blk == 23)
            highSide = rmsSide(buf);
    }

    const double ratio = highSide / std::max(1.0e-9, inHighSide);
    const bool ok = (lowSide < 0.005) && (ratio > 1.90);
    std::cout << "[GATE] Per-Band Width: lowSideRms=" << std::fixed << std::setprecision(5) << lowSide
              << ", highSideGain=" << std::setprecision(3) << ratio << "x -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateMonoCheck()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kMonoCheck, 1.0f);
    setParam(st, NImage::params::kMonoMaker, 0.0f);
    setParam(st, NImage::params::kStereoize, 40.0f);
    setParam(st, NImage::params::kLowWidth, 140.0f);
    setParam(st, NImage::params::kMidWidth, 150.0f);
    setParam(st, NImage::params::kHighWidth, 160.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    double maxDiff = 0.0;
    double outMid = 0.0;

    for (int blk = 0; blk < 16; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            buf.setSample(0, i, 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t)));
            buf.setSample(1, i, 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t)));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
        for (int i = 0; i < 512; ++i)
            maxDiff = std::max(maxDiff, static_cast<double>(std::abs(buf.getSample(0, i) - buf.getSample(1, i))));
        if (blk == 15)
            outMid = rmsMid(buf);
    }

    const bool ok = (maxDiff < 1.0e-6) && (outMid > 0.05);
    std::cout << "[GATE] Mono Check (L == R): maxDiff=" << std::scientific << std::setprecision(2)
              << maxDiff << ", outMid=" << std::fixed << std::setprecision(3) << outMid
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateDynamicWidth()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kMonoCheck, 0.0f);
    setParam(st, NImage::params::kMonoMaker, 0.0f);
    setParam(st, NImage::params::kStereoize, 0.0f);
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);
    setParam(st, NImage::params::kDynWidth, 100.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    // 1. Silent lead-in (10 blocks) to settle envelopes at zero
    for (int blk = 0; blk < 10; ++blk)
    {
        buf.clear();
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
    }

    // 2. Sharp transient onset (block 0): 1 kHz stereo (L=sin, R=0 -> strong Mid + Side)
    double transientRatio = 0.0;
    double sustainRatio = 0.0;
    for (int blk = 0; blk < 30; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const float s = 0.60f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * t));
            buf.setSample(0, i, s);
            buf.setSample(1, i, 0.0f);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
        if (blk == 0)
        {
            // Skip first 48 samples (1 ms) for smoother + attack settle, measure transient narrowing
            const double sRms = rmsSide(buf, 48);
            const double mRms = rmsMid(buf, 48);
            transientRatio = sRms / std::max(1.0e-9, mRms);
        }
        if (blk == 29)
        {
            const double sRms = rmsSide(buf);
            const double mRms = rmsMid(buf);
            sustainRatio = sRms / std::max(1.0e-9, mRms);
        }
    }

    const bool ok = (sustainRatio > 0.80) && (transientRatio < sustainRatio * 0.45);
    std::cout << "[GATE] Dynamic Width (transient narrows side vs sustain): transientS/M="
              << std::fixed << std::setprecision(3) << transientRatio
              << ", sustainS/M=" << sustainRatio << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gatePerBandDynWidthIndependence()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kXoverLow, 200.0f);
    setParam(st, NImage::params::kXoverHigh, 2800.0f);
    setParam(st, NImage::params::kMonoMaker, 0.0f);
    setParam(st, NImage::params::kStereoize, 0.0f);
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);
    setParam(st, NImage::params::kDynWidth, 100.0f);
    setParam(st, NImage::params::kOutput, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    // 1. Settle steady wide 6 kHz stereo pad in High band (20 blocks)
    double baseHighSide = 0.0;
    for (int blk = 0; blk < 20; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const float hi = 0.15f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * t));
            buf.setSample(0, i, hi);
            buf.setSample(1, i, -hi); // pure Side in High band
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
        if (blk == 19)
            baseHighSide = rmsSide(buf);
    }

    // 2. Inject huge 60 Hz mono kick transient in Low band (smooth 2ms onset, no broadband click)
    //    while keeping 6 kHz stereo pad steady
    double kickHighSide = 0.0;
    for (int i = 0; i < 512; ++i)
    {
        const double t = ph / 48000.0;
        const double kickT = static_cast<double>(i) / 48000.0;
        const double kickEnv = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::pi * std::min(1.0, kickT / 0.002));
        const float kick = 0.70f * static_cast<float>(kickEnv * std::sin(2.0 * juce::MathConstants<double>::pi * 60.0 * kickT));
        const float hi   = 0.15f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * t));
        buf.setSample(0, i, kick + hi);
        buf.setSample(1, i, kick - hi);
        ph += 1.0;
    }
    proc.processBlock(buf, midi);
    if (!checkFinite(buf))
        return false;
    kickHighSide = rmsSide(buf, 48);

    const double retention = kickHighSide / std::max(1.0e-9, baseHighSide);
    const bool ok = retention > 0.90;
    std::cout << "[GATE] Per-Band DynWidth Independence (kick leaves High intact): retention="
              << std::fixed << std::setprecision(3) << retention << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateMonitorModes()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kMonoCheck, 0.0f);
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 100.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    auto runMode = [&](int modeIdx, double& outL, double& outR, double& diffLR) -> bool
    {
        setParam(st, NImage::params::kMonitorMode, static_cast<float>(modeIdx));
        for (int blk = 0; blk < 12; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = ph / 48000.0;
                const float l = 0.40f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 500.0 * t));
                const float r = 0.10f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 500.0 * t));
                buf.setSample(0, i, l);
                buf.setSample(1, i, r);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (!checkFinite(buf))
                return false;
        }
        outL = rmsChannel(buf, 0);
        outR = rmsChannel(buf, 1);
        double maxD = 0.0;
        for (int i = 0; i < 512; ++i)
            maxD = std::max(maxD, static_cast<double>(std::abs(buf.getSample(0, i) - buf.getSample(1, i))));
        diffLR = maxD;
        return true;
    };

    double lSide = 0, rSide = 0, dSide = 0;
    double lLeft = 0, rLeft = 0, dLeft = 0;
    double lRight = 0, rRight = 0, dRight = 0;
    double lSwap = 0, rSwap = 0, dSwap = 0;

    bool ok = runMode(2, lSide, rSide, dSide)
           && runMode(3, lLeft, rLeft, dLeft)
           && runMode(4, lRight, rRight, dRight)
           && runMode(5, lSwap, rSwap, dSwap);

    // L=0.4, R=0.1 -> SIDE=0.15, LEFT=0.4, RIGHT=0.1, SWAP=(0.1, 0.4)
    ok &= (dSide < 1.0e-5) && (lSide > 0.08 && lSide < 0.14);
    ok &= (dLeft < 1.0e-5) && (lLeft > lRight * 3.0);
    ok &= (dRight < 1.0e-5) && (rRight > 0.05 && rRight < 0.10);
    ok &= (rSwap > lSwap * 3.0);

    std::cout << "[GATE] Monitor Audition Modes (SIDE/L/R/SWAP): sideRms=" << std::fixed << std::setprecision(3)
              << lSide << ", swapR/L=" << (rSwap / std::max(1.0e-9, lSwap))
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateCorrGuard()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kCorrGuard, 2.0f); // +0.2 threshold
    setParam(st, NImage::params::kLowWidth, 100.0f);
    setParam(st, NImage::params::kMidWidth, 180.0f);
    setParam(st, NImage::params::kHighWidth, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    // Feed 1 kHz signal with strong out-of-phase component (M=0.2, S=0.4 -> negative correlation)
    for (int blk = 0; blk < 40; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double m = 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * t);
            const double s = 0.35 * std::cos(2.0 * juce::MathConstants<double>::pi * 1000.0 * t);
            buf.setSample(0, i, static_cast<float>(m + s));
            buf.setSample(1, i, static_cast<float>(m - s));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
    }

    const auto snap = proc.getDsp().getMeterSnapshot();
    const bool ok = snap.bandCorr[1] >= 0.14f;
    std::cout << "[GATE] Per-Band Correlation Guard (+0.2): midBandCorr=" << std::fixed << std::setprecision(3)
              << snap.bandCorr[1] << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateStereoizeCleanMode()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kStereoize, 85.0f);
    setParam(st, NImage::params::kStereoizeMode, 1.0f); // CLEAN all-pass

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    double inMidSq = 0.0, outMidSq = 0.0, outSideSq = 0.0;
    long count = 0;

    for (int blk = 0; blk < 40; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const float m = 0.35f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * t));
            buf.setSample(0, i, m);
            buf.setSample(1, i, m);
            ph += 1.0;
        }
        if (blk >= 20)
            for (int i = 0; i < 512; ++i)
                inMidSq += static_cast<double>(buf.getSample(0, i)) * buf.getSample(0, i);

        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;

        if (blk >= 20)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double m = 0.5 * (buf.getSample(0, i) + buf.getSample(1, i));
                const double s = 0.5 * (buf.getSample(0, i) - buf.getSample(1, i));
                outMidSq += m * m;
                outSideSq += s * s;
            }
            count += 512;
        }
    }

    const double inMidRms = std::sqrt(inMidSq / std::max(1L, count));
    const double outMidRms = std::sqrt(outMidSq / std::max(1L, count));
    const double outSideRms = std::sqrt(outSideSq / std::max(1L, count));
    const double midErrDb = std::abs(20.0 * std::log10(std::max(1.0e-9, outMidRms) / std::max(1.0e-9, inMidRms)));
    const bool ok = (outSideRms > 0.08) && (midErrDb < 0.05);
    std::cout << "[GATE] Stereoize CLEAN (comb-free all-pass): outSideRms=" << std::fixed << std::setprecision(4)
              << outSideRms << ", midErrDb=" << midErrDb << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateAutoGain()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kLowWidth, 180.0f);
    setParam(st, NImage::params::kMidWidth, 200.0f);
    setParam(st, NImage::params::kHighWidth, 200.0f);
    setParam(st, NImage::params::kAutoGain, 1.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    double inRms = 0.0, outRms = 0.0;

    for (int blk = 0; blk < 120; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / 48000.0;
            const double m = 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * t);
            const double s = 0.20 * std::cos(2.0 * juce::MathConstants<double>::pi * 1000.0 * t);
            buf.setSample(0, i, static_cast<float>(m + s));
            buf.setSample(1, i, static_cast<float>(m - s));
            ph += 1.0;
        }
        if (blk == 119)
            inRms = std::sqrt(0.5 * (rmsChannel(buf, 0) * rmsChannel(buf, 0) + rmsChannel(buf, 1) * rmsChannel(buf, 1)));
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            return false;
        if (blk == 119)
            outRms = std::sqrt(0.5 * (rmsChannel(buf, 0) * rmsChannel(buf, 0) + rmsChannel(buf, 1) * rmsChannel(buf, 1)));
    }

    const double errDb = std::abs(20.0 * std::log10(std::max(1.0e-9, outRms) / std::max(1.0e-9, inRms)));
    const bool ok = errDb < 0.35;
    std::cout << "[GATE] K-Weighted RMS Auto-Gain (200% width): loudnessErrDb=" << std::fixed << std::setprecision(3)
              << errDb << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateCpuHeadroom()
{
    NImageAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NImage::params::kPower, 1.0f);
    setParam(st, NImage::params::kMonoMaker, 1.0f);
    setParam(st, NImage::params::kStereoize, 65.0f);
    setParam(st, NImage::params::kLowWidth, 40.0f);
    setParam(st, NImage::params::kMidWidth, 120.0f);
    setParam(st, NImage::params::kHighWidth, 160.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 512; ++i)
    {
        buf.setSample(0, i, 0.25f * std::sin(0.05f * static_cast<float>(i)));
        buf.setSample(1, i, 0.25f * std::cos(0.05f * static_cast<float>(i)));
    }

    constexpr int numBlocks = 938; // ~10.0 seconds at 48 kHz
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < numBlocks; ++b)
        proc.processBlock(buf, midi);
    const auto t1 = std::chrono::steady_clock::now();

    const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(numBlocks * 512) / 48000.0;
    const double cpuPct = (elapsedSec / audioSec) * 100.0;
    const bool ok = cpuPct < 25.0;
    std::cout << "[GATE] CPU Headroom (10s @ 48kHz): " << std::fixed << std::setprecision(2)
              << cpuPct << "% -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        const juce::String arg(argv[i]);
        if (arg == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    bool allOk = true;
    allOk &= gateLr4FlatSum();
    allOk &= gateMonoMaker();
    allOk &= gateStereoize();
    allOk &= gatePerBandWidth();
    allOk &= gateMonoCheck();
    allOk &= gateDynamicWidth();
    allOk &= gatePerBandDynWidthIndependence();
    allOk &= gateMonitorModes();
    allOk &= gateCorrGuard();
    allOk &= gateStereoizeCleanMode();
    allOk &= gateAutoGain();
    allOk &= gateCpuHeadroom();

    std::cout << (allOk ? "ALL GATES PASSED\n" : "SOME GATES FAILED\n");
    return allOk ? 0 : 1;
}

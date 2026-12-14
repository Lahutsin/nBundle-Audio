#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NAlignProcessor.h"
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

double channelRms(const juce::AudioBuffer<float>& buf, int ch)
{
    double sum = 0.0;
    const int n = buf.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        const double v = static_cast<double>(buf.getSample(ch, i));
        sum += v * v;
    }
    return std::sqrt(sum / std::max(1, n));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NAlignAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kMode, 0.0f);     // STEREO L/R
    setParam(st, NAlign::params::kDelayMs, 3.40f); // Applied delay
    setParam(st, NAlign::params::kPhaseDeg, 35.0f);
    setParam(st, NAlign::params::kPhaseFreq, 220.0f);
    setParam(st, NAlign::params::kLowPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kLowXoverHz, 160.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    constexpr double sr = 48000.0;
    constexpr double offsetSec = 0.0034; // 3.4 ms

    for (int blk = 0; blk < 24; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double tL = ph / sr - offsetSec;
            const double tR = ph / sr;
            auto sig = [](double t) -> double
            {
                if (t < 0.0) return 0.0;
                return 0.28 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                     + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 233.0 * t)
                     + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 517.0 * t)
                     + 0.09 * std::sin(2.0 * juce::MathConstants<double>::pi * 1140.0 * t);
            };
            buf.setSample(0, i, static_cast<float>(sig(tL)));
            buf.setSample(1, i, static_cast<float>(sig(tR)));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NAlignAudioProcessorEditor*>(editor.get()))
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

bool gateSubSampleDelay()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f);
    setParam(st, NAlign::params::kDelayMs, 5.25f); // 252.0 samples
    setParam(st, NAlign::params::kFineSamples, 0.5f); // +0.5 samples -> 252.5 samples total
    setParam(st, NAlign::params::kMix, 100.0f);
    setParam(st, NAlign::params::kPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kInvert, 0.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    // Settle smoother for 2 blocks of silence
    for (int b = 0; b < 2; ++b)
    {
        buf.clear();
        proc.processBlock(buf, midi);
    }

    // Send impulse at sample 64 on both L and R
    buf.clear();
    buf.setSample(0, 64, 1.0f);
    buf.setSample(1, 64, 1.0f);
    proc.processBlock(buf, midi);

    // Collect R output over 1024 samples (this block + next block)
    std::vector<float> outR(1024, 0.0f);
    for (int i = 0; i < 512; ++i)
        outR[static_cast<size_t>(i)] = buf.getSample(1, i);

    buf.clear();
    proc.processBlock(buf, midi);
    for (int i = 0; i < 512; ++i)
        outR[static_cast<size_t>(512 + i)] = buf.getSample(1, i);

    // Expected position = 64 + 252.5 = 316.5
    // Compute energy-weighted centroid around [312..321]
    double num = 0.0, den = 0.0;
    for (int i = 310; i <= 324; ++i)
    {
        const double w = static_cast<double>(outR[static_cast<size_t>(i)]);
        const double w2 = w * w;
        num += static_cast<double>(i) * w2;
        den += w2;
    }
    const double centroid = (den > 1.0e-9) ? (num / den) : 0.0;
    const double errSamples = std::abs(centroid - 316.5);
    const bool ok = errSamples < 0.25;
    std::cout << "[Gate 1] Sub-sample delay (252.5 smpl): centroid=" << std::fixed << std::setprecision(3)
              << centroid << " (expected 316.5, err=" << errSamples << " smpl) -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gatePolarityInvert()
{
    NAlignAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f);
    setParam(st, NAlign::params::kDelayMs, 0.0f);
    setParam(st, NAlign::params::kFineSamples, 0.0f);
    setParam(st, NAlign::params::kInvert, 1.0f);
    setParam(st, NAlign::params::kPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kMix, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    for (int blk = 0; blk < 4; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * ph / 48000.0));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    double sumSq = 0.0;
    for (int i = 0; i < 512; ++i)
    {
        const double d = static_cast<double>(buf.getSample(0, i) + buf.getSample(1, i));
        sumSq += d * d;
    }
    const double cancelRms = std::sqrt(sumSq / 512.0);
    const double cancelDb = 20.0 * std::log10(std::max(1.0e-12, cancelRms));
    const bool ok = cancelRms < 1.0e-5;
    std::cout << "[Gate 2] Polarity Invert cancellation: L+R RMS=" << std::setprecision(2) << cancelDb
              << " dBFS -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateAllPassPhase()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f);
    setParam(st, NAlign::params::kDelayMs, 0.0f);
    setParam(st, NAlign::params::kFineSamples, 0.0f);
    setParam(st, NAlign::params::kInvert, 0.0f);
    setParam(st, NAlign::params::kPhaseDeg, 180.0f);
    setParam(st, NAlign::params::kPhaseFreq, 250.0f);
    setParam(st, NAlign::params::kMix, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    // 1) Broadband RMS preservation (measure over 1.0s after settling so cross-terms average out)
    double inSumSq = 0.0, outSumSq = 0.0;
    long long countSamples = 0;
    for (int blk = 0; blk < 112; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / sr;
            const float s = static_cast<float>(
                0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 80.0 * t)
              + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 250.0 * t)
              + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 900.0 * t)
              + 0.15 * std::sin(2.0 * juce::MathConstants<double>::pi * 3200.0 * t));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            if (blk >= 16)
                inSumSq += static_cast<double>(s) * static_cast<double>(s);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (blk >= 16)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double y = static_cast<double>(buf.getSample(1, i));
                outSumSq += y * y;
            }
            countSamples += 512;
        }
    }

    const double inRms = std::sqrt(inSumSq / static_cast<double>(countSamples));
    const double outRms = std::sqrt(outSumSq / static_cast<double>(countSamples));
    const double diffDb = 20.0 * std::log10(std::max(1.0e-9, outRms) / std::max(1.0e-9, inRms));

    // 2) Verify 180 deg phase shift at 250 Hz (L + R should cancel)
    proc.reset();
    ph = 0.0;
    double sumSq = 0.0;
    for (int blk = 0; blk < 16; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 250.0 * ph / sr));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if (blk == 15)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double d = static_cast<double>(buf.getSample(0, i) + buf.getSample(1, i));
                sumSq += d * d;
            }
        }
    }
    const double cancelRms = std::sqrt(sumSq / 512.0);

    const bool ok = std::abs(diffDb) < 0.05 && cancelRms < 0.02;
    std::cout << "[Gate 3] All-Pass 180 deg @ 250 Hz: RMS diff=" << std::setprecision(4) << diffDb
              << " dB, 250Hz L+R cancel RMS=" << cancelRms << " -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateCrossCorrelationDetector()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f); // STEREO L/R
    setParam(st, NAlign::params::kDelayMs, 0.0f);
    setParam(st, NAlign::params::kInvert, 0.0f);
    setParam(st, NAlign::params::kPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kMix, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    constexpr double offsetSec = 0.005; // 5.0 ms

    auto genSig = [](double t) -> float
    {
        if (t < 0.0) return 0.0f;
        return static_cast<float>(
            0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 137.0 * t)
          + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 311.0 * t)
          + 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 683.0 * t)
          + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 1429.0 * t)
          + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 2711.0 * t));
    };

    for (int blk = 0; blk < 20; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, genSig(ph / sr - offsetSec)); // L delayed by 5 ms
            buf.setSample(1, i, genSig(ph / sr));             // R arrives 5 ms earlier
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const auto mBefore = proc.getDsp().getMeterSnapshot();
    const bool detOk = mBefore.detectorValid
                    && std::abs(mBefore.suggestedDelayMs - 5.0f) < 0.05f
                    && !mBefore.suggestedPolarity;

    proc.applyAutoAlign();
    for (int blk = 0; blk < 16; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, genSig(ph / sr - offsetSec));
            buf.setSample(1, i, genSig(ph / sr));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const auto mAfter = proc.getDsp().getMeterSnapshot();
    const bool alignOk = mAfter.correlationAfter > 0.98f;
    const bool ok = detOk && alignOk;

    std::cout << "[Gate 4] Cross-Correlation 5.0 ms detector: detected=" << std::setprecision(3)
              << mBefore.suggestedDelayMs << " ms, pol=" << (mBefore.suggestedPolarity ? "INV" : "NORM")
              << ", corrAfter=" << mAfter.correlationAfter << " -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateCpuHeadroom()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    constexpr int numBlocks = 2000;
    proc.prepareToPlay(sr, blockSize);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kDelayMs, 4.25f);
    setParam(st, NAlign::params::kPhaseDeg, 120.0f);
    setParam(st, NAlign::params::kPhaseFreq, 300.0f);

    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    for (int i = 0; i < blockSize; ++i)
    {
        const float s = static_cast<float>(0.3 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr));
        buf.setSample(0, i, s);
        buf.setSample(1, i, s * 0.9f);
    }

    const auto t0 = std::chrono::steady_clock::now();
    bool finiteOk = true;
    for (int blk = 0; blk < numBlocks; ++blk)
    {
        proc.processBlock(buf, midi);
        if (!checkFinite(buf))
            finiteOk = false;
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(numBlocks * blockSize) / sr;
    const double cpuPct = (elapsedSec / audioSec) * 100.0;
    const bool ok = finiteOk && (cpuPct < 25.0);

    std::cout << "[Gate 5] CPU Headroom: " << std::setprecision(2) << cpuPct
              << "% (elapsed=" << elapsedSec << "s / audio=" << audioSec << "s, finite="
              << (finiteOk ? "yes" : "NO") << ") -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateMultiBandLowPhase()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f);
    setParam(st, NAlign::params::kDelayMs, 0.0f);
    setParam(st, NAlign::params::kFineSamples, 0.0f);
    setParam(st, NAlign::params::kInvert, 0.0f);
    setParam(st, NAlign::params::kPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kLowXoverHz, 160.0f);
    setParam(st, NAlign::params::kMix, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    auto runTone = [&](double freqHz, float lowPhaseDeg, std::vector<float>& outR)
    {
        proc.reset();
        setParam(st, NAlign::params::kLowPhaseDeg, lowPhaseDeg);
        double ph = 0.0;
        for (int blk = 0; blk < 24; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * freqHz * ph / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
        }
        outR.resize(512);
        for (int i = 0; i < 512; ++i)
            outR[static_cast<size_t>(i)] = buf.getSample(1, i);
    };

    // 1) At 80 Hz (low band center f0 = 160 * 0.5): -180 deg vs -2.5 deg (both 100% LR4 engaged) should invert
    std::vector<float> lowRef, lowRot;
    runTone(80.0, -2.5f, lowRef);
    runTone(80.0, -180.0f, lowRot);

    double lowCancelSq = 0.0, lowRefSq = 0.0, lowRotSq = 0.0;
    for (int i = 0; i < 512; ++i)
    {
        const double a = lowRef[static_cast<size_t>(i)];
        const double b = lowRot[static_cast<size_t>(i)];
        lowRefSq += a * a;
        lowRotSq += b * b;
        lowCancelSq += (a + b) * (a + b);
    }
    const double lowCancelRatio = std::sqrt(lowCancelSq / std::max(1.0e-9, lowRefSq));
    const double lowGainDiffDb = 20.0 * std::log10(std::sqrt(lowRotSq) / std::max(1.0e-9, std::sqrt(lowRefSq)));

    // 2) At 1500 Hz (high band, well above 160 Hz): -180 deg vs -2.5 deg should be virtually identical
    std::vector<float> hiRef, hiRot;
    runTone(1500.0, -2.5f, hiRef);
    runTone(1500.0, -180.0f, hiRot);

    double hiDiffSq = 0.0, hiRefSq = 0.0;
    for (int i = 0; i < 512; ++i)
    {
        const double a = hiRef[static_cast<size_t>(i)];
        const double b = hiRot[static_cast<size_t>(i)];
        hiRefSq += a * a;
        hiDiffSq += (a - b) * (a - b);
    }
    const double highRelErr = std::sqrt(hiDiffSq / std::max(1.0e-9, hiRefSq));

    const bool ok = std::abs(lowGainDiffDb) < 1.25 && lowCancelRatio < 0.15 && highRelErr < 0.01;
    std::cout << "[Gate 6] Multi-Band Low Phase (-180 deg < 160 Hz): 80Hz gainDiff=" << std::setprecision(3) << lowGainDiffDb
              << " dB, 80Hz cancelRatio=" << lowCancelRatio << ", 1.5kHz diffErr=" << highRelErr << " -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateAutoTrack()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f);
    setParam(st, NAlign::params::kDelayMs, 0.0f);
    setParam(st, NAlign::params::kFineSamples, 0.0f);
    setParam(st, NAlign::params::kInvert, 0.0f);
    setParam(st, NAlign::params::kPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kLowPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kMix, 100.0f);
    setParam(st, NAlign::params::kAutoTrack, 1.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;
    constexpr double offsetSec = 0.005; // 5.0 ms

    auto genSig = [](double t) -> float
    {
        if (t < 0.0) return 0.0f;
        return static_cast<float>(
            0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 137.0 * t)
          + 0.20 * std::sin(2.0 * juce::MathConstants<double>::pi * 311.0 * t)
          + 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 683.0 * t)
          + 0.14 * std::sin(2.0 * juce::MathConstants<double>::pi * 1429.0 * t));
    };

    // Run ~2.1 s (200 blocks) so Auto-Track slews delayMs toward +5.0 ms
    for (int blk = 0; blk < 200; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, genSig(ph / sr - offsetSec));
            buf.setSample(1, i, genSig(ph / sr));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
        if ((blk % 4) == 3)
            proc.runAnalysisNow();
        proc.flushPendingAutoTrackToState();
    }
    proc.runAnalysisNow();
    proc.flushPendingAutoTrackToState();

    const float trackedDelay = nbundle::dsp::loadFloat(st, NAlign::params::kDelayMs, 0.0f);
    const auto m = proc.getDsp().getMeterSnapshot();
    const bool ok = std::abs(trackedDelay - 5.0f) < 0.25f && m.correlationAfter > 0.95f;
    std::cout << "[Gate 7] AUTO TRACK slew (target 5.00 ms): tracked=" << std::setprecision(3) << trackedDelay
              << " ms, corrAfter=" << m.correlationAfter << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gatePdcNegativeDelay()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 1.0f);     // EXT SIDECHAIN
    setParam(st, NAlign::params::kPdcMode, 1.0f);  // PDC +/-20 ms (960 samples @ 48 kHz)
    setParam(st, NAlign::params::kDelayMs, -5.0f); // -240 samples -> net 720 samples in buffer
    setParam(st, NAlign::params::kFineSamples, 0.0f);
    setParam(st, NAlign::params::kMix, 100.0f);
    proc.prepareToPlay(sr, 512);

    const int reportedLat = proc.getLatencySamples();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 4; ++b)
    {
        buf.clear();
        proc.processBlock(buf, midi);
    }

    // Send impulse at sample 64
    buf.clear();
    buf.setSample(0, 64, 1.0f);
    buf.setSample(1, 64, 1.0f);
    proc.processBlock(buf, midi);

    std::vector<float> outL(1536, 0.0f);
    for (int i = 0; i < 512; ++i)
        outL[static_cast<size_t>(i)] = buf.getSample(0, i);

    for (int blk = 1; blk < 3; ++blk)
    {
        buf.clear();
        proc.processBlock(buf, midi);
        for (int i = 0; i < 512; ++i)
            outL[static_cast<size_t>(blk * 512 + i)] = buf.getSample(0, i);
    }

    // Expected position = 64 + (960 - 240) = 784
    int peakIdx = 0;
    float peakVal = 0.0f;
    for (int i = 0; i < 1536; ++i)
    {
        if (std::abs(outL[static_cast<size_t>(i)]) > peakVal)
        {
            peakVal = std::abs(outL[static_cast<size_t>(i)]);
            peakIdx = i;
        }
    }

    const bool ok = (reportedLat == 960) && (std::abs(peakIdx - 784) <= 1) && (peakVal > 0.9f);
    std::cout << "[Gate 8] PDC +/-20ms Negative Delay (-5 ms in EXT SC): lat=" << reportedLat
              << " smpl, impulseIdx=" << peakIdx << " (expected 784) -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gateAutoPhaseAndMonitor()
{
    NAlignAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NAlign::params::kPower, 1.0f);
    setParam(st, NAlign::params::kMode, 0.0f);
    setParam(st, NAlign::params::kDelayMs, 0.0f);
    setParam(st, NAlign::params::kFineSamples, 0.0f);
    setParam(st, NAlign::params::kInvert, 0.0f);
    setParam(st, NAlign::params::kPhaseDeg, 0.0f);
    setParam(st, NAlign::params::kPhaseFreq, 250.0f);
    setParam(st, NAlign::params::kMix, 100.0f);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    // Feed inverted 250 Hz + 500 Hz signal on R relative to L
    for (int blk = 0; blk < 12; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / sr;
            const float s = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 250.0 * t)
                                             + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 500.0 * t));
            buf.setSample(0, i, s);
            buf.setSample(1, i, -s);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    proc.applyAutoPhase();

    // Verify DIFF monitor mode cancels when aligned
    setParam(st, NAlign::params::kMonitorMode, 3.0f); // DIFF
    for (int blk = 0; blk < 12; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / sr;
            const float s = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 250.0 * t)
                                             + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 500.0 * t));
            buf.setSample(0, i, s);
            buf.setSample(1, i, -s);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const double diffRms = channelRms(buf, 0);
    const auto m = proc.getDsp().getMeterSnapshot();
    const bool ok = m.correlationAfter > 0.98f && diffRms < 0.02;
    std::cout << "[Gate 9] AUTO PHASE + DIFF Monitor: corrAfter=" << std::setprecision(3) << m.correlationAfter
              << ", diffRms=" << diffRms << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    bool allPass = true;
    allPass &= gateSubSampleDelay();
    allPass &= gatePolarityInvert();
    allPass &= gateAllPassPhase();
    allPass &= gateCrossCorrelationDetector();
    allPass &= gateCpuHeadroom();
    allPass &= gateMultiBandLowPhase();
    allPass &= gateAutoTrack();
    allPass &= gatePdcNegativeDelay();
    allPass &= gateAutoPhaseAndMonitor();

    std::cout << "\nOverall nAlign DSP Gates: " << (allPass ? "ALL PASSED" : "FAILED") << "\n";
    return allPass ? 0 : 1;
}

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NSatProcessor.h"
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

    NSatAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Showcase preset: 15 IPS Vintage Bus (rich multiband saturation across Low/Mid/High)
    proc.setCurrentProgram(2);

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

            // Sub/Low bass + warm chord mids + crisp high harmonics
            const double low  = 0.34 * std::sin(nbundle::dsp::kTwoPi * 75.0 * t)
                              + 0.22 * std::exp(-beat * 10.0) * std::sin(nbundle::dsp::kTwoPi * 55.0 * t);
            const double midL = 0.18 * std::sin(nbundle::dsp::kTwoPi * 440.0 * t)
                              + 0.14 * std::sin(nbundle::dsp::kTwoPi * 659.3 * t)
                              + 0.11 * std::sin(nbundle::dsp::kTwoPi * 1180.0 * t);
            const double midR = 0.18 * std::sin(nbundle::dsp::kTwoPi * 441.5 * t)
                              + 0.14 * std::sin(nbundle::dsp::kTwoPi * 661.0 * t)
                              + 0.11 * std::sin(nbundle::dsp::kTwoPi * 1184.0 * t);
            const double high = 0.11 * std::sin(nbundle::dsp::kTwoPi * 4800.0 * t)
                              + 0.08 * std::sin(nbundle::dsp::kTwoPi * 7600.0 * t);

            buf.setSample(0, i, static_cast<float>(low + midL + high));
            buf.setSample(1, i, static_cast<float>(low + midR + high * 0.92));
            ++sampleIdx;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NSatAudioProcessorEditor*>(editor.get()))
    {
        for (int k = 0; k < 6; ++k)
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
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    std::cout << "=== nSat Offline DSP Verification Suite ===\n\n";

    NSatAudioProcessor proc;
    auto& state = proc.getState();
    NSat::Processor dsp;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    int failures = 0;

    auto check = [&](const std::string& name, bool pass, const std::string& detail) {
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << std::left << std::setw(42) << name << " | " << detail << "\n";
        if (!pass) ++failures;
    };

    // 1. Latency-Aligned 2x OS Fullband Delta Null (0% Drive)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSat::params::multiband, 0.0f);
        setParam(state, NSat::params::midDrive, 0.0f);
        setParam(state, NSat::params::wowFlutter, 0.0f);
        setParam(state, NSat::params::tone, 0.0f);
        setParam(state, NSat::params::autoGain, 0.0f);
        setParam(state, NSat::params::oversampling, 1.0f); // 2x
        setParam(state, NSat::params::delta, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double phase = 0.0;
        const double inc = nbundle::dsp::kTwoPi * 1000.0 / sr;
        double inPow = 0.0, resPow = 0.0;

        for (int blk = 0; blk < 50; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.35 * std::sin(phase));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 15) inPow += static_cast<double>(x) * static_cast<double>(x);
                phase += inc;
            }
            dsp.process(buf, state);
            if (blk >= 15)
                for (int i = 0; i < blockSize; ++i)
                    resPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double nullDb = 10.0 * std::log10(std::max(1.0e-18, resPow / std::max(1.0e-18, inPow)));
        check("Latency-Aligned DELTA Null (2x OS)", nullDb < -45.0,
              "Residual=" + std::to_string(nullDb).substr(0, 6) + " dB (lat=" + std::to_string(dsp.getLatencySamples()) + " smp)");
    }

    // 2. All 7 Saturation Models Finite & Harmonic Output
    {
        bool allOk = true;
        double minDelta = 1.0e9;
        for (int m = 0; m < NSat::params::kModelCount; ++m)
        {
            proc.setCurrentProgram(0);
            setParam(state, NSat::params::model, static_cast<float>(m));
            setParam(state, NSat::params::multiband, 1.0f);
            setParam(state, NSat::params::lowDrive, 65.0f);
            setParam(state, NSat::params::midDrive, 65.0f);
            setParam(state, NSat::params::highDrive, 65.0f);
            setParam(state, NSat::params::delta, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double ph = 0.0;
            double deltaSq = 0.0;
            for (int blk = 0; blk < 25; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(0.5 * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += nbundle::dsp::kTwoPi * 440.0 / sr;
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) allOk = false;
                    if (blk >= 10) deltaSq += static_cast<double>(y) * static_cast<double>(y);
                }
            }
            minDelta = std::min(minDelta, std::sqrt(deltaSq / (15.0 * blockSize)));
        }
        check("All 7 Models Finite & Active Harmonics", allOk && minDelta > 0.005,
              "Min harmonic delta RMS=" + std::to_string(minDelta).substr(0, 6));
    }

    // 3. 1:1 K-Weighted Auto-Gain Loudness Lock
    {
        proc.setCurrentProgram(2);
        setParam(state, NSat::params::autoGain, 1.0f);
        setParam(state, NSat::params::wowFlutter, 0.0f);
        setParam(state, NSat::params::delta, 0.0f);
        setParam(state, NSat::params::mix, 100.0f);
        setParam(state, NSat::params::output, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph = 0.0;
        double inPow = 0.0, outPow = 0.0;
        for (int blk = 0; blk < 140; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(ph));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 80) inPow += static_cast<double>(x) * static_cast<double>(x);
                ph += nbundle::dsp::kTwoPi * 1000.0 / sr;
            }
            dsp.process(buf, state);
            if (blk >= 80)
                for (int i = 0; i < blockSize; ++i)
                    outPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double diffDb = 10.0 * std::log10(std::max(1.0e-18, outPow / std::max(1.0e-18, inPow)));
        check("1:1 K-Weighted Auto-Gain Loudness Lock", std::abs(diffDb) < 1.2,
              "In/Out diff=" + std::to_string(diffDb).substr(0, 6) + " dB");
    }

    // 4. CPU Headroom Benchmark (4x OS Multiband)
    {
        proc.setCurrentProgram(1); // 4x OS Multiband
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            buf.setSample(0, i, 0.35f * std::sin(0.08f * static_cast<float>(i)));
            buf.setSample(1, i, 0.35f * std::cos(0.08f * static_cast<float>(i)));
        }

        constexpr int blocks = 200;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, state);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec   = static_cast<double>(blocks * blockSize) / sr;
        const double cpuPct     = 100.0 * elapsedSec / audioSec;
        check("CPU Headroom (4x OS 3-Band)", cpuPct < 25.0,
              "CPU=" + std::to_string(cpuPct).substr(0, 5) + "% of real-time");
    }

    // 5. Phase-Coherent Multiband LR4 DELTA Null at Crossover Frequencies (0% Drive)
    {
        proc.setCurrentProgram(0);
        setParam(state, NSat::params::multiband, 1.0f);
        setParam(state, NSat::params::lowXover, 220.0f);
        setParam(state, NSat::params::highXover, 3200.0f);
        setParam(state, NSat::params::lowDrive, 0.0f);
        setParam(state, NSat::params::midDrive, 0.0f);
        setParam(state, NSat::params::highDrive, 0.0f);
        setParam(state, NSat::params::wowFlutter, 0.0f);
        setParam(state, NSat::params::tone, 0.0f);
        setParam(state, NSat::params::autoGain, 0.0f);
        setParam(state, NSat::params::oversampling, 1.0f); // 2x
        setParam(state, NSat::params::delta, 1.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double ph1 = 0.0, ph2 = 0.0;
        const double inc1 = nbundle::dsp::kTwoPi * 220.0 / sr;
        const double inc2 = nbundle::dsp::kTwoPi * 3200.0 / sr;
        double inPow = 0.0, resPow = 0.0;

        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(ph1) + 0.25 * std::sin(ph2));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 20) inPow += static_cast<double>(x) * static_cast<double>(x);
                ph1 += inc1;
                ph2 += inc2;
            }
            dsp.process(buf, state);
            if (blk >= 20)
                for (int i = 0; i < blockSize; ++i)
                    resPow += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
        }
        const double nullDb = 10.0 * std::log10(std::max(1.0e-18, resPow / std::max(1.0e-18, inPow)));
        check("Multiband LR4 Phase-Coherent DELTA Null", nullDb < -35.0,
              "Xover 220Hz+3.2kHz residual=" + std::to_string(nullDb).substr(0, 6) + " dB");
    }

    // 6. TRIODE C1 Smoothness at Zero-Crossing (No u=0 derivative break)
    {
        constexpr double eps = 1.0e-5;
        const double y0 = NSat::Processor::evalTransferCurve(2, 0.0, 0.7, 0.2);
        const double yp = NSat::Processor::evalTransferCurve(2, eps, 0.7, 0.2);
        const double ym = NSat::Processor::evalTransferCurve(2, -eps, 0.7, 0.2);
        const double slopePos = (yp - y0) / eps;
        const double slopeNeg = (y0 - ym) / eps;
        const double slopeDiff = std::abs(slopePos - slopeNeg);
        check("TRIODE C1 Zero-Crossing Smoothness", slopeDiff < 1.0e-3 && std::abs(y0) < 1.0e-9,
              "slopeDiff=" + std::to_string(slopeDiff) + " y(0)=" + std::to_string(y0));
    }

    // 7. True Pre-Shaper M/S Matrix Zero Cross-Modulation
    {
        auto runSideTest = [&](double midAmp) -> double
        {
            proc.setCurrentProgram(0);
            setParam(state, NSat::params::multiband, 0.0f);
            setParam(state, NSat::params::model, 6.0f); // HARD CLIP
            setParam(state, NSat::params::midDrive, 85.0f);
            setParam(state, NSat::params::msBalance, 100.0f); // Side only
            setParam(state, NSat::params::wowFlutter, 0.0f);
            setParam(state, NSat::params::autoGain, 0.0f);
            setParam(state, NSat::params::oversampling, 0.0f);
            setParam(state, NSat::params::mix, 100.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            double phM = 0.0, phS = 0.0;
            double sideRms = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 20; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double m = midAmp * std::sin(phM);
                    const double s = 0.25 * std::sin(phS);
                    buf.setSample(0, i, static_cast<float>(m + s));
                    buf.setSample(1, i, static_cast<float>(m - s));
                    phM += nbundle::dsp::kTwoPi * 180.0 / sr;
                    phS += nbundle::dsp::kTwoPi * 1000.0 / sr;
                }
                dsp.process(buf, state);
                if (blk >= 10)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const double outS = 0.5 * (buf.getSample(0, i) - buf.getSample(1, i));
                        sideRms += outS * outS;
                        ++cnt;
                    }
                }
            }
            return std::sqrt(sideRms / std::max(1, cnt));
        };
        const double sideAlone = runSideTest(0.0);
        const double sideWithLoudMid = runSideTest(0.95);
        const double diff = std::abs(sideAlone - sideWithLoudMid);
        check("True Pre-Shaper M/S Zero Cross-Mod", diff < 1.0e-4 && sideAlone > 0.05,
              "SideRMS(M=0)=" + std::to_string(sideAlone).substr(0, 6) + " SideRMS(M=0.95)=" + std::to_string(sideWithLoudMid).substr(0, 6));
    }

    // 8. Per-Band Model Override + Sag + Pre HPF / Post LPF Tone Guard
    {
        proc.setCurrentProgram(0);
        setParam(state, NSat::params::multiband, 1.0f);
        setParam(state, NSat::params::lowModel, 5.0f);  // XFMR
        setParam(state, NSat::params::midModel, 3.0f);  // TRIODE
        setParam(state, NSat::params::highModel, 2.0f); // TAPE 30
        setParam(state, NSat::params::sag, 75.0f);
        setParam(state, NSat::params::preHpf, 180.0f);
        setParam(state, NSat::params::postLpf, 4500.0f);
        setParam(state, NSat::params::autoGain, 0.0f);
        setParam(state, NSat::params::wowFlutter, 0.0f);

        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        bool allFinite = true;
        double phLow = 0.0, phHigh = 0.0;
        double inLowPow = 0.0, outLowPow = 0.0;
        for (int blk = 0; blk < 20; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = static_cast<float>(0.4 * std::sin(phLow) + 0.2 * std::sin(phHigh));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
                if (blk >= 10) inLowPow += static_cast<double>(x) * static_cast<double>(x);
                phLow  += nbundle::dsp::kTwoPi * 35.0 / sr;
                phHigh += nbundle::dsp::kTwoPi * 14000.0 / sr;
            }
            dsp.process(buf, state);
            for (int i = 0; i < blockSize; ++i)
            {
                const float y0 = buf.getSample(0, i);
                const float y1 = buf.getSample(1, i);
                if (!std::isfinite(y0) || !std::isfinite(y1)) allFinite = false;
                if (blk >= 10) outLowPow += static_cast<double>(y0) * static_cast<double>(y0);
            }
        }
        const double attenDb = 10.0 * std::log10(std::max(1.0e-18, outLowPow / std::max(1.0e-18, inLowPow)));
        check("Per-Band Models + Sag + HPF/LPF Guard", allFinite && attenDb < -10.0,
              "Finite=" + std::string(allFinite ? "yes" : "no") + " 35Hz+14kHz atten=" + std::to_string(attenDb).substr(0, 6) + " dB");
    }

    // 9. Bipolar Dynamic Drive (+100% Transient Push vs -100% Transient Duck / Sustain Warmth)
    {
        struct DynMetrics { double transRms { 0.0 }; double sustRms { 0.0 }; bool finite { true }; };
        auto runDynTest = [&](float envDrivePct) -> DynMetrics
        {
            proc.setCurrentProgram(0);
            setParam(state, NSat::params::multiband, 0.0f);
            setParam(state, NSat::params::model, 5.0f); // SOFT CLIP
            setParam(state, NSat::params::midDrive, 40.0f);
            setParam(state, NSat::params::bias, 0.0f);
            setParam(state, NSat::params::sag, 0.0f);
            setParam(state, NSat::params::envDrive, envDrivePct);
            setParam(state, NSat::params::wowFlutter, 0.0f);
            setParam(state, NSat::params::tone, 0.0f);
            setParam(state, NSat::params::autoGain, 0.0f);
            setParam(state, NSat::params::oversampling, 0.0f); // 1x for exact window alignment
            setParam(state, NSat::params::delta, 1.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);

            const int totalSamples = static_cast<int>(0.42 * sr);
            const int transStart   = static_cast<int>(0.080 * sr);
            const int transEnd     = static_cast<int>(0.105 * sr);
            const int mTransStart  = static_cast<int>(0.084 * sr);
            const int mTransEnd    = static_cast<int>(0.102 * sr);
            const int mSustStart   = static_cast<int>(0.260 * sr);
            const int mSustEnd     = static_cast<int>(0.360 * sr);

            double transSq = 0.0, sustSq = 0.0;
            int transCnt = 0, sustCnt = 0;
            bool ok = true;
            double ph = 0.0;
            const double inc = nbundle::dsp::kTwoPi * 500.0 / sr;

            for (int pos = 0; pos < totalSamples; pos += blockSize)
            {
                const int n = std::min(blockSize, totalSamples - pos);
                buf.setSize(2, n, false, false, true);
                for (int i = 0; i < n; ++i)
                {
                    const int s = pos + i;
                    double amp = 0.0;
                    if (s >= transStart && s < transEnd) amp = 0.85;
                    else if (s >= transEnd)              amp = 0.30;
                    const float x = static_cast<float>(amp * std::sin(ph));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    ph += inc;
                }
                dsp.process(buf, state);
                for (int i = 0; i < n; ++i)
                {
                    const int s = pos + i;
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y)) ok = false;
                    if (s >= mTransStart && s < mTransEnd) { transSq += static_cast<double>(y) * y; ++transCnt; }
                    if (s >= mSustStart  && s < mSustEnd)  { sustSq  += static_cast<double>(y) * y; ++sustCnt;  }
                }
            }
            return { std::sqrt(transSq / std::max(1, transCnt)), std::sqrt(sustSq / std::max(1, sustCnt)), ok };
        };

        const auto mPos  = runDynTest(100.0f);
        const auto mZero = runDynTest(0.0f);
        const auto mNeg  = runDynTest(-100.0f);

        const bool pass = mPos.finite && mZero.finite && mNeg.finite
            && (mPos.transRms > mZero.transRms * 1.15)
            && (mNeg.transRms < mZero.transRms * 0.85)
            && (mNeg.sustRms  > mZero.sustRms  * 1.10);

        check("Bipolar Dynamic Drive (Trans vs Sust)", pass,
              "Trans(+/0/-)=" + std::to_string(mPos.transRms).substr(0, 5) + "/"
              + std::to_string(mZero.transRms).substr(0, 5) + "/"
              + std::to_string(mNeg.transRms).substr(0, 5)
              + " Sust(0/-)=" + std::to_string(mZero.sustRms).substr(0, 5) + "/"
              + std::to_string(mNeg.sustRms).substr(0, 5));
    }

    // 10. Magnetic Hysteresis & Flux-Dependent HF Self-Erasure (TAPE 15, TAPE 30, XFMR)
    {
        const std::array<int, 3> magModels { 0, 1, 4 }; // TAPE 15, TAPE 30, XFMR
        bool allFinite = true;
        bool allSelfErase = true;
        double minEraseDb = 0.0;

        auto measureHfAmp = [&](int modelIdx, double lfFluxAmp) -> double
        {
            proc.setCurrentProgram(0);
            setParam(state, NSat::params::multiband, 0.0f);
            setParam(state, NSat::params::model, static_cast<float>(modelIdx));
            setParam(state, NSat::params::midDrive, 80.0f);
            setParam(state, NSat::params::bias, 0.0f);
            setParam(state, NSat::params::sag, 0.0f);
            setParam(state, NSat::params::envDrive, 0.0f);
            setParam(state, NSat::params::wowFlutter, 0.0f);
            setParam(state, NSat::params::tone, 0.0f);
            setParam(state, NSat::params::autoGain, 0.0f);
            setParam(state, NSat::params::oversampling, 1.0f); // 2x
            setParam(state, NSat::params::delta, 0.0f);
            setParam(state, NSat::params::mix, 100.0f);

            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);

            const double fLf = 100.0;
            const double fHf = 10000.0;
            double phLf = 0.0, phHf = 0.0;
            const double incLf = nbundle::dsp::kTwoPi * fLf / sr;
            const double incHf = nbundle::dsp::kTwoPi * fHf / sr;
            double re = 0.0, im = 0.0;
            int cnt = 0;

            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = static_cast<float>(lfFluxAmp * std::sin(phLf) + 0.08 * std::sin(phHf));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                    phLf += incLf;
                    phHf += incHf;
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = buf.getSample(0, i);
                    if (!std::isfinite(y) || std::abs(y) > 10.0f) allFinite = false;
                    if (blk >= 12)
                    {
                        const double angle = nbundle::dsp::kTwoPi * fHf * static_cast<double>(cnt) / sr;
                        re += static_cast<double>(y) * std::cos(angle);
                        im += static_cast<double>(y) * std::sin(angle);
                        ++cnt;
                    }
                }
            }
            return (2.0 / std::max(1, cnt)) * std::hypot(re, im);
        };

        for (int m : magModels)
        {
            const double hfAlone    = measureHfAmp(m, 0.0);
            const double hfWithFlux = measureHfAmp(m, 0.65);
            const double eraseDb    = 20.0 * std::log10(std::max(1.0e-12, hfWithFlux) / std::max(1.0e-12, hfAlone));
            if (!(hfWithFlux < hfAlone * 0.96))
                allSelfErase = false;
            minEraseDb = (m == 0) ? eraseDb : std::max(minEraseDb, eraseDb); // least negative attenuation
        }

        // Also stress-test extreme hot input (±2.5) at 100% drive for stability
        for (int m : magModels)
        {
            proc.setCurrentProgram(0);
            setParam(state, NSat::params::multiband, 0.0f);
            setParam(state, NSat::params::model, static_cast<float>(m));
            setParam(state, NSat::params::midDrive, 100.0f);
            setParam(state, NSat::params::autoGain, 0.0f);
            setParam(state, NSat::params::oversampling, 2.0f); // 4x
            juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
            dsp.prepare(spec);
            juce::AudioBuffer<float> buf(2, blockSize);
            for (int blk = 0; blk < 10; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float x = (blk == 0 && i == 0) ? 4.0f : static_cast<float>(2.5 * std::sin(0.13 * static_cast<double>(blk * blockSize + i)));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, -x);
                }
                dsp.process(buf, state);
                for (int i = 0; i < blockSize; ++i)
                    if (!std::isfinite(buf.getSample(0, i)) || !std::isfinite(buf.getSample(1, i))
                        || std::abs(buf.getSample(0, i)) > 10.0f)
                        allFinite = false;
            }
        }

        check("Magnetic Hysteresis & HF Self-Erasure", allFinite && allSelfErase,
              "Finite=" + std::string(allFinite ? "yes" : "no")
              + " Min HF flux kiss=" + std::to_string(minEraseDb).substr(0, 6) + " dB");
    }

    std::cout << "\nSummary: " << (failures == 0 ? "ALL GATES PASSED" : (std::to_string(failures) + " FAILED")) << "\n";
    return failures;
}

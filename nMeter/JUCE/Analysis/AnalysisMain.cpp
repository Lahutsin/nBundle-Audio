#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NMeterProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

// Deterministic PRNG + pink noise filter for rich broadband musical spectrum
struct PinkNoiseGen
{
    uint32_t rng { 0x12345678u };
    double b0 { 0 }, b1 { 0 }, b2 { 0 }, b3 { 0 }, b4 { 0 }, b5 { 0 }, b6 { 0 };

    double nextWhite() noexcept
    {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng) / 2147483648.0) - 1.0;
    }

    double nextPink() noexcept
    {
        const double w = nextWhite();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
        b6 = w * 0.115926;
        return pink;
    }
};

void synthesizeMusicStereo(juce::AudioBuffer<float>& buf,
                           double sr,
                           int64_t& sampleIdx,
                           PinkNoiseGen& pinkL,
                           PinkNoiseGen& pinkR,
                           double levelScale,
                           double airBoost)
{
    const int n = buf.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(sampleIdx) / sr;
        const double beatPos = std::fmod(t * 2.05, 1.0); // ~123 BPM

        // Punchy mono-centered kick + warm sub
        const double kickEnv = std::exp(-beatPos * 12.0);
        const double kickFreq = 50.0 + 90.0 * std::exp(-beatPos * 32.0);
        const double kick = 0.24 * kickEnv * std::sin(2.0 * juce::MathConstants<double>::pi * kickFreq * beatPos);
        const double sub = 0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 65.4 * t);

        // Warm stereo harmonic pad
        const double padL = 0.060 * std::sin(2.0 * juce::MathConstants<double>::pi * 130.8 * t)
                          + 0.045 * std::sin(2.0 * juce::MathConstants<double>::pi * 261.6 * t + 0.3)
                          + 0.035 * std::sin(2.0 * juce::MathConstants<double>::pi * 392.0 * t)
                          + 0.025 * std::sin(2.0 * juce::MathConstants<double>::pi * 784.0 * t + 0.7)
                          + 0.018 * std::sin(2.0 * juce::MathConstants<double>::pi * 2637.0 * t);

        const double padR = 0.060 * std::sin(2.0 * juce::MathConstants<double>::pi * 131.1 * t + 0.2)
                          + 0.045 * std::sin(2.0 * juce::MathConstants<double>::pi * 262.1 * t - 0.2)
                          + 0.035 * std::sin(2.0 * juce::MathConstants<double>::pi * 393.0 * t + 0.5)
                          + 0.025 * std::sin(2.0 * juce::MathConstants<double>::pi * 786.0 * t - 0.4)
                          + 0.018 * std::sin(2.0 * juce::MathConstants<double>::pi * 2642.0 * t + 0.6);

        // Broadband pink-noise body + correlated stereo width (keeps correlation ~+0.74)
        const double pMid  = pinkL.nextPink();
        const double pSide = pinkR.nextPink() * 0.56;
        const double air   = (pinkL.nextWhite() - pinkR.nextWhite()) * 0.015 * airBoost;

        const double l = levelScale * (kick + sub + padL + 0.42 * (pMid + pSide) + air);
        const double r = levelScale * (kick + sub + padR + 0.42 * (pMid - pSide) - air);

        buf.setSample(0, i, static_cast<float>(std::clamp(l, -0.95, 0.95)));
        buf.setSample(1, i, static_cast<float>(std::clamp(r, -0.95, 0.95)));
        ++sampleIdx;
    }
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NMeterAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);
    proc.setCurrentProgram(0); // Spotify -14 LUFS (MODERN target, 4.5 dB/oct)

    // Load a synthetic reference track so the Sapphire Reference Spectrum & Player bar are populated
    {
        constexpr int refLen = static_cast<int>(sr * 10.0);
        juce::AudioBuffer<float> refBuf(2, refLen);
        PinkNoiseGen rPinkL { 0xCAFEBABEu }, rPinkR { 0xDEADBEEFu };
        int64_t refIdx = 0;
        synthesizeMusicStereo(refBuf, sr, refIdx, rPinkL, rPinkR, 1.45, 1.35);
        proc.getDspMutable().loadReferenceBuffer("Reference_Master_48k.wav", refBuf, sr);
    }

    // Feed ~4.2 seconds of rich broadband stereo mix audio (~ -13.8 LUFS)
    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    PinkNoiseGen pinkL { 0x13579BDFu }, pinkR { 0x2468ACE0u };
    int64_t sampleIdx = 0;
    const int totalBlocks = static_cast<int>((4.2 * sr) / blockSize);

    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        synthesizeMusicStereo(buf, sr, sampleIdx, pinkL, pinkR, 1.25, 1.0);
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NMeterAudioProcessorEditor*>(editor.get()))
    {
        for (int k = 0; k < 12; ++k)
            e->refreshVisualsNow();
    }

    const int w = editor->getWidth();
    const int h = editor->getHeight();
    constexpr float scale = 2.0f;
    juce::Image img(juce::Image::ARGB,
                    static_cast<int>(std::round(w * scale)),
                    static_cast<int>(std::round(h * scale)),
                    true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        editor->paintEntireComponent(g, true);
    }

    juce::File outFile(outPath);
    outFile.getParentDirectory().createDirectory();
    if (auto stream = outFile.createOutputStream())
    {
        stream->setPosition(0);
        stream->truncate();
        juce::PNGImageFormat png;
        if (png.writeImageToStream(img, *stream))
        {
            std::cout << "Wrote screenshot: " << outPath
                      << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
            return 0;
        }
    }
    std::cerr << "Failed to write screenshot: " << outPath << "\n";
    return 1;
}

int runSelfTests()
{
    NMeterAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Test 1: 1 kHz -14 dBFS stereo sine -> LUFS should be close to -14.0 LUFS, correlation +1.0
    {
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        const float amp = static_cast<float>(std::pow(10.0, -14.0 / 20.0));
        int64_t idx = 0;
        for (int b = 0; b < 320; ++b) // ~3.4 s
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = amp * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * static_cast<float>(idx++) / static_cast<float>(sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const auto m = proc.getDsp().getMeterSnapshot();
        std::cout << std::fixed << std::setprecision(2)
                  << "[Test 1: 1kHz -14dBFS Mono Sine] M=" << m.momentaryLufs
                  << " S=" << m.shortTermLufs << " I=" << m.integratedLufs
                  << " TP=" << m.maxTruePeakDb << " Corr=" << m.correlation << "\n";
        if (std::abs(m.integratedLufs - (-14.0f)) > 1.5f || m.correlation < 0.98f)
        {
            std::cerr << "FAIL: Loudness or correlation out of expected range!\n";
            return 1;
        }
    }

    // Test 2: Out-of-phase sine -> correlation should approach -1.0
    {
        proc.getDspMutable().reset();
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        int64_t idx = 0;
        for (int b = 0; b < 100; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float>(idx++) / static_cast<float>(sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, -s);
            }
            proc.processBlock(buf, midi);
        }
        const auto m = proc.getDsp().getMeterSnapshot();
        std::cout << "[Test 2: Out-of-Phase Sine] Corr=" << m.correlation << "\n";
        if (m.correlation > -0.95f)
        {
            std::cerr << "FAIL: Out-of-phase correlation should be ~ -1.0!\n";
            return 1;
        }
    }

    // Test 3: Reference Player A/B isolation (must NOT pollute Live Integrated LUFS or Max True Peak!)
    {
        proc.getDspMutable().reset();
        setParam(proc.getState(), NMeter::params::refAb, 0.0f);
        setParam(proc.getState(), NMeter::params::refMatch, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        const float liveAmp = static_cast<float>(std::pow(10.0, -14.0 / 20.0));
        int64_t idx = 0;
        for (int b = 0; b < 320; ++b) // ~3.4 s live -14 dBFS
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = liveAmp * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * static_cast<float>(idx++) / static_cast<float>(sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const auto liveBefore = proc.getDsp().getMeterSnapshot();

        // Load a much louder (-1 dBFS) reference track and audition it via REF A/B
        juce::AudioBuffer<float> refBuf(2, static_cast<int>(sr * 4.0));
        const float refAmp = static_cast<float>(std::pow(10.0, -1.0 / 20.0));
        for (int i = 0; i < refBuf.getNumSamples(); ++i)
        {
            const float s = refAmp * std::sin(2.0f * juce::MathConstants<float>::pi * 500.0f * static_cast<float>(i) / static_cast<float>(sr));
            refBuf.setSample(0, i, s);
            refBuf.setSample(1, i, s);
        }
        proc.getDspMutable().loadReferenceBuffer("LoudRef.wav", refBuf, sr);
        // Reload a second time to exercise retiredRefTracks memory cleanup
        proc.getDspMutable().loadReferenceBuffer("LoudRef2.wav", refBuf, sr);

        setParam(proc.getState(), NMeter::params::refAb, 1.0f);
        float refOutPeak = 0.0f;
        for (int b = 0; b < 80; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            refOutPeak = std::max(refOutPeak, buf.getMagnitude(0, blockSize));
        }
        const auto duringRef = proc.getDsp().getMeterSnapshot();

        // Switch back to LIVE MIX and verify Live Integrated LUFS & Max TP were NOT polluted
        setParam(proc.getState(), NMeter::params::refAb, 0.0f);
        for (int b = 0; b < 10; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
        }
        const auto liveAfter = proc.getDsp().getMeterSnapshot();

        std::cout << "[Test 3: REF A/B Isolation] RefOutPeak=" << refOutPeak
                  << " LiveI_Before=" << liveBefore.integratedLufs
                  << " LiveI_After=" << liveAfter.integratedLufs
                  << " LiveTP_Before=" << liveBefore.maxTruePeakDb
                  << " LiveTP_After=" << liveAfter.maxTruePeakDb
                  << " RefTP=" << duringRef.maxTruePeakDb << "\n";

        if (refOutPeak < 0.75f || !duringRef.monitoringRef)
        {
            std::cerr << "FAIL: Reference A/B did not output reference audio!\n";
            return 1;
        }
        if (std::abs(liveAfter.integratedLufs - liveBefore.integratedLufs) > 0.25f
            || std::abs(liveAfter.maxTruePeakDb - liveBefore.maxTruePeakDb) > 0.25f)
        {
            std::cerr << "FAIL: REF A/B polluted Live Mix Integrated LUFS or Max True Peak!\n";
            return 1;
        }
    }

    // Test 4: EBU R128 LRA + True Peak Ceiling Over Counter + 4096-pt M/S FFT + History + Seek/Loop
    {
        proc.getDspMutable().reset();
        setParam(proc.getState(), NMeter::params::refAb, 0.0f);
        setParam(proc.getState(), NMeter::params::tpCeiling, 0.0f); // -1.0 dBTP

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        int64_t idx = 0;
        // 4 seconds quiet (-22 dBFS) followed by 4 seconds loud (-0.2 dBFS, exceeding -1.0 dBTP ceiling)
        const int blocksPerSeg = static_cast<int>((4.0 * sr) / blockSize);
        for (int seg = 0; seg < 2; ++seg)
        {
            const float amp = (seg == 0) ? static_cast<float>(std::pow(10.0, -22.0 / 20.0))
                                         : static_cast<float>(std::pow(10.0, -0.2 / 20.0));
            for (int b = 0; b < blocksPerSeg; ++b)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float t = static_cast<float>(idx++) / static_cast<float>(sr);
                    const float l = amp * std::sin(2.0f * juce::MathConstants<float>::pi * 800.0f * t);
                    const float r = amp * 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 800.0f * t + 0.4f);
                    buf.setSample(0, i, l);
                    buf.setSample(1, i, r);
                }
                proc.processBlock(buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < blockSize; ++i)
                        if (!std::isfinite(buf.getSample(ch, i)))
                        {
                            std::cerr << "FAIL: NaN/Inf detected in output!\n";
                            return 1;
                        }
            }
        }

        const auto m = proc.getDsp().getMeterSnapshot();
        NMeter::VisualSnapshot vis;
        proc.getDspMutable().pullVisualData(vis, 4.5f, 1, true, true);

        // Exercise seek & loop A/B
        proc.getDspMutable().setRefLoopA(0.25f);
        proc.getDspMutable().setRefLoopB(0.50f);
        proc.getDspMutable().seekReference(0.30f);

        std::cout << "[Test 4: LRA / Overs / 4096 M/S FFT / History] LRA=" << m.lraLu
                  << " LU, Overs=" << m.tpOverCount
                  << ", HistoryPts=" << vis.historyCount
                  << ", HasSide=" << (vis.hasSideSpectrum ? 1 : 0) << "\n";

        if (m.lraLu < 2.0f || m.tpOverCount == 0 || vis.historyCount < 20 || !vis.hasSideSpectrum)
        {
            std::cerr << "FAIL: LRA, Over Counter, History, or M/S FFT check failed!\n";
            return 1;
        }
    }

    std::cout << "All nMeter DSP verification tests PASSED.\n";
    return 0;
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }
    return runSelfTests();
}

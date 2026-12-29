#include <cmath>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "AlignGroupHub.h"
#include "NAlignMixProcessor.h"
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

// Generate realistic live drum transient sequence (kick + snare + broadband room hits)
std::vector<float> generateLiveDrumSource(int totalSamples, double sr)
{
    std::vector<float> sig(static_cast<size_t>(totalSamples), 0.0f);
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

    const std::vector<int> hitPositions { 4000, 14000, 24000, 34000, 44000 };
    for (size_t h = 0; h < hitPositions.size(); ++h)
    {
        const int start = hitPositions[h];
        const bool isKick = (h % 2 == 0);
        const int hitLen = static_cast<int>(sr * 0.16);
        for (int i = 0; i < hitLen && (start + i) < totalSamples; ++i)
        {
            const double t = static_cast<double>(i) / sr;
            double s = 0.0;
            if (isKick)
            {
                const double f = 52.0 + 140.0 * std::exp(-t * 35.0);
                s = 0.55 * std::sin(nbundle::dsp::kTwoPi * f * t) * std::exp(-t * 14.0)
                  + 0.25 * noise(rng) * std::exp(-t * 120.0);
            }
            else
            {
                s = 0.35 * std::sin(nbundle::dsp::kTwoPi * 195.0 * t) * std::exp(-t * 22.0)
                  + 0.45 * noise(rng) * std::exp(-t * 28.0);
            }
            sig[static_cast<size_t>(start + i)] += static_cast<float>(s);
        }
    }
    return sig;
}

// Fractional-sample time shift helper for building realistic multi-mic test tracks
// arrivalOffsetMs > 0 means mic hears sound LATER than REF; < 0 means mic hears sound EARLIER than REF.
std::vector<float> makeMicSignal(const std::vector<float>& src, double sr,
                                 double arrivalOffsetMs, bool invertPol = false, float noiseLevel = 0.01f)
{
    const int n = static_cast<int>(src.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    const double shiftSamples = arrivalOffsetMs * 0.001 * sr;
    const float sign = invertPol ? -1.0f : 1.0f;
    std::mt19937 rng(static_cast<unsigned int>(std::abs(arrivalOffsetMs * 1000.0) + (invertPol ? 777 : 11)));
    std::uniform_real_distribution<float> dist(-noiseLevel, noiseLevel);

    for (int i = 0; i < n; ++i)
    {
        const double rp = static_cast<double>(i) - shiftSamples;
        const int i0 = static_cast<int>(std::floor(rp));
        double val = 0.0;
        if (i0 >= 1 && i0 < n - 2)
        {
            const double t = rp - static_cast<double>(i0);
            const double t2 = t * t;
            const double t3 = t2 * t;
            const double xm1 = src[static_cast<size_t>(i0 - 1)];
            const double x0  = src[static_cast<size_t>(i0)];
            const double xp1 = src[static_cast<size_t>(i0 + 1)];
            const double xp2 = src[static_cast<size_t>(i0 + 2)];
            val = 0.5 * ((2.0 * x0) + (-xm1 + xp1) * t
                       + (2.0 * xm1 - 5.0 * x0 + 4.0 * xp1 - xp2) * t2
                       + (-xm1 + 3.0 * x0 - 3.0 * xp1 + xp2) * t3);
        }
        out[static_cast<size_t>(i)] = static_cast<float>(val) * sign + dist(rng);
    }
    return out;
}

double getTotalDelayMs(NAlignMixAudioProcessor& proc, double sr)
{
    auto& st = proc.getState();
    const double dMs = static_cast<double>(nbundle::dsp::loadFloat(st, NAlignMix::params::kDelayMs, 0.0f));
    const double fine = static_cast<double>(nbundle::dsp::loadFloat(st, NAlignMix::params::kFineSamples, 0.0f));
    return dMs + (fine / sr) * 1000.0;
}

//==============================================================================
// 2x UI Screenshot Renderer (6-Mic Live Drum Kit in GROUP MATRIX!)
//==============================================================================
int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 52000;
    const auto src = generateLiveDrumSource(totalSmpl, sr);

    struct MicSpec { const char* name; double arrivalMs; bool inv; };
    const std::array<MicSpec, 6> mics {{
        { "OH Overheads",  0.00, false },
        { "Kick In",      -2.40, false },
        { "Kick Out",     -1.15, true  },
        { "Snare Top",    -3.10, false },
        { "Snare Bottom", -2.85, true  },
        { "Room Stereo", +11.60, false }
    }};

    std::vector<std::unique_ptr<NAlignMixAudioProcessor>> procs;
    std::vector<std::vector<float>> tracksAudio;
    for (const auto& m : mics)
    {
        auto p = std::make_unique<NAlignMixAudioProcessor>();
        p->prepareToPlay(sr, 512);
        p->setTrackName(m.name, true);
        setParam(p->getState(), NAlignMix::params::kGroup, 0.0f);
        setParam(p->getState(), NAlignMix::params::kAlignMode, 1.0f); // TIME + PHASE
        setParam(p->getState(), NAlignMix::params::kPdcMode, 1.0f);
        procs.push_back(std::move(p));
        tracksAudio.push_back(makeMicSignal(src, sr, m.arrivalMs, m.inv, 0.008f));
    }
    procs[0]->makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (size_t t = 0; t < procs.size(); ++t)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = tracksAudio[t][static_cast<size_t>(pos + i)];
                buf.setSample(0, i, s);
                buf.setSample(1, i, s * 0.94f);
            }
            procs[t]->processBlock(buf, midi);
        }
    }

    procs[0]->solveGroupSync();
    for (auto& p : procs)
        p->applyPendingSolutionNow();

    // Feed a few blocks so appliedDelayMs / meters reflect aligned state in Group Matrix
    for (int blk = 0; blk < 6; ++blk)
    {
        const int pos = 14000 + blk * 512;
        for (size_t t = 0; t < procs.size(); ++t)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = tracksAudio[t][static_cast<size_t>(pos + i)];
                buf.setSample(0, i, s);
                buf.setSample(1, i, s * 0.94f);
            }
            procs[t]->processBlock(buf, midi);
        }
    }

    // Open UI on Snare Bottom (index 4) so it shows live offset, 180 deg invert, and full 6-mic matrix!
    std::unique_ptr<juce::AudioProcessorEditor> editor(procs[4]->createEditor());
    if (auto* e = dynamic_cast<NAlignMixAudioProcessorEditor*>(editor.get()))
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
    return 1;
}

//==============================================================================
// Verification Gates
//==============================================================================
bool gate1LiveSixMicDrumKitPdc()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 52000;
    const auto src = generateLiveDrumSource(totalSmpl, sr);

    struct MicSpec { const char* name; double arrivalMs; bool inv; };
    const std::array<MicSpec, 6> mics {{
        { "OH Overheads",  0.00, false },
        { "Kick In",      -2.40, false },
        { "Kick Out",     -1.15, true  },
        { "Snare Top",    -3.10, false },
        { "Snare Bottom", -2.85, true  },
        { "Room Stereo", +11.60, false } // Late mic -> requires NEGATIVE delay advance (-11.60 ms)!
    }};

    std::vector<std::unique_ptr<NAlignMixAudioProcessor>> procs;
    std::vector<std::vector<float>> audio;
    for (const auto& m : mics)
    {
        auto p = std::make_unique<NAlignMixAudioProcessor>();
        p->prepareToPlay(sr, 512);
        p->setTrackName(m.name, true);
        setParam(p->getState(), NAlignMix::params::kGroup, 0.0f);
        setParam(p->getState(), NAlignMix::params::kAlignMode, 0.0f); // TIME ONLY
        setParam(p->getState(), NAlignMix::params::kPdcMode, 1.0f);   // PDC +/-25ms
        procs.push_back(std::move(p));
        audio.push_back(makeMicSignal(src, sr, m.arrivalMs, m.inv, 0.008f));
    }
    procs[0]->makeThisTrackReference();

    // Measure unaligned 6-mic bus sum RMS
    double unalignedSumSq = 0.0;
    for (int i = 0; i < totalSmpl; ++i)
    {
        double s = 0.0;
        for (size_t t = 0; t < procs.size(); ++t)
            s += audio[t][static_cast<size_t>(i)];
        unalignedSumSq += s * s;
    }
    const double unalignedRms = std::sqrt(unalignedSumSq / static_cast<double>(totalSmpl));

    // Feed audio into all 6 instances
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (size_t t = 0; t < procs.size(); ++t)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = audio[t][static_cast<size_t>(pos + i)];
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            procs[t]->processBlock(buf, midi);
        }
    }

    // 1-click ALIGN GROUP triggered from Kick In (non-REF track!)
    const bool solvedOk = procs[1]->solveGroupSync();
    for (auto& p : procs)
        p->applyPendingSolutionNow();

    double maxErrMs = 0.0;
    bool polOk = true;
    for (size_t t = 0; t < procs.size(); ++t)
    {
        const double expectedDelayMs = -mics[t].arrivalMs;
        const double actualDelayMs = getTotalDelayMs(*procs[t], sr);
        const bool actualInv = nbundle::dsp::loadBool(procs[t]->getState(), NAlignMix::params::kInvert, false);
        maxErrMs = std::max(maxErrMs, std::abs(actualDelayMs - expectedDelayMs));
        if (actualInv != mics[t].inv)
            polOk = false;
    }

    // Re-run all 6 tracks through aligned processors & measure coherent bus sum RMS!
    for (auto& p : procs) p->releaseResources();
    for (auto& p : procs) p->prepareToPlay(sr, 512);
    // Settle smoothers
    for (int b = 0; b < 8; ++b)
        for (auto& p : procs) { buf.clear(); p->processBlock(buf, midi); }

    double alignedSumSq = 0.0;
    int counted = 0;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        std::array<double, 512> mixBlock {};
        for (size_t t = 0; t < procs.size(); ++t)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = audio[t][static_cast<size_t>(pos + i)];
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            procs[t]->processBlock(buf, midi);
            for (int i = 0; i < 512; ++i)
                mixBlock[static_cast<size_t>(i)] += static_cast<double>(buf.getSample(0, i));
        }
        if (pos >= 2048)
        {
            for (double v : mixBlock) alignedSumSq += v * v;
            counted += 512;
        }
    }
    const double alignedRms = std::sqrt(alignedSumSq / std::max(1, counted));
    const double punchGainDb = 20.0 * std::log10(std::max(1.0e-6, alignedRms / std::max(1.0e-6, unalignedRms)));

    const bool ok = solvedOk && (maxErrMs < 0.15) && polOk && (punchGainDb > 3.0);
    std::cout << "[Gate 1] 6-Mic Live Drum Kit (PDC +/-25ms, incl. -11.6ms Room advance): maxErr="
              << std::fixed << std::setprecision(3) << maxErrMs << " ms, pol=" << (polOk ? "6/6 OK" : "FAIL")
              << ", sumPunch=+" << std::setprecision(2) << punchGainDb << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate2ZeroLatGroupAutoShift()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 48000;
    const auto src = generateLiveDrumSource(totalSmpl, sr);

    // 3 tracks: OH (0ms), Kick (-3.0ms early), Room (+8.0ms late)
    // In ZERO LAT mode, hub should auto-shift entire group by +8.0ms so Room=0, OH=+8.0, Kick=+11.0 (all >= 0, 0 PDC!)
    std::array<std::unique_ptr<NAlignMixAudioProcessor>, 3> procs;
    std::array<double, 3> arrivals { 0.0, -3.0, +8.0 };
    std::array<std::vector<float>, 3> audio;

    for (size_t i = 0; i < 3; ++i)
    {
        procs[i] = std::make_unique<NAlignMixAudioProcessor>();
        procs[i]->prepareToPlay(sr, 512);
        setParam(procs[i]->getState(), NAlignMix::params::kGroup, 1.0f);     // Group B
        setParam(procs[i]->getState(), NAlignMix::params::kAlignMode, 0.0f); // TIME ONLY
        setParam(procs[i]->getState(), NAlignMix::params::kPdcMode, 0.0f);   // ZERO LAT
        audio[i] = makeMicSignal(src, sr, arrivals[i], false, 0.005f);
    }
    procs[0]->makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (size_t t = 0; t < 3; ++t)
        {
            for (int i = 0; i < 512; ++i)
            {
                buf.setSample(0, i, audio[t][static_cast<size_t>(pos + i)]);
                buf.setSample(1, i, audio[t][static_cast<size_t>(pos + i)]);
            }
            procs[t]->processBlock(buf, midi);
        }
    }

    const bool solved = procs[0]->solveGroupSync();
    for (auto& p : procs) p->applyPendingSolutionNow();

    const double d0 = getTotalDelayMs(*procs[0], sr); // Expected ~ +8.0
    const double d1 = getTotalDelayMs(*procs[1], sr); // Expected ~ +11.0
    const double d2 = getTotalDelayMs(*procs[2], sr); // Expected ~  0.0
    const bool zeroPdc = (procs[0]->getDsp().computePdcSamples(procs[0]->getState()) == 0);
    const bool ok = solved && zeroPdc
                 && std::abs(d0 - 8.0) < 0.15
                 && std::abs(d1 - 11.0) < 0.15
                 && std::abs(d2 - 0.0) < 0.15;
    std::cout << "[Gate 2] ZERO LAT Group Auto-Shift to Latest Mic: OH=" << std::setprecision(2) << d0
              << " ms, Kick=" << d1 << " ms, Room=" << d2 << " ms (PDC=0) -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate3TimePlusAllPassPhaseOptimizer()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 48000;
    const auto src = generateLiveDrumSource(totalSmpl, sr);

    // REF (e.g. OH / Bass Amp) has causal 2-stage all-pass phase dispersion (~180 deg @ 220 Hz);
    // TARGET (e.g. Close Mic / Bass DI) arrives 1.8 ms earlier -> TIME + PHASE causal All-Pass matches it!
    auto refSig = src;
    nbundle::dsp::Biquad64 ap1, ap2;
    const double g = std::tan(nbundle::dsp::kPi * 220.0 / sr);
    const double g2 = g * g;
    const double gQ = g / 0.70710678;
    const double den = 1.0 + gQ + g2;
    ap1.b0 = (1.0 - gQ + g2) / den; ap1.b1 = 2.0 * (g2 - 1.0) / den; ap1.b2 = 1.0; ap1.a1 = ap1.b1; ap1.a2 = ap1.b0;
    ap2 = ap1;
    for (float& s : refSig)
        s = static_cast<float>(ap2.process(ap1.process(static_cast<double>(s))));

    auto tgt = makeMicSignal(src, sr, -1.8, false, 0.002f);

    NAlignMixAudioProcessor pRef, pTgt;
    pRef.prepareToPlay(sr, 512);
    pTgt.prepareToPlay(sr, 512);
    setParam(pRef.getState(), NAlignMix::params::kGroup, 2.0f);
    setParam(pTgt.getState(), NAlignMix::params::kGroup, 2.0f);
    setParam(pRef.getState(), NAlignMix::params::kAlignMode, 1.0f); // TIME + PHASE
    setParam(pTgt.getState(), NAlignMix::params::kAlignMode, 1.0f);
    pRef.makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (int i = 0; i < 512; ++i) { buf.setSample(0, i, refSig[static_cast<size_t>(pos + i)]); buf.setSample(1, i, refSig[static_cast<size_t>(pos + i)]); }
        pRef.processBlock(buf, midi);
        for (int i = 0; i < 512; ++i) { buf.setSample(0, i, tgt[static_cast<size_t>(pos + i)]); buf.setSample(1, i, tgt[static_cast<size_t>(pos + i)]); }
        pTgt.processBlock(buf, midi);
    }

    const bool solved = pRef.solveGroupSync();
    pRef.applyPendingSolutionNow();
    pTgt.applyPendingSolutionNow();

    const auto sol = pTgt.getLatestSolutionSnapshot();
    const bool ok = solved && (sol.corrAfter > sol.corrBefore + 0.35f) && (sol.corrAfter > 0.80f);
    std::cout << "[Gate 3] TIME + PHASE All-Pass Optimizer: corr " << std::setprecision(2)
              << sol.corrBefore << " -> " << sol.corrAfter << " (delay=" << getTotalDelayMs(pTgt, sr)
              << " ms, inv=" << (sol.invert ? "1" : "0") << ", phase=" << sol.phaseDeg
              << " deg @ " << sol.phaseFreq << " Hz) -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate4SpectralPhaseMatchBassDiAmp()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 52000;
    const auto di = generateLiveDrumSource(totalSmpl, sr);

    // Simulate Bass Amp Cab: LR4 3-band crossover (strong frequency-dependent phase dispersion!) + 2.5 ms delay
    auto amp = makeMicSignal(di, sr, +2.5, false, 0.002f);
    nbundle::dsp::LinkwitzRiley3Band lr4;
    lr4.setCrossovers(sr, 220.0, 2400.0);
    for (float& s : amp)
    {
        double lo = 0.0, mid = 0.0, hi = 0.0;
        lr4.process(static_cast<double>(s), lo, mid, hi);
        s = static_cast<float>(lo + mid + hi);
    }

    NAlignMixAudioProcessor pDi, pAmp;
    pDi.prepareToPlay(sr, 512);
    pAmp.prepareToPlay(sr, 512);
    setParam(pDi.getState(),  NAlignMix::params::kGroup, 3.0f);
    setParam(pAmp.getState(), NAlignMix::params::kGroup, 3.0f);
    setParam(pDi.getState(),  NAlignMix::params::kAlignMode, 2.0f); // SPECTRAL
    setParam(pAmp.getState(), NAlignMix::params::kAlignMode, 2.0f);
    setParam(pDi.getState(),  NAlignMix::params::kSpectralAmt, 100.0f);
    setParam(pAmp.getState(), NAlignMix::params::kSpectralAmt, 100.0f);
    pDi.makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (int i = 0; i < 512; ++i) { buf.setSample(0, i, di[static_cast<size_t>(pos + i)]); buf.setSample(1, i, di[static_cast<size_t>(pos + i)]); }
        pDi.processBlock(buf, midi);
        for (int i = 0; i < 512; ++i) { buf.setSample(0, i, amp[static_cast<size_t>(pos + i)]); buf.setSample(1, i, amp[static_cast<size_t>(pos + i)]); }
        pAmp.processBlock(buf, midi);
    }

    const bool solved = pDi.solveGroupSync();
    pDi.applyPendingSolutionNow();
    pAmp.applyPendingSolutionNow();

    const auto sol = pAmp.getLatestSolutionSnapshot();
    const bool ok = solved && sol.hasSpectralIr && (sol.corrAfter > sol.corrBefore + 0.30f) && (sol.corrAfter > 0.78f);
    std::cout << "[Gate 4] SPECTRAL 1024-Tap Phase Match (Bass DI + LR4 Amp): corr " << std::setprecision(2)
              << sol.corrBefore << " -> " << sol.corrAfter << " (delay=" << getTotalDelayMs(pAmp, sr)
              << " ms, inv=" << (sol.invert ? "1" : "0") << ") -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate5MultiGroupIsolation()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 46000;
    const auto src = generateLiveDrumSource(totalSmpl, sr);
    const auto tA = makeMicSignal(src, sr, -4.0, false, 0.002f);
    const auto tB = makeMicSignal(src, sr, +6.0, false, 0.002f);

    NAlignMixAudioProcessor refA, tgtA, refB, tgtB;
    for (auto* p : { &refA, &tgtA, &refB, &tgtB })
    {
        p->prepareToPlay(sr, 512);
        setParam(p->getState(), NAlignMix::params::kAlignMode, 0.0f);
    }
    setParam(refA.getState(), NAlignMix::params::kGroup, 4.0f); // Group E
    setParam(tgtA.getState(), NAlignMix::params::kGroup, 4.0f);
    setParam(refB.getState(), NAlignMix::params::kGroup, 5.0f); // Group F
    setParam(tgtB.getState(), NAlignMix::params::kGroup, 5.0f);
    refA.makeThisTrackReference();
    refB.makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        auto feed = [&](NAlignMixAudioProcessor& p, const std::vector<float>& v)
        {
            for (int i = 0; i < 512; ++i) { buf.setSample(0, i, v[static_cast<size_t>(pos + i)]); buf.setSample(1, i, v[static_cast<size_t>(pos + i)]); }
            p.processBlock(buf, midi);
        };
        feed(refA, src); feed(tgtA, tA);
        feed(refB, src); feed(tgtB, tB);
    }

    // Solve ONLY Group E -> Group F must stay untouched at 0.00 ms!
    refA.solveGroupSync();
    refA.applyPendingSolutionNow();
    tgtA.applyPendingSolutionNow();
    tgtB.applyPendingSolutionNow();

    const double dA = getTotalDelayMs(tgtA, sr);
    const double dB_before = getTotalDelayMs(tgtB, sr);

    // Now solve Group F -> tgtB should lock to -6.00 ms while tgtA remains +4.00 ms!
    refB.solveGroupSync();
    refB.applyPendingSolutionNow();
    tgtB.applyPendingSolutionNow();
    const double dB_after = getTotalDelayMs(tgtB, sr);

    const bool ok = std::abs(dA - 4.0) < 0.15 && std::abs(dB_before) < 0.01 && std::abs(dB_after - (-6.0)) < 0.15;
    std::cout << "[Gate 5] Independent Multi-Group Isolation (E vs F): grpE=" << std::setprecision(2) << dA
              << " ms, grpF=" << dB_before << " -> " << dB_after << " ms -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate6StateAndSafetyGuard()
{
    NAlignMixAudioProcessor p1;
    p1.prepareToPlay(48000.0, 512);
    p1.setTrackName("Snare Top", true);
    setParam(p1.getState(), NAlignMix::params::kGroup, 2.0f);
    setParam(p1.getState(), NAlignMix::params::kAlignMode, 2.0f);
    setParam(p1.getState(), NAlignMix::params::kDelayMs, -5.25f);
    setParam(p1.getState(), NAlignMix::params::kInvert, 1.0f);

    // Load a custom non-trivial Spectral FIR IR via state round-trip test
    std::array<float, NAlignMix::kSpectralIrSize> testIr {};
    for (int i = 0; i < NAlignMix::kSpectralIrSize; ++i)
        testIr[static_cast<size_t>(i)] = (i == NAlignMix::kSpectralIrHalf) ? 0.85f
                                       : ((i == NAlignMix::kSpectralIrHalf + 3) ? -0.25f : 0.0f);
    const_cast<NAlignMix::DspProcessor&>(p1.getDsp()).loadSpectralIr(testIr);

    juce::MemoryBlock mb;
    p1.getStateInformation(mb);

    NAlignMixAudioProcessor p2;
    p2.prepareToPlay(48000.0, 512);
    p2.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));

    std::array<float, NAlignMix::kSpectralIrSize> restoredIr {};
    const bool hasRestoredIr = p2.getDsp().getSavedSpectralIr(restoredIr);
    double maxIrErr = 0.0;
    if (hasRestoredIr)
    {
        for (size_t i = 0; i < testIr.size(); ++i)
            maxIrErr = std::max(maxIrErr, static_cast<double>(std::abs(testIr[i] - restoredIr[i])));
    }
    const bool spectralStateOk = hasRestoredIr && p2.getDsp().getMeterSnapshot().spectralActive && (maxIrErr < 1.0e-6);

    const bool stateOk = (p2.getTrackName() == "Snare Top")
                      && (p2.getCurrentGroupIndex() == 2)
                      && std::abs(nbundle::dsp::loadFloat(p2.getState(), NAlignMix::params::kDelayMs) - (-5.25f)) < 0.02f
                      && nbundle::dsp::loadBool(p2.getState(), NAlignMix::params::kInvert)
                      && spectralStateOk;

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 5, std::numeric_limits<float>::quiet_NaN());
    buf.setSample(1, 15, std::numeric_limits<float>::infinity());
    p2.processBlock(buf, midi);
    const bool finiteOk = checkFinite(buf);

    const bool ok = stateOk && finiteOk;
    std::cout << "[Gate 6] State Round-Trip (incl. Spectral IR) & NaN/Inf OutputSafetyGuard: state="
              << (stateOk ? "OK" : "FAIL") << ", spectralIr=" << (spectralStateOk ? "OK" : "FAIL")
              << ", finite=" << (finiteOk ? "OK" : "FAIL")
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate7MstCorrelationGraphChaining()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 52000;

    // Two completely uncorrelated broadband drum sources: srcA (kick/cymbal) and srcB (snare)
    std::vector<float> srcA = generateLiveDrumSource(totalSmpl, sr);
    std::vector<float> srcB(static_cast<size_t>(totalSmpl), 0.0f);
    std::mt19937 rngB(98765);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (int h : { 7500, 18500, 29500, 40500 })
    {
        for (int i = 0; i < 4000 && (h + i) < totalSmpl; ++i)
        {
            const double t = static_cast<double>(i) / sr;
            srcB[static_cast<size_t>(h + i)] += static_cast<float>(
                (0.45 * std::sin(nbundle::dsp::kTwoPi * 240.0 * t) + 0.55 * dist(rngB)) * std::exp(-t * 25.0));
        }
    }

    // Track 0 (OH = REF): hears ONLY srcA at 0.0 ms
    // Track 1 (Snare Top): hears srcA at -2.50 ms AND srcB at -2.50 ms
    // Track 2 (Snare Bottom): hears ONLY srcB at -3.70 ms, INVERTED (zero direct correlation with OH!)
    auto track0 = srcA;
    auto t1A = makeMicSignal(srcA, sr, -2.50, false, 0.002f);
    auto t1B = makeMicSignal(srcB, sr, -2.50, false, 0.002f);
    std::vector<float> track1(static_cast<size_t>(totalSmpl));
    for (int i = 0; i < totalSmpl; ++i)
        track1[static_cast<size_t>(i)] = 0.65f * t1A[static_cast<size_t>(i)] + 0.65f * t1B[static_cast<size_t>(i)];
    auto track2 = makeMicSignal(srcB, sr, -3.70, true, 0.002f);

    NAlignMixAudioProcessor pOh, pTop, pBot;
    for (auto* p : { &pOh, &pTop, &pBot })
    {
        p->prepareToPlay(sr, 512);
        setParam(p->getState(), NAlignMix::params::kGroup, 6.0f);     // Group G
        setParam(p->getState(), NAlignMix::params::kAlignMode, 0.0f); // TIME ONLY
        setParam(p->getState(), NAlignMix::params::kPdcMode, 1.0f);
    }
    pOh.makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        auto feed = [&](NAlignMixAudioProcessor& p, const std::vector<float>& v)
        {
            for (int i = 0; i < 512; ++i) { buf.setSample(0, i, v[static_cast<size_t>(pos + i)]); buf.setSample(1, i, v[static_cast<size_t>(pos + i)]); }
            p.processBlock(buf, midi);
        };
        feed(pOh, track0);
        feed(pTop, track1);
        feed(pBot, track2);
    }

    const bool solved = pOh.solveGroupSync();
    pOh.applyPendingSolutionNow();
    pTop.applyPendingSolutionNow();
    pBot.applyPendingSolutionNow();

    const double dTop = getTotalDelayMs(pTop, sr); // Expected +2.50 ms
    const double dBot = getTotalDelayMs(pBot, sr); // Expected +3.70 ms via MST chain!
    const auto solBot = pBot.getLatestSolutionSnapshot();

    const bool ok = solved
                 && std::abs(dTop - 2.50) < 0.15
                 && std::abs(dBot - 3.70) < 0.15
                 && solBot.invert
                 && solBot.usedMstChain;
    std::cout << "[Gate 7] Prim's MST Correlation Graph Chain (OH->Top->Bot): top="
              << std::setprecision(2) << dTop << " ms, bot=" << dBot << " ms (exp +3.70), inv="
              << (solBot.invert ? "1" : "0") << ", mstChain=" << (solBot.usedMstChain ? "YES" : "NO")
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate8TrueStereoLrSkewAlignment()
{
    constexpr double sr = 48000.0;
    constexpr int totalSmpl = 52000;
    const auto src = generateLiveDrumSource(totalSmpl, sr);

    // Stereo Overheads (REF) where Right mic is +0.75 ms (36 samples) farther than Left mic
    const auto ohL = src;
    const auto ohR = makeMicSignal(src, sr, +0.75, false, 0.002f);
    const auto closeMic = makeMicSignal(src, sr, -2.0, false, 0.002f);

    NAlignMixAudioProcessor pOh, pClose;
    for (auto* p : { &pOh, &pClose })
    {
        p->prepareToPlay(sr, 512);
        setParam(p->getState(), NAlignMix::params::kGroup, 7.0f);     // Group H
        setParam(p->getState(), NAlignMix::params::kAlignMode, 0.0f);
        setParam(p->getState(), NAlignMix::params::kPdcMode, 1.0f);
    }
    pOh.makeThisTrackReference();

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, ohL[static_cast<size_t>(pos + i)]);
            buf.setSample(1, i, ohR[static_cast<size_t>(pos + i)]);
        }
        pOh.processBlock(buf, midi);
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, closeMic[static_cast<size_t>(pos + i)]);
            buf.setSample(1, i, closeMic[static_cast<size_t>(pos + i)]);
        }
        pClose.processBlock(buf, midi);
    }

    const bool solved = pOh.solveGroupSync();
    pOh.applyPendingSolutionNow();
    pClose.applyPendingSolutionNow();

    const double detectedSkew = pOh.getDsp().getStereoSkewSamples(); // Expected ~ +36.0 samples

    // Re-run stereo OH through aligned processor and verify L vs R correlation > 0.99!
    pOh.releaseResources();
    pOh.prepareToPlay(sr, 512);
    double dot = 0.0, eL = 0.0, eR = 0.0;
    for (int pos = 0; pos + 512 <= totalSmpl; pos += 512)
    {
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample(0, i, ohL[static_cast<size_t>(pos + i)]);
            buf.setSample(1, i, ohR[static_cast<size_t>(pos + i)]);
        }
        pOh.processBlock(buf, midi);
        if (pos >= 2048)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double l = buf.getSample(0, i);
                const double r = buf.getSample(1, i);
                dot += l * r;
                eL  += l * l;
                eR  += r * r;
            }
        }
    }
    const double lrCorrAfter = dot / std::sqrt(std::max(1.0e-12, eL * eR));
    const bool ok = solved && std::abs(detectedSkew - 36.0) < 1.5 && (lrCorrAfter > 0.99);
    std::cout << "[Gate 8] True Stereo L/R Skew Alignment (+0.75 ms = 36 smp): detSkew="
              << std::setprecision(2) << detectedSkew << " smp, L/R corrAfter="
              << std::setprecision(4) << lrCorrAfter << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--render-ui" && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    juce::ScopedJuceInitialiser_GUI guiInit;

    std::cout << "=== nAlignMix Multi-Track Auto-Alignment Verification Suite ===\n";
    bool allPass = true;
    allPass &= gate1LiveSixMicDrumKitPdc();
    allPass &= gate2ZeroLatGroupAutoShift();
    allPass &= gate3TimePlusAllPassPhaseOptimizer();
    allPass &= gate4SpectralPhaseMatchBassDiAmp();
    allPass &= gate5MultiGroupIsolation();
    allPass &= gate6StateAndSafetyGuard();
    allPass &= gate7MstCorrelationGraphChaining();
    allPass &= gate8TrueStereoLrSkewAlignment();

    std::cout << "=== OVERALL: " << (allPass ? "ALL 8 GATES PASSED" : "FAILED") << " ===\n";
    return allPass ? 0 : 1;
}

#include <chrono>
#include <cmath>
#include <complex>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NAmpProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 512;

void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float val)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(val));
}

bool isFiniteBuffer(const juce::AudioBuffer<float>& buf)
{
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (!std::isfinite(buf.getSample(ch, i)))
                return false;
    return true;
}

double rmsDb(const std::vector<float>& x, size_t start = 0)
{
    if (start >= x.size())
        return -120.0;
    double sum = 0.0;
    const size_t n = x.size() - start;
    for (size_t i = start; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return 20.0 * std::log10(std::max(1.0e-7, std::sqrt(sum / static_cast<double>(n))));
}

// Single-frequency DFT magnitude (Hann-windowed, normalized so amplitude-A sine -> A)
double toneMagAtFreq(const std::vector<float>& x, double freqHz, double sr, size_t start = 0)
{
    if (start + 64 >= x.size())
        return 0.0;
    const size_t n = x.size() - start;
    const double w = 2.0 * juce::MathConstants<double>::pi * freqHz / sr;
    double re = 0.0, im = 0.0, winSum = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * static_cast<double>(i) / static_cast<double>(n - 1));
        const double s = static_cast<double>(x[start + i]) * win;
        re += s * std::cos(w * static_cast<double>(i));
        im -= s * std::sin(w * static_cast<double>(i));
        winSum += win;
    }
    return 2.0 * std::hypot(re, im) / std::max(1.0, winSum);
}

std::vector<float> runSine(NAmpAudioProcessor& proc, double freqHz, double amp, int numBlocks)
{
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve(static_cast<size_t>(numBlocks * kBlock));
    const double w = 2.0 * juce::MathConstants<double>::pi * freqHz / kSr;
    int sampleIdx = 0;

    for (int b = 0; b < numBlocks; ++b)
    {
        for (int i = 0; i < kBlock; ++i)
        {
            const float s = static_cast<float>(amp * std::sin(w * static_cast<double>(sampleIdx++)));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        proc.processBlock(buf, midi);
        for (int i = 0; i < kBlock; ++i)
            out.push_back(buf.getSample(0, i));
    }
    return out;
}

double measureThdPct(const std::vector<float>& sig, double fundHz, double sr, size_t start)
{
    const double f1 = std::max(1.0e-7, toneMagAtFreq(sig, fundHz, sr, start));
    double harmSq = 0.0;
    for (int h = 2; h <= 8; ++h)
    {
        if (fundHz * h >= sr * 0.45)
            break;
        const double fh = toneMagAtFreq(sig, fundHz * h, sr, start);
        harmSq += fh * fh;
    }
    return 100.0 * std::sqrt(harmSq) / f1;
}

void resetNeutralClean(NAmpAudioProcessor& proc)
{
    auto& st = proc.getState();
    proc.setCurrentProgram(0);
    setParam(st, NAmp::params::kPower, 1.0f);
    setParam(st, NAmp::params::kInput, 0.0f);
    setParam(st, NAmp::params::kOutput, 0.0f);
    setParam(st, NAmp::params::kOversampling, 1.0f); // 4x HQ
    setParam(st, NAmp::params::kGateThresh, -80.0f); // Gate off
    setParam(st, NAmp::params::kOdOn, 0.0f);
    setParam(st, NAmp::params::kAmpModel, 0.0f);
    setParam(st, NAmp::params::kGain, 3.0f);
    setParam(st, NAmp::params::kBass, 5.0f);
    setParam(st, NAmp::params::kMid, 5.0f);
    setParam(st, NAmp::params::kTreble, 5.0f);
    setParam(st, NAmp::params::kPresence, 5.0f);
    setParam(st, NAmp::params::kDepth, 5.0f);
    setParam(st, NAmp::params::kMaster, 5.0f);
    setParam(st, NAmp::params::kBright, 0.0f);
    setParam(st, NAmp::params::kCabOn, 0.0f);
    setParam(st, NAmp::params::kRoomMix, 0.0f);
    proc.releaseResources();
    proc.prepareToPlay(kSr, kBlock);
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NAmpAudioProcessor proc;
    proc.prepareToPlay(kSr, kBlock);
    proc.setCurrentProgram(7); // Djent Boosted Gate (visually rich preset)
    setParam(proc.getState(), NAmp::params::kCabBlend, 35.0f);
    setParam(proc.getState(), NAmp::params::kMaster, 7.2f);
    setParam(proc.getState(), NAmp::params::kRoomMix, 22.0f);

    // Feed guitar-like harmonic chord signal so spectrum, sag meter, and MeterBridge are alive
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    double ph = 0.0;
    for (int blk = 0; blk < 45; ++blk)
    {
        for (int i = 0; i < kBlock; ++i)
        {
            const double t = ph / kSr;
            const double s = 0.16 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                           + 0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 164.8 * t)
                           + 0.10 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                           + 0.07 * std::sin(2.0 * juce::MathConstants<double>::pi * 329.6 * t)
                           + 0.04 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t);
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.96));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NAmpAudioProcessorEditor*>(editor.get()))
        e->refreshVisualsNow();

    const int w = editor->getWidth();
    const int h = editor->getHeight();
    juce::Image img(juce::Image::ARGB, w * 2, h * 2, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        editor->paintEntireComponent(g, false);
    }

    juce::File outFile(outPath);
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::FileOutputStream fos(outFile);
    if (!fos.openedOk())
    {
        std::cerr << "Failed to open screenshot output: " << outPath << "\n";
        return 1;
    }
    juce::PNGImageFormat png;
    png.writeImageToStream(img, fos);
    std::cout << "Saved 2x Retina screenshot (" << (w * 2) << "x" << (h * 2) << ") to " << outPath << "\n";
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if ((arg == "--screenshot" || arg == "--render-ui") && i + 1 < argc)
            return renderScreenshot(argv[i + 1]);
    }

    juce::ScopedJuceInitialiser_GUI guiInit;

    int passed = 0;
    constexpr int totalGates = 12;

    auto report = [&](int idx, const char* name, bool ok, const std::string& detail)
    {
        if (ok) ++passed;
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] Gate " << idx << " - " << name
                  << " | " << detail << "\n";
    };

    std::cout << "=== nAmp Offline DSP Verification Suite (11 Gates) ===\n";

    //--------------------------------------------------------------------------
    // Gate 1: Power Bypass Unity Passthrough (< 0.02 dB error, exact PDC)
    //--------------------------------------------------------------------------
    {
        NAmpAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        auto& st = proc.getState();
        setParam(st, NAmp::params::kOversampling, 1.0f); // 4x HQ
        setParam(st, NAmp::params::kPower, 0.0f);        // Bypassed

        // Settle power crossfade
        juce::AudioBuffer<float> settle(2, kBlock);
        juce::MidiBuffer midi;
        for (int b = 0; b < 12; ++b)
        {
            settle.clear();
            proc.processBlock(settle, midi);
        }

        const int pdc = proc.getDsp().getLatencySamples();
        const int testBlocks = 12;
        std::vector<float> dryIn, wetOut;
        dryIn.reserve(static_cast<size_t>(testBlocks * kBlock));
        wetOut.reserve(static_cast<size_t>(testBlocks * kBlock));

        int idx = 0;
        for (int b = 0; b < testBlocks; ++b)
        {
            juce::AudioBuffer<float> buf(2, kBlock);
            for (int i = 0; i < kBlock; ++i)
            {
                const double t = static_cast<double>(idx++) / kSr;
                const float s = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 310.0 * t)
                                                 + 0.22 * std::sin(2.0 * juce::MathConstants<double>::pi * 1750.0 * t));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                dryIn.push_back(s);
            }
            proc.processBlock(buf, midi);
            for (int i = 0; i < kBlock; ++i)
                wetOut.push_back(buf.getSample(0, i));
        }

        double maxErr = 0.0;
        double inSq = 0.0, outSq = 0.0;
        for (size_t i = static_cast<size_t>(pdc + 512); i < dryIn.size(); ++i)
        {
            const float d = dryIn[i - static_cast<size_t>(pdc)];
            const float w = wetOut[i];
            maxErr = std::max(maxErr, static_cast<double>(std::abs(w - d)));
            inSq += static_cast<double>(d) * d;
            outSq += static_cast<double>(w) * w;
        }
        const double magErrDb = std::abs(20.0 * std::log10(std::sqrt(outSq / std::max(1.0e-12, inSq))));
        const bool ok = (pdc > 0) && (magErrDb < 0.02) && (maxErr < 1.0e-4);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(5)
           << "PDC=" << pdc << " smp, magErr=" << magErrDb << " dB, maxSampleErr=" << maxErr;
        report(1, "Power Bypass Unity & Exact PDC", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 2: All 5 Amp Models Distinct Harmonic & Bass Fundamental Signatures
    //--------------------------------------------------------------------------
    {
        std::array<double, 5> thd {};
        std::array<double, 5> h2Ratio {};
        double bassSvt60RelDb = 0.0;
        double modern60RelDb = 0.0;

        for (int m = 0; m < 5; ++m)
        {
            NAmpAudioProcessor proc;
            resetNeutralClean(proc);
            auto& st = proc.getState();
            setParam(st, NAmp::params::kAmpModel, static_cast<float>(m));
            setParam(st, NAmp::params::kGain, 5.5f);
            setParam(st, NAmp::params::kMaster, 5.5f);
            setParam(st, NAmp::params::kCabOn, 0.0f);

            const auto sig = runSine(proc, 220.0, 0.20, 24);
            const size_t start = static_cast<size_t>(8 * kBlock);
            thd[static_cast<size_t>(m)] = measureThdPct(sig, 220.0, kSr, start);
            const double f1 = std::max(1.0e-7, toneMagAtFreq(sig, 220.0, kSr, start));
            const double f2 = toneMagAtFreq(sig, 440.0, kSr, start);
            h2Ratio[static_cast<size_t>(m)] = 100.0 * f2 / f1;

            if (m == 2 || m == 4)
            {
                resetNeutralClean(proc);
                setParam(st, NAmp::params::kAmpModel, static_cast<float>(m));
                setParam(st, NAmp::params::kGain, 3.0f);
                setParam(st, NAmp::params::kMaster, 4.5f);
                setParam(st, NAmp::params::kCabOn, 0.0f);
                const auto s60  = runSine(proc, 60.0,  0.10, 24);
                resetNeutralClean(proc);
                setParam(st, NAmp::params::kAmpModel, static_cast<float>(m));
                setParam(st, NAmp::params::kGain, 3.0f);
                setParam(st, NAmp::params::kMaster, 4.5f);
                setParam(st, NAmp::params::kCabOn, 0.0f);
                const auto s220 = runSine(proc, 220.0, 0.10, 24);

                const double m60  = std::max(1.0e-7, toneMagAtFreq(s60,  60.0,  kSr, start));
                const double m220 = std::max(1.0e-7, toneMagAtFreq(s220, 220.0, kSr, start));
                const double relDb = 20.0 * std::log10(m60 / m220);
                if (m == 4) bassSvt60RelDb = relDb;
                else        modern60RelDb = relDb;
            }
        }

        const bool ok = (thd[0] < thd[1]) && (thd[1] < thd[2])
                     && (thd[2] > 20.0)
                     && (h2Ratio[3] > 2.0) // Vox Class-A even harmonic chime
                     && (bassSvt60RelDb > -2.5)
                     && (bassSvt60RelDb > modern60RelDb + 6.0);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "THD% [Tweed=" << thd[0] << ", Brit=" << thd[1] << ", Modern=" << thd[2]
           << ", Vox=" << thd[3] << "(H2=" << h2Ratio[3] << "%), SVT=" << thd[4]
           << "], SVT 60Hz=" << bassSvt60RelDb << " dB vs Modern=" << modern60RelDb << " dB";
        report(2, "5 Distinct Tube Amp Models", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 3: Input Noise Gate (-65 dBFS hiss cut > 30 dB, -12 dBFS pick clean)
    //--------------------------------------------------------------------------
    {
        auto runGateLevel = [&](double inDb, float threshDb) -> double
        {
            NAmpAudioProcessor proc;
            resetNeutralClean(proc);
            auto& st = proc.getState();
            setParam(st, NAmp::params::kGain, 2.0f);
            setParam(st, NAmp::params::kMaster, 5.0f);
            setParam(st, NAmp::params::kGateThresh, threshDb);

            const double amp = std::pow(10.0, inDb * 0.05);
            const auto out = runSine(proc, 440.0, amp, 30); // ~320 ms -> plenty of time to close/open
            return rmsDb(out, static_cast<size_t>(18 * kBlock));
        };

        const double hissOpenDb   = runGateLevel(-65.0, -80.0f);
        const double hissGatedDb  = runGateLevel(-65.0, -45.0f);
        const double hissCutDb    = hissOpenDb - hissGatedDb;

        const double pickOpenDb   = runGateLevel(-12.0, -80.0f);
        const double pickGatedDb  = runGateLevel(-12.0, -45.0f);
        const double pickLossDb   = std::abs(pickOpenDb - pickGatedDb);

        const bool ok = (hissCutDb > 30.0) && (pickLossDb < 0.5);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "Hiss(-65 dBFS) cut=" << hissCutDb << " dB, Pick(-12 dBFS) delta=" << pickLossDb << " dB";
        report(3, "Precision Input Noise Gate", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 4: Overdrive Pedal (mid saturation + cuts muddy sub < 150 Hz)
    //--------------------------------------------------------------------------
    {
        auto probeOd = [&](bool odOn, double freqHz, double amp) -> std::pair<double, double>
        {
            NAmpAudioProcessor proc;
            resetNeutralClean(proc);
            auto& st = proc.getState();
            setParam(st, NAmp::params::kGain, 1.5f);
            setParam(st, NAmp::params::kMaster, 4.5f);
            setParam(st, NAmp::params::kOdOn, odOn ? 1.0f : 0.0f);
            setParam(st, NAmp::params::kOdDrive, 65.0f);
            setParam(st, NAmp::params::kOdTone, 60.0f);
            setParam(st, NAmp::params::kOdLevel, 70.0f);

            const auto sig = runSine(proc, freqHz, amp, 22);
            const size_t start = static_cast<size_t>(8 * kBlock);
            return { toneMagAtFreq(sig, freqHz, kSr, start), measureThdPct(sig, freqHz, kSr, start) };
        };

        const auto [m80Off,  thd80Off]  = probeOd(false, 80.0,  0.18);
        const auto [m850Off, thd850Off] = probeOd(false, 850.0, 0.18);
        const auto [m80On,   thd80On]   = probeOd(true,  80.0,  0.18);
        const auto [m850On,  thd850On]  = probeOd(true,  850.0, 0.18);

        const double ratioOffDb = 20.0 * std::log10(std::max(1.0e-7, m80Off) / std::max(1.0e-7, m850Off));
        const double ratioOnDb  = 20.0 * std::log10(std::max(1.0e-7, m80On)  / std::max(1.0e-7, m850On));
        const double subTightenDb = ratioOffDb - ratioOnDb; // Positive = sub < 150 Hz tightened vs 850 Hz

        const bool ok = (thd850On > thd850Off + 6.0) && (subTightenDb > 5.0);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "850Hz THD: " << thd850Off << "% -> " << thd850On
           << "%, Sub(80Hz/850Hz) tighten=" << subTightenDb << " dB";
        report(4, "Tube Screamer Overdrive Pedal", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 5: Tone Stack & NFB Controls (Bass, Mid, Treble, Presence, Depth > 4 dB)
    //--------------------------------------------------------------------------
    {
        struct ControlProbe { const char* id; const char* label; double freqHz; };
        const std::array<ControlProbe, 5> probes {{
            { NAmp::params::kBass,     "Bass",     95.0 },
            { NAmp::params::kMid,      "Mid",      520.0 },
            { NAmp::params::kTreble,   "Treble",   3500.0 },
            { NAmp::params::kPresence, "Presence", 4800.0 },
            { NAmp::params::kDepth,    "Depth",    88.0 }
        }};

        bool allOk = true;
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1);

        for (size_t i = 0; i < probes.size(); ++i)
        {
            auto measureAt = [&](float val) -> double
            {
                NAmpAudioProcessor proc;
                resetNeutralClean(proc);
                auto& st = proc.getState();
                setParam(st, NAmp::params::kGain, 1.5f);
                setParam(st, NAmp::params::kMaster, 3.5f);
                setParam(st, probes[i].id, val);
                const auto sig = runSine(proc, probes[i].freqHz, 0.08, 18);
                return 20.0 * std::log10(std::max(1.0e-7, toneMagAtFreq(sig, probes[i].freqHz, kSr, static_cast<size_t>(6 * kBlock))));
            };
            const double lowDb  = measureAt(0.0f);
            const double highDb = measureAt(10.0f);
            const double delta  = highDb - lowDb;
            if (delta <= 4.0)
                allOk = false;
            if (i > 0) ss << ", ";
            ss << probes[i].label << "=+" << delta << " dB";
        }

        report(5, "Tone Stack & NFB Controls (> 4 dB)", allOk, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 6: 4x OS High-Gain Anti-Aliasing, Zero DC Offset, Smooth Cab HF Rolloff
    //--------------------------------------------------------------------------
    {
        NAmpAudioProcessor proc;
        resetNeutralClean(proc);
        auto& st = proc.getState();
        setParam(st, NAmp::params::kOversampling, 1.0f); // 4x HQ
        setParam(st, NAmp::params::kAmpModel, 2.0f);     // Modern High-Gain
        setParam(st, NAmp::params::kOdOn, 1.0f);
        setParam(st, NAmp::params::kOdDrive, 45.0f);
        setParam(st, NAmp::params::kGain, 8.2f);
        setParam(st, NAmp::params::kMaster, 6.0f);
        setParam(st, NAmp::params::kCabOn, 1.0f);
        setParam(st, NAmp::params::kCabA, 0.0f);         // 4x12 V30
        setParam(st, NAmp::params::kCabBlend, 0.0f);

        const auto sig = runSine(proc, 1200.0, 0.25, 28);
        const size_t start = static_cast<size_t>(10 * kBlock);

        // DC offset measurement
        double sum = 0.0;
        const size_t n = sig.size() - start;
        for (size_t i = start; i < sig.size(); ++i)
            sum += static_cast<double>(sig[i]);
        const double dcDb = 20.0 * std::log10(std::max(1.0e-7, std::abs(sum / static_cast<double>(n))));

        // Compare mid-band harmonics (1.2k + 2.4k + 3.6k) vs fizz (> 9 kHz) through 4x12 V30 Cab IR
        const double midMag  = std::hypot(toneMagAtFreq(sig, 1200.0, kSr, start),
                                          toneMagAtFreq(sig, 2400.0, kSr, start));
        const double fizzMag = std::hypot(toneMagAtFreq(sig, 9600.0, kSr, start),
                                          toneMagAtFreq(sig, 12000.0, kSr, start));
        const double hfRolloffDb = 20.0 * std::log10(std::max(1.0e-7, midMag) / std::max(1.0e-7, fizzMag));

        // Non-harmonic aliasing probe at non-integer bin (e.g. 1730 Hz & 2890 Hz for 1200 Hz fundamental)
        const double aliasMag = std::max(toneMagAtFreq(sig, 1730.0, kSr, start),
                                         toneMagAtFreq(sig, 2890.0, kSr, start));
        const double aliasDb = 20.0 * std::log10(std::max(1.0e-7, aliasMag));

        const bool ok = (dcDb < -60.0) && (hfRolloffDb > 15.0) && (aliasDb < -55.0);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "DC=" << dcDb << " dBFS, Cab HF rolloff=" << hfRolloffDb << " dB, AliasFloor=" << aliasDb << " dBFS";
        report(6, "4x OS High-Gain Anti-Aliasing & DC", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 7: Dual Cab IR Engine (Distinct A/B, Blend, Cab Off HF, Phase Invert)
    //--------------------------------------------------------------------------
    {
        auto measureCabTone = [&](bool cabOn, int cabA, int cabB, float blend, bool invB, double freqHz) -> double
        {
            NAmpAudioProcessor proc;
            resetNeutralClean(proc);
            auto& st = proc.getState();
            setParam(st, NAmp::params::kGain, 1.5f);
            setParam(st, NAmp::params::kMaster, 4.0f);
            setParam(st, NAmp::params::kCabOn, cabOn ? 1.0f : 0.0f);
            setParam(st, NAmp::params::kCabA, static_cast<float>(cabA));
            setParam(st, NAmp::params::kCabB, static_cast<float>(cabB));
            setParam(st, NAmp::params::kCabBlend, blend);
            setParam(st, NAmp::params::kCabAHpf, 40.0f);
            setParam(st, NAmp::params::kCabALpf, 16000.0f);
            setParam(st, NAmp::params::kCabBHpf, 40.0f);
            setParam(st, NAmp::params::kCabBLpf, 16000.0f);
            setParam(st, NAmp::params::kCabBPhase, invB ? 1.0f : 0.0f);
            const auto sig = runSine(proc, freqHz, 0.12, 18);
            return 20.0 * std::log10(std::max(1.0e-7, toneMagAtFreq(sig, freqHz, kSr, static_cast<size_t>(8 * kBlock))));
        };

        // 4x12 V30 (bright 2.4k spike) vs 1x15 Vintage Bass (warm 65 Hz, rolled-off 2.4k)
        const double v30Tilt  = measureCabTone(true, 0, 5,   0.0f, false, 2400.0)
                              - measureCabTone(true, 0, 5,   0.0f, false, 70.0);
        const double b15Tilt  = measureCabTone(true, 0, 5, 100.0f, false, 2400.0)
                              - measureCabTone(true, 0, 5, 100.0f, false, 70.0);
        const double midTilt  = measureCabTone(true, 0, 5,  50.0f, false, 2400.0)
                              - measureCabTone(true, 0, 5,  50.0f, false, 70.0);

        const double cabOn10k  = measureCabTone(true,  0, 1, 0.0f, false, 10000.0);
        const double cabOff10k = measureCabTone(false, 0, 1, 0.0f, false, 10000.0);
        const double cabOffHfDelta = cabOff10k - cabOn10k;

        // Phase invert cancellation (same Cab A & Cab B at 50% blend)
        const double sumInPhase  = measureCabTone(true, 0, 0, 50.0f, false, 1000.0);
        const double sumInvPhase = measureCabTone(true, 0, 0, 50.0f, true,  1000.0);
        const double phaseCancelDb = sumInPhase - sumInvPhase;

        const bool ok = ((v30Tilt - b15Tilt) > 8.0)
                     && (midTilt < v30Tilt && midTilt > b15Tilt)
                     && (cabOffHfDelta > 12.0)
                     && (phaseCancelDb > 30.0);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "V30 vs 1x15 tilt=" << (v30Tilt - b15Tilt) << " dB (50% blend=" << midTilt
           << "), CabOff 10k=+" << cabOffHfDelta << " dB, PhaseInv cancel=" << phaseCancelDb << " dB";
        report(7, "Dual Cab IR Engine & Phase Invert", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 8: Custom WAV IR Loading & Persistence Round-Trip
    //--------------------------------------------------------------------------
    {
        const juce::File tmpWav = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                      .getChildFile("namp_test_custom_ir.wav");
        tmpWav.deleteFile();

        // Create a distinct high-pass impulse WAV (delta [+0.6, -0.6] -> strong 9 kHz bright boost vs dark built-in cab)
        {
            juce::AudioBuffer<float> irBuf(1, 256);
            irBuf.clear();
            irBuf.setSample(0, 0, 0.7f);
            irBuf.setSample(0, 1, -0.7f);
            juce::WavAudioFormat wav;
            if (auto fos = std::unique_ptr<juce::OutputStream>(tmpWav.createOutputStream()))
            {
                const auto opts = juce::AudioFormatWriterOptions()
                                      .withSampleRate(kSr)
                                      .withNumChannels(1)
                                      .withBitsPerSample(24);
                if (auto writer = wav.createWriterFor(fos, opts))
                    writer->writeFromAudioSampleBuffer(irBuf, 0, irBuf.getNumSamples());
            }
        }

        NAmpAudioProcessor procA;
        resetNeutralClean(procA);
        setParam(procA.getState(), NAmp::params::kCabOn, 1.0f);
        setParam(procA.getState(), NAmp::params::kCabA, 0.0f); // 4x12 V30 built-in cab
        setParam(procA.getState(), NAmp::params::kCabBlend, 0.0f);
        setParam(procA.getState(), NAmp::params::kCabALpf, 16000.0f);

        const auto builtInSig = runSine(procA, 9000.0, 0.15, 16);
        const double builtIn9kDb = 20.0 * std::log10(std::max(1.0e-7, toneMagAtFreq(builtInSig, 9000.0, kSr, static_cast<size_t>(6 * kBlock))));

        juce::String err;
        const bool loaded = procA.loadCustomIr(tmpWav, err, false);
        const auto customSig = runSine(procA, 9000.0, 0.15, 16);
        const double custom9kDb = 20.0 * std::log10(std::max(1.0e-7, toneMagAtFreq(customSig, 9000.0, kSr, static_cast<size_t>(6 * kBlock))));

        juce::MemoryBlock stateBlob;
        procA.getStateInformation(stateBlob);

        NAmpAudioProcessor procB;
        procB.prepareToPlay(kSr, kBlock);
        procB.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
        const bool persisted = procB.getDsp().isCustomIrActive(false)
                            && (procB.getDsp().getCustomIrPath(false) == tmpWav.getFullPathName());

        const auto restoredSig = runSine(procB, 9000.0, 0.15, 16);
        const double restored9kDb = 20.0 * std::log10(std::max(1.0e-7, toneMagAtFreq(restoredSig, 9000.0, kSr, static_cast<size_t>(6 * kBlock))));

        tmpWav.deleteFile();

        const bool ok = loaded && persisted
                     && (custom9kDb > builtIn9kDb + 8.0)
                     && (std::abs(restored9kDb - custom9kDb) < 0.5);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "loaded=" << (loaded ? "YES" : "NO")
           << ", persisted=" << (persisted ? "YES" : "NO")
           << ", 9kHz BuiltIn=" << builtIn9kDb << " dB -> Custom=" << custom9kDb
           << " dB -> Restored=" << restored9kDb << " dB";
        report(8, "Custom WAV IR Load & Persistence", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 9: Mono-In -> Stereo-Out Bus Handling & Oversized Block Chunking
    //--------------------------------------------------------------------------
    {
        NAmpAudioProcessor proc;
        juce::AudioProcessor::BusesLayout monoToStereo;
        monoToStereo.inputBuses.add(juce::AudioChannelSet::mono());
        monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool layoutSupported = proc.isBusesLayoutSupported(monoToStereo);
        const bool layoutSet = proc.setBusesLayout(monoToStereo);

        proc.prepareToPlay(kSr, 512);
        proc.setCurrentProgram(0);
        setParam(proc.getState(), NAmp::params::kRoomMix, 55.0f);

        // Process oversized 2048-sample blocks when prepared for 512!
        juce::AudioBuffer<float> bigBuf(2, 2048);
        juce::MidiBuffer midi;
        bool allFinite = true;
        double sumL = 0.0, sumR = 0.0, sumDiff = 0.0;
        int idx = 0;

        for (int b = 0; b < 8; ++b)
        {
            bigBuf.clear();
            for (int i = 0; i < 2048; ++i)
            {
                const float s = static_cast<float>(0.22 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * static_cast<double>(idx++) / kSr));
                bigBuf.setSample(0, i, s); // Only ch 0 has mono DI input!
            }
            proc.processBlock(bigBuf, midi);
            if (!isFiniteBuffer(bigBuf))
                allFinite = false;

            if (b >= 2)
            {
                for (int i = 0; i < 2048; ++i)
                {
                    const double l = bigBuf.getSample(0, i);
                    const double r = bigBuf.getSample(1, i);
                    sumL += l * l;
                    sumR += r * r;
                    sumDiff += (l - r) * (l - r);
                }
            }
        }

        const double rmsL = 20.0 * std::log10(std::max(1.0e-7, std::sqrt(sumL / (6.0 * 2048.0))));
        const double rmsR = 20.0 * std::log10(std::max(1.0e-7, std::sqrt(sumR / (6.0 * 2048.0))));
        const double diffDb = 20.0 * std::log10(std::max(1.0e-7, std::sqrt(sumDiff / (6.0 * 2048.0))));

        const bool ok = layoutSupported && layoutSet && allFinite
                     && (rmsL > -35.0) && (rmsR > -35.0)
                     && (diffDb > -50.0); // Stereo room creates true stereo width from mono DI

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "Mono->Stereo=" << (layoutSupported && layoutSet ? "OK" : "FAIL")
           << ", 2048>512 chunk=" << (allFinite ? "OK" : "FAIL")
           << ", L=" << rmsL << " dB, R=" << rmsR << " dB, StereoDiff=" << diffDb << " dB";
        report(9, "Mono->Stereo Bus & 2048-Sample Chunking", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 10: State Round-Trip + NaN/Inf OutputSafetyGuard + 4x OS CPU (< 6%)
    //--------------------------------------------------------------------------
    {
        NAmpAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.setCurrentProgram(7); // Djent Boosted Gate
        setParam(proc.getState(), NAmp::params::kGain, 7.65f);
        setParam(proc.getState(), NAmp::params::kCabBlend, 42.5f);
        setParam(proc.getState(), NAmp::params::kRoomMix, 33.0f);
        setParam(proc.getState(), NAmp::params::kCabBPhase, 1.0f);

        juce::MemoryBlock stateBlob;
        proc.getStateInformation(stateBlob);

        NAmpAudioProcessor restored;
        restored.prepareToPlay(kSr, kBlock);
        restored.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));

        const bool stateOk = (std::abs(nbundle::dsp::loadFloat(restored.getState(), NAmp::params::kGain, 0.0f) - 7.65f) < 0.05f)
                          && (std::abs(nbundle::dsp::loadFloat(restored.getState(), NAmp::params::kCabBlend, 0.0f) - 42.5f) < 0.5f)
                          && (std::abs(nbundle::dsp::loadFloat(restored.getState(), NAmp::params::kRoomMix, 0.0f) - 33.0f) < 0.5f)
                          && nbundle::dsp::loadBool(restored.getState(), NAmp::params::kCabBPhase, false);

        // NaN / Inf safety guard test
        juce::AudioBuffer<float> badBuf(2, kBlock);
        juce::MidiBuffer midi;
        badBuf.clear();
        badBuf.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
        badBuf.setSample(1, 20, std::numeric_limits<float>::infinity());
        badBuf.setSample(0, 30, -std::numeric_limits<float>::infinity());
        restored.processBlock(badBuf, midi);
        const bool nanFinite = isFiniteBuffer(badBuf);

        // Full-load 4x OS CPU benchmark (2.0 seconds of stereo 48 kHz = 188 blocks of 512)
        // Worst-case full rig: Gate + OD + Modern High-Gain 4x OS + Dual Cab 50% Blend + Stereo Room
        setParam(restored.getState(), NAmp::params::kOversampling, 1.0f);
        setParam(restored.getState(), NAmp::params::kOdOn, 1.0f);
        setParam(restored.getState(), NAmp::params::kAmpModel, 2.0f);
        setParam(restored.getState(), NAmp::params::kCabOn, 1.0f);
        setParam(restored.getState(), NAmp::params::kCabBlend, 50.0f);
        setParam(restored.getState(), NAmp::params::kRoomMix, 35.0f);

        juce::AudioBuffer<float> benchBuf(2, kBlock);
        for (int i = 0; i < kBlock; ++i)
        {
            const float s = static_cast<float>(0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 196.0 * static_cast<double>(i) / kSr));
            benchBuf.setSample(0, i, s);
            benchBuf.setSample(1, i, s * 0.95f);
        }

        // Warmup
        for (int w = 0; w < 8; ++w)
            restored.processBlock(benchBuf, midi);

        constexpr int benchBlocks = 188; // 2.0053 s @ 48 kHz
        const double audioDurationSec = static_cast<double>(benchBlocks * kBlock) / kSr;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < benchBlocks; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float s = static_cast<float>(0.20 * std::sin(0.025 * static_cast<double>(i + b)));
                benchBuf.setSample(0, i, s);
                benchBuf.setSample(1, i, s);
            }
            restored.processBlock(benchBuf, midi);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double cpuPct = 100.0 * elapsedSec / audioDurationSec;

        const bool ok = stateOk && nanFinite && (cpuPct < 6.0);

        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "State=" << (stateOk ? "OK" : "FAIL")
           << ", NaN/Inf=" << (nanFinite ? "SAFE" : "FAIL")
           << ", 4x OS Full-Rig CPU=" << cpuPct << "% (< 6.0%)";
        report(10, "State Round-Trip, NaN Guard & CPU", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 11: 4096-Tap Zero-Latency Hybrid Partitioned FFT IR & Dual-Cab Stereo Spread
    //--------------------------------------------------------------------------
    {
        NAmpAudioProcessor proc;
        resetNeutralClean(proc);
        auto& st = proc.getState();
        setParam(st, NAmp::params::kGain, 1.0f);
        setParam(st, NAmp::params::kMaster, 4.0f);
        setParam(st, NAmp::params::kCabOn, 1.0f);
        setParam(st, NAmp::params::kCabBlend, 0.0f);
        setParam(st, NAmp::params::kCabAHpf, 40.0f);
        setParam(st, NAmp::params::kCabALpf, 16000.0f);

        // Load a 3000-tap custom IR with primary pulse at tap 0 and late room reflection at tap 2400 (50 ms > old 1024-tap cap!)
        juce::AudioBuffer<float> longIr(1, 3000);
        longIr.clear();
        longIr.setSample(0, 0, 0.8f);
        longIr.setSample(0, 2400, 0.5f);
        const bool loaded = proc.getDsp().loadCustomIrBuffer(longIr, kSr, "LongRoom3000", {}, false);

        // Feed impulse after settling crossfade
        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        for (int b = 0; b < 6; ++b) { buf.clear(); proc.processBlock(buf, midi); }

        std::vector<float> resp;
        resp.reserve(kBlock * 10);
        for (int b = 0; b < 10; ++b)
        {
            buf.clear();
            if (b == 0)
            {
                buf.setSample(0, 0, 0.5f);
                buf.setSample(1, 0, 0.5f);
            }
            proc.processBlock(buf, midi);
            for (int i = 0; i < kBlock; ++i)
                resp.push_back(buf.getSample(0, i));
        }

        // Find primary peak and verify late echo appears ~2400 samples later!
        int peak0 = 0;
        float peak0Val = 0.0f;
        for (int i = 0; i < 600; ++i)
        {
            if (std::abs(resp[static_cast<size_t>(i)]) > peak0Val)
            {
                peak0Val = std::abs(resp[static_cast<size_t>(i)]);
                peak0 = i;
            }
        }
        float latePeakVal = 0.0f;
        int latePeakIdx = 0;
        for (int i = peak0 + 2380; i <= std::min<int>(static_cast<int>(resp.size()) - 1, peak0 + 2420); ++i)
        {
            if (std::abs(resp[static_cast<size_t>(i)]) > latePeakVal)
            {
                latePeakVal = std::abs(resp[static_cast<size_t>(i)]);
                latePeakIdx = i;
            }
        }

        // Test Dual-Cab Haas micro-delay & stereo spread (L != R on mono input)
        setParam(st, NAmp::params::kCabBlend, 50.0f);
        proc.getDsp().setCabBDelayMs(4.0f);
        proc.getDsp().setCabStereoSpread(80.0f);
        double stereoDiff = 0.0;
        for (int b = 0; b < 6; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float s = 0.25f * std::sin(0.06f * static_cast<float>(b * kBlock + i));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (b == 5)
            {
                for (int i = 0; i < kBlock; ++i)
                    stereoDiff += std::abs(buf.getSample(0, i) - buf.getSample(1, i));
            }
        }

        const bool echoOk = loaded && peak0Val > 1.0e-3f && latePeakVal > peak0Val * 0.35f && std::abs((latePeakIdx - peak0) - 2400) <= 4;
        const bool stereoOk = (stereoDiff > 1.0);
        const bool ok = echoOk && stereoOk;
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(3)
           << "LongIR(3000 taps): deltaTap=" << (latePeakIdx - peak0) << " (exp 2400), echoRatio="
           << (latePeakVal / std::max(1.0e-6f, peak0Val)) << ", stereoDiff=" << stereoDiff;
        report(11, "4096-Tap Hybrid FFT Cab IR & Stereo Spread", ok, ss.str());
    }

    //--------------------------------------------------------------------------
    // Gate 12: Native .nam (LSTM & WaveNet) Inference, Pre/Post Pedalboard & Chromatic Tuner
    //--------------------------------------------------------------------------
    {
        // 12a: Real .nam LSTM JSON capture
        const juce::String lstmJson = R"({
            "version": "0.5.2",
            "architecture": "LSTM",
            "sample_rate": 48000,
            "config": { "num_layers": 1, "hidden_size": 2, "input_size": 1 },
            "weights": [
                0.8, 0.1, 0.0,  0.5, 0.0, 0.1,
                0.2, 0.1, 0.0,  0.2, 0.0, 0.1,
                1.4, 0.2, -0.1, -1.2, 0.1, 0.2,
                0.9, 0.0, 0.1,  0.9, 0.1, 0.0,
                0.5, 0.5,  0.5, 0.5,  0.0, 0.0,  0.5, 0.5,
                0.85, -0.75, 0.0
            ]
        })";

        // 12b: Real .nam WaveNet dilated causal Conv1D JSON capture
        const juce::String wavenetJson = R"({
            "version": "0.5.2",
            "architecture": "WaveNet",
            "sample_rate": 48000,
            "config": {
                "head_scale": 1.0,
                "layers": [{
                    "input_size": 1, "condition_size": 1, "head_size": 1,
                    "channels": 2, "kernel_size": 2, "dilations": [1, 2],
                    "activation": "Tanh", "gated": false, "head_bias": false
                }]
            },
            "weights": [
                1.0, -0.8,
                0.5, 0.4, 0.1, -0.2,  -0.3, 0.6, 0.2, 0.3,   0.0, 0.0,   0.4, -0.3,   0.6, 0.1, -0.1, 0.5,   0.0, 0.0,
                0.4, 0.5, -0.1, 0.2,  0.2, -0.4, 0.3, 0.4,   0.0, 0.0,   0.3, 0.2,    0.5, -0.1, 0.1, 0.6,   0.0, 0.0,
                0.7, -0.5
            ]
        })";

        NAmpAudioProcessor proc;
        resetNeutralClean(proc);
        auto& st = proc.getState();
        setParam(st, NAmp::params::kCabOn, 0.0f);
        setParam(st, NAmp::params::kGain, 6.0f);
        setParam(st, NAmp::params::kMaster, 6.0f);

        juce::String errLstm, errWn;
        const bool lstmLoaded = proc.getDsp().loadNamJsonString("TestLSTM", lstmJson, errLstm);
        const auto lstmOut = runSine(proc, 110.0, 0.30, 8);
        double lstmRms = 0.0;
        for (float v : lstmOut) lstmRms += v * v;
        lstmRms = std::sqrt(lstmRms / std::max<size_t>(1, lstmOut.size()));

        const bool wnLoaded = proc.getDsp().loadNamJsonString("TestWaveNet", wavenetJson, errWn);
        const auto wnOut = runSine(proc, 110.0, 0.30, 8);
        double wnRms = 0.0;
        for (float v : wnOut) wnRms += v * v;
        wnRms = std::sqrt(wnRms / std::max<size_t>(1, wnOut.size()));

        // Verify all 6 built-in .nam neural amp profiles load & produce finite audio + XML state round-trip
        bool builtInNamOk = true;
        for (int bi = 0; bi < 6; ++bi)
        {
            juce::String bErr;
            if (!proc.loadBuiltInNamPreset(bi, bErr)) { builtInNamOk = false; break; }
            const auto bOut = runSine(proc, 110.0, 0.25, 4);
            double bRms = 0.0;
            for (float v : bOut)
            {
                if (!std::isfinite(v)) { builtInNamOk = false; break; }
                bRms += v * v;
            }
            if (std::sqrt(bRms / std::max<size_t>(1, bOut.size())) < 0.01) { builtInNamOk = false; break; }
        }
        if (builtInNamOk)
        {
            juce::MemoryBlock namState;
            proc.getStateInformation(namState);
            NAmpAudioProcessor procRestore;
            procRestore.prepareToPlay(kSr, kBlock);
            procRestore.setStateInformation(namState.getData(), static_cast<int>(namState.getSize()));
            builtInNamOk = procRestore.getDsp().isNamActive() && procRestore.getLoadedNamPath() == "builtin:5";
        }

        // Chromatic tuner on 110.0 Hz A2 DI input
        const auto tuner = proc.getDsp().getTunerReading();
        const bool tunerOk = tuner.locked && tuner.midiNote == 45 && std::abs(tuner.centsError) < 3.0f;

        // Pedalboard: Pre-Comp + Post Stereo Chorus + Post Stereo Delay
        proc.clearNamModel();
        setParam(st, NAmp::params::kCompOn, 1.0f);
        setParam(st, NAmp::params::kCompAmt, 70.0f);
        setParam(st, NAmp::params::kChorusOn, 1.0f);
        setParam(st, NAmp::params::kChorusMix, 60.0f);
        setParam(st, NAmp::params::kDelayOn, 1.0f);
        setParam(st, NAmp::params::kDelayMs, 60.0f);
        setParam(st, NAmp::params::kDelayFb, 50.0f);
        setParam(st, NAmp::params::kDelayMix, 50.0f);
        juce::AudioBuffer<float> pbBuf(2, kBlock);
        juce::MidiBuffer midi;
        float tailEnergy = 0.0f;
        for (int b = 0; b < 14; ++b)
        {
            pbBuf.clear();
            if (b < 2)
                for (int i = 0; i < kBlock; ++i)
                {
                    const float s = 0.3f * std::sin(0.05f * static_cast<float>(b * kBlock + i));
                    pbBuf.setSample(0, i, s); pbBuf.setSample(1, i, s);
                }
            proc.processBlock(pbBuf, midi);
            if (b >= 6)
                for (int i = 0; i < kBlock; ++i)
                    tailEnergy += std::abs(pbBuf.getSample(0, i)) + std::abs(pbBuf.getSample(1, i));
        }

        const bool ok = lstmLoaded && wnLoaded && builtInNamOk && lstmRms > 0.02 && wnRms > 0.02 && tunerOk && tailEnergy > 1.0f;
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(3)
           << "NAM(LSTM=" << lstmRms << ", WaveNet=" << wnRms << ", 6xBuiltIn=" << (builtInNamOk ? "OK" : "FAIL")
           << "), Tuner(A2=" << tuner.detectedHz << "Hz, err=" << tuner.centsError << "ct), PedalTail=" << tailEnergy;
        report(12, "Native .nam (LSTM/WaveNet), Pedalboard & Tuner", ok, ss.str());
    }

    std::cout << "\nSummary: " << passed << " / " << totalGates << " gates PASSED.\n";
    return (passed == totalGates) ? 0 : 1;
}

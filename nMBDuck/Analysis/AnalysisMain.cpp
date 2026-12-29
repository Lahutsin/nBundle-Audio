#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 512;

double rmsRange(const juce::AudioBuffer<float>& buf, int ch, int start, int count)
{
    double sum = 0.0;
    const float* p = buf.getReadPointer(ch);
    const int end = std::min(buf.getNumSamples(), start + count);
    const int n = std::max(1, end - start);
    for (int i = start; i < end; ++i)
        sum += static_cast<double>(p[i]) * static_cast<double>(p[i]);
    return std::sqrt(sum / static_cast<double>(n));
}

double goertzelAmp(const juce::AudioBuffer<float>& buf, int ch, int start, int count, double freqHz, double sr)
{
    const float* p = buf.getReadPointer(ch);
    const int end = std::min(buf.getNumSamples(), start + count);
    const int n = std::max(1, end - start);
    const double w = 2.0 * nbundle::dsp::kPi * freqHz / sr;
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double x = static_cast<double>(p[start + i]);
        const double ang = w * static_cast<double>(i);
        re += x * std::cos(ang);
        im -= x * std::sin(ang);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(n);
}

void fillSine(juce::AudioBuffer<float>& buf, double freqHz, double ampL, double ampR, double sr)
{
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const double v = std::sin(2.0 * nbundle::dsp::kPi * freqHz * static_cast<double>(i) / sr);
        buf.addSample(0, i, static_cast<float>(ampL * v));
        if (buf.getNumChannels() > 1)
            buf.addSample(1, i, static_cast<float>(ampR * v));
    }
}

juce::AudioBuffer<float> runDsp(NMBDuckAudioProcessor& proc,
                                const juce::AudioBuffer<float>& mainIn,
                                const juce::AudioBuffer<float>* scIn = nullptr,
                                const std::vector<std::pair<int, juce::MidiMessage>>* midiEvents = nullptr,
                                double bpm = 120.0,
                                bool usePpq = true,
                                int blockSize = kBlock)
{
    juce::AudioBuffer<float> out(mainIn.getNumChannels(), mainIn.getNumSamples());
    out.clear();
    const int total = mainIn.getNumSamples();
    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = std::min(blockSize, total - pos);
        juce::AudioBuffer<float> blk(mainIn.getNumChannels(), n);
        for (int ch = 0; ch < mainIn.getNumChannels(); ++ch)
            blk.copyFrom(ch, 0, mainIn, ch, pos, n);

        juce::AudioBuffer<float> scBlk;
        const juce::AudioBuffer<float>* scPtr = nullptr;
        if (scIn != nullptr)
        {
            scBlk.setSize(scIn->getNumChannels(), n);
            for (int ch = 0; ch < scIn->getNumChannels(); ++ch)
                scBlk.copyFrom(ch, 0, *scIn, ch, pos, n);
            scPtr = &scBlk;
        }

        juce::MidiBuffer midi;
        if (midiEvents != nullptr)
        {
            for (const auto& ev : *midiEvents)
                if (ev.first >= pos && ev.first < pos + n)
                    midi.addEvent(ev.second, ev.first - pos);
        }

        NMBDuck::TransportInfo tr;
        tr.isPlaying = usePpq;
        tr.hasPpq = usePpq;
        tr.bpm = bpm;
        tr.ppqPosition = (static_cast<double>(pos) / kSr) * (bpm / 60.0);

        proc.getDsp().process(blk, scPtr, midi, tr, mainIn.getNumChannels());
        for (int ch = 0; ch < mainIn.getNumChannels(); ++ch)
            out.copyFrom(ch, pos, blk, ch, 0, n);
    }
    return out;
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NMBDuckAudioProcessor proc;
    proc.prepareToPlay(kSr, kBlock);
    proc.setCurrentProgram(0); // EDM Sub + Mid Pump

    // Feed 1.2s of bass + mid + high audio so OLED waveform & GR meters come alive
    juce::AudioBuffer<float> buf(2, static_cast<int>(kSr * 1.2));
    buf.clear();
    fillSine(buf, 70.0,   0.40, 0.40, kSr);
    fillSine(buf, 850.0,  0.25, 0.25, kSr);
    fillSine(buf, 5500.0, 0.12, 0.12, kSr);
    (void)runDsp(proc, buf);

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NMBDuckAudioProcessorEditor*>(editor.get()))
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
        if (std::string(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(juce::String(argv[i + 1]));
    }

    juce::ScopedJuceInitialiser_GUI juceInit;
    int passed = 0;
    constexpr int kTotalGates = 12;

    auto report = [&](int num, const char* name, bool ok, const std::string& detail)
    {
        std::cout << "[Gate " << std::setw(2) << num << "] " << (ok ? "PASS" : "FAIL")
                  << " | " << name << " -> " << detail << "\n";
        if (ok) ++passed;
    };

    //--------------------------------------------------------------------------
    // Gate 1: Unity Neutral Passthrough (3-Band LR4 flat magnitude sum < 0.05 dB & 0 smp PDC)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.initPreset();

        const int len = 24000;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        fillSine(in, 60.0,   0.25, 0.25, kSr);
        fillSine(in, 1000.0, 0.25, 0.25, kSr);
        fillSine(in, 8000.0, 0.25, 0.25, kSr);

        auto out = runDsp(proc, in);
        const double e60 = std::abs(20.0 * std::log10(goertzelAmp(out, 0, 8000, 12000, 60.0, kSr) / 0.25));
        const double e1k = std::abs(20.0 * std::log10(goertzelAmp(out, 0, 8000, 12000, 1000.0, kSr) / 0.25));
        const double e8k = std::abs(20.0 * std::log10(goertzelAmp(out, 0, 8000, 12000, 8000.0, kSr) / 0.25));
        const double maxErr = std::max({ e60, e1k, e8k });
        const int pdc = proc.getDsp().getLatencySamples();

        const bool ok = (pdc == 0) && (maxErr < 0.05);
        std::ostringstream os;
        os << "pdc=" << pdc << " smp, maxFlatErr=" << std::fixed << std::setprecision(4) << maxErr
           << " dB (60Hz=" << e60 << ", 1k=" << e1k << ", 8k=" << e8k << ")";
        report(1, "3-Band LR4 Unity Flat Sum & Zero Latency", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 2: True 3-Band Independent Isolation (Low=60Hz, Mid=1kHz, High=8kHz)
    //--------------------------------------------------------------------------
    {
        auto testSoloBandDuck = [](int bandIdx, double& cut60, double& cut1k, double& cut8k)
        {
            NMBDuckAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            proc.initPreset();
            nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kXoverLowHz, 180.0f);
            nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kXoverHighHz, 2500.0f);
            nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kFadeMs, 0.0f);
            nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[static_cast<size_t>(bandIdx)], 100.0f);
            // Constant 0.0 curve so the selected band is fully ducked across the whole cycle
            proc.setBandCurve(bandIdx, NMBDuck::DuckCurve({ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } }));

            const int len = 24000;
            juce::AudioBuffer<float> in(2, len);
            in.clear();
            fillSine(in, 60.0,   0.25, 0.25, kSr);
            fillSine(in, 1000.0, 0.25, 0.25, kSr);
            fillSine(in, 8000.0, 0.25, 0.25, kSr);

            auto out = runDsp(proc, in);
            cut60 = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 60.0, kSr)));
            cut1k = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 1000.0, kSr)));
            cut8k = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 8000.0, kSr)));
        };

        double l60, l1k, l8k, m60, m1k, m8k, h60, h1k, h8k;
        testSoloBandDuck(0, l60, l1k, l8k);
        testSoloBandDuck(1, m60, m1k, m8k);
        testSoloBandDuck(2, h60, h1k, h8k);

        const bool lowOk  = (l60 > 20.0) && (std::abs(l1k) < 0.5) && (std::abs(l8k) < 0.5);
        const bool midOk  = (m1k > 20.0) && (std::abs(m60) < 0.5) && (std::abs(m8k) < 0.5);
        const bool highOk = (h8k > 20.0) && (std::abs(h60) < 0.5) && (std::abs(h1k) < 0.5);

        std::ostringstream os;
        os << std::fixed << std::setprecision(1)
           << "LowDuck(60=" << l60 << "dB, 1k=" << l1k << ", 8k=" << l8k << "), "
           << "MidDuck(1k=" << m1k << "dB), HighDuck(8k=" << h8k << "dB)";
        report(2, "True 3-Band Independent Ducking Isolation", lowOk && midOk && highOk, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 3: Independent Per-Band Breakpoint Curves (Low front-duck, High tail-duck)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.initPreset();
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kFadeMs, 0.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[2], 100.0f);
        // Low: ducked on first half [0..0.4], open on second half [0.6..1.0]
        proc.setBandCurve(0, NMBDuck::DuckCurve({ { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.0f, 0.0f }, { 0.45f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }));
        // High: open on first half [0..0.5], ducked on second half [0.6..0.95]
        proc.setBandCurve(2, NMBDuck::DuckCurve({ { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.0f }, { 0.55f, 0.0f, 0.0f }, { 0.95f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }));

        // 1/4 note at 120 BPM = 0.5s = 24000 samples
        const int len = 48000;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        fillSine(in, 60.0,   0.30, 0.30, kSr);
        fillSine(in, 8000.0, 0.30, 0.30, kSr);

        auto out = runDsp(proc, in, nullptr, nullptr, 120.0, true);
        // Cycle 2 starts at sample 24000 (0.5s):
        // First quarter (phase 0.1..0.3 -> smp 26400..31200): Low ducked, High open
        const double lowEarly  = goertzelAmp(out, 0, 26400, 4800, 60.0, kSr);
        const double highEarly = goertzelAmp(out, 0, 26400, 4800, 8000.0, kSr);
        // Late quarter (phase 0.65..0.85 -> smp 39600..44400): Low open, High ducked
        const double lowLate   = goertzelAmp(out, 0, 39600, 4800, 60.0, kSr);
        const double highLate  = goertzelAmp(out, 0, 39600, 4800, 8000.0, kSr);

        const bool ok = (lowEarly < 0.04 && lowLate > 0.24) && (highEarly > 0.24 && highLate < 0.04);
        std::ostringstream os;
        os << std::fixed << std::setprecision(3)
           << "Low(early=" << lowEarly << ", late=" << lowLate << "), High(early=" << highEarly << ", late=" << highLate << ")";
        report(3, "Independent Per-Band Breakpoint Curves", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 4: Independent Per-Band Polyrhythmic Rates (Low=1/4, Mid=1/8)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.initPreset();
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kFadeMs, 0.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[1], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandRateLink[0], 0.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandRateLink[1], 0.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandRate[0], 7.0f);  // 1/4 = 0.5s
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandRate[1], 10.0f); // 1/8 = 0.25s

        // Same curve on both: ducked on [0..0.35], open on [0.4..1.0]
        const NMBDuck::DuckCurve c({ { 0.0f, 0.0f, 0.0f }, { 0.35f, 0.0f, 0.0f }, { 0.40f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } });
        proc.setBandCurve(0, c);
        proc.setBandCurve(1, c);

        const int len = 48000;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        fillSine(in, 60.0,   0.30, 0.30, kSr);
        fillSine(in, 1000.0, 0.30, 0.30, kSr);
        auto out = runDsp(proc, in, nullptr, nullptr, 120.0, true);

        // At t=0.77s..0.82s (smp 37000..39400):
        // Low (1/4=0.5s) is at phase 0.54..0.64 -> OPEN!
        // Mid (1/8=0.25s) is at phase 0.08..0.28 -> DUCKED!
        const double lowAt077 = goertzelAmp(out, 0, 37000, 2400, 60.0, kSr);
        const double midAt077 = goertzelAmp(out, 0, 37000, 2400, 1000.0, kSr);

        const bool ok = (lowAt077 > 0.24) && (midAt077 < 0.04);
        std::ostringstream os;
        os << std::fixed << std::setprecision(3) << "t=0.77s: Low(1/4 open)=" << lowAt077 << ", Mid(1/8 ducked)=" << midAt077;
        report(4, "Polyrhythmic Per-Band Independent Rates", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 5: Per-Band Solo, Bypass & Makeup Gain
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.initPreset();
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandSolo[0], 1.0f);   // Solo LOW only
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandGainDb[0], 6.0f); // +6 dB LOW makeup

        const int len = 24000;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        fillSine(in, 60.0,   0.20, 0.20, kSr);
        fillSine(in, 1000.0, 0.20, 0.20, kSr);
        fillSine(in, 8000.0, 0.20, 0.20, kSr);
        auto out = runDsp(proc, in);

        const double g60Db = 20.0 * std::log10(goertzelAmp(out, 0, 8000, 12000, 60.0, kSr) / 0.20);
        const double cut1k = 20.0 * std::log10(0.20 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 1000.0, kSr)));
        const double cut8k = 20.0 * std::log10(0.20 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 8000.0, kSr)));

        // Verify Bypass disables ducking on Mid
        NMBDuckAudioProcessor procByp;
        procByp.prepareToPlay(kSr, kBlock);
        procByp.initPreset();
        nbundle::dsp::setParamPlain(procByp.getState(), NMBDuck::params::kBandDepth[1], 100.0f);
        nbundle::dsp::setParamPlain(procByp.getState(), NMBDuck::params::kBandBypass[1], 1.0f);
        procByp.setBandCurve(1, NMBDuck::DuckCurve({ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } }));
        auto outByp = runDsp(procByp, in);
        const double bypLoss1k = std::abs(20.0 * std::log10(goertzelAmp(outByp, 0, 8000, 12000, 1000.0, kSr) / 0.20));

        const bool ok = (std::abs(g60Db - 6.0) < 0.4) && (cut1k > 24.0) && (cut8k > 24.0) && (bypLoss1k < 0.2);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "SoloLow+6dB(60Hz=" << g60Db << "dB, 1kCut=" << cut1k << "dB, 8kCut=" << cut8k << "dB), BypMidLoss=" << bypLoss1k << "dB";
        report(5, "Per-Band Solo, Bypass & Makeup Gain", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 6: Per-Band M/S Channel Target (Low=MID only, High=SIDE only)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.initPreset();
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandChMode[0], 1.0f); // MID
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[2], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandChMode[2], 2.0f); // SIDE
        const NMBDuck::DuckCurve zeroC({ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } });
        proc.setBandCurve(0, zeroC);
        proc.setBandCurve(2, zeroC);

        const int len = 24000;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        // Low 60 Hz: Mid (L=+, R=+) + Side 75 Hz (L=+, R=-)
        fillSine(in, 60.0,   0.25,  0.25, kSr); // Mid
        fillSine(in, 75.0,   0.25, -0.25, kSr); // Side
        // High 7000 Hz Mid + 8500 Hz Side
        fillSine(in, 7000.0, 0.25,  0.25, kSr); // Mid
        fillSine(in, 8500.0, 0.25, -0.25, kSr); // Side

        auto out = runDsp(proc, in);
        const double lowMidCut   = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 60.0, kSr)));
        const double lowSideLoss = std::abs(20.0 * std::log10(goertzelAmp(out, 0, 8000, 12000, 75.0, kSr) / 0.25));
        const double hiMidLoss   = std::abs(20.0 * std::log10(goertzelAmp(out, 0, 8000, 12000, 7000.0, kSr) / 0.25));
        const double hiSideCut   = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 8500.0, kSr)));

        const bool ok = (lowMidCut > 20.0 && lowSideLoss < 0.5) && (hiSideCut > 20.0 && hiMidLoss < 0.5);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "LowMID(cut=" << lowMidCut << "dB, sideLoss=" << lowSideLoss << "dB), HighSIDE(cut=" << hiSideCut << "dB, midLoss=" << hiMidLoss << "dB)";
        report(6, "Per-Band M/S Channel Target", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 7: MIDI Trigger & Audio Sidechain Trigger + Lookahead PDC
    //--------------------------------------------------------------------------
    {
        // A) Audio Sidechain Trigger with 10 ms Lookahead PDC
        NMBDuckAudioProcessor procAud;
        procAud.prepareToPlay(kSr, kBlock);
        procAud.initPreset();
        nbundle::dsp::setParamPlain(procAud.getState(), NMBDuck::params::kTriggerMode, 2.0f); // AUDIO
        nbundle::dsp::setParamPlain(procAud.getState(), NMBDuck::params::kScThreshold, -18.0f);
        nbundle::dsp::setParamPlain(procAud.getState(), NMBDuck::params::kScLookaheadMs, 10.0f);
        nbundle::dsp::setParamPlain(procAud.getState(), NMBDuck::params::kFadeMs, 0.0f);
        nbundle::dsp::setParamPlain(procAud.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        procAud.setBandCurve(0, NMBDuck::DuckCurve({ { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.0f, 0.0f }, { 0.5f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }));

        const int len = 32000;
        juce::AudioBuffer<float> mainIn(2, len), scIn(2, len);
        mainIn.clear(); scIn.clear();
        fillSine(mainIn, 70.0, 0.35, 0.35, kSr);
        // Sidechain kick pulse at sample 10000
        for (int i = 10000; i < 11000; ++i)
        {
            const float k = static_cast<float>(0.8 * std::sin(2.0 * nbundle::dsp::kPi * 80.0 * (i - 10000) / kSr));
            scIn.setSample(0, i, k);
            scIn.setSample(1, i, k);
        }
        auto outAud = runDsp(procAud, mainIn, &scIn);
        const int pdc = procAud.getDsp().getLatencySamples();
        const double preRms  = rmsRange(outAud, 0, 4000, 4000);
        const double duckRms = rmsRange(outAud, 0, 12000, 4000);
        const double audCutDb = 20.0 * std::log10(preRms / std::max(1e-6, duckRms));

        // B) MIDI Trigger
        NMBDuckAudioProcessor procMidi;
        procMidi.prepareToPlay(kSr, kBlock);
        procMidi.initPreset();
        nbundle::dsp::setParamPlain(procMidi.getState(), NMBDuck::params::kTriggerMode, 1.0f); // MIDI
        nbundle::dsp::setParamPlain(procMidi.getState(), NMBDuck::params::kFadeMs, 0.0f);
        nbundle::dsp::setParamPlain(procMidi.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        procMidi.setBandCurve(0, NMBDuck::DuckCurve({ { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.0f, 0.0f }, { 0.5f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }));
        std::vector<std::pair<int, juce::MidiMessage>> evs { { 10000, juce::MidiMessage::noteOn(1, 60, 0.9f) } };
        auto outMidi = runDsp(procMidi, mainIn, nullptr, &evs);
        const double midiCutDb = 20.0 * std::log10(rmsRange(outMidi, 0, 4000, 4000) / std::max(1e-6, rmsRange(outMidi, 0, 12000, 4000)));

        const bool ok = (pdc == 480) && (audCutDb > 18.0) && (midiCutDb > 18.0);
        std::ostringstream os;
        os << "PDC=" << pdc << " smp (exp 480), AudioSC_cut=" << std::fixed << std::setprecision(1)
           << audCutDb << "dB, MIDI_cut=" << midiCutDb << "dB";
        report(7, "MIDI & Audio Sidechain Trigger + Lookahead PDC", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 8: 3-Band Dynamic Sidechain ENV FOLLOW (Trackspacer-Style Band-Selective Ducking)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.initPreset();
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kTriggerMode, 3.0f); // ENV FOLLOW
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kScThreshold, -24.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[1], 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NMBDuck::params::kBandDepth[2], 100.0f);

        const int len = 24000;
        juce::AudioBuffer<float> mainIn(2, len), scIn(2, len);
        mainIn.clear(); scIn.clear();
        fillSine(mainIn, 70.0,   0.25, 0.25, kSr);
        fillSine(mainIn, 1000.0, 0.25, 0.25, kSr);
        fillSine(mainIn, 8000.0, 0.25, 0.25, kSr);
        // Sidechain has ONLY 1000 Hz vocal-mid energy -> must duck ONLY Mid band!
        fillSine(scIn, 1000.0, 0.50, 0.50, kSr);

        auto out = runDsp(proc, mainIn, &scIn);
        const double cutLow  = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 70.0, kSr)));
        const double cutMid  = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 1000.0, kSr)));
        const double cutHigh = 20.0 * std::log10(0.25 / std::max(1e-6, goertzelAmp(out, 0, 8000, 12000, 8000.0, kSr)));

        const bool ok = (cutMid > 12.0) && (std::abs(cutLow) < 0.8) && (std::abs(cutHigh) < 0.8);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "SC=1kHz -> LowCut=" << cutLow << "dB, MidCut=" << cutMid << "dB, HighCut=" << cutHigh << "dB";
        report(8, "3-Band ENV FOLLOW (Trackspacer-Style Sidechain)", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 9: Delta Audition Exactness + Bass Mono Side Collapse
    //--------------------------------------------------------------------------
    {
        auto buildSig = []()
        {
            juce::AudioBuffer<float> b(2, 24000);
            b.clear();
            fillSine(b, 70.0,   0.30,  0.30, kSr);
            fillSine(b, 1000.0, 0.25,  0.25, kSr);
            return b;
        };
        auto in = buildSig();

        NMBDuckAudioProcessor pClean, pDelta, pRef;
        pClean.prepareToPlay(kSr, kBlock); pClean.initPreset();
        pDelta.prepareToPlay(kSr, kBlock); pDelta.initPreset();
        pRef.prepareToPlay(kSr, kBlock);   pRef.initPreset();

        nbundle::dsp::setParamPlain(pClean.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        nbundle::dsp::setParamPlain(pDelta.getState(), NMBDuck::params::kBandDepth[0], 100.0f);
        nbundle::dsp::setParamPlain(pDelta.getState(), NMBDuck::params::kDelta, 1.0f);

        auto outRef   = runDsp(pRef, in);
        auto outClean = runDsp(pClean, in);
        auto outDelta = runDsp(pDelta, in);

        double maxDeltaErr = 0.0;
        for (int i = 4096; i < in.getNumSamples(); ++i)
            maxDeltaErr = std::max(maxDeltaErr, std::abs(static_cast<double>(outDelta.getSample(0, i)) - static_cast<double>(outRef.getSample(0, i) - outClean.getSample(0, i))));

        // Bass Mono: 50 Hz pure Side (L=+, R=-) must collapse > 20 dB below 150 Hz
        NMBDuckAudioProcessor pBm;
        pBm.prepareToPlay(kSr, kBlock);
        pBm.initPreset();
        nbundle::dsp::setParamPlain(pBm.getState(), NMBDuck::params::kBassMono, 1.0f);
        nbundle::dsp::setParamPlain(pBm.getState(), NMBDuck::params::kBassMonoFreq, 150.0f);
        juce::AudioBuffer<float> bmIn(2, 24000);
        bmIn.clear();
        fillSine(bmIn, 50.0, 0.30, -0.30, kSr);
        auto bmOut = runDsp(pBm, bmIn);
        const double bmSideAtten = 20.0 * std::log10(0.30 / std::max(1e-6, goertzelAmp(bmOut, 0, 8000, 12000, 50.0, kSr)));

        const bool ok = (maxDeltaErr < 1.0e-3) && (bmSideAtten > 20.0);
        std::ostringstream os;
        os << "deltaMaxErr=" << std::scientific << maxDeltaErr
           << ", bassMono50HzSideCut=" << std::fixed << std::setprecision(1) << bmSideAtten << " dB";
        report(9, "Delta Audition Exactness & Bass Mono", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 10: Mono->Stereo Bus, Oversized 2048-smp Block & NaN/Inf SafetyGuard
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        juce::AudioProcessor::BusesLayout monoToStereo;
        monoToStereo.inputBuses.add(juce::AudioChannelSet::mono());
        monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool busOk = proc.isBusesLayoutSupported(monoToStereo);
        proc.prepareToPlay(kSr, 512);
        proc.setCurrentProgram(0);

        juce::AudioBuffer<float> big(2, 2048);
        big.clear();
        for (int i = 0; i < 2048; ++i)
            big.setSample(0, i, static_cast<float>(0.3 * std::sin(2.0 * nbundle::dsp::kPi * 440.0 * i / kSr)));
        juce::MidiBuffer midi;
        NMBDuck::TransportInfo tr;
        proc.getDsp().process(big, nullptr, midi, tr, 1);
        const double ch1Rms = rmsRange(big, 1, 512, 1024);

        // NaN / Inf guard via processBlock
        juce::AudioBuffer<float> poison(2, 512);
        poison.clear();
        poison.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
        poison.setSample(1, 20, std::numeric_limits<float>::infinity());
        poison.setSample(0, 30, 50.0f);
        proc.processBlock(poison, midi);
        bool allFinite = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                if (!std::isfinite(poison.getSample(ch, i)))
                    allFinite = false;

        const bool ok = busOk && (ch1Rms > 0.05) && allFinite;
        std::ostringstream os;
        os << "Mono->Stereo=" << (busOk ? "OK" : "FAIL") << ", ch1Rms=" << std::fixed << std::setprecision(3) << ch1Rms
           << ", NaN/InfGuard=" << (allFinite ? "OK" : "FAIL");
        report(10, "Mono->Stereo Bus, 2048-smp Block & SafetyGuard", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 11: Full State XML Round-Trip (APVTS + All 3 Band Curves)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor procA;
        procA.prepareToPlay(kSr, kBlock);
        nbundle::dsp::setParamPlain(procA.getState(), NMBDuck::params::kXoverLowHz, 240.0f);
        nbundle::dsp::setParamPlain(procA.getState(), NMBDuck::params::kXoverHighHz, 3800.0f);
        nbundle::dsp::setParamPlain(procA.getState(), NMBDuck::params::kBandDepth[2], 82.0f);
        const NMBDuck::DuckCurve customHigh({ { 0.0f, 0.2f, -0.3f }, { 0.35f, 0.9f, 0.4f }, { 1.0f, 1.0f, 0.0f } });
        procA.setBandCurve(2, customHigh);

        juce::MemoryBlock blob;
        procA.getStateInformation(blob);

        NMBDuckAudioProcessor procB;
        procB.prepareToPlay(kSr, kBlock);
        procB.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));

        const float rLo = nbundle::dsp::loadFloat(procB.getState(), NMBDuck::params::kXoverLowHz, 0.0f);
        const float rHi = nbundle::dsp::loadFloat(procB.getState(), NMBDuck::params::kXoverHighHz, 0.0f);
        const float rD2 = nbundle::dsp::loadFloat(procB.getState(), NMBDuck::params::kBandDepth[2], 0.0f);
        const auto rCurve = procB.getBandCurve(2);

        const bool ok = (std::abs(rLo - 240.0f) < 1.5f)
                     && (std::abs(rHi - 3800.0f) < 20.0f)
                     && (std::abs(rD2 - 82.0f) < 0.5f)
                     && (rCurve == customHigh);
        std::ostringstream os;
        os << "xover=(" << rLo << ", " << rHi << "), b2Depth=" << rD2 << "%, curveMatch=" << (rCurve == customHigh ? "YES" : "NO");
        report(11, "State XML Round-Trip (APVTS + 3-Band Curves)", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 12: CPU Headroom Benchmark (< 3.0% RT with all 3 bands + Bass Mono active)
    //--------------------------------------------------------------------------
    {
        NMBDuckAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        proc.setCurrentProgram(4); // Polyrhythm 1/4-1/8-1/16 (all 3 bands active + Bass Mono!)

        constexpr double kBenchSec = 5.0;
        const int benchSamples = static_cast<int>(kSr * kBenchSec);
        juce::AudioBuffer<float> blk(2, kBlock);
        blk.clear();
        fillSine(blk, 80.0,   0.3, 0.3, kSr);
        fillSine(blk, 1000.0, 0.2, 0.2, kSr);
        fillSine(blk, 6000.0, 0.1, 0.1, kSr);
        juce::MidiBuffer midi;
        NMBDuck::TransportInfo tr;
        tr.isPlaying = true; tr.hasPpq = true; tr.bpm = 128.0;

        const auto t0 = std::chrono::steady_clock::now();
        for (int pos = 0; pos < benchSamples; pos += kBlock)
        {
            juce::AudioBuffer<float> tmp = blk;
            tr.ppqPosition = (static_cast<double>(pos) / kSr) * (128.0 / 60.0);
            proc.getDsp().process(tmp, nullptr, midi, tr, 2);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double cpuPct = (elapsedSec / kBenchSec) * 100.0;

        const bool ok = (cpuPct < 3.0);
        std::ostringstream os;
        os << "CPU=" << std::fixed << std::setprecision(2) << cpuPct << "% RT (< 3.0%)";
        report(12, "Full 3-Band CPU Headroom", ok, os.str());
    }

    std::cout << "\n=== nMBDuck Verification Summary: " << passed << " / " << kTotalGates << " PASS ===\n";
    return (passed == kTotalGates) ? 0 : 1;
}

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NMBCompProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "NBundleDynamicsTest.h"

namespace
{
constexpr double kSr = 48000.0;
constexpr double kTwoPi = 6.28318530717958647692;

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
    const float* p = buf.getReadPointer(ch);
    for (int i = 0; i < n; ++i)
        sum += static_cast<double>(p[i]) * static_cast<double>(p[i]);
    return std::sqrt(sum / std::max(1, n));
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

double linToDb(double v)
{
    return 20.0 * std::log10(std::max(1.0e-12, v));
}

double measureSineGainDb(NMBCompAudioProcessor& proc, double freqHz, double amp = 0.25, int settleBlocks = 16, int measBlocks = 16)
{
    constexpr int blk = 512;
    juce::AudioBuffer<float> buf(2, blk);
    juce::MidiBuffer midi;
    double ph = 0.0;
    const double dph = kTwoPi * freqHz / kSr;

    // Measure over an exact integer number of cycles to eliminate phase-shift windowing bias
    const int minMeasSamples = measBlocks * blk;
    const int cycles = std::max(8, static_cast<int>(std::ceil(static_cast<double>(minMeasSamples) * freqHz / kSr)));
    const int exactMeasSamples = static_cast<int>(std::llround(static_cast<double>(cycles) * kSr / freqHz));
    const int totalMeasBlocks = (exactMeasSamples + blk - 1) / blk;

    double outSq = 0.0;
    int counted = 0;

    for (int b = 0; b < settleBlocks + totalMeasBlocks; ++b)
    {
        for (int i = 0; i < blk; ++i)
        {
            const float s = static_cast<float>(amp * std::sin(ph));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            ph += dph;
        }
        proc.processBlock(buf, midi);
        if (b >= settleBlocks)
        {
            for (int i = 0; i < blk && counted < exactMeasSamples; ++i, ++counted)
            {
                const double y = static_cast<double>(buf.getSample(0, i));
                outSq += y * y;
            }
        }
    }
    const double exactInRms = amp * 0.7071067811865475;
    const double outRms = std::sqrt(outSq / std::max(1, counted));
    return linToDb(outRms / std::max(1.0e-12, exactInRms));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NMBCompAudioProcessor proc;
    proc.prepareToPlay(kSr, 512);
    proc.setCurrentProgram(16); // Vari-Mu Glue

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0.0;

    for (int blk = 0; blk < 90; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = ph / kSr;
            // Rich full-spectrum musical test signal across all 4 bands
            const double sub   = 0.38 * std::sin(kTwoPi * 68.0 * t);
            const double lmf   = 0.24 * std::sin(kTwoPi * 340.0 * t) + 0.14 * std::sin(kTwoPi * 620.0 * t);
            const double hmf   = 0.18 * std::sin(kTwoPi * 1900.0 * t) + 0.12 * std::sin(kTwoPi * 3400.0 * t);
            const double high  = 0.07 * std::sin(kTwoPi * 7800.0 * t) + 0.05 * std::sin(kTwoPi * 12500.0 * t);
            const double sL = sub + lmf + hmf + high;
            const double sR = sub + lmf * 0.92 + hmf * 1.08 + high * 0.90;
            buf.setSample(0, i, static_cast<float>(sL * 0.62));
            buf.setSample(1, i, static_cast<float>(sR * 0.62));
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NMBCompAudioProcessorEditor*>(editor.get()))
    {
        e->selectBand(1);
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

std::string fmt(double v, int prec = 4)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}
} // namespace

int main(int argc, char* argv[])
{
    if (argc == 3 && std::string(argv[1]) == "--render-legacy")
    {
        juce::ScopedJuceInitialiser_GUI init;
        return nbundle::test::renderLegacy<NMBCompAudioProcessor>(argv[2], 0, 16);
    }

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
            std::cout << " -- " << detail;
        std::cout << "\n";
        if (!pass)
            ++failures;
    };

    //--------------------------------------------------------------------------
    // Gate 1: Neutral 4-band LR4 unity sum flatness (< 0.05 dB across 40 Hz..16 kHz)
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        proc.initPreset(); // Init Clean (ratio 1:1, upAmount 0, ott 0, makeup 0, MIN phase)
        proc.prepareToPlay(kSr, 512);

        const std::array<double, 12> freqs {
            40.0, 80.0, 140.0, 260.0, 500.0, 1000.0, 1800.0, 3200.0, 5500.0, 8500.0, 12000.0, 16000.0
        };
        double maxErrDb = 0.0;
        for (double f : freqs)
        {
            proc.prepareToPlay(kSr, 512);
            const double gDb = measureSineGainDb(proc, f, 0.25, 16, 8);
            maxErrDb = std::max(maxErrDb, std::abs(gDb));
        }
        const int lat = proc.getLatencySamples();
        const bool ok = (maxErrDb < 0.05) && (lat == 0);
        gate("Gate 1: Neutral 4-Band LR4 Unity Sum Flatness", ok,
             "maxErr=" + fmt(maxErrDb, 5) + " dB (< 0.05 dB), latency=" + std::to_string(lat) + " smp");
    }

    //--------------------------------------------------------------------------
    // Gate 2: Linear-Phase 4-band unity sum & exact PDC latency reporting
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        proc.initPreset();
        setParam(proc.getState(), NMBComp::params::kPhaseMode, static_cast<float>(NMBComp::params::kLinPhase));
        proc.prepareToPlay(kSr, 512);

        const int reportedLat = proc.getLatencySamples();
        const int expectedLat = NMBComp::Processor::kLinearPhaseLatency; // 512

        const std::array<double, 10> freqs {
            40.0, 100.0, 140.0, 500.0, 1000.0, 2500.0, 5500.0, 9000.0, 12000.0, 16000.0
        };
        double maxErrDb = 0.0;
        for (double f : freqs)
        {
            proc.prepareToPlay(kSr, 512);
            const double gDb = measureSineGainDb(proc, f, 0.25, 16, 8);
            maxErrDb = std::max(maxErrDb, std::abs(gDb));
        }

        // Verify exact impulse delay equals reportedLat (512 samples)
        proc.prepareToPlay(kSr, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int blk = 0; blk < 4; ++blk)
        {
            buf.clear();
            if (blk == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            proc.processBlock(buf, midi);
            for (int i = 0; i < 512; ++i)
            {
                const float v = std::abs(buf.getSample(0, i));
                if (v > peakVal)
                {
                    peakVal = v;
                    peakIdx = blk * 512 + i;
                }
            }
        }

        const bool ok = (maxErrDb < 0.05) && (reportedLat == expectedLat) && (peakIdx == expectedLat);
        gate("Gate 2: Linear-Phase 4-Band Unity Sum & Exact PDC", ok,
             "maxErr=" + fmt(maxErrDb, 5) + " dB, reportedPDC=" + std::to_string(reportedLat)
             + " smp, impulsePeakAt=" + std::to_string(peakIdx) + " smp");
    }

    //--------------------------------------------------------------------------
    // Gate 3: Per-band frequency isolation
    // (compressing LOW only doesn't affect 4 kHz; compressing HIGH only doesn't affect 80 Hz)
    //--------------------------------------------------------------------------
    {
        // Case A: Heavy compression on LOW only (< 140 Hz)
        NMBCompAudioProcessor procA;
        procA.initPreset();
        auto& stA = procA.getState();
        setParam(stA, NMBComp::params::kBandIds[0].thresh, -30.0f);
        setParam(stA, NMBComp::params::kBandIds[0].ratio, 12.0f);
        setParam(stA, NMBComp::params::kBandIds[0].knee, 0.0f);
        setParam(stA, NMBComp::params::kBandIds[0].range, 36.0f);
        setParam(stA, NMBComp::params::kBandIds[0].attack, 1.0f);
        setParam(stA, NMBComp::params::kBandIds[0].release, 40.0f);

        procA.prepareToPlay(kSr, 512);
        const double lowComp80Hz = measureSineGainDb(procA, 80.0, 0.5, 24, 10);
        procA.prepareToPlay(kSr, 512);
        const double lowComp4kHz = measureSineGainDb(procA, 4000.0, 0.5, 24, 10);

        // Case B: Heavy compression on HIGH only (> 5500 Hz)
        NMBCompAudioProcessor procB;
        procB.initPreset();
        auto& stB = procB.getState();
        setParam(stB, NMBComp::params::kBandIds[3].thresh, -30.0f);
        setParam(stB, NMBComp::params::kBandIds[3].ratio, 12.0f);
        setParam(stB, NMBComp::params::kBandIds[3].knee, 0.0f);
        setParam(stB, NMBComp::params::kBandIds[3].range, 36.0f);
        setParam(stB, NMBComp::params::kBandIds[3].attack, 1.0f);
        setParam(stB, NMBComp::params::kBandIds[3].release, 40.0f);

        procB.prepareToPlay(kSr, 512);
        const double highComp10kHz = measureSineGainDb(procB, 10000.0, 0.5, 24, 10);
        procB.prepareToPlay(kSr, 512);
        const double highComp80Hz = measureSineGainDb(procB, 80.0, 0.5, 24, 10);

        const bool ok = (lowComp80Hz < -12.0) && (std::abs(lowComp4kHz) < 0.05)
                     && (highComp10kHz < -12.0) && (std::abs(highComp80Hz) < 0.05);
        gate("Gate 3: Per-Band Frequency Isolation", ok,
             "LOW@80Hz=" + fmt(lowComp80Hz, 2) + "dB, LOW@4kHz=" + fmt(lowComp4kHz, 4)
             + "dB | HIGH@10kHz=" + fmt(highComp10kHz, 2) + "dB, HIGH@80Hz=" + fmt(highComp80Hz, 4) + "dB");
    }

    //--------------------------------------------------------------------------
    // Gate 4: Downward compression ratio & threshold accuracy + GR metering
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        proc.initPreset();
        auto& st = proc.getState();
        // Configure Band 2 (LMF: 80..3500 Hz, centered at 530 Hz so crossover skirt bleed < 0.01 dB)
        setParam(st, NMBComp::params::kXover1, 80.0f);
        setParam(st, NMBComp::params::kXover2, 3500.0f);
        setParam(st, NMBComp::params::kXover3, 9000.0f);
        setParam(st, NMBComp::params::kBandIds[1].thresh, -20.0f);
        setParam(st, NMBComp::params::kBandIds[1].ratio, 4.0f);
        setParam(st, NMBComp::params::kBandIds[1].knee, 0.0f);
        setParam(st, NMBComp::params::kBandIds[1].range, 36.0f);
        setParam(st, NMBComp::params::kBandIds[1].attack, 1.0f);
        setParam(st, NMBComp::params::kBandIds[1].release, 50.0f);
        proc.prepareToPlay(kSr, 512);

        // Input peak = -8.0 dBFS (12 dB above -20 dB threshold) -> expected GR = 12 * (1 - 1/4) = 9.0 dB
        const double ampLoud = std::pow(10.0, -8.0 / 20.0);
        const double gainLoudDb = measureSineGainDb(proc, 530.0, ampLoud, 32, 16);
        const auto snapLoud = proc.getDsp().getMeterSnapshot();

        // Input peak = -26.0 dBFS (6 dB below -20 dB threshold) -> expected GR = 0.0 dB
        proc.prepareToPlay(kSr, 512);
        const double ampQuiet = std::pow(10.0, -26.0 / 20.0);
        const double gainQuietDb = measureSineGainDb(proc, 530.0, ampQuiet, 32, 16);

        const double grErr = std::abs(gainLoudDb - (-9.0));
        const double meterErr = std::abs(static_cast<double>(snapLoud.bandDynGainDb[1]) - (-9.0));
        const bool ok = (grErr < 0.35) && (meterErr < 0.35) && (std::abs(gainQuietDb) < 0.05) && (snapLoud.maxGrDb > 8.5f);
        gate("Gate 4: Downward Compression Ratio & Threshold + GR Metering", ok,
             "aboveGain=" + fmt(gainLoudDb, 2) + "dB (exp -9.00), meterB2=" + fmt(snapLoud.bandDynGainDb[1], 2)
             + "dB, belowGain=" + fmt(gainQuietDb, 4) + "dB");
    }

    //--------------------------------------------------------------------------
    // Gate 5: Upward compression / OTT quiet-signal lift + loud-signal tame
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        proc.initPreset();
        auto& st = proc.getState();
        // Engage OTT 100% macro on top of Init Clean!
        setParam(st, NMBComp::params::kOtt, 100.0f);
        proc.prepareToPlay(kSr, 512);

        // Quiet signal (-42 dBFS @ 450 Hz) should be lifted significantly by upward compression
        const double ampQuiet = std::pow(10.0, -42.0 / 20.0);
        const double quietGainDb = measureSineGainDb(proc, 450.0, ampQuiet, 40, 12);

        // Loud signal (-4 dBFS @ 450 Hz) should be tamed significantly by downward compression
        proc.prepareToPlay(kSr, 512);
        const double ampLoud = std::pow(10.0, -4.0 / 20.0);
        const double loudGainDb = measureSineGainDb(proc, 450.0, ampLoud, 40, 12);

        // Digital silence should remain silent (noise-floor gate prevents boost of silence)
        proc.prepareToPlay(kSr, 512);
        juce::AudioBuffer<float> sil(2, 512);
        juce::MidiBuffer midi;
        for (int b = 0; b < 20; ++b)
        {
            sil.clear();
            proc.processBlock(sil, midi);
        }
        const double silRms = bufferRms(sil);

        const bool ok = (quietGainDb > 8.0) && (loudGainDb < -8.0) && (silRms < 1.0e-7);
        gate("Gate 5: Upward Compression / OTT Lift & Loud Tame", ok,
             "quiet(-42dB) gain=" + fmt(quietGainDb, 2) + "dB, loud(-4dB) gain=" + fmt(loudGainDb, 2)
             + "dB, silenceRms=" + fmt(silRms, 8));
    }

    //--------------------------------------------------------------------------
    // Gate 6: Lookahead PDC alignment & DELTA null (< -80 dB at neutral)
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        proc.initPreset();
        auto& st = proc.getState();
        setParam(st, NMBComp::params::kLookahead, 5.0f); // 5.0 ms @ 48 kHz = 240 smp
        setParam(st, NMBComp::params::kDelta, 1.0f);
        proc.prepareToPlay(kSr, 512);

        const int reportedLat = proc.getLatencySamples();
        const int expectedLat = 240;

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double residualRms = 0.0;
        for (int blk = 0; blk < 24; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = ph / kSr;
                const float s = static_cast<float>(0.35 * std::sin(kTwoPi * 90.0 * t)
                                                 + 0.30 * std::sin(kTwoPi * 600.0 * t)
                                                 + 0.25 * std::sin(kTwoPi * 2800.0 * t)
                                                 + 0.15 * std::sin(kTwoPi * 9000.0 * t));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s * 0.8f);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 12)
                residualRms = std::max(residualRms, bufferRms(buf));
        }

        // Also test DELTA null in Linear-Phase + Lookahead mode
        setParam(st, NMBComp::params::kPhaseMode, static_cast<float>(NMBComp::params::kLinPhase));
        proc.prepareToPlay(kSr, 512);
        const int linLookLat = proc.getLatencySamples();
        double linResidualRms = 0.0;
        for (int blk = 0; blk < 24; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = ph / kSr;
                const float s = static_cast<float>(0.35 * std::sin(kTwoPi * 110.0 * t)
                                                 + 0.25 * std::sin(kTwoPi * 2400.0 * t)
                                                 + 0.20 * std::sin(kTwoPi * 8000.0 * t));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 12)
                linResidualRms = std::max(linResidualRms, bufferRms(buf));
        }

        const double minNullDb = linToDb(residualRms);
        const double linNullDb = linToDb(linResidualRms);
        const bool ok = (reportedLat == expectedLat)
                     && (linLookLat == expectedLat + NMBComp::Processor::kLinearPhaseLatency)
                     && (minNullDb < -80.0) && (linNullDb < -80.0);
        gate("Gate 6: Lookahead PDC Alignment & DELTA Null", ok,
             "minPDC=" + std::to_string(reportedLat) + "smp, minNull=" + fmt(minNullDb, 1)
             + "dB | linPDC=" + std::to_string(linLookLat) + "smp, linNull=" + fmt(linNullDb, 1) + "dB");
    }

    //--------------------------------------------------------------------------
    // Gate 7: M/S per-band independence (compressing SIDE in HIGH band leaves MID untouched)
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        proc.initPreset();
        auto& st = proc.getState();
        // Band 4 (HIGH > 5500 Hz) set to SIDE mode with heavy compression
        setParam(st, NMBComp::params::kBandIds[3].mode, static_cast<float>(NMBComp::params::kSide));
        setParam(st, NMBComp::params::kBandIds[3].thresh, -32.0f);
        setParam(st, NMBComp::params::kBandIds[3].ratio, 12.0f);
        setParam(st, NMBComp::params::kBandIds[3].knee, 0.0f);
        setParam(st, NMBComp::params::kBandIds[3].range, 36.0f);
        setParam(st, NMBComp::params::kBandIds[3].attack, 0.5f);
        setParam(st, NMBComp::params::kBandIds[3].release, 40.0f);
        proc.prepareToPlay(kSr, 512);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double midInSq = 0.0, midOutSq = 0.0;
        double sideInSq = 0.0, sideOutSq = 0.0;
        int nMeas = 0;

        for (int blk = 0; blk < 36; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = ph / kSr;
                // Distinct HIGH-band Mid (9 kHz) and Side (11 kHz) tones
                const double midSig  = 0.35 * std::sin(kTwoPi * 9000.0 * t);
                const double sideSig = 0.35 * std::sin(kTwoPi * 11000.0 * t);
                buf.setSample(0, i, static_cast<float>(midSig + sideSig));
                buf.setSample(1, i, static_cast<float>(midSig - sideSig));
                if (blk >= 24)
                {
                    midInSq += midSig * midSig;
                    sideInSq += sideSig * sideSig;
                }
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
            if (blk >= 24)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double outL = buf.getSample(0, i);
                    const double outR = buf.getSample(1, i);
                    const double outM = 0.5 * (outL + outR);
                    const double outS = 0.5 * (outL - outR);
                    midOutSq += outM * outM;
                    sideOutSq += outS * outS;
                }
                nMeas += 512;
            }
        }

        const double midChangeDb = linToDb(std::sqrt(midOutSq / nMeas) / std::sqrt(midInSq / nMeas));
        const double sideChangeDb = linToDb(std::sqrt(sideOutSq / nMeas) / std::sqrt(sideInSq / nMeas));
        const bool ok = (std::abs(midChangeDb) < 0.05) && (sideChangeDb < -12.0);
        gate("Gate 7: M/S Per-Band Independence (HIGH SIDE only)", ok,
             "MID change=" + fmt(midChangeDb, 4) + "dB (< 0.05), SIDE change=" + fmt(sideChangeDb, 2) + "dB (< -12)");
    }

    //--------------------------------------------------------------------------
    // Gate 8: External Sidechain ducking in selected band
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        auto layout = proc.getBusesLayout();
        layout.inputBuses.getReference(1) = juce::AudioChannelSet::stereo();
        const bool layoutOk = proc.setBusesLayout(layout);

        proc.initPreset();
        auto& st = proc.getState();
        setParam(st, NMBComp::params::kExtSc, 1.0f);
        // Band 0 (LOW < 140 Hz) compresses strongly when SC has loud 80 Hz kick
        setParam(st, NMBComp::params::kBandIds[0].thresh, -30.0f);
        setParam(st, NMBComp::params::kBandIds[0].ratio, 10.0f);
        setParam(st, NMBComp::params::kBandIds[0].knee, 0.0f);
        setParam(st, NMBComp::params::kBandIds[0].range, 36.0f);
        setParam(st, NMBComp::params::kBandIds[0].attack, 1.0f);
        setParam(st, NMBComp::params::kBandIds[0].release, 40.0f);
        proc.prepareToPlay(kSr, 512);

        juce::AudioBuffer<float> buf(4, 512); // ch 0..1 main, ch 2..3 sidechain
        juce::MidiBuffer midi;
        double ph = 0.0;

        auto runScTest = [&](double scAmp)
        {
            double outLowSq = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = ph / kSr;
                    // Quiet main bass tone (-36 dBFS, well below -30 dB threshold on its own)
                    const float mainSig = static_cast<float>(0.015 * std::sin(kTwoPi * 75.0 * t));
                    const float scSig   = static_cast<float>(scAmp * std::sin(kTwoPi * 75.0 * t));
                    buf.setSample(0, i, mainSig);
                    buf.setSample(1, i, mainSig);
                    buf.setSample(2, i, scSig);
                    buf.setSample(3, i, scSig);
                    ph += 1.0;
                }
                proc.processBlock(buf, midi);
                if (blk >= 20)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const double y = buf.getSample(0, i);
                        outLowSq += y * y;
                    }
                    cnt += 512;
                }
            }
            return std::sqrt(outLowSq / std::max(1, cnt));
        };

        const double rmsSilentSc = runScTest(0.0);
        const double rmsLoudSc   = runScTest(0.6);
        const double duckDb = linToDb(rmsLoudSc / std::max(1.0e-12, rmsSilentSc));
        const bool ok = layoutOk && (duckDb < -12.0);
        gate("Gate 8: External Sidechain Band Ducking", ok,
             "busLayout=" + std::string(layoutOk ? "OK" : "FAIL") + ", ducking=" + fmt(duckDb, 2) + "dB (< -12 dB)");
    }

    //--------------------------------------------------------------------------
    // Gate 9: Mono-in -> Stereo-out bus handling & oversized block chunking (2048 > 512)
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc;
        juce::AudioProcessor::BusesLayout monoToStereo;
        monoToStereo.inputBuses.add(juce::AudioChannelSet::mono());
        monoToStereo.inputBuses.add(juce::AudioChannelSet::disabled());
        monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool supported = proc.isBusesLayoutSupported(monoToStereo);
        const bool applied = supported && proc.setBusesLayout(monoToStereo);

        proc.setCurrentProgram(0); // Mastering Glue
        proc.prepareToPlay(kSr, 512);

        // Pass an oversized 2048-sample buffer (4x prepared block size)
        juce::AudioBuffer<float> bigBuf(2, 2048);
        juce::MidiBuffer midi;
        for (int i = 0; i < 2048; ++i)
        {
            const float s = static_cast<float>(0.35 * std::sin(kTwoPi * 220.0 * static_cast<double>(i) / kSr));
            bigBuf.setSample(0, i, s);
            bigBuf.setSample(1, i, 0.0f);
        }
        proc.processBlock(bigBuf, midi);

        const bool finite = checkFinite(bigBuf);
        const double rmsL = channelRms(bigBuf, 0);
        const double rmsR = channelRms(bigBuf, 1);
        double maxLrDiff = 0.0;
        for (int i = 0; i < 2048; ++i)
            maxLrDiff = std::max(maxLrDiff, static_cast<double>(std::abs(bigBuf.getSample(0, i) - bigBuf.getSample(1, i))));

        const bool ok = applied && finite && (rmsL > 0.05) && (rmsR > 0.05) && (maxLrDiff < 1.0e-6);
        gate("Gate 9: Mono-in->Stereo-out & Oversized Block Chunking (2048 > 512)", ok,
             "applied=" + std::string(applied ? "OK" : "FAIL") + ", rmsL=" + fmt(rmsL, 4)
             + ", rmsR=" + fmt(rmsR, 4) + ", maxLRDiff=" + fmt(maxLrDiff, 7));
    }

    //--------------------------------------------------------------------------
    // Gate 10: State round-trip + NaN/Inf OutputSafetyGuard + CPU headroom (< 5% RT)
    //--------------------------------------------------------------------------
    {
        NMBCompAudioProcessor proc1;
        proc1.setCurrentProgram(3); // OTT Aggressive 100%
        setParam(proc1.getState(), NMBComp::params::kXover1, 185.0f);
        setParam(proc1.getState(), NMBComp::params::kXover2, 1350.0f);
        setParam(proc1.getState(), NMBComp::params::kXover3, 6800.0f);
        setParam(proc1.getState(), NMBComp::params::kLookahead, 3.5f);
        setParam(proc1.getState(), NMBComp::params::kBandIds[2].mode, static_cast<float>(NMBComp::params::kSide));
        setParam(proc1.getState(), NMBComp::params::kBandIds[2].makeup, 4.5f);

        juce::MemoryBlock stateBlob;
        proc1.getStateInformation(stateBlob);

        NMBCompAudioProcessor proc2;
        proc2.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));

        auto& st2 = proc2.getState();
        const bool stateOk = (std::abs(nbundle::dsp::loadFloat(st2, NMBComp::params::kXover1) - 185.0f) < 0.5f)
                          && (std::abs(nbundle::dsp::loadFloat(st2, NMBComp::params::kXover2) - 1350.0f) < 0.5f)
                          && (std::abs(nbundle::dsp::loadFloat(st2, NMBComp::params::kXover3) - 6800.0f) < 0.5f)
                          && (std::abs(nbundle::dsp::loadFloat(st2, NMBComp::params::kLookahead) - 3.5f) < 0.1f)
                          && (nbundle::dsp::loadInt(st2, NMBComp::params::kBandIds[2].mode) == NMBComp::params::kSide)
                          && (std::abs(nbundle::dsp::loadFloat(st2, NMBComp::params::kBandIds[2].makeup) - 4.5f) < 0.1f);

        // NaN / Inf / Panic safety guard test
        proc2.prepareToPlay(kSr, 512);
        juce::AudioBuffer<float> badBuf(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i)
        {
            badBuf.setSample(0, i, 0.2f * std::sin(0.05f * static_cast<float>(i)));
            badBuf.setSample(1, i, 0.2f * std::cos(0.05f * static_cast<float>(i)));
        }
        badBuf.setSample(0, 64, std::numeric_limits<float>::quiet_NaN());
        badBuf.setSample(1, 128, std::numeric_limits<float>::infinity());
        badBuf.setSample(0, 256, 1.0e5f);
        proc2.processBlock(badBuf, midi);
        const bool safeOk = checkFinite(badBuf);

        // Real-time CPU benchmark (5 seconds of stereo 48 kHz audio in 512-sample blocks)
        NMBCompAudioProcessor cpuProc;
        cpuProc.setCurrentProgram(2); // OTT Punch 50% (MIN-phase active all 4 bands + lookahead)
        cpuProc.prepareToPlay(kSr, 512);
        juce::AudioBuffer<float> benchBuf(2, 512);
        for (int i = 0; i < 512; ++i)
        {
            const float s = static_cast<float>(0.3 * std::sin(kTwoPi * 120.0 * i / kSr)
                                             + 0.2 * std::sin(kTwoPi * 1400.0 * i / kSr)
                                             + 0.15 * std::sin(kTwoPi * 7200.0 * i / kSr));
            benchBuf.setSample(0, i, s);
            benchBuf.setSample(1, i, s * 0.95f);
        }

        constexpr int kBenchBlocks = 469; // ~5.0 seconds @ 48 kHz
        const double audioSec = static_cast<double>(kBenchBlocks * 512) / kSr;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < kBenchBlocks; ++b)
            cpuProc.processBlock(benchBuf, midi);
        const auto t1 = std::chrono::steady_clock::now();
        const double minCpuPct = 100.0 * std::chrono::duration<double>(t1 - t0).count() / audioSec;

        // Also measure Linear-Phase CPU
        setParam(cpuProc.getState(), NMBComp::params::kPhaseMode, static_cast<float>(NMBComp::params::kLinPhase));
        cpuProc.prepareToPlay(kSr, 512);
        const auto t2 = std::chrono::steady_clock::now();
        for (int b = 0; b < kBenchBlocks; ++b)
            cpuProc.processBlock(benchBuf, midi);
        const auto t3 = std::chrono::steady_clock::now();
        const double linCpuPct = 100.0 * std::chrono::duration<double>(t3 - t2).count() / audioSec;

        const bool ok = stateOk && safeOk && (minCpuPct < 5.0) && (linCpuPct < 5.0);
        gate("Gate 10: State Round-Trip + SafetyGuard + CPU Headroom", ok,
             "state=" + std::string(stateOk ? "OK" : "FAIL")
             + ", safety=" + std::string(safeOk ? "OK" : "FAIL")
             + ", MIN_CPU=" + fmt(minCpuPct, 2) + "%, LIN_CPU=" + fmt(linCpuPct, 2) + "% (< 5%)");
    }

    const bool tubeOk = nbundle::test::testTube<NMBCompAudioProcessor>(
        NMBComp::params::kTube[1], nbundle::tube::variMu,
        [](NMBCompAudioProcessor& p)
        {
            p.initPreset();
            nbundle::dsp::setParamPlain(p.getState(), NMBComp::params::kBandIds[1].thresh, -28);
            nbundle::dsp::setParamPlain(p.getState(), NMBComp::params::kBandIds[1].ratio, 4);
        },
        [](NMBCompAudioProcessor& p) { return p.getDsp().getMeterSnapshot().maxGrDb; });
    gate("Gate 11: Tube transfer, dynamics, state and automation", tubeOk);

    {
        NMBCompAudioProcessor p;
        p.initPreset();
        auto& state = p.getState();
        const auto& band = NMBComp::params::kBandIds[1];
        const auto& valve = NMBComp::params::kTube[1];
        setParam(state, valve.mode, nbundle::tube::line);
        setParam(state, valve.drive, 85);
        setParam(state, band.mode, NMBComp::params::kSide);
        const auto mid = nbundle::test::measure(p);
        const auto side = nbundle::test::measure(p, 500, true);
        setParam(state, band.bypass, 1);
        const auto bypass = nbundle::test::measure(p, 500, true);
        setParam(state, band.bypass, 0);
        const auto sub = nbundle::test::measure(p, 40, true);
        const bool ok = std::abs(mid.amplitude[0] - 0.4) < 1.e-5 && side.harmonicDb(3) > -55
                     && std::abs(bypass.amplitude[0] - 0.4) < 1.e-5 && bypass.harmonicDb(3) < -100
                     && std::abs(sub.amplitude[0] - 0.4) < 0.001;
        gate("Gate 12: LMF tube Side routing, bypass and sub retention", ok,
             "Mid=" + fmt(mid.amplitude[0], 6) + ", Side H3=" + fmt(side.harmonicDb(3), 2)
             + " dBr, bypass H3=" + fmt(bypass.harmonicDb(3), 2) + " dBr, 40Hz=" + fmt(sub.amplitude[0], 6));

        auto old = state.copyState();
        for (const auto& ids : NMBComp::params::kTube)
            nbundle::tube::forEach(ids, {}, true, [&](const char* id, float)
            {
                old.removeChild(old.getChildWithProperty("id", id), nullptr);
            });
        juce::MemoryBlock data;
        juce::AudioProcessor::copyXmlToBinary(*old.createXml(), data);
        p.setCurrentProgram(16);
        p.setStateInformation(data.getData(), int(data.getSize()));
        bool cleared = true;
        for (const auto& ids : NMBComp::params::kTube)
            cleared &= nbundle::dsp::loadInt(state, ids.mode) == 0;
        gate("Gate 13: Pre-tube nMBComp project resets all tube stages", cleared);
    }
    std::cout << "\nSummary: " << (13 - failures) << "/13 gates passed.\n";
    return failures == 0 ? 0 : 1;
}

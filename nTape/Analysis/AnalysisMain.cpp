#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "PresetLibrary.h"
#include "NTapeProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;

void setParam(juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

void disableAllModules(juce::AudioProcessorValueTreeState& st)
{
    setParam(st, NTape::params::kPower,      1.0f);
    setParam(st, NTape::params::kMagnitude, 100.0f);
    setParam(st, NTape::params::kInputDb,    0.0f);
    setParam(st, NTape::params::kOutputDb,   0.0f);
    setParam(st, NTape::params::kMix,      100.0f);
    setParam(st, NTape::params::kAutoGain,   0.0f);

    setParam(st, NTape::params::kNoiseOn,    0.0f);
    setParam(st, NTape::params::kWobbleOn,   0.0f);
    setParam(st, NTape::params::kSatOn,      0.0f);
    setParam(st, NTape::params::kDigitalOn,  0.0f);
    setParam(st, NTape::params::kMagOn,      0.0f);
    setParam(st, NTape::params::kSpaceOn,    0.0f);

    setParam(st, NTape::params::kToneHpf,   20.0f);
    setParam(st, NTape::params::kToneLpf, 20000.0f);
    setParam(st, NTape::params::kWidth,    100.0f);
}

bool checkFinite(const juce::AudioBuffer<float>& buf)
{
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (!std::isfinite(buf.getSample(ch, i)))
                return false;
    return true;
}

double calcRms(const juce::AudioBuffer<float>& buf, int ch, int start, int count)
{
    double sum = 0.0;
    const float* d = buf.getReadPointer(ch);
    for (int i = 0; i < count; ++i)
    {
        const double v = static_cast<double>(d[start + i]);
        sum += v * v;
    }
    return std::sqrt(sum / std::max(1, count));
}

double linToDbSafe(double v)
{
    return 20.0 * std::log10(std::max(1.0e-9, std::abs(v)));
}

void processInBlocks(NTapeAudioProcessor& proc, juce::AudioBuffer<float>& buf, int blockSize)
{
    juce::MidiBuffer midi;
    const int total = buf.getNumSamples();
    const int nCh = buf.getNumChannels();
    juce::AudioBuffer<float> tmp(nCh, blockSize);
    for (int off = 0; off < total; off += blockSize)
    {
        const int n = std::min(blockSize, total - off);
        tmp.setSize(nCh, n, false, false, true);
        for (int ch = 0; ch < nCh; ++ch)
            tmp.copyFrom(ch, 0, buf, ch, off, n);
        proc.processBlock(tmp, midi);
        for (int ch = 0; ch < nCh; ++ch)
            buf.copyFrom(ch, off, tmp, ch, 0, n);
    }
}

// Measure harmonic magnitudes using Hann-windowed DFT at exact bin frequencies
double measureBinDb(const float* data, int n, double sr, double freqHz)
{
    double re = 0.0, im = 0.0;
    double winSum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 * (1.0 - std::cos(kTwoPi * i / static_cast<double>(n)));
        const double x = static_cast<double>(data[i]) * w;
        const double ph = kTwoPi * freqHz * i / sr;
        re += x * std::cos(ph);
        im -= x * std::sin(ph);
        winSum += w;
    }
    const double mag = 2.0 * std::hypot(re, im) / std::max(1.0, winSum);
    return linToDbSafe(mag);
}

int renderScreenshot(const std::string& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NTapeAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0); // Vinyl 1 (Classic Lo-Fi)

    // Pump 1.5s of rich musical signal so reels, waveform, wobble ribbon, and meters are fully populated
    constexpr int renderSamples = 72000;
    juce::AudioBuffer<float> audio(2, renderSamples);
    for (int i = 0; i < renderSamples; ++i)
    {
        const double t = static_cast<double>(i) / 48000.0;
        const double env = 0.55 + 0.35 * std::sin(kTwoPi * 2.2 * t);
        const double sL = env * (0.28 * std::sin(kTwoPi * 220.0 * t)
                               + 0.16 * std::sin(kTwoPi * 329.63 * t + 0.3)
                               + 0.11 * std::sin(kTwoPi * 440.0 * t + 0.9)
                               + 0.06 * std::sin(kTwoPi * 659.25 * t));
        const double sR = env * (0.28 * std::sin(kTwoPi * 220.0 * t + 0.25)
                               + 0.16 * std::sin(kTwoPi * 329.63 * t + 0.8)
                               + 0.11 * std::sin(kTwoPi * 440.0 * t + 1.5)
                               + 0.06 * std::sin(kTwoPi * 659.25 * t + 0.5));
        audio.setSample(0, i, static_cast<float>(sL));
        audio.setSample(1, i, static_cast<float>(sR));
    }
    processInBlocks(proc, audio, 512);

    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    if (auto* tapeEd = dynamic_cast<NTapeAudioProcessorEditor*>(ed.get()))
    {
        tapeEd->setBounds(0, 0, 1120, 620);
        tapeEd->refreshVisualsNow();
        tapeEd->refreshVisualsNow();

        // Render crisp 2x Retina PNG (2240 x 1240)
        const int w = 1120 * 2;
        const int h = 620 * 2;
        juce::Image img(juce::Image::ARGB, w, h, true);
        {
            juce::Graphics g(img);
            g.addTransform(juce::AffineTransform::scale(2.0f));
            tapeEd->paintEntireComponent(g, true);
        }

        juce::File outFile(outPath);
        outFile.getParentDirectory().createDirectory();
        outFile.deleteFile();
        juce::FileOutputStream fos(outFile);
        if (fos.openedOk())
        {
            juce::PNGImageFormat png;
            png.writeImageToStream(img, fos);
            std::cout << "Rendered 2x UI screenshot to: " << outPath << " (" << w << "x" << h << ")\n";
            return 0;
        }
    }
    std::cerr << "Failed to render UI screenshot to: " << outPath << "\n";
    return 1;
}

//==============================================================================
// Gate 1: Bypass & Magnitude 0% Unity Passthrough (< 0.02 dB error, exact PDC)
//==============================================================================
bool gate1BypassAndMagnitudeZeroUnity()
{
    constexpr double sr = 48000.0;
    constexpr int N = 24000;

    auto measureMode = [&](bool powerOff) -> std::pair<double, int>
    {
        NTapeAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(1); // Heavy Dusty Crate preset with all modules active
        auto& st = proc.getState();
        if (powerOff)
            setParam(st, NTape::params::kPower, 0.0f);
        else
            setParam(st, NTape::params::kMagnitude, 0.0f);

        // Settle smoothers for 0.1 s
        juce::AudioBuffer<float> settle(2, 4800);
        settle.clear();
        processInBlocks(proc, settle, 512);

        juce::AudioBuffer<float> dry(2, N);
        for (int i = 0; i < N; ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const float v = static_cast<float>(0.35 * std::sin(kTwoPi * 440.0 * t)
                                             + 0.20 * std::sin(kTwoPi * 2300.0 * t));
            dry.setSample(0, i, v);
            dry.setSample(1, i, v * 0.8f);
        }
        juce::AudioBuffer<float> wet(dry);
        processInBlocks(proc, wet, 512);

        const int reportedLat = proc.getLatencySamples();

        // Find exact delay via cross-correlation around reportedLat
        int bestLag = 0;
        double bestCorr = -1.0;
        for (int lag = 0; lag <= 64; ++lag)
        {
            double corr = 0.0;
            for (int i = 4096; i < N - 128; ++i)
                corr += static_cast<double>(dry.getSample(0, i - lag)) * static_cast<double>(wet.getSample(0, i));
            if (corr > bestCorr)
            {
                bestCorr = corr;
                bestLag = lag;
            }
        }

        const double rmsDry = calcRms(dry, 0, 4096 - reportedLat, N - 4224);
        const double rmsWet = calcRms(wet, 0, 4096, N - 4224);
        const double magErrDb = std::abs(linToDbSafe(rmsWet / std::max(1.0e-9, rmsDry)));

        double diffSq = 0.0;
        const int evalN = N - 4224;
        for (int i = 0; i < evalN; ++i)
        {
            const double d = static_cast<double>(wet.getSample(0, 4096 + i))
                           - static_cast<double>(dry.getSample(0, 4096 + i - reportedLat));
            diffSq += d * d;
        }
        const double nullDb = linToDbSafe(std::sqrt(diffSq / evalN) / std::max(1.0e-9, rmsDry));
        (void) nullDb;
        return { magErrDb, bestLag - reportedLat };
    };

    const auto [bypErrDb, bypLagErr] = measureMode(true);
    const auto [mag0ErrDb, mag0LagErr] = measureMode(false);

    const bool ok = (bypErrDb < 0.02) && (mag0ErrDb < 0.02)
                 && (std::abs(bypLagErr) <= 1) && (std::abs(mag0LagErr) <= 1);

    std::cout << "[Gate 1] Bypass & Magnitude 0% Unity: bypErr=" << std::fixed << std::setprecision(4)
              << bypErrDb << " dB (lagErr=" << bypLagErr << "), mag0Err=" << mag0ErrDb
              << " dB (lagErr=" << mag0LagErr << ") -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 2: Noise Generator + Envelope Follow (Active on Signal, Ducks in Silence)
//==============================================================================
bool gate2NoiseAndEnvelopeFollow()
{
    constexpr double sr = 48000.0;
    NTapeAudioProcessor proc;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    disableAllModules(st);
    setParam(st, NTape::params::kNoiseOn, 1.0f);
    setParam(st, NTape::params::kNoiseType, 0.0f); // VINYL CRACKLE
    setParam(st, NTape::params::kNoiseLevel, 85.0f);
    setParam(st, NTape::params::kNoiseFollow, 100.0f);
    setParam(st, NTape::params::kNoiseTone, 0.0f);

    // 0.6s active sine (-12 dBFS) followed by 1.0s exact silence
    const int activeN = 28800;
    const int silenceN = 48000;
    juce::AudioBuffer<float> buf(2, activeN + silenceN);
    buf.clear();
    for (int i = 0; i < activeN; ++i)
    {
        const float v = static_cast<float>(0.25 * std::sin(kTwoPi * 440.0 * i / sr));
        buf.setSample(0, i, v);
        buf.setSample(1, i, v);
    }

    juce::AudioBuffer<float> dry(buf);
    processInBlocks(proc, buf, 512);
    const int lat = proc.getLatencySamples();

    // Measure noise residual during active signal (subtract aligned dry)
    double resSq = 0.0;
    const int evalStart = 8000;
    const int evalLen = 16000;
    for (int i = 0; i < evalLen; ++i)
    {
        const double d = static_cast<double>(buf.getSample(0, evalStart + i))
                       - static_cast<double>(dry.getSample(0, evalStart + i - lat));
        resSq += d * d;
    }
    const double activeNoiseDb = linToDbSafe(std::sqrt(resSq / evalLen));

    // Measure noise during final 0.4s of silence (should duck cleanly below -60 dBFS!)
    const double silentNoiseDb = linToDbSafe(calcRms(buf, 0, activeN + 28800, 19200));

    // Now test noiseFollow = 0% during silence (noise should remain clearly audible)
    setParam(st, NTape::params::kNoiseFollow, 0.0f);
    juce::AudioBuffer<float> idleBuf(2, 24000);
    idleBuf.clear();
    processInBlocks(proc, idleBuf, 512);
    const double unfollowedIdleDb = linToDbSafe(calcRms(idleBuf, 0, 4800, 19200));

    const double duckingDb = activeNoiseDb - silentNoiseDb;
    const bool ok = checkFinite(buf) && (activeNoiseDb > -48.0) && (silentNoiseDb < -62.0)
                 && (duckingDb > 22.0) && (unfollowedIdleDb > -48.0);

    std::cout << "[Gate 2] Noise + Envelope Follow: activeNoise=" << std::setprecision(1) << activeNoiseDb
              << " dBFS, silentFollow100=" << silentNoiseDb << " dBFS (duck=" << duckingDb
              << " dB), follow0Idle=" << unfollowedIdleDb << " dBFS -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 3: Wobble Pitch Modulation (Smooth Hermite Continuity, Zero Clicks)
//==============================================================================
bool gate3WobblePitchModulation()
{
    constexpr double sr = 48000.0;
    constexpr int N = 96000; // 2 seconds
    NTapeAudioProcessor proc;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    disableAllModules(st);
    setParam(st, NTape::params::kWobbleOn, 1.0f);
    setParam(st, NTape::params::kWowDepth, 75.0f);
    setParam(st, NTape::params::kWowRate, 1.4f);
    setParam(st, NTape::params::kFlutterDepth, 35.0f);
    setParam(st, NTape::params::kFlutterRate, 11.0f);
    setParam(st, NTape::params::kWobbleStereo, 65.0f);

    juce::AudioBuffer<float> buf(2, N);
    for (int i = 0; i < N; ++i)
    {
        const float v = static_cast<float>(0.5 * std::sin(kTwoPi * 1000.0 * i / sr));
        buf.setSample(0, i, v);
        buf.setSample(1, i, v);
    }
    processInBlocks(proc, buf, 512);

    // Measure instantaneous frequency via interpolated positive zero-crossings after settle
    double minFreq = 1.0e9, maxFreq = 0.0;
    double prevCross = -1.0;
    double maxStep = 0.0;
    const float* dL = buf.getReadPointer(0);
    const float* dR = buf.getReadPointer(1);
    double lrDiffSq = 0.0;

    for (int i = 12000; i < N - 1; ++i)
    {
        maxStep = std::max(maxStep, static_cast<double>(std::abs(dL[i] - dL[i - 1])));
        const double lr = static_cast<double>(dL[i] - dR[i]);
        lrDiffSq += lr * lr;

        if (dL[i - 1] <= 0.0f && dL[i] > 0.0f)
        {
            const double frac = -static_cast<double>(dL[i - 1]) / std::max(1.0e-12, static_cast<double>(dL[i] - dL[i - 1]));
            const double cross = static_cast<double>(i - 1) + frac;
            if (prevCross > 0.0)
            {
                const double instFreq = sr / (cross - prevCross);
                if (instFreq > 500.0 && instFreq < 2000.0)
                {
                    minFreq = std::min(minFreq, instFreq);
                    maxFreq = std::max(maxFreq, instFreq);
                }
            }
            prevCross = cross;
        }
    }

    const double excursionHz = maxFreq - minFreq;
    const double stereoDiffDb = linToDbSafe(std::sqrt(lrDiffSq / (N - 12000)));
    // Theoretical max sample-to-sample step for 0.5 amp 1100 Hz sine at 48 kHz is 0.5 * 2*pi*1100/48000 = 0.072
    const bool smooth = (maxStep < 0.14);
    const bool ok = checkFinite(buf) && (excursionHz > 25.0) && (stereoDiffDb > -30.0) && smooth;

    std::cout << "[Gate 3] Wobble Hermite Pitch Mod: range=" << std::setprecision(1) << minFreq << ".." << maxFreq
              << " Hz (excursion=" << excursionHz << " Hz), stereoDiff=" << stereoDiffDb
              << " dBFS, maxStep=" << std::setprecision(4) << maxStep << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 4: 2x OS ADAA Tape Saturation (H2/H3 Enrichment, Zero DC, Low Aliasing)
//==============================================================================
bool gate4OversampledTapeSaturation()
{
    constexpr double sr = 48000.0;
    constexpr int N = 32768;
    NTapeAudioProcessor proc;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    disableAllModules(st);
    setParam(st, NTape::params::kSatOn, 1.0f);
    setParam(st, NTape::params::kSatModel, 2.0f); // TUBE PRE (rich H2 + H3)
    setParam(st, NTape::params::kSatDrive, 75.0f);
    setParam(st, NTape::params::kSatBias, 45.0f);
    setParam(st, NTape::params::kSatFocus, 45.0f);

    // Exact bin-aligned 1000 Hz test tone (1000 / 48000 * 16384 = 341.33 -> use 937.5 Hz = bin 320 exact!)
    constexpr double f0 = 937.5;
    juce::AudioBuffer<float> buf(2, N);
    for (int i = 0; i < N; ++i)
    {
        const float v = static_cast<float>(0.5 * std::sin(kTwoPi * f0 * i / sr));
        buf.setSample(0, i, v);
        buf.setSample(1, i, v);
    }
    processInBlocks(proc, buf, 512);

    const float* evalPtr = buf.getReadPointer(0) + 16384;
    const int evalN = 16384;

    double dcSum = 0.0;
    for (int i = 0; i < evalN; ++i) dcSum += evalPtr[i];
    const double dcDb = linToDbSafe(dcSum / evalN);

    const double h1Db = measureBinDb(evalPtr, evalN, sr, f0);
    const double h2Db = measureBinDb(evalPtr, evalN, sr, 2.0 * f0) - h1Db;
    const double h3Db = measureBinDb(evalPtr, evalN, sr, 3.0 * f0) - h1Db;

    // Test high-frequency aliasing at 5625 Hz (3rd harmonic 16875 Hz, 5th aliases to 19875 Hz)
    NTapeAudioProcessor procAlias;
    procAlias.prepareToPlay(sr, 512);
    disableAllModules(procAlias.getState());
    setParam(procAlias.getState(), NTape::params::kSatOn, 1.0f);
    setParam(procAlias.getState(), NTape::params::kSatModel, 0.0f); // REEL 15IPS
    setParam(procAlias.getState(), NTape::params::kSatDrive, 65.0f);
    setParam(procAlias.getState(), NTape::params::kSatBias, 0.0f);

    juce::AudioBuffer<float> hiBuf(2, N);
    constexpr double fHi = 5625.0;
    for (int i = 0; i < N; ++i)
    {
        const float v = static_cast<float>(0.45 * std::sin(kTwoPi * fHi * i / sr));
        hiBuf.setSample(0, i, v);
        hiBuf.setSample(1, i, v);
    }
    processInBlocks(procAlias, hiBuf, 512);
    const float* hiEval = hiBuf.getReadPointer(0) + 16384;
    const double hiFundDb = measureBinDb(hiEval, evalN, sr, fHi);
    const double alias5Db = measureBinDb(hiEval, evalN, sr, 48000.0 - 5.0 * fHi) - hiFundDb; // 19875 Hz foldback

    const bool ok = checkFinite(buf) && (h2Db > -42.0) && (h3Db > -42.0)
                 && (dcDb < -55.0) && (alias5Db < -62.0);

    std::cout << "[Gate 4] 2x OS ADAA Tape Sat: H2=" << std::setprecision(1) << h2Db
              << " dBc, H3=" << h3Db << " dBc, DC=" << dcDb << " dBFS, Alias5="
              << alias5Db << " dBc -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 5: Digital Bit/SR Crush (SR-Consistent Across 48 kHz & 96 kHz)
//==============================================================================
bool gate5DigitalCrushSrConsistency()
{
    auto measureCrushThdn = [](double sr) -> double
    {
        NTapeAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        auto& st = proc.getState();
        disableAllModules(st);
        setParam(st, NTape::params::kDigitalOn, 1.0f);
        setParam(st, NTape::params::kBitDepth, 6.0f);
        setParam(st, NTape::params::kSrReduce, 6000.0f);
        setParam(st, NTape::params::kCrushSmooth, 0.0f);

        const int N = static_cast<int>(sr * 0.5);
        juce::AudioBuffer<float> buf(2, N);
        for (int i = 0; i < N; ++i)
        {
            const float v = static_cast<float>(0.5 * std::sin(kTwoPi * 500.0 * i / sr));
            buf.setSample(0, i, v);
            buf.setSample(1, i, v);
        }
        processInBlocks(proc, buf, 512);

        const int evalN = static_cast<int>(sr * 0.25);
        const int start = N - evalN;
        const double totalRms = calcRms(buf, 0, start, evalN);
        const double fundDb = measureBinDb(buf.getReadPointer(0) + start, evalN, sr, 500.0);
        const double fundRms = std::pow(10.0, fundDb * 0.05) * 0.70710678;
        const double noiseRms = std::sqrt(std::max(1.0e-12, totalRms * totalRms - fundRms * fundRms));
        return linToDbSafe(noiseRms / std::max(1.0e-9, fundRms));
    };

    const double thdn48 = measureCrushThdn(48000.0);
    const double thdn96 = measureCrushThdn(96000.0);
    const double srDiff = std::abs(thdn48 - thdn96);

    const bool ok = (thdn48 > -24.0) && (thdn96 > -24.0) && (srDiff < 2.0);
    std::cout << "[Gate 5] Digital Bit/SR Crush: THD+N@48k=" << std::setprecision(2) << thdn48
              << " dB, @96k=" << thdn96 << " dB (diff=" << srDiff << " dB) -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 6: Magnetic Dropouts (Intermittent Smooth Dips, Zero Clicks/NaN)
//==============================================================================
bool gate6MagneticDropouts()
{
    constexpr double sr = 48000.0;
    constexpr int N = 144000; // 3 seconds
    NTapeAudioProcessor proc;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    disableAllModules(st);
    setParam(st, NTape::params::kMagOn, 1.0f);
    setParam(st, NTape::params::kWear, 35.0f);
    setParam(st, NTape::params::kDropouts, 85.0f);
    setParam(st, NTape::params::kStereoWear, 60.0f);

    juce::AudioBuffer<float> buf(2, N);
    for (int i = 0; i < N; ++i)
    {
        const float v = static_cast<float>(0.5 * std::sin(kTwoPi * 1000.0 * i / sr));
        buf.setSample(0, i, v);
        buf.setSample(1, i, v);
    }
    processInBlocks(proc, buf, 512);

    // Analyze 20 ms windows for intermittent dips and sample-to-sample click check
    double minWinDb = 0.0, maxWinDb = -120.0;
    const int winLen = 960; // 20 ms
    for (int off = 4800; off + winLen < N; off += winLen)
    {
        const double db = linToDbSafe(calcRms(buf, 0, off, winLen));
        minWinDb = std::min(minWinDb, db);
        maxWinDb = std::max(maxWinDb, db);
    }

    double maxStep = 0.0;
    const float* dL = buf.getReadPointer(0);
    for (int i = 4800; i < N; ++i)
        maxStep = std::max(maxStep, static_cast<double>(std::abs(dL[i] - dL[i - 1])));

    const double dipDepthDb = maxWinDb - minWinDb;
    const bool ok = checkFinite(buf) && (dipDepthDb > 3.5) && (maxStep < 0.14);

    std::cout << "[Gate 6] Magnetic Dropouts: peakWin=" << std::setprecision(1) << maxWinDb
              << " dBFS, minDip=" << minWinDb << " dBFS (dip=" << dipDepthDb
              << " dB), maxStep=" << std::setprecision(4) << maxStep << " -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 7: Space FDN Decay & Smooth Tone HPF/LPF Filtering
//==============================================================================
bool gate7SpaceAndToneFilters()
{
    constexpr double sr = 48000.0;

    // 7A: Space FDN decay tail
    NTapeAudioProcessor procSp;
    procSp.prepareToPlay(sr, 512);
    disableAllModules(procSp.getState());
    setParam(procSp.getState(), NTape::params::kSpaceOn, 1.0f);
    setParam(procSp.getState(), NTape::params::kSpaceDecay, 1.0f);
    setParam(procSp.getState(), NTape::params::kSpaceMix, 55.0f);

    const int N = 84000; // 1.75 s
    juce::AudioBuffer<float> spBuf(2, N);
    spBuf.clear();
    for (int i = 0; i < 1200; ++i) // 25 ms burst
    {
        const double env = std::sin(kPi * i / 1200.0);
        const float v = static_cast<float>(0.6 * env * std::sin(kTwoPi * 700.0 * i / sr));
        spBuf.setSample(0, i, v);
        spBuf.setSample(1, i, v);
    }
    processInBlocks(procSp, spBuf, 512);

    const double earlyTailDb = linToDbSafe(calcRms(spBuf, 0, 12000, 4800)); // 0.25..0.35 s
    const double lateTailDb  = linToDbSafe(calcRms(spBuf, 0, 57600, 4800)); // 1.20..1.30 s

    // 7B: Tone HPF (500 Hz) + LPF (3000 Hz)
    auto measureToneGain = [](double freqHz) -> double
    {
        NTapeAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        disableAllModules(proc.getState());
        setParam(proc.getState(), NTape::params::kToneHpf, 500.0f);
        setParam(proc.getState(), NTape::params::kToneLpf, 3000.0f);

        juce::AudioBuffer<float> b(2, 16384);
        for (int i = 0; i < 16384; ++i)
        {
            const float v = static_cast<float>(0.4 * std::sin(kTwoPi * freqHz * i / 48000.0));
            b.setSample(0, i, v);
            b.setSample(1, i, v);
        }
        const double inRms = calcRms(b, 0, 8192, 8192);
        processInBlocks(proc, b, 512);
        const double outRms = calcRms(b, 0, 8192, 8192);
        return linToDbSafe(outRms / std::max(1.0e-9, inRms));
    };

    const double g100  = measureToneGain(100.0);
    const double g1200 = measureToneGain(1200.0);
    const double g12k  = measureToneGain(12000.0);

    const bool ok = checkFinite(spBuf) && (earlyTailDb > -52.0) && (lateTailDb < earlyTailDb - 14.0)
                 && (g100 < -16.0) && (std::abs(g1200) < 2.0) && (g12k < -16.0);

    std::cout << "[Gate 7] Space FDN & Tone EQ: earlyTail=" << std::setprecision(1) << earlyTailDb
              << " dBFS, lateTail=" << lateTailDb << " dBFS; Tone(100/1.2k/12k)="
              << g100 << "/" << g1200 << "/" << g12k << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 8: Master MAGNITUDE Scaling (0% Clean -> 50% Medium -> 100% Full Smoothly)
//==============================================================================
bool gate8MagnitudeScaling()
{
    constexpr double sr = 48000.0;
    constexpr int N = 32768;

    // 8A: Phase-aligned multi-engine coloration intensity (Noise + Distort + Magnetic + Space + Tone)
    auto measureColorDiffAtMag = [](float magPct) -> double
    {
        NTapeAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(0); // Vinyl 1 (Classic Lo-Fi)
        auto& st = proc.getState();
        setParam(st, NTape::params::kWobbleOn, 0.0f); // Wobble excursion tested separately below
        setParam(st, NTape::params::kAutoGain, 0.0f);
        setParam(st, NTape::params::kMagnitude, magPct);

        juce::AudioBuffer<float> settle(2, 4096);
        settle.clear();
        processInBlocks(proc, settle, 512);

        juce::AudioBuffer<float> dry(2, N);
        for (int i = 0; i < N; ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const float v = static_cast<float>(0.32 * std::sin(kTwoPi * 330.0 * t)
                                             + 0.18 * std::sin(kTwoPi * 1480.0 * t));
            dry.setSample(0, i, v);
            dry.setSample(1, i, v);
        }
        juce::AudioBuffer<float> wet(dry);
        processInBlocks(proc, wet, 512);
        const int lat = proc.getLatencySamples();

        double diffSq = 0.0;
        const int evalN = N - 8192;
        for (int i = 0; i < evalN; ++i)
        {
            const double d = static_cast<double>(wet.getSample(0, 8192 + i))
                           - static_cast<double>(dry.getSample(0, 8192 + i - lat));
            diffSq += d * d;
        }
        return std::sqrt(diffSq / evalN);
    };

    // 8B: Wobble pitch excursion scaling at 0%, 50%, 100%
    auto measureWobbleExcursionAtMag = [](float magPct) -> double
    {
        NTapeAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        disableAllModules(proc.getState());
        setParam(proc.getState(), NTape::params::kWobbleOn, 1.0f);
        setParam(proc.getState(), NTape::params::kWowDepth, 70.0f);
        setParam(proc.getState(), NTape::params::kWowRate, 1.4f);
        setParam(proc.getState(), NTape::params::kMagnitude, magPct);

        constexpr int M = 64000;
        juce::AudioBuffer<float> b(2, M);
        for (int i = 0; i < M; ++i)
        {
            const float v = static_cast<float>(0.5 * std::sin(kTwoPi * 1000.0 * i / sr));
            b.setSample(0, i, v);
            b.setSample(1, i, v);
        }
        processInBlocks(proc, b, 512);

        double minF = 1.0e9, maxF = 0.0, prevC = -1.0;
        const float* d = b.getReadPointer(0);
        for (int i = 10000; i < M - 1; ++i)
        {
            if (d[i - 1] <= 0.0f && d[i] > 0.0f)
            {
                const double frac = -static_cast<double>(d[i - 1]) / std::max(1.0e-12, static_cast<double>(d[i] - d[i - 1]));
                const double c = static_cast<double>(i - 1) + frac;
                if (prevC > 0.0)
                {
                    const double f = sr / (c - prevC);
                    if (f > 500.0 && f < 2000.0) { minF = std::min(minF, f); maxF = std::max(maxF, f); }
                }
                prevC = c;
            }
        }
        return (maxF > minF) ? (maxF - minF) : 0.0;
    };

    const double d0   = measureColorDiffAtMag(0.0f);
    const double d50  = measureColorDiffAtMag(50.0f);
    const double d100 = measureColorDiffAtMag(100.0f);

    const double w0   = measureWobbleExcursionAtMag(0.0f);
    const double w50  = measureWobbleExcursionAtMag(50.0f);
    const double w100 = measureWobbleExcursionAtMag(100.0f);

    const bool ok = (d0 < 1.0e-3) && (d50 > d0 * 50.0) && (d100 > d50 * 1.25)
                 && (w0 < 0.5) && (w50 > 15.0) && (w100 > w50 * 1.5);

    std::cout << "[Gate 8] Master MAGNITUDE Scaling: colorDiff(0/50/100%)=" << std::setprecision(5) << d0
              << "/" << std::setprecision(4) << d50 << "/" << d100
              << ", wobbleHz(0/50/100%)=" << std::setprecision(1) << w0 << "/" << w50 << "/" << w100
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 9: Mono-In -> Stereo-Out Bus Handling & Oversized Block Chunking (2048 > 512)
//==============================================================================
bool gate9MonoToStereoAndOversizedBlocks()
{
    constexpr double sr = 48000.0;
    NTapeAudioProcessor proc;

    juce::AudioProcessor::BusesLayout monoToStereo;
    monoToStereo.inputBuses.add(juce::AudioChannelSet::mono());
    monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());

    const bool layoutSupported = proc.isBusesLayoutSupported(monoToStereo);
    const bool layoutApplied   = proc.setBusesLayout(monoToStereo);

    proc.prepareToPlay(sr, 512); // Prepared for 512!
    proc.setCurrentProgram(2);   // VHS Dream (wide stereo wobble + noise + wear + space)

    // Process 8 oversized blocks of 2048 samples (> 512) with ONLY ch 0 populated (ch 1 zeroed)
    juce::MidiBuffer midi;
    double rmsLAcc = 0.0, rmsRAcc = 0.0, diffAcc = 0.0;
    bool allFinite = true;
    constexpr int bigBlock = 2048;
    constexpr int numBlocks = 8;

    for (int b = 0; b < numBlocks; ++b)
    {
        juce::AudioBuffer<float> buf(2, bigBlock);
        buf.clear();
        for (int i = 0; i < bigBlock; ++i)
        {
            const int sampleIdx = b * bigBlock + i;
            const float v = static_cast<float>(0.35 * std::sin(kTwoPi * 320.0 * sampleIdx / sr));
            buf.setSample(0, i, v); // Mono input on ch 0 only!
            buf.setSample(1, i, 0.0f);
        }
        proc.processBlock(buf, midi);
        allFinite &= checkFinite(buf);

        if (b >= 2)
        {
            for (int i = 0; i < bigBlock; ++i)
            {
                const double l = buf.getSample(0, i);
                const double r = buf.getSample(1, i);
                rmsLAcc += l * l;
                rmsRAcc += r * r;
                diffAcc += (l - r) * (l - r);
            }
        }
    }

    const int cnt = (numBlocks - 2) * bigBlock;
    const double outLDb = linToDbSafe(std::sqrt(rmsLAcc / cnt));
    const double outRDb = linToDbSafe(std::sqrt(rmsRAcc / cnt));
    const double sideDb = linToDbSafe(std::sqrt(diffAcc / cnt));

    const bool ok = layoutSupported && layoutApplied && allFinite
                 && (outLDb > -25.0) && (outRDb > -25.0) && (sideDb > -38.0);

    std::cout << "[Gate 9] Mono->Stereo & 2048-Block Chunking: layout=" << (layoutSupported ? "OK" : "NO")
              << ", outL=" << std::setprecision(1) << outLDb << " dBFS, outR=" << outRDb
              << " dBFS, stereoSide=" << sideDb << " dBFS -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

//==============================================================================
// Gate 10: State Round-Trip + NaN/Inf OutputSafetyGuard + CPU Headroom (< 4% RT)
//==============================================================================
bool gate10StateSafetyAndCpu()
{
    constexpr double sr = 48000.0;

    // 10A: State serialization round-trip
    NTapeAudioProcessor procA;
    procA.prepareToPlay(sr, 512);
    procA.setCurrentProgram(7); // Broken Tape Dropouts
    setParam(procA.getState(), NTape::params::kMagnitude, 73.5f);
    setParam(procA.getState(), NTape::params::kToneHpf, 215.0f);
    setParam(procA.getState(), NTape::params::kToneLpf, 6800.0f);
    setParam(procA.getState(), NTape::params::kDigitalOn, 1.0f);
    setParam(procA.getState(), NTape::params::kBitDepth, 9.5f);

    juce::MemoryBlock stateBlob;
    procA.getStateInformation(stateBlob);

    NTapeAudioProcessor procB;
    procB.prepareToPlay(sr, 512);
    procB.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));

    auto& sb = procB.getState();
    const bool stateOk = (std::abs(nbundle::dsp::loadFloat(sb, NTape::params::kMagnitude) - 73.5f) < 0.2f)
                      && (std::abs(nbundle::dsp::loadFloat(sb, NTape::params::kToneHpf) - 215.0f) < 2.0f)
                      && (std::abs(nbundle::dsp::loadFloat(sb, NTape::params::kToneLpf) - 6800.0f) < 20.0f)
                      && (nbundle::dsp::loadBool(sb, NTape::params::kDigitalOn) == true)
                      && (std::abs(nbundle::dsp::loadFloat(sb, NTape::params::kBitDepth) - 9.5f) < 0.2f);

    // 10B: NaN / Inf / +40 dBFS OutputSafetyGuard stress test
    juce::AudioBuffer<float> poison(2, 512);
    poison.clear();
    poison.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
    poison.setSample(1, 20, std::numeric_limits<float>::infinity());
    poison.setSample(0, 30, -std::numeric_limits<float>::infinity());
    poison.setSample(1, 100, 150.0f);
    juce::MidiBuffer midi;
    procB.processBlock(poison, midi);

    bool safetyOk = checkFinite(poison);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i)
            if (std::abs(poison.getSample(ch, i)) > 4.05f)
                safetyOk = false;

    // 10C: Worst-case CPU benchmark (ALL 6 modules ON + 2x OS + AutoGain, 10s of stereo 48 kHz audio)
    NTapeAudioProcessor procCpu;
    procCpu.prepareToPlay(sr, 512);
    procCpu.setCurrentProgram(1); // Dusty Crate (ALL 6 modules ON!)
    setParam(procCpu.getState(), NTape::params::kNoiseOn, 1.0f);
    setParam(procCpu.getState(), NTape::params::kWobbleOn, 1.0f);
    setParam(procCpu.getState(), NTape::params::kSatOn, 1.0f);
    setParam(procCpu.getState(), NTape::params::kDigitalOn, 1.0f);
    setParam(procCpu.getState(), NTape::params::kMagOn, 1.0f);
    setParam(procCpu.getState(), NTape::params::kSpaceOn, 1.0f);
    setParam(procCpu.getState(), NTape::params::kAutoGain, 1.0f);

    constexpr int blockSize = 512;
    constexpr int totalBlocks = 938; // ~10.005 s at 48 kHz
    juce::AudioBuffer<float> benchBuf(2, blockSize);
    for (int i = 0; i < blockSize; ++i)
    {
        const float v = static_cast<float>(0.3 * std::sin(kTwoPi * 440.0 * i / sr));
        benchBuf.setSample(0, i, v);
        benchBuf.setSample(1, i, v * 0.9f);
    }

    // Warmup
    for (int i = 0; i < 16; ++i)
        procCpu.processBlock(benchBuf, midi);

    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < totalBlocks; ++b)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const float v = static_cast<float>(0.3 * std::sin(kTwoPi * 440.0 * i / sr));
            benchBuf.setSample(0, i, v);
            benchBuf.setSample(1, i, v * 0.9f);
        }
        procCpu.processBlock(benchBuf, midi);
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = (static_cast<double>(totalBlocks * blockSize)) / sr;
    const double cpuPct = (elapsedSec / audioSec) * 100.0;

    const bool ok = stateOk && safetyOk && (cpuPct < 4.0);
    std::cout << "[Gate 10] State + SafetyGuard + CPU (all 6 ON): state=" << (stateOk ? "OK" : "FAIL")
              << ", safety=" << (safetyOk ? "OK" : "FAIL")
              << ", cpu=" << std::setprecision(2) << cpuPct << "% RT -> "
              << (ok ? "PASS" : "FAIL") << "\n";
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

    std::cout << "=== nTape Offline DSP Verification Suite (10 Gates) ===\n";
    bool allPass = true;
    allPass &= gate1BypassAndMagnitudeZeroUnity();
    allPass &= gate2NoiseAndEnvelopeFollow();
    allPass &= gate3WobblePitchModulation();
    allPass &= gate4OversampledTapeSaturation();
    allPass &= gate5DigitalCrushSrConsistency();
    allPass &= gate6MagneticDropouts();
    allPass &= gate7SpaceAndToneFilters();
    allPass &= gate8MagnitudeScaling();
    allPass &= gate9MonoToStereoAndOversizedBlocks();
    allPass &= gate10StateSafetyAndCpu();

    std::cout << "=== OVERALL: " << (allPass ? "ALL 10 GATES PASSED" : "FAILED") << " ===\n";
    return allPass ? 0 : 1;
}

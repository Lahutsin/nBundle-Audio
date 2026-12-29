#include <cmath>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NRassEngine.h"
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

struct XorShiftRng
{
    uint32_t s { 0x9E3779B9u };
    float nextWhite() noexcept
    {
        uint32_t x = s;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s = x;
        return static_cast<float>(static_cast<int32_t>(x)) * (1.0f / 2147483648.0f);
    }
};

// Paul Kellet 7-state +/-0.05 dB pink noise generator for test stimuli
struct PinkGen
{
    XorShiftRng rng;
    double b0 { 0 }, b1 { 0 }, b2 { 0 }, b3 { 0 }, b4 { 0 }, b5 { 0 }, b6 { 0 };
    float next() noexcept
    {
        const double w = static_cast<double>(rng.nextWhite());
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
        b6 = w * 0.115926;
        return static_cast<float>(pink);
    }
};

float sampleAtFreq(const std::array<float, NRass::kNumFreqBins>& arr, double hz)
{
    const float fIdx = NRass::freqHzToBinFloat(hz);
    const int i0 = std::clamp(static_cast<int>(std::floor(fIdx)), 0, NRass::kNumFreqBins - 1);
    const int i1 = std::min(NRass::kNumFreqBins - 1, i0 + 1);
    const float t = fIdx - static_cast<float>(i0);
    return arr[static_cast<size_t>(i0)] * (1.0f - t) + arr[static_cast<size_t>(i1)] * t;
}

// Gate 1: Zero-latency bit-transparent passthrough + built-in Signal Generator
bool gatePassthroughAndGenerator()
{
    NRassAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NRass::params::kGenMode, 0.0f); // OFF

    juce::AudioBuffer<float> buf(2, 512), orig(2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 512; ++i)
    {
        const float l = static_cast<float>(0.35 * std::sin(2.0 * nbundle::dsp::kPi * 440.0 * i / sr));
        const float r = static_cast<float>(0.25 * std::cos(2.0 * nbundle::dsp::kPi * 880.0 * i / sr));
        buf.setSample(0, i, l); orig.setSample(0, i, l);
        buf.setSample(1, i, r); orig.setSample(1, i, r);
    }
    proc.processBlock(buf, midi);

    double maxDiff = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i)
            maxDiff = std::max(maxDiff, std::abs(static_cast<double>(buf.getSample(ch, i) - orig.getSample(ch, i))));

    const bool latOk = (proc.getLatencySamples() == 0);

    // Enable Sine 1 kHz @ -12.0 dBFS peak
    setParam(st, NRass::params::kGenMode, 3.0f); // SINE
    setParam(st, NRass::params::kGenFreqHz, 1000.0f);
    setParam(st, NRass::params::kGenLevelDb, -12.0f);
    setParam(st, NRass::params::kGenToRef, 1.0f);

    for (int b = 0; b < 6; ++b)
    {
        buf.clear();
        proc.processBlock(buf, midi);
    }
    float peak = 0.0f;
    for (int i = 0; i < 512; ++i)
        peak = std::max(peak, std::abs(buf.getSample(0, i)));
    const double peakDb = 20.0 * std::log10(std::max(1.0e-9, static_cast<double>(peak)));
    const bool genOk = std::abs(peakDb - (-12.0)) < 0.25 && checkFinite(buf);

    const bool ok = (maxDiff < 1.0e-6) && latOk && genOk;
    std::cout << "[Gate 1] Passthrough & Generator: diff=" << std::scientific << std::setprecision(2) << maxDiff
              << ", lat=" << proc.getLatencySamples() << " smp, sinePeak=" << std::fixed << std::setprecision(2)
              << peakDb << " dBFS -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 2: Multirate MR-FFT Transfer Function Magnitude & Phase across LF..HF stages
bool gateMultiResTransferFunction()
{
    NRassAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NRass::params::kViewMode, 0.0f);    // TRANSFER FN
    setParam(st, NRass::params::kRouteMode, 0.0f);   // L=REF / R=MEAS
    setParam(st, NRass::params::kSmoothOct, 1.0f);   // 1/24 oct
    setParam(st, NRass::params::kAvgMode, 0.0f);     // COMPLEX
    setParam(st, NRass::params::kAvgTimeSec, 0.40f);
    setParam(st, NRass::params::kAutoNorm, 0.0f);

    // Known DUT: -6.0 dB @ 125 Hz (Q=1.2) + +6.0 dB @ 1000 Hz (Q=1.2) + +4.5 dB shelf @ 8 kHz
    nbundle::dsp::Biquad64 eqLow, eqMid, eqHigh;
    eqLow.setPeak(sr, 125.0, 1.2, -6.0);
    eqMid.setPeak(sr, 1000.0, 1.2, 6.0);
    eqHigh.setShelf(sr, 8000.0, 0.707, 4.5, true);

    PinkGen pink;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    // Feed 3.0 seconds (~282 blocks) so even lowest multirate stage (750 Hz, 1024-pt) settles multiple frames
    for (int blk = 0; blk < 285; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double x = static_cast<double>(pink.next()) * 0.45;
            const double y = eqHigh.process(eqMid.process(eqLow.process(x)));
            buf.setSample(0, i, static_cast<float>(x));
            buf.setSample(1, i, static_cast<float>(y));
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const auto snap = proc.getEngine().getSnapshot();
    const float mag40   = sampleAtFreq(snap.tfMagDb, 40.0);
    const float mag125  = sampleAtFreq(snap.tfMagDb, 125.0);
    const float mag1k   = sampleAtFreq(snap.tfMagDb, 1000.0);
    const float mag3k   = sampleAtFreq(snap.tfMagDb, 3000.0);
    const float mag12k  = sampleAtFreq(snap.tfMagDb, 12000.0);

    // Minimum-phase boost at 1 kHz has positive (leading) phase below 1 kHz (~720 Hz) and negative above (~1380 Hz)
    const float ph720  = sampleAtFreq(snap.tfPhaseDeg, 720.0);
    const float ph1380 = sampleAtFreq(snap.tfPhaseDeg, 1380.0);

    const double exp40  = nbundle::dsp::linToDb(eqLow.magnitudeAt(40.0, sr) * eqMid.magnitudeAt(40.0, sr) * eqHigh.magnitudeAt(40.0, sr));
    const double exp125 = nbundle::dsp::linToDb(eqLow.magnitudeAt(125.0, sr) * eqMid.magnitudeAt(125.0, sr) * eqHigh.magnitudeAt(125.0, sr));
    const double exp1k  = nbundle::dsp::linToDb(eqLow.magnitudeAt(1000.0, sr) * eqMid.magnitudeAt(1000.0, sr) * eqHigh.magnitudeAt(1000.0, sr));
    const double exp3k  = nbundle::dsp::linToDb(eqLow.magnitudeAt(3000.0, sr) * eqMid.magnitudeAt(3000.0, sr) * eqHigh.magnitudeAt(3000.0, sr));
    const double exp12k = nbundle::dsp::linToDb(eqLow.magnitudeAt(12000.0, sr) * eqMid.magnitudeAt(12000.0, sr) * eqHigh.magnitudeAt(12000.0, sr));

    const bool magOk = std::abs(mag40  - exp40)  < 0.85
                    && std::abs(mag125 - exp125) < 0.85
                    && std::abs(mag1k  - exp1k)  < 0.75
                    && std::abs(mag3k  - exp3k)  < 0.75
                    && std::abs(mag12k - exp12k) < 0.85;
    const bool phaseOk = (ph720 > 12.0f) && (ph1380 < -12.0f);
    const bool ok = magOk && phaseOk;

    std::cout << "[Gate 2] Multi-Res Transfer Function: 40Hz=" << std::setprecision(2) << mag40
              << "dB, 125Hz=" << mag125 << "dB (exp " << exp125 << "), 1k=" << mag1k
              << "dB (exp " << exp1k << "), 12k=" << mag12k << "dB (exp " << exp12k
              << "), ph(720/1380)=" << ph720 << "/" << ph1380 << " deg -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 3: Coherence estimator gamma^2 (Clean ~1.0, 0 dB SNR ~0.5, Uncorrelated ~0.0)
bool gateCoherenceEstimator()
{
    auto measureCoh = [](float signalGain, float noiseGain) -> float
    {
        NRassAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        auto& st = proc.getState();
        setParam(st, NRass::params::kViewMode, 0.0f);
        setParam(st, NRass::params::kRouteMode, 0.0f);
        setParam(st, NRass::params::kAvgTimeSec, 0.80f);
        setParam(st, NRass::params::kSmoothOct, 2.0f); // 1/12 oct

        XorShiftRng rngX { 0x12345678u }, rngN { 0x87654321u };
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = rngX.nextWhite() * 0.35f;
                const float n = rngN.nextWhite() * 0.35f;
                buf.setSample(0, i, x);
                buf.setSample(1, i, signalGain * x + noiseGain * n);
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        return sampleAtFreq(proc.getEngine().getSnapshot().coherence, 1000.0);
    };

    const float cohClean = measureCoh(1.0f, 0.0f);
    const float coh0dB   = measureCoh(1.0f, 1.0f); // 0 dB SNR => gamma^2 = 0.50
    const float cohNoise = measureCoh(0.0f, 1.0f);

    const bool ok = (cohClean > 0.96f) && (coh0dB > 0.36f && coh0dB < 0.64f) && (cohNoise < 0.22f);
    std::cout << "[Gate 3] Coherence gamma^2 @ 1kHz: clean=" << std::setprecision(3) << cohClean
              << ", 0dB_SNR=" << coh0dB << " (exp ~0.50), uncorr=" << cohNoise
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 4: Delay Finder (11.25 ms + 180 deg invert) -> applyDelayFinder() recovers HF Coherence & flattens Phase
bool gateDelayFinderAndAlignment()
{
    NRassAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NRass::params::kViewMode, 0.0f);
    setParam(st, NRass::params::kRouteMode, 0.0f);
    setParam(st, NRass::params::kAvgTimeSec, 0.40f);

    constexpr int delaySamples = 540; // 11.25 ms @ 48 kHz
    std::vector<float> hist(4096, 0.0f);
    int wPos = 0;
    XorShiftRng rng { 0xCAFEBABEu };
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    for (int blk = 0; blk < 140; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = rng.nextWhite() * 0.4f;
            hist[static_cast<size_t>(wPos & 4095)] = x;
            const float y = -hist[static_cast<size_t>((wPos - delaySamples) & 4095)]; // 180 deg inverted + delayed
            ++wPos;
            buf.setSample(0, i, x);
            buf.setSample(1, i, y);
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const auto before = proc.getEngine().getSnapshot();
    const bool detOk = before.delayValid
                    && std::abs(before.detectedDelayMs - 11.25f) < 0.06f
                    && before.detectedInvert;

    proc.applyDelayFinder();
    proc.clearAverages();

    for (int blk = 0; blk < 140; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = rng.nextWhite() * 0.4f;
            hist[static_cast<size_t>(wPos & 4095)] = x;
            const float y = -hist[static_cast<size_t>((wPos - delaySamples) & 4095)];
            ++wPos;
            buf.setSample(0, i, x);
            buf.setSample(1, i, y);
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const auto after = proc.getEngine().getSnapshot();
    const float coh8k = sampleAtFreq(after.coherence, 8000.0);
    const float ph500 = sampleAtFreq(after.tfPhaseDeg, 500.0);
    const float ph8k  = sampleAtFreq(after.tfPhaseDeg, 8000.0);
    const bool alignOk = (coh8k > 0.96f) && (std::abs(ph500) < 4.0f) && (std::abs(ph8k) < 5.0f);
    const bool ok = detOk && alignOk;

    std::cout << "[Gate 4] Delay Finder (11.25 ms, INV): det=" << std::setprecision(3) << before.detectedDelayMs
              << " ms, inv=" << (before.detectedInvert ? "YES" : "NO")
              << ", coh8kAfter=" << coh8k << ", ph(500/8k)=" << ph500 << "/" << ph8k
              << " deg -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 5: Fractional-Octave RTA (AES17 -12 dBFS 1 kHz Sine + Pink Noise Flatness across octave boundaries)
bool gateRtaCalibrationAndFlatness()
{
    constexpr double sr = 48000.0;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    // 1) -12 dBFS 1 kHz Sine
    NRassAudioProcessor procSine;
    procSine.prepareToPlay(sr, 512);
    setParam(procSine.getState(), NRass::params::kViewMode, 1.0f);  // RTA + SPECTRO
    setParam(procSine.getState(), NRass::params::kSmoothOct, 2.0f); // 1/12 oct
    setParam(procSine.getState(), NRass::params::kRtaTilt, 0.0f);
    setParam(procSine.getState(), NRass::params::kSplWeight, 2.0f); // Z-FLAT
    setParam(procSine.getState(), NRass::params::kAvgTimeSec, 0.25f);

    const double amp = nbundle::dsp::dbToLin(-12.0);
    double ph = 0.0;
    for (int blk = 0; blk < 100; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float s = static_cast<float>(amp * std::sin(2.0 * nbundle::dsp::kPi * 1000.0 * ph / sr));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            ph += 1.0;
        }
        procSine.processBlock(buf, midi);
    }
    procSine.runAnalysisNow();
    const float rta1k = sampleAtFreq(procSine.getEngine().getSnapshot().rtaMeasDb, 1000.0);
    const bool sineOk = std::abs(rta1k - (-12.0f)) < 0.75f;

    // 2) Pink Noise 1/3-Octave RTA flatness from 63 Hz to 8 kHz
    NRassAudioProcessor procPink;
    procPink.prepareToPlay(sr, 512);
    setParam(procPink.getState(), NRass::params::kViewMode, 1.0f);  // RTA + SPECTRO
    setParam(procPink.getState(), NRass::params::kSmoothOct, 4.0f); // 1/3 oct
    setParam(procPink.getState(), NRass::params::kRtaTilt, 0.0f);
    setParam(procPink.getState(), NRass::params::kSplWeight, 2.0f); // Z-FLAT
    setParam(procPink.getState(), NRass::params::kAvgTimeSec, 1.20f);

    PinkGen pink;
    for (int blk = 0; blk < 320; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float s = pink.next() * 0.5f;
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        procPink.processBlock(buf, midi);
    }
    procPink.runAnalysisNow();
    const auto& rta = procPink.getEngine().getSnapshot().rtaMeasDb;
    const std::array<double, 8> testBands { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };
    float minB = 999.0f, maxB = -999.0f;
    for (double f : testBands)
    {
        const float v = sampleAtFreq(rta, f);
        minB = std::min(minB, v);
        maxB = std::max(maxB, v);
    }
    const float spreadDb = maxB - minB;
    const bool pinkOk = (maxB > -50.0f) && (spreadDb < 3.0f);
    const bool ok = sineOk && pinkOk;

    std::cout << "[Gate 5] Fractional-Octave RTA: 1kHz_sine=" << std::setprecision(2) << rta1k
              << " dBFS (exp -12.0), pink_1/3_spread(63..8k)=" << spreadDb
              << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 6: SPL IEC 61672 A/C/Z Weighting & Live IR Schroeder RT60
bool gateSplWeightingAndLiveIrRt60()
{
    constexpr double sr = 48000.0;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    auto runToneSpl = [&](double freqHz) -> NRass::AnalysisSnapshot
    {
        NRassAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        setParam(proc.getState(), NRass::params::kSplCalDb, 100.0f);
        double ph = 0.0;
        const double amp = nbundle::dsp::dbToLin(-10.0); // RMS = -13.01 dBFS => 86.99 dB SPL @ 1 kHz
        for (int blk = 0; blk < 120; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = static_cast<float>(amp * std::sin(2.0 * nbundle::dsp::kPi * freqHz * ph / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        return proc.getEngine().getSnapshot();
    };

    const auto s1k  = runToneSpl(1000.0);
    const auto s100 = runToneSpl(100.0);

    // At 1 kHz: A, C, Z must agree within 0.2 dB (~87.0 dB SPL)
    const bool cal1kOk = std::abs(s1k.splFastZ - 86.99f) < 0.35f
                      && std::abs(s1k.splFastA - s1k.splFastZ) < 0.25f
                      && std::abs(s1k.splFastC - s1k.splFastZ) < 0.25f;
    // At 100 Hz: IEC 61672 A-weighting = -19.1 dB, C-weighting = -0.3 dB
    const float diffA100 = s100.splFastA - s100.splFastZ;
    const float diffC100 = s100.splFastC - s100.splFastZ;
    const bool wt100Ok = std::abs(diffA100 - (-19.1f)) < 1.0f && std::abs(diffC100 - (-0.3f)) < 0.5f;

    // Synthetic decaying feedback comb/reverb IR check (target RT60 ~ 0.18 s within Live IR window)
    NRassAudioProcessor procIr;
    procIr.prepareToPlay(sr, 512);
    setParam(procIr.getState(), NRass::params::kViewMode, 2.0f); // LIVE IR / ETC
    // Simple sparse multi-tap exponential decay FIR of RT60 = 0.16 s (-60 dB at 0.16 s => alpha = 10^(-3 / (0.16 * sr)))
    constexpr int numTaps = 24;
    std::array<int, numTaps> tapDelays {};
    std::array<float, numTaps> tapGains {};
    for (int t = 0; t < numTaps; ++t)
    {
        tapDelays[static_cast<size_t>(t)] = t * 180; // every 3.75 ms up to 86 ms
        const double timeSec = static_cast<double>(tapDelays[static_cast<size_t>(t)]) / sr;
        const double env = std::pow(10.0, (-60.0 * (timeSec / 0.16)) / 20.0);
        tapGains[static_cast<size_t>(t)] = static_cast<float>((t % 2 == 0 ? 1.0 : -0.85) * env);
    }
    std::vector<float> irHist(8192, 0.0f);
    int wPos = 0;
    XorShiftRng rng { 0x55AA1234u };
    for (int blk = 0; blk < 160; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = rng.nextWhite() * 0.35f;
            irHist[static_cast<size_t>(wPos & 8191)] = x;
            float y = 0.0f;
            for (int t = 0; t < numTaps; ++t)
                y += tapGains[static_cast<size_t>(t)] * irHist[static_cast<size_t>((wPos - tapDelays[static_cast<size_t>(t)]) & 8191)];
            ++wPos;
            buf.setSample(0, i, x);
            buf.setSample(1, i, y);
        }
        procIr.processBlock(buf, midi);
    }
    procIr.runAnalysisNow();
    const auto irSnap = procIr.getEngine().getSnapshot();
    const bool irOk = irSnap.rt60Valid && (irSnap.rt60Sec > 0.11f && irSnap.rt60Sec < 0.23f);

    const bool ok = cal1kOk && wt100Ok && irOk;
    std::cout << "[Gate 6] SPL IEC 61672 & Live IR RT60: 1k_Z=" << std::setprecision(2) << s1k.splFastZ
              << "dBSPL, 100Hz_dA=" << diffA100 << "dB, 100Hz_dC=" << diffC100
              << "dB, RT60=" << irSnap.rt60Sec << "s (exp ~0.16s) -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 7: Inter-instance LINK TX -> LINK RX Transfer Function across BUS A (zero sidechain)
bool gateInterInstanceLinkBus()
{
    constexpr double sr = 48000.0;
    NRassAudioProcessor txProc, rxProc;
    txProc.prepareToPlay(sr, 512);
    rxProc.prepareToPlay(sr, 512);

    setParam(txProc.getState(), NRass::params::kViewMode,  0.0f);
    setParam(txProc.getState(), NRass::params::kRouteMode, 2.0f); // LINK TX
    setParam(txProc.getState(), NRass::params::kLinkBus,   0.0f); // BUS A
    setParam(rxProc.getState(), NRass::params::kViewMode,  0.0f);
    setParam(rxProc.getState(), NRass::params::kRouteMode, 3.0f); // LINK RX
    setParam(rxProc.getState(), NRass::params::kLinkBus,   0.0f); // BUS A
    setParam(rxProc.getState(), NRass::params::kAvgTimeSec, 0.35f);

    nbundle::dsp::Biquad64 chainEq;
    chainEq.setPeak(sr, 1000.0, 1.0, 6.0);

    PinkGen pink;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    for (int blk = 0; blk < 180; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = pink.next() * 0.4f;
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
        }
        // 1. Pre-FX instance transmits clean Reference to BUS A
        txProc.processBlock(buf, midi);

        // 2. Simulated DAW FX chain (+6 dB @ 1 kHz)
        for (int i = 0; i < 512; ++i)
        {
            const float y = static_cast<float>(chainEq.process(static_cast<double>(buf.getSample(0, i))));
            buf.setSample(0, i, y);
            buf.setSample(1, i, y);
        }

        // 3. Post-FX instance reads Reference from BUS A and computes Transfer Function
        rxProc.processBlock(buf, midi);
    }
    rxProc.runAnalysisNow();

    const auto snap = rxProc.getEngine().getSnapshot();
    const float mag1k = sampleAtFreq(snap.tfMagDb, 1000.0);
    const float coh1k = sampleAtFreq(snap.coherence, 1000.0);
    const bool ok = snap.linkRxActive && std::abs(mag1k - 6.0f) < 0.75f && coh1k > 0.95f;

    std::cout << "[Gate 7] Inter-Instance LINK TX->RX (BUS A): active=" << (snap.linkRxActive ? "YES" : "NO")
              << ", mag1k=" << std::setprecision(2) << mag1k << " dB (exp +6.0), coh1k=" << coh1k
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 8: CPU Headroom Benchmark (must be < 1.0% audio-thread CPU and < 2.0% total w/ synchronous MR-FFT!)
bool gateCpuHeadroom()
{
    NRassAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    constexpr int numBlocks = 2000; // 21.333 seconds of real-time 48 kHz stereo audio
    proc.prepareToPlay(sr, blockSize);

    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    XorShiftRng rng;
    for (int i = 0; i < blockSize; ++i)
    {
        const float x = rng.nextWhite() * 0.3f;
        buf.setSample(0, i, x);
        buf.setSample(1, i, x * 0.85f);
    }

    const auto t0 = std::chrono::steady_clock::now();
    bool finiteOk = true;
    for (int blk = 0; blk < numBlocks; ++blk)
    {
        proc.processBlock(buf, midi);
        // Also drive synchronous MR-FFT analysis at realistic worker cadence (~every 4 blocks) to measure FULL DSP cost
        if ((blk & 3) == 3)
            proc.runAnalysisNow();
        if (!checkFinite(buf))
            finiteOk = false;
    }
    const auto t1 = std::chrono::steady_clock::now();

    const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = (static_cast<double>(numBlocks) * static_cast<double>(blockSize)) / sr;
    const double cpuPct = (elapsedSec / audioSec) * 100.0;
    const bool ok = finiteOk && (cpuPct < 2.0); // Target < 2% total (audio + MR-FFT + IR + SPL combined!)

    std::cout << "[Gate 8] Full Engine CPU Benchmark (Audio + MR-FFT + IR + SPL @ 48 kHz): "
              << std::setprecision(3) << cpuPct << "% of 1 core ("
              << elapsedSec * 1000.0 << " ms for " << std::setprecision(1) << audioSec << " s audio) -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 9: Stereo Mix Frequency Analyzer (MIX SPECTRUM: Total L+R, Mid, Side & Per-Frequency Phase Correlation)
bool gateMixSpectrumAnalyzer()
{
    NRassAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NRass::params::kViewMode,  4.0f); // MIX SPECTRUM (8192-pt HD)
    setParam(st, NRass::params::kSmoothOct, 0.0f); // 1/48 crisp HD
    setParam(st, NRass::params::kRtaTilt,   0.0f);
    setParam(st, NRass::params::kSplWeight, 2.0f); // Z-FLAT
    setParam(st, NRass::params::kAvgTimeSec, 0.30f);

    const double amp100 = nbundle::dsp::dbToLin(-12.0); // In-phase Mono @ 100 Hz
    const double amp2k  = nbundle::dsp::dbToLin(-18.0); // Out-of-phase Side @ 2000 Hz
    double ph = 0.0;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    for (int blk = 0; blk < 180; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float mono100 = static_cast<float>(amp100 * std::sin(2.0 * nbundle::dsp::kPi * 100.0 * ph / sr));
            const float side2k  = static_cast<float>(amp2k  * std::sin(2.0 * nbundle::dsp::kPi * 2000.0 * ph / sr));
            buf.setSample(0, i, mono100 + side2k);
            buf.setSample(1, i, mono100 - side2k);
            ph += 1.0;
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    const auto snap = proc.getEngine().getSnapshot();
    auto peakNearFreq = [](const std::array<float, NRass::kNumFreqBins>& arr, double hz) -> float
    {
        const int c = std::clamp(static_cast<int>(std::lround(NRass::freqHzToBinFloat(hz))), 1, NRass::kNumFreqBins - 2);
        return std::max({ arr[static_cast<size_t>(c - 1)], arr[static_cast<size_t>(c)], arr[static_cast<size_t>(c + 1)] });
    };
    const float mix100  = peakNearFreq(snap.mixTotalDb, 100.0);
    const float mid100  = peakNearFreq(snap.mixMidDb,   100.0);
    const float corr100 = sampleAtFreq(snap.mixStereoCorr, 100.0);
    const float mix2k   = peakNearFreq(snap.mixTotalDb, 2000.0);
    const float side2k  = peakNearFreq(snap.mixSideDb,  2000.0);
    const int b2k = std::clamp(static_cast<int>(std::lround(NRass::freqHzToBinFloat(2000.0))), 0, NRass::kNumFreqBins - 1);
    const float corr2k  = snap.mixStereoCorr[static_cast<size_t>(b2k)];

    const bool ok = std::abs(mix100 - (-12.0f)) < 0.75f
                 && std::abs(mid100 - (-12.0f)) < 0.75f
                 && corr100 > 0.95f
                 && std::abs(mix2k - (-18.0f)) < 0.75f
                 && std::abs(side2k - (-18.0f)) < 0.75f
                 && corr2k < -0.95f;

    std::cout << "[Gate 9] Stereo Mix Spectrum Analyzer: 100Hz_Mix=" << std::setprecision(2) << mix100
              << "dB (corr=" << corr100 << "), 2kHz_Mix=" << mix2k
              << "dB (side=" << side2k << "dB, corr=" << corr2k << ") -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 10: Extended 320 ms Delay Finder, .cal Mic Calibration, Trace Persistence/CSV & ISO 3382 C50/C80
bool gateMicCalTracePersistenceAndExtendedDelay()
{
    constexpr double sr = 48000.0;
    NRassAudioProcessor proc;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NRass::params::kViewMode, 0.0f);
    setParam(st, NRass::params::kRouteMode, 0.0f); // L=REF, R=MEAS
    setParam(st, NRass::params::kSmoothOct, 2.0f);
    setParam(st, NRass::params::kAvgTimeSec, 0.35f);

    // 1) Feed flat 0 dB system with 320 ms delay (15360 samples > old 200 ms cap!)
    constexpr int longDelaySmp = 15360; // 320.0 ms @ 48 kHz
    std::vector<float> ring(32768, 0.0f);
    int wp = 0;
    XorShiftRng rng { 0x99887766u };
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int blk = 0; blk < 260; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = rng.nextWhite() * 0.35f;
            ring[static_cast<size_t>(wp & 32767)] = x;
            const float y = ring[static_cast<size_t>((wp - longDelaySmp) & 32767)];
            ++wp;
            buf.setSample(0, i, x);
            buf.setSample(1, i, y);
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();
    const auto snapDelay = proc.getEngine().getSnapshot();
    const bool longDelayOk = snapDelay.delayValid && std::abs(snapDelay.detectedDelayMs - 320.0f) < 0.25f;

    // 2) Apply 320 ms delay and verify .cal mic calibration subtraction (+4.0 dB error at 1 kHz -> -4.0 dB TF)
    proc.applyDelayFinder();
    proc.clearAverages();
    for (int blk = 0; blk < 160; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = rng.nextWhite() * 0.35f;
            ring[static_cast<size_t>(wp & 32767)] = x;
            const float y = ring[static_cast<size_t>((wp - longDelaySmp) & 32767)];
            ++wp;
            buf.setSample(0, i, x);
            buf.setSample(1, i, y);
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();
    const float rawTf1k = sampleAtFreq(proc.getEngine().getSnapshot().tfMagDb, 1000.0);

    const juce::String calText =
        "* UMIK-1 Test Cal\n"
        "20.0 0.0 0.0\n"
        "500.0 0.0 0.0\n"
        "1000.0 4.0 15.0\n"
        "2000.0 0.0 0.0\n"
        "20000.0 0.0 0.0\n";
    const bool calLoaded = proc.getEngine().setMicCalibrationText("UMIK-Test", calText);
    proc.runAnalysisNow();
    const auto calSnap = proc.getEngine().getSnapshot();
    const float calTf1k = sampleAtFreq(calSnap.tfMagDb, 1000.0);
    const bool calOk = calLoaded && calSnap.micCalActive && std::abs((calTf1k - rawTf1k) - (-4.0f)) < 0.25f;

    // 3) Capture trace -> save state -> restore in fresh processor -> verify trace + micCal + CSV export
    proc.captureTrace(0);
    juce::MemoryBlock stateMb;
    proc.getStateInformation(stateMb);

    NRassAudioProcessor restored;
    restored.prepareToPlay(sr, 512);
    restored.setStateInformation(stateMb.getData(), static_cast<int>(stateMb.getSize()));
    const auto restoredTrace = restored.getTrace(0);
    const bool persistOk = restoredTrace.active
                        && restoredTrace.label.isNotEmpty()
                        && restored.hasMicCalibration()
                        && restored.getMicCalibrationName() == "UMIK-Test";

    const juce::File tmpCsv = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("nrass_gate10_trace.csv");
    const bool csvOk = restored.exportTraceToCsv(0, tmpCsv)
                    && tmpCsv.loadFileAsString().contains("Frequency_Hz,Magnitude_dB,Phase_deg,Coherence,RTA_dB");
    tmpCsv.deleteFile();

    // 4) ISO 3382 C50 / C80 finite sanity on the live impulse
    const bool isoOk = std::isfinite(calSnap.c50Db) && std::isfinite(calSnap.c80Db)
                    && (calSnap.c80Db >= calSnap.c50Db - 0.5f);

    const bool ok = longDelayOk && calOk && persistOk && csvOk && isoOk;
    std::cout << "[Gate 10] Extended 320ms Delay, .cal Mic Cal, Trace Persist/CSV & ISO3382: det="
              << std::setprecision(2) << snapDelay.detectedDelayMs << "ms, calDelta1k="
              << (calTf1k - rawTf1k) << "dB, persist=" << (persistOk ? "OK" : "FAIL")
              << ", csv=" << (csvOk ? "OK" : "FAIL")
              << ", C50/C80=" << calSnap.c50Db << "/" << calSnap.c80Db << "dB -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// Gate 11: Smaart v9 Spatial Averaging, Concert SPL 1m/15m Logger & Alarm CSV, Target Curves
bool gateSpatialAverageSplLoggerAndTargetCurves()
{
    constexpr double sr = 48000.0;
    NRassAudioProcessor proc;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NRass::params::kViewMode, 0.0f);
    setParam(st, NRass::params::kRouteMode, 0.0f);
    setParam(st, NRass::params::kSmoothOct, 2.0f);
    setParam(st, NRass::params::kAvgTimeSec, 0.25f);
    setParam(st, NRass::params::kSplCalDb, 110.0f);
    proc.getEngine().setSplAlarmThresholdDb(92.0f);

    // Capture Mic 1 (flat 0 dB) into T1, Mic 2 (+6 dB @ 1 kHz) into T2, then Spatial Power Avg into T3
    auto feedSystem = [&](double gainDb)
    {
        proc.clearAverages();
        XorShiftRng rng { 0x11223344u };
        const float g = static_cast<float>(nbundle::dsp::dbToLin(gainDb));
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int blk = 0; blk < 140; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = rng.nextWhite() * 0.45f;
                buf.setSample(0, i, x);
                buf.setSample(1, i, x * g);
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
    };

    feedSystem(0.0);
    proc.captureTrace(0);
    feedSystem(6.0);
    proc.captureTrace(1);

    const bool avgOk = proc.captureSpatialAverageTrace(2, false);
    const auto avgTrace = proc.getTrace(2);
    // Exact power average of 0 dB (P=1) and +6.02 dB (P=4) = 10*log10(2.5) = +3.98 dB!
    const float avg1k = sampleAtFreq(avgTrace.magDb, 1000.0);
    const bool spatialMagOk = avgOk && std::abs(avg1k - 3.98f) < 0.65f;

    const auto splSnap = proc.getEngine().getSnapshot();
    const bool splLogOk = (splSnap.splLeqA1m > 85.0f) && (splSnap.splLeqA15m > 85.0f)
                       && (splSnap.splAlarmExposureSec > 0.2f);
    const auto splCsv = proc.getEngine().exportSplLogCsv();
    const bool splCsvOk = splCsv.contains("Time_Sec,SPL_Fast_dBA,SPL_Fast_dBC,SPL_LAeq_dBA")
                       && splCsv.contains("LAeq_1m=");

    std::array<float, NRass::kNumFreqBins> paTarget {};
    NRass::Engine::buildTargetCurve(NRass::Engine::TargetCurve::LivePaTilt, paTarget);
    const float pa60 = sampleAtFreq(paTarget, 60.0);
    const float pa10k = sampleAtFreq(paTarget, 10000.0);
    const bool targetOk = (pa60 > 3.0f) && (pa10k < -2.5f);

    const bool ok = spatialMagOk && splLogOk && splCsvOk && targetOk;
    std::cout << "[Gate 11] Spatial Avg, SPL 1m/15m Logger & Target Curves: avg1k="
              << std::setprecision(2) << avg1k << "dB (exp 3.98), LAeq1m=" << splSnap.splLeqA1m
              << "dBA, alarmSec=" << splSnap.splAlarmExposureSec << "s, PA_Tilt(60/10k)="
              << pa60 << "/" << pa10k << "dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool saveEditorPng(NRassAudioProcessor& proc, const juce::File& outFile,
                   float previewHoverNormX = -1.0f, bool showBrowser = false)
{
    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NRassAudioProcessorEditor*>(editor.get()))
    {
        e->refreshVisualsNow();
        if (previewHoverNormX >= 0.0f)
            e->setPreviewHover(previewHoverNormX);
        if (showBrowser)
            e->openPresetBrowser();
    }

    const int w = editor->getWidth();
    const int h = editor->getHeight();
    juce::Image img(juce::Image::ARGB, w * 2, h * 2, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        editor->paintEntireComponent(g, true);
    }

    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    if (auto stream = outFile.createOutputStream())
    {
        juce::PNGImageFormat png;
        png.writeImageToStream(img, *stream);
        std::cout << "Saved 2x UI screenshot to " << outFile.getFullPathName()
                  << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
        return true;
    }
    std::cerr << "Failed to write screenshot to " << outFile.getFullPathName() << "\n";
    return false;
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NRassAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    proc.setCurrentProgram(1); // "Dual-FFT Transfer Fn"
    auto& st = proc.getState();
    setParam(st, NRass::params::kViewMode, 0.0f);    // TRANSFER FN
    setParam(st, NRass::params::kRouteMode, 0.0f);   // L=REF / R=MEAS
    setParam(st, NRass::params::kRefDelayMs, 4.25f); // Aligned 4.25 ms propagation delay
    setParam(st, NRass::params::kSmoothOct, 1.0f);   // 1/24 oct
    setParam(st, NRass::params::kAvgTimeSec, 0.80f);

    nbundle::dsp::Biquad64 roomLow, roomBump, roomPres, roomAir;
    roomLow.setShelf(sr, 75.0, 0.75, 3.2, false);
    roomBump.setPeak(sr, 260.0, 1.4, 4.8);
    roomPres.setPeak(sr, 2800.0, 1.8, -3.6);
    roomAir.setShelf(sr, 11000.0, 0.707, -2.5, true);

    constexpr int delaySmpl = 204; // 4.25 ms @ 48 kHz
    std::vector<float> dlyBuf(1024, 0.0f);
    int wPos = 0;
    PinkGen pink;
    XorShiftRng ambientRng { 0x77771111u };
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    for (int blk = 0; blk < 220; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = pink.next() * 0.42f;
            dlyBuf[static_cast<size_t>(wPos & 1023)] = x;
            const double xd = static_cast<double>(dlyBuf[static_cast<size_t>((wPos - delaySmpl) & 1023)]);
            ++wPos;
            const double y = roomAir.process(roomPres.process(roomBump.process(roomLow.process(xd))))
                           + static_cast<double>(ambientRng.nextWhite()) * 0.015;
            buf.setSample(0, i, x);
            buf.setSample(1, i, static_cast<float>(y));
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();
    proc.captureTrace(0); // Capture T1 ("BEFORE EQ")

    proc.clearAverages();
    nbundle::dsp::Biquad64 corrBump, corrPres;
    corrBump.setPeak(sr, 260.0, 1.4, -3.8);
    corrPres.setPeak(sr, 2800.0, 1.8, 2.8);

    for (int blk = 0; blk < 220; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float x = pink.next() * 0.42f;
            dlyBuf[static_cast<size_t>(wPos & 1023)] = x;
            const double xd = static_cast<double>(dlyBuf[static_cast<size_t>((wPos - delaySmpl) & 1023)]);
            ++wPos;
            double y = roomAir.process(roomPres.process(roomBump.process(roomLow.process(xd))));
            y = corrPres.process(corrBump.process(y)) + static_cast<double>(ambientRng.nextWhite()) * 0.012;
            buf.setSample(0, i, x);
            buf.setSample(1, i, static_cast<float>(y));
        }
        proc.processBlock(buf, midi);
    }
    proc.runAnalysisNow();

    return saveEditorPng(proc, juce::File(outPath)) ? 0 : 1;
}

int renderGallery(const juce::String& dirPath)
{
    juce::File dir(dirPath);
    dir.createDirectory();

    // 1. Main Transfer Function (Plugin.png)
    if (renderScreenshot(dir.getChildFile("Plugin.png").getFullPathName()) != 0)
        return 1;

    juce::ScopedJuceInitialiser_GUI guiInit;
    constexpr double sr = 48000.0;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    // 0. Mix_Spectrum.png (8192-pt High-Definition Blackman-Harris Mastering Spectrum @ +4.5 dB/oct, 1/48 crisp resolution)
    {
        NRassAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(0); // "Master Mix Spectrum HD" (1/48 crisp HD, +4.5 dB/oct mastering tilt)

        PinkGen pinkM, pinkS;
        nbundle::dsp::Biquad64 subHpf, bassBody, lowMid, hfRoll, airLpf;
        subHpf.setHighpass(sr, 30.0, 0.707);
        bassBody.setPeak(sr, 62.0, 1.05, 5.2);
        lowMid.setPeak(sr, 210.0, 0.9, 1.8);
        hfRoll.setShelf(sr, 1600.0, 0.50, -9.5, true);
        airLpf.setLowpass(sr, 17500.0, 0.65);

        nbundle::dsp::Biquad64 sideHpf, sideRoll;
        sideHpf.setHighpass(sr, 160.0, 0.75);
        sideRoll.setShelf(sr, 1800.0, 0.50, -10.0, true);

        double ph = 0.0;
        for (int blk = 0; blk < 260; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = ph / sr;
                double harmM = 0.0, harmS = 0.0;
                for (int h = 1; h <= 14; ++h)
                {
                    const double amp = 0.022 / std::pow(static_cast<double>(h), 1.15);
                    harmM += amp * std::sin(2.0 * nbundle::dsp::kPi * (110.0 * h) * t + h * 0.7)
                           + amp * 0.8 * std::sin(2.0 * nbundle::dsp::kPi * (164.8 * h) * t + h * 1.3);
                    if (h >= 3)
                        harmS += amp * 0.55 * std::cos(2.0 * nbundle::dsp::kPi * (130.8 * h) * t + h * 0.9);
                }

                double mid = pinkM.next() * 0.36 + harmM;
                mid = airLpf.process(hfRoll.process(lowMid.process(bassBody.process(subHpf.process(mid)))));

                double side = pinkS.next() * 0.22 + harmS;
                side = sideRoll.process(sideHpf.process(side));

                buf.setSample(0, i, static_cast<float>(mid + side));
                buf.setSample(1, i, static_cast<float>(mid - side));
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        if (!saveEditorPng(proc, dir.getChildFile("Mix_Spectrum.png")))
            return 1;
    }

    // 2. TransferFn_Cursor.png (Crossover & Phase Dispersion + T1/T2 + Interactive Crosshair Cursor + Polar Avg)
    {
        NRassAudioProcessor txProc, proc;
        txProc.prepareToPlay(sr, 512);
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(4); // "PA Sub/Top Xover Align"
        auto& st = proc.getState();
        setParam(txProc.getState(), NRass::params::kRouteMode, 2.0f); // LINK TX
        setParam(st, NRass::params::kRouteMode, 3.0f);                // LINK RX <- BUS A
        setParam(st, NRass::params::kRefDelayMs, 6.80f);
        setParam(st, NRass::params::kAutoNorm, 0.0f);

        PinkGen pink;
        XorShiftRng noiseRng { 0x31415926u };
        constexpr int dly = 326; // 6.79 ms
        std::vector<float> dBuf(2048, 0.0f);
        int wp = 0;

        // First capture Sub-only lowpass trace into T1
        nbundle::dsp::Biquad64 subLp1, subLp2;
        subLp1.setLowpass(sr, 95.0, 0.707);
        subLp2.setLowpass(sr, 95.0, 0.707);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = pink.next() * 0.45f;
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            txProc.processBlock(buf, midi);
            for (int i = 0; i < 512; ++i)
            {
                const float x = buf.getSample(0, i);
                dBuf[static_cast<size_t>(wp & 2047)] = x;
                const double xd = dBuf[static_cast<size_t>((wp - dly) & 2047)];
                ++wp;
                const float y = static_cast<float>(subLp2.process(subLp1.process(xd)) + noiseRng.nextWhite() * 0.008);
                buf.setSample(0, i, y); buf.setSample(1, i, y);
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        proc.captureTrace(0); // T1 = Sub

        // Capture Top-only highpass trace into T2
        proc.clearAverages();
        nbundle::dsp::Biquad64 topHp1, topHp2, topEq, apDisp;
        topHp1.setHighpass(sr, 95.0, 0.707);
        topHp2.setHighpass(sr, 95.0, 0.707);
        topEq.setPeak(sr, 1350.0, 1.5, 3.4);
        apDisp.setAllpass(sr, 420.0, 0.85);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = pink.next() * 0.45f;
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            txProc.processBlock(buf, midi);
            for (int i = 0; i < 512; ++i)
            {
                const float x = buf.getSample(0, i);
                dBuf[static_cast<size_t>(wp & 2047)] = x;
                const double xd = dBuf[static_cast<size_t>((wp - dly) & 2047)];
                ++wp;
                const float y = static_cast<float>(apDisp.process(topEq.process(topHp2.process(topHp1.process(xd)))) + noiseRng.nextWhite() * 0.010);
                buf.setSample(0, i, y); buf.setSample(1, i, y);
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        proc.captureTrace(1); // T2 = Top

        // Live combined Sub + Top aligned system
        proc.clearAverages();
        subLp1.reset(); subLp2.reset(); topHp1.reset(); topHp2.reset(); topEq.reset(); apDisp.reset();
        for (int blk = 0; blk < 220; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = pink.next() * 0.45f;
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            txProc.processBlock(buf, midi);
            for (int i = 0; i < 512; ++i)
            {
                const float x = buf.getSample(0, i);
                dBuf[static_cast<size_t>(wp & 2047)] = x;
                const double xd = dBuf[static_cast<size_t>((wp - dly) & 2047)];
                ++wp;
                const double sub = subLp2.process(subLp1.process(xd)) * 1.18;
                const double top = apDisp.process(topEq.process(topHp2.process(topHp1.process(xd))));
                const float y = static_cast<float>(sub + top + noiseRng.nextWhite() * 0.012);
                buf.setSample(0, i, y); buf.setSample(1, i, y);
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        // Hover cursor right at 1.35 kHz (log10(1350/20)/3 = 0.610)
        if (!saveEditorPng(proc, dir.getChildFile("TransferFn_Cursor.png"), 0.610f))
            return 1;
        // Also render PresetBrowser.png on top of this rich session
        if (!saveEditorPng(proc, dir.getChildFile("PresetBrowser.png"), -1.0f, true))
            return 1;
    }

    // 3. RTA_Spectrograph.png (1/12-Octave RTA + Vibrant Scrolling Waterfall Spectrograph with Stage Feedback Ring)
    {
        NRassAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(8); // "1/12 RTA + Spectrograph" (0.0 dB/oct RTA tilt)
        auto& st = proc.getState();
        setParam(st, NRass::params::kViewMode, 1.0f);  // RTA + SPECTRO
        setParam(st, NRass::params::kSmoothOct, 2.0f); // 1/12 oct
        setParam(st, NRass::params::kAvgTimeSec, 0.55f);

        PinkGen pinkL, pinkR;
        nbundle::dsp::Biquad64 refBass, refSlope, measBass, measSlope;
        refBass.setPeak(sr, 72.0, 1.1, 5.5);
        refSlope.setShelf(sr, 2200.0, 0.55, -9.5, true);
        measBass.setPeak(sr, 72.0, 1.1, 6.2);
        measSlope.setShelf(sr, 2200.0, 0.55, -10.5, true);

        double tSample = 0.0;
        for (int step = 0; step < 210; ++step)
        {
            const double envKick = (step % 18 < 5) ? 0.34 : 0.08;
            const double sweepHz = 220.0 * std::pow(7.0, 0.5 * (1.0 + std::sin(step * 0.11)));
            for (int blk = 0; blk < 3; ++blk)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = tSample / sr;
                    const double ref = refSlope.process(refBass.process(pinkL.next() * 1.15))
                                     + 0.10 * std::sin(2.0 * nbundle::dsp::kPi * 82.0 * t);
                    const double meas = measSlope.process(measBass.process(pinkR.next() * 1.25))
                                      + envKick * std::sin(2.0 * nbundle::dsp::kPi * 68.0 * t)
                                      + 0.08 * std::sin(2.0 * nbundle::dsp::kPi * sweepHz * t)
                                      + 0.15 * std::sin(2.0 * nbundle::dsp::kPi * 2450.0 * t);
                    buf.setSample(0, i, static_cast<float>(ref));
                    buf.setSample(1, i, static_cast<float>(meas));
                    tSample += 1.0;
                }
                proc.processBlock(buf, midi);
            }
            proc.runAnalysisNow();
        }
        // Hover cursor right on the 2.45 kHz feedback hotspot (log10(2450/20)/3 = 0.696)
        if (!saveEditorPng(proc, dir.getChildFile("RTA_Spectrograph.png"), 0.696f))
            return 1;
    }

    // 4. LiveIR_ETC.png (Room Impulse Response, Early Reflections, Logarithmic ETC & Schroeder RT60)
    {
        NRassAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(8); // "Live IR & Room RT60"
        auto& st = proc.getState();
        setParam(st, NRass::params::kViewMode, 2.0f); // LIVE IR / ETC
        setParam(st, NRass::params::kRefDelayMs, 12.40f);

        constexpr int baseDelay = 595; // 12.40 ms (4.25 m)
        constexpr int nTaps = 42;
        std::array<int, nTaps> delays {};
        std::array<float, nTaps> gains {};
        XorShiftRng tapRng { 0xA5A5F00Du };
        delays[0] = baseDelay;
        gains[0]  = 1.0f;
        for (int t = 1; t < nTaps; ++t)
        {
            const int rel = t * 98 + static_cast<int>((tapRng.nextWhite() + 1.0f) * 18.0f);
            delays[static_cast<size_t>(t)] = baseDelay + rel;
            const double relSec = static_cast<double>(rel) / sr;
            const double decay = std::pow(10.0, (-60.0 * (relSec / 0.24)) / 20.0);
            gains[static_cast<size_t>(t)] = static_cast<float>((t % 2 == 0 ? 0.72 : -0.68) * decay);
        }

        std::vector<float> irRing(16384, 0.0f);
        int wp = 0;
        XorShiftRng sigRng { 0x13572468u };
        for (int blk = 0; blk < 190; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = sigRng.nextWhite() * 0.16f;
                irRing[static_cast<size_t>(wp & 16383)] = x;
                float y = 0.0f;
                for (int t = 0; t < nTaps; ++t)
                    y += gains[static_cast<size_t>(t)] * irRing[static_cast<size_t>((wp - delays[static_cast<size_t>(t)]) & 16383)];
                ++wp;
                buf.setSample(0, i, x);
                buf.setSample(1, i, y);
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        if (!saveEditorPng(proc, dir.getChildFile("LiveIR_ETC.png")))
            return 1;
    }

    // 5. SPL_LEQ.png (FOH Concert SPL & 30-Second Compliance History)
    {
        NRassAudioProcessor proc;
        proc.prepareToPlay(sr, 512);
        proc.setCurrentProgram(9); // "FOH Concert SPL & LEQ"
        auto& st = proc.getState();
        setParam(st, NRass::params::kViewMode, 3.0f); // SPL + LEQ
        setParam(st, NRass::params::kSplCalDb, 112.0f);

        PinkGen pink;
        double ph = 0.0;
        // Simulate ~32 seconds of dynamic live FOH concert mix (3000 blocks of 512 samples)
        for (int blk = 0; blk < 3000; ++blk)
        {
            const double sec = (blk * 512.0) / sr;
            const double dynEnv = 0.22 + 0.16 * std::sin(sec * 0.42) + 0.08 * std::cos(sec * 1.35)
                                + ((blk % 90 < 12) ? 0.18 : 0.0);
            for (int i = 0; i < 512; ++i)
            {
                const double sub = 0.55 * std::sin(2.0 * nbundle::dsp::kPi * 58.0 * ph / sr);
                const double body = pink.next() * 0.95;
                const float s = static_cast<float>(dynEnv * (body + sub));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
                ph += 1.0;
            }
            proc.processBlock(buf, midi);
        }
        proc.runAnalysisNow();
        if (!saveEditorPng(proc, dir.getChildFile("SPL_LEQ.png")))
            return 1;
    }

    return 0;
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(juce::String(argv[i + 1]));
        if (std::string(argv[i]) == "--gallery" && i + 1 < argc)
            return renderGallery(juce::String(argv[i + 1]));
    }

    std::cout << "============================================================\n";
    std::cout << " nRASS Offline DSP & Multi-Resolution FFT Verification Suite\n";
    std::cout << "============================================================\n";

    int passed = 0;
    constexpr int total = 11;

    if (gatePassthroughAndGenerator())    ++passed;
    if (gateMultiResTransferFunction())   ++passed;
    if (gateCoherenceEstimator())         ++passed;
    if (gateDelayFinderAndAlignment())    ++passed;
    if (gateRtaCalibrationAndFlatness())  ++passed;
    if (gateSplWeightingAndLiveIrRt60())  ++passed;
    if (gateInterInstanceLinkBus())       ++passed;
    if (gateCpuHeadroom())                ++passed;
    if (gateMixSpectrumAnalyzer())        ++passed;
    if (gateMicCalTracePersistenceAndExtendedDelay()) ++passed;
    if (gateSpatialAverageSplLoggerAndTargetCurves()) ++passed;

    std::cout << "------------------------------------------------------------\n";
    std::cout << " Result: " << passed << " / " << total << " gates PASSED\n";
    std::cout << "============================================================\n";

    return (passed == total) ? 0 : 1;
}
